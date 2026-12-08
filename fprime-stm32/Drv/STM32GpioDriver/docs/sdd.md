# Stm32::Stm32GpioDriver

## 1. Introduction

`Stm32GpioDriver` is a bare-metal implementation of the [`Drv.Gpio`](https://github.com/nasa/fprime/blob/devel/Drv/Interfaces/Gpio.fpp) interface for the STM32H7. Each instance owns exactly one GPIO line, configured once as either a push-pull output or a floating input via `open()`. Unlike [`Drv::LinuxGpioDriver`](https://github.com/nasa/fprime/blob/devel/Drv/LinuxGpioDriver/docs/sdd.md), there is no character-device/ioctl layer and no interrupt-detection thread: `gpioWrite`/`gpioRead` are synchronous ports that call `HAL_GPIO_WritePin()`/`HAL_GPIO_ReadPin()` directly on the caller's thread, and `gpioInterrupt` is left unconnected (EXTI/NVIC-based interrupt support, if ever needed, belongs in a separate ISR-latch-and-poll design, not a polling thread — bare-metal execution here has none).

## 2. Requirements

| Name | Description | Validation |
|---|---|---|
| STM32-GPIO-COMP-001 | Shall implement the `Drv.Gpio` interface | inspection |
| STM32-GPIO-COMP-002 | Shall configure a GPIO line as a push-pull output or a floating input | inspection |
| STM32-GPIO-COMP-003 | Shall apply a caller-supplied default state before an output pin's mode is enabled, so it never glitches | inspection |
| STM32-GPIO-COMP-004 | Shall reject read/write requests that do not match the configured mode, and requests before `open()` | inspection |
| STM32-GPIO-COMP-005 | Shall verify by register readback that the pin took the requested mode, and report `Fw::Success::FAILURE` with a `ConfigureError` event if it did not | inspection |

## 3. Design

### 3.1 Port model

`import Drv.Gpio` provides `gpioWrite`/`gpioRead` (sync input, each returning `Drv::GpioStatus`) and `gpioInterrupt` (`Svc.Cycle` output, left unconnected in this project's topology). There is no telemetry: a mode mismatch or a pre-`open()` call is already communicated to the immediate, synchronous caller via the `Drv::GpioStatus` return value, so there is nothing left to log per transaction.

`open()` is a plain public method (not a port) and returns `Fw::Success`. Two events report its outcome once per instance (`Stm32GpioDriver.fpp`):

| Event | Severity | ID | Arguments |
|---|---|---|---|
| `ConfigureSuccess` | activity high | 1 | `pin: U32`, `requestedMode: Fw.Direction` |
| `ConfigureError` | warning high | 0 | `pin: U32`, `requestedMode: Fw.Direction` |

A single instance owns one line, so there are no instance-selection macros in `Drv/config/Stm32Config.hpp` for GPIO: the `Stm32::GpioPort` enum (`A`..`K`, `Stm32GpioDriver.hpp`) covers every port, and `Stm32GpioDriver.cpp`'s `toHalPort()`/`enableGpioClock()` guard each case on the HAL's own `defined(GPIOx)`/`defined(__HAL_RCC_GPIOx_CLK_ENABLE)` so a part without a given port simply never resolves it (and then `FW_ASSERT`s on the null handle).

### 3.2 `open()`

Enables the target port's AHB4 clock (explicit `__HAL_RCC_GPIOx_CLK_ENABLE()` switch, matching the convention CubeMX already generates in `FprimeStm32BaremetalReference/Hardware/stm32h753_hal/Core/Src/gpio.c`), writes the requested default level *before* switching an output pin's mode register, then calls `HAL_GPIO_Init()`. Ordering the write first avoids a transient glitch through whatever level happened to be latched in the output register at reset.

`hwConfigurePin()` then reads the configuration back (`halPort->MODER >> (POSITION_VAL(pin) * 2) & GPIO_MODE`) and compares it against what was requested; `open()` returns `Fw::Success::FAILURE` and emits `ConfigureError` if the readback does not match, leaving `m_opened` false so every subsequent port call returns `NOT_OPENED`.

### 3.3 `gpioWrite`/`gpioRead`

Both check `m_opened` (`NOT_OPENED` if `open()` was never called) and `m_mode` (`INVALID_MODE` if the pin was configured for the other direction) before touching hardware, then call `HAL_GPIO_WritePin()`/`HAL_GPIO_ReadPin()` and translate `Fw::Logic::HIGH`/`LOW` to `GPIO_PIN_SET`/`RESET`.

## 4. Usage

`open(port, pin, mode, defaultState = Fw::Logic::LOW)` takes a `Stm32::GpioPort`, a pin **bit mask** (not a pin index -- pass the HAL's `GPIO_PIN_n` macro), an `Fw::Direction` (`OUT`/`IN`), and the initial level for an output pin. It returns `Fw::Success`.

```cpp
// configureTopology(), from ReferenceDeploymentTopology.cpp -- on-board LED1 (PF10):
const Fw::Success gpioDriverOpened = gpioDriver.open(Stm32::GpioPort::F, GPIO_PIN_10, Fw::Direction::OUT);
if (gpioDriverOpened == Fw::Success::FAILURE) {
    Fw::Logger::log("[ERROR] Failed to open GPIO\n");
}
```

A second instance is just a second component instance with its own `open()` call -- this driver keeps no file-static state at all, so any number of lines across any number of ports can be open simultaneously. The reference deployment does exactly this for the RFM9X reset line (`Stm32::GpioPort::K`, `GPIO_PIN_2`).
