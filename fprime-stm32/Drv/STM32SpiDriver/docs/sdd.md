# Stm32::Stm32SpiDriver

## 1. Introduction

`Stm32SpiDriver` is a bare-metal implementation of the [`Drv.Spi`](https://github.com/nasa/fprime/blob/devel/Drv/Interfaces/Spi.fpp) interface for an STM32H7 SPI peripheral, selected per instance at `open()` time. It is a raw bus-master driver only: there is no sensor-specific register model layered on top -- a sensor component (or a topology-level test command) is expected to drive this component's ports directly, framing its own register-address/data bytes into the write buffer.

Each instance is opened in exactly one transfer mode, chosen by the caller at `open()` time. `Stm32::TransferMode` is a two-value `enum class` defined in [`Drv/config/Stm32TransferMode.hpp`](https://github.com/fprime-community/fprime-stm32/blob/devel/fprime-stm32/Drv/config/Stm32TransferMode.hpp) and shared with `Stm32I2cDriver`/`Stm32UartDriver`; it is registered as a config header by `Drv/config/CMakeLists.txt`, so a consuming project can override the file but not the two enumerator names:

- **`Stm32::TransferMode::POLLED`** (the default for this driver): `SpiWriteRead`/`SpiReadWrite` perform a single blocking `HAL_SPI_TransmitReceive()` call and return once the transfer is physically complete. No DMA setup, no cache-coherence concern, and the buffers may live in any RAM region including DTCM -- the right choice for small, low-rate sensors (e.g. the BMP280).
- **`Stm32::TransferMode::DMA`**: the instance serves `spiWriteReadAsync`, a request/completion port pair. A request starts `HAL_SPI_TransmitReceive_DMA()` and returns immediately; the transfer completes asynchronously, and `poll()` -- called every cyclic-executive pass, not from a rate group -- drains the ISR-latched outcome and invokes the completion port. This is the appropriate mode for anything that must not block the cyclic executive while a transfer is in flight (in this project: the RFM9X radio). Buffers handed to this path **must not** live in DTCM -- see §3.7.

`spiWriteReadAsync` is the port that is mode-gated: it rejects every request on a POLLED instance (§3.5). `SpiWriteRead`/`SpiReadWrite` are *not* gated -- the handler never reads `m_transferMode` at all (`Stm32SpiDriverCommon.cpp:59-98`), so invoking them on a DMA-mode instance issues a blocking `HAL_SPI_TransmitReceive()` on a DMA-linked handle. No client in this project does that; a DMA-mode instance is expected to use only `spiWriteReadAsync`.

## 2. Requirements

| Name | Description | Validation |
|---|---|---|
| STM32-SPI-COMP-001 | Shall implement the `Drv.Spi` interface | inspection |
| STM32-SPI-COMP-002 | Shall configure a caller-selected SPI instance (via `MX_SPIn_Init()`) and a caller-selected chip-select GPIO pin at `open()`, and reject transactions issued before `open()` | inspection |
| STM32-SPI-COMP-003 | Shall drive the configured chip-select pin low for the duration of each transfer and high otherwise | inspection |
| STM32-SPI-COMP-004 | Shall perform a blocking full-duplex transfer of equal-sized write/read buffers via `SpiWriteRead`/`SpiReadWrite` when opened `POLLED`, bounded by a caller-selected transaction watchdog | inspection |
| STM32-SPI-COMP-005 | Shall support multiple simultaneous instances (different SPI peripheral and/or chip-select pin per instance, independently POLLED or DMA) with no shared mutable component state between them | inspection |
| STM32-SPI-COMP-010 | Shall check the shared peripheral's busy state before asserting its own chip-select, so it never selects its device while a sibling instance on the same peripheral is transferring (see §3.8 for the limits of this check) | inspection, test |
| STM32-SPI-COMP-006 | Shall select POLLED (default) or DMA transfer per instance at `open()` time | inspection, test |
| STM32-SPI-COMP-007 | When opened DMA, shall serve `spiWriteReadAsync` requests by starting `HAL_SPI_TransmitReceive_DMA()` and returning immediately, delivering exactly one completion via `spiWriteReadAsyncComplete` per request, from `poll()`, never from an ISR and never from inside the request call | inspection, test |
| STM32-SPI-COMP-008 | A DMA-mode transfer shall clean the D-cache over the write buffer before, and invalidate it over the read buffer after, the transfer, and shall assert both buffers are reachable by the DMA controller (not DTCM) | inspection |
| STM32-SPI-COMP-009 | `poll()` shall recover a DMA-mode transfer that exceeds its watchdog by aborting it and delivering an error completion, and shall be a harmless no-op when no transfer is in flight (including on a POLLED-mode instance) | inspection, test |

## 3. Design

### 3.1 Port model

`import Drv.Spi` provides `SpiWriteRead` (guarded, returns a `Drv::SpiStatus`) and the deprecated `SpiReadWrite` (plain synchronous, no return value -- forwards to `SpiWriteRead` and discards the status, matching `Drv::LinuxSpiDriver`'s own handling of this port). Both ports take the same `ref writeBuffer: Fw.Buffer, ref readBuffer: Fw.Buffer` pair; the two buffers must be the same size, since a SPI transfer is inherently full-duplex (one byte clocked out for every byte clocked in).

Alongside those, `Stm32SpiDriver.fpp` hand-declares a second, asynchronous port pair:

- `spiWriteReadAsync` (guarded input, `Drv.SpiWriteReadRequest`) -- the request. No return value.
- `spiWriteReadAsyncComplete` (output, `Drv.SpiWriteReadCallback`) -- the completion, invoked once per request from `poll()`.

Both use the framework's own types: the port types `Drv.SpiWriteReadRequest`/`Drv.SpiWriteReadCallback` come from [`Drv/Ports/SpiDriverPorts.fpp`](https://github.com/nasa/fprime/blob/devel/Drv/Ports/SpiDriverPorts.fpp), and the array size from the `Drv.AsyncSpiCfg.SpiDriverPorts` constant in [`default/config/AsyncSpiCfg.fpp`](https://github.com/nasa/fprime/blob/devel/default/config/AsyncSpiCfg.fpp) (currently `10`). The only thing hand-written is the two port *declarations*, rather than `import Drv.AsyncGuardedSpi`:

**Name collision.** `Drv.Spi` and [`Drv.AsyncGuardedSpi`](https://github.com/nasa/fprime/blob/devel/Drv/Interfaces/AsyncGuardedSpi.fpp) both declare a guarded port literally named `SpiWriteRead`; FPP rejects importing both into one component as a duplicate port name. Since this component must serve the synchronous `Drv.Spi` contract *and* an asynchronous one, the async pair is declared directly with distinct names (`spiWriteReadAsync`/`spiWriteReadAsyncComplete`) instead. Port types and array sizing are identical to `Drv.AsyncGuardedSpi`'s, so a client wired against that interface connects here unchanged -- only the names differ. `fprime-sensors`' `Rfm9XManager` connects to exactly these two ports (`Rfm9X/Subtopology/Subtopology.fpp:15-16`).

Note that `Drv.SpiStatus` *does* define `SPI_BUSY_ERR = 6` (`SpiDriverPorts.fpp:25`) in the current framework, but this driver does not use it: both "a transfer is already in flight" and "wrong mode" are reported as `SPI_OTHER_ERR`.

`SpiWriteRead` and `spiWriteReadAsync` are `guarded`, not just `sync`: F´'s generated `*_handlerBase()` wrapper calls `this->lock()` before invoking the handler and `this->unLock()` after, serializing concurrent callers into this component's internal state. (`SpiReadWrite` is declared `sync` by `Drv.Spi`, so its handler takes the lock explicitly -- `Stm32SpiDriverCommon.cpp:94-98` wraps its forward to `SpiWriteRead_handler()` in `this->lock()`/`this->unLock()` by hand.) For the synchronous ports this lock is held for the entire blocking POLLED transfer -- harmless, since nothing else needs to run while it blocks. For `spiWriteReadAsync` the lock is held only long enough to start the DMA transfer and return; the long-running wait for completion happens later, in `poll()`, which is **not** called from inside any guarded port and therefore never holds this lock across the DMA transfer itself. This is what makes `poll()` safe to run on every cyclic-executive pass without starving other guarded callers (see §3.6 for why an earlier design -- blocking inside the guarded call -- was fatal).

**This lock is per-component-instance, not per-peripheral.** `lock()`/`unLock()` take `m_guardedPortMutex`, an `Os::Mutex` **member** of the autocoded `Stm32SpiDriverComponentBase`, so it serializes only concurrent callers of *this* driver object's ports. It does **not** exclude a sibling `Stm32SpiDriver` instance opened on the same physical SPI peripheral -- that instance has its own, unrelated mutex. The only cross-instance interlock is the `hwIsBusy()` check on the shared HAL handle (§3.4, §3.5, §3.8).

The component declares two events (`Events.fppi`) and no telemetry, no commands, and no parameters:

| Event | Severity | ID | Arguments | Throttle |
|---|---|---|---|---|
| `PortOpened` | activity high | 0 | `busInstance: string size 8` | — |
| `HalError` | warning high | 1 | `op: string size 24`, `status: I32` | 1 every 10 s |

`HalError` is emitted whenever a blocking or DMA-start SPI HAL call does not return `HAL_OK`. `op` is the HAL operation name: `"TransmitReceive"` (POLLED path), `"TransmitReceive_DMA"` (DMA-start failure, and also the watchdog timeout in `poll()`, reported with `status` 3 == `HAL_TIMEOUT`).

### 3.2 Common/Real/Stub split

Following the convention in `lib/fprime-stm32/README.md`, this driver splits into three files sharing one HAL-free header (`Stm32SpiDriver.hpp`):

- `Stm32SpiDriverCommon.cpp` -- port handler logic and the `poll()` state machine, all hardware-independent. Always built.
- `Stm32SpiDriver.cpp` -- the real HAL boundary (`open`/`hwSetCs`/`hwTransmitReceive`/`hwStartAsyncTransfer`/`hwAbortAsyncTransfer`/`hwFinishAsyncTransfer`), built only for the `stm32h7` target. The only file allowed to include `spi.h`/call `HAL_SPI_*`/`HAL_GPIO_*`.
- `Stm32SpiDriverStub.cpp` -- the same boundary methods against injectable/observable stub state, built for host UT and any non-`stm32h7` build. Never included in a flight build.

### 3.3 `open(instance, csPort, csPin, timeoutMs, mode)`

`open()` returns `Fw::Success`. On the real target it only ever returns `Fw::Success::SUCCESS` -- every failure mode it can detect (an unresolvable instance, an unresolvable CS port, a missing DMA linkage) is a build/configuration mistake and is caught by `FW_ASSERT` rather than reported as a status. The `Fw::Success` return exists for signature parity with the other drivers' `open()` and for the host stub, which *can* return `FAILURE` (driven by the UT's `Stub_hwOpenSucceeds`). Callers in the reference topology still check it.

It takes an `SpiInstance` (`Spi1`-`Spi6`, mirroring `Stm32I2cDriver`'s `I2cInstance` switch), a chip-select GPIO identifier (`Stm32::GpioPort` + a pin **bit mask** -- the same vocabulary `Stm32GpioDriver::open()` uses, so no new "which pin" type is invented), a per-transaction timeout in milliseconds (default 10 ms, matching `Stm32I2cDriver`'s watchdog convention), and a `Stm32::TransferMode` (default `POLLED`, trailing both other params so every existing call site keeps compiling and keeps its current, polled behavior unchanged). It calls the CubeMX-generated `MX_SPIn_Init()` for the selected instance -- but only if that handle is still in `HAL_SPI_STATE_RESET`, so a second instance opening the *same* peripheral does not re-initialize it underneath the first -- then configures the chip-select pin as a push-pull output, idle HIGH (deselected) -- SPI5 is configured `NSS_SOFT` in this project's CubeMX setup (`Hardware/stm32h753_hal/Core/Src/spi.c`'s `MX_SPI5_Init()`), so the HAL never drives any CS pin on its own; this driver owns that GPIO directly, the same way it owns the SPI peripheral. It also enables the CS port's own AHB4 clock before configuring the pin, so the CS line does not have to be a port some other driver already brought up.

When `mode` is `DMA`, `open()` additionally:

1. Calls `MX_DMA_Init()` (idempotent; the DMA1 clock/NVIC must be up before `HAL_SPI_MspInit()` links a stream to this instance).
2. Asserts that CubeMX has actually linked both DMA streams to this instance -- `FW_ASSERT(halHandle->hdmatx != nullptr)` / `hdmarx != nullptr` (`Stm32SpiDriver.cpp:340-341`). Without this, `HAL_SPI_TransmitReceive_DMA()` would dereference a null DMA handle mid-transfer.
3. Registers `{halHandle, this}` into a small fixed-size table (`s_spiRegistry`, `SPI_INSTANCE_CAPACITY = 6`, indexed by the instance) so `HAL_SPI_TxRxCpltCallback()`/`HAL_SPI_ErrorCallback()` -- plain HAL callbacks with no instance/context argument -- can route back to the correct component instance, the same registry pattern `Stm32UartDriver` uses for its own ISR callbacks (see its [`docs/sdd.md`](https://github.com/fprime-community/fprime-stm32/blob/devel/fprime-stm32/Drv/STM32UartDriver/docs/sdd.md) §3.7).

A POLLED instance skips all three. Because it is never registered, `spiWriteReadAsync` rejects every request on a POLLED instance (§3.5): without a registry entry the completion ISR would have nothing to call back into, and the request would silently run to its own watchdog timeout on every attempt instead of failing fast.

Because the registry is indexed by `SpiInstance`, **only one DMA-mode instance per physical peripheral can be registered at a time** -- a second DMA-mode `open()` on the same `SpiInstance` overwrites the first entry, and the first instance's completions would then be delivered to the second component. Two instances on one peripheral are only safe in the configuration this project actually uses: one DMA, one POLLED (§3.8).

Only `Spi5` has a CubeMX-generated handle/init function in this project today, and only `SPI5_INSTANCE` is `true` in the project's config override (`FprimeStm32BaremetalReference/config/fprime-stm32/Stm32Config.hpp:97-99`); `toHalHandle()` resolves `nullptr` for every other instance and `open()`'s `FW_ASSERT` catches it. Adding a second instance for a different board only requires generating that peripheral's CubeMX config, enabling its `SPIn_INSTANCE` macro, and one switch case in each of `toHalHandle()`/`callInstanceInit()`; the header, `Common.cpp`, and the `Stub` are already instance-agnostic.

SPI5's CubeMX configuration in this project (`Hardware/stm32h753_hal/Core/Src/spi.c`): master, 2-line full duplex, 8-bit data, CPOL low / CPHA 1st edge, MSB first, CRC disabled, `NSS_SOFT`, `BaudRatePrescaler = SPI_BAUDRATEPRESCALER_32` off the `RCC_SPI45CLKSOURCE_D2PCLK1` clock. Signals are PF7 (SCK), PF8 (MISO), PF9 (MOSI) on `GPIO_AF5_SPI5`. `HAL_SPI_MspInit()` links `DMA1_Stream2` (RX, `DMA_REQUEST_SPI5_RX`) and `DMA1_Stream3` (TX, `DMA_REQUEST_SPI5_TX`), both byte-aligned, `DMA_NORMAL`, `DMA_PRIORITY_LOW`, FIFO disabled, and enables `SPI5_IRQn` at NVIC priority `(0, 0)`.

**Multi-instance safety**: this driver stores only HAL-free state on the component itself (the `SpiInstance` enum, the `GpioPort`+pin, the timeout, the transfer mode) and re-resolves the actual HAL pointers from that state on every `hwSetCs()`/`hwTransmitReceive()`/`hwStartAsyncTransfer()` call, matching the same per-instance approach every STM32 driver in this library now uses. This is deliberate: the BMP280 and the RFM9X radio need two simultaneously-open `Stm32SpiDriver` instances that never share mutable *component* state -- and the two instances may independently be POLLED or DMA. They do, however, share the underlying HAL handle when opened on the same peripheral, which is a separate concern with real limits -- see §3.8.

`MX_SPIn_Init()` traps in `Error_Handler()` on failure rather than returning a status, matching every other `MX_*_Init()` in this project, so `open()` cannot observe a failure there.

### 3.4 `SpiWriteRead`/`SpiReadWrite` (POLLED mode)

`SpiWriteRead_handler()` (`Stm32SpiDriverCommon.cpp:59-92`) runs, in order:

1. `SPI_OPEN_ERR` if `open()` was never called.
2. `FW_ASSERT`s that both of the caller's `Fw::Buffer`s are non-null and that `writeBuffer.getSize() == readBuffer.getSize()` -- a SPI transfer is inherently full-duplex, so an unequal pair is a programming error, not a runtime condition.
3. **Busy-wait on the shared peripheral.** `while (hwIsBusy())`, bounded by `m_timeoutMs` measured with `Os::RawTime` (`Stm32SpiDriverCommon.cpp:68-80`). `hwIsBusy()` reads `halHandle->State != HAL_SPI_STATE_READY` on the *shared* HAL handle, so this is what keeps this instance from asserting its own CS while a sibling instance on the same peripheral is mid-transfer (§3.8).
4. `hwSetCs(true)`, a single blocking `HAL_SPI_TransmitReceive()` bounded by `m_timeoutMs`, then `hwSetCs(false)` -- unconditionally, even on a HAL failure, so a failed transfer never leaves the device selected.
5. `SPI_OK` on `HAL_OK`; otherwise a `HalError` event (`op = "TransmitReceive"`) and `SPI_WRITE_ERR`.

**The busy-wait at step 3 does not reject on timeout -- it `break`s out of the loop and proceeds with the transfer anyway** (`Stm32SpiDriverCommon.cpp:77-79`). There is no "bus busy" status returned and no event emitted on that path. If the peripheral really were still busy, the subsequent `HAL_SPI_TransmitReceive()` would return `HAL_BUSY` and the handler would report it as `SPI_WRITE_ERR` with a `HalError` event -- but the CS line would already have been driven low over a sibling's in-flight transfer, which is the actual hazard. There is no retry: the HAL call is issued exactly once.

This differs deliberately from the DMA path, which **rejects** rather than proceeding when `hwIsBusy()` is true (§3.5). §3.8 covers what that asymmetry means on a shared bus, and carries the open question about this branch's reachability.

### 3.5 `spiWriteReadAsync`/`poll()` (DMA mode)

`spiWriteReadAsync_handler()` (`Stm32SpiDriverCommon.cpp`):

Every rejection below is delivered the same way a success is: via one `spiWriteReadAsyncComplete_out()` call on the same `portNum`, with both buffers handed back unchanged. The handler itself has no return value, so a caller always sees exactly one completion per request.

1. `SPI_OPEN_ERR` if the instance hasn't been `open()`ed.
2. `SPI_OTHER_ERR` if the instance was not opened with `TransferMode::DMA` (see §3.3 for why such an instance was never registered for ISR routing).
3. `FW_ASSERT`s both buffers non-null and equal-sized (same full-duplex contract as the sync path).
4. `SPI_OTHER_ERR` if a transfer is already in flight on *this* instance (`m_asyncPending`).
5. `SPI_OTHER_ERR` if `hwIsBusy()` -- i.e. the shared peripheral is mid-transfer, which on this project's wiring means a *sibling* instance on the same bus is transferring (`Stm32SpiDriverCommon.cpp:131-134`). **This path rejects immediately; it does not wait and does not proceed.** That is the opposite of the POLLED path's bounded-wait-then-proceed (§3.4), and it is the safer of the two: the request is simply refused, and the client is expected to retry on its next pass.
6. Otherwise: records the in-flight state, `hwSetCs(true)`, calls `hwStartAsyncTransfer()` (`Stm32::AssertDmaSafe()` on both buffers, `Stm32::CleanDCacheForDma()` on the write buffer, `HAL_SPI_TransmitReceive_DMA()`), and returns. A HAL failure to even *start* the transfer de-asserts CS, clears the in-flight state, emits `HalError` (`op = "TransmitReceive_DMA"`), and reports `SPI_WRITE_ERR` immediately; a successful start leaves the transfer in flight for `poll()` to observe later -- **never** from inside this handler call.

`poll()` is called every cyclic-executive pass (see `Main.cpp`'s `while(true)` loop, not from a rate group, so completions are serviced with minimal latency) and is a no-op whenever no `spiWriteReadAsync` request is outstanding -- including, trivially, on a POLLED-mode instance, which never sets its in-flight flag. When a transfer is outstanding:

- If the ISR (`HAL_SPI_TxRxCpltCallback()`/`HAL_SPI_ErrorCallback()`) has already latched an outcome, `poll()` picks it up directly.
- Otherwise it checks the per-transfer watchdog (an `Os::RawTime`-timed comparison against the `open()`-time timeout); if still within budget it returns and tries again next pass; if exceeded, it calls `hwAbortAsyncTransfer()` (`HAL_SPI_Abort()` -- completes via the same ISR) and reports `SPI_OTHER_ERR`.

On a successful completion, `poll()` drives chip-select high, runs `hwFinishAsyncTransfer()` (`Stm32::InvalidateDCacheForDma()` on the read buffer), and invokes `spiWriteReadAsyncComplete_out()` with the original write/read buffers and the final status -- exactly once per accepted request. `m_asyncPending` (set on request acceptance, cleared on delivery) is deliberately distinct from `m_dmaBusy` (set on start, cleared by the ISR) so a second `poll()` call after delivery cannot re-deliver stale buffers.

Note that the ISR handlers themselves (`signalDmaComplete()`/`signalDmaError()`) also call `hwSetCs(false)` (`Stm32SpiDriverCommon.cpp:38-48`), so CS is released in the interrupt that ends the transfer rather than waiting for the next `poll()` pass. `poll()`'s own `hwSetCs(false)` is then a harmless repeat, and is what releases CS on the watchdog-abort path.

**Prerequisite for any other instance**: SPI5's CubeMX configuration in this project *does* attach both DMA requests (§3.3), so `open(..., TransferMode::DMA)` on `Spi5` works as described -- this is the configuration the RFM9X radio uses on real hardware. Opening any *other* instance in DMA mode first requires regenerating the CubeMX project with that peripheral's own DMA requests linked; `open()`'s `hdmatx`/`hdmarx` assertions catch the omission at configure time rather than letting a transfer dereference a null DMA handle.

### 3.6 Why DMA mode is a separate async port, not a blocking wait inside the guarded call

An earlier version of this driver served DMA transfers through `SpiWriteRead` itself: `hwTransmitReceive()` would start `HAL_SPI_TransmitReceive_DMA()` and then busy-wait for completion *inside* the guarded port call, temporarily calling `this->unLock()` before the wait and `this->lock()` after -- because on this bare-metal target, `lock()`/`unLock()` resolve to `Os::Mutex::take()`/`release()` (`Os/Stm32H7/Mutex.cpp`), which preserve/restore `PRIMASK` around `__disable_irq()`. Left locked for the whole call, the SPI/DMA completion interrupt that the busy-wait depends on could never fire, so the wait would spin to its own timeout on every single DMA transfer, unconditionally -- this is exactly the bug `Stm32I2cDriver`'s identical DMA path hit the first time it was run on real hardware.

The unlock/relock trick made that work, but only by relying on this executive being cooperative and non-preemptive (nothing but an ISR can run while the port is momentarily unlocked, and this codebase's ISRs never make F´ port calls) -- a fragile invariant to depend on for every future DMA-mode caller. The current design removes the dependency entirely: `spiWriteReadAsync_handler()` only *starts* the transfer and returns, so the guarded lock is held for a bounded, short duration, never across the DMA wait. `poll()`, which performs the actual wait/recovery, runs outside any guarded port, so it can never be blocked by -- or block -- a concurrent guarded caller. This is the same shape `Stm32UartDriver` already used for its own DMA-backed TX/RX ring buffer, and the same shape `Stm32I2cDriver`'s own async ports now use (see its [`docs/sdd.md`](https://github.com/fprime-community/fprime-stm32/blob/devel/fprime-stm32/Drv/STM32I2cDriver/docs/sdd.md) §3.6).

### 3.7 DMA-buffer safety: which memory is legal

A DMA-mode transfer hands the *caller's* `Fw::Buffer` data pointers straight to the DMA controller, so where those buffers live matters. `hwStartAsyncTransfer()` (`Stm32SpiDriver.cpp:396-398`) calls, in order:

```cpp
Stm32::AssertDmaSafe(txData, size);
Stm32::AssertDmaSafe(rxData, size);
Stm32::CleanDCacheForDma(txData, size);
```

All three live in [`Core/CortexM7/CacheMaintenance.hpp`](https://github.com/fprime-community/fprime-stm32/blob/devel/fprime-stm32/Core/CortexM7/CacheMaintenance.hpp) (the symbol is `Stm32::AssertDmaSafe`, not an `Spi`-prefixed name), and the completion side calls `Stm32::InvalidateDCacheForDma()` on the read buffer from `hwFinishAsyncTransfer()`.

**The rule.** `AssertDmaSafe(addr, size)` rejects a buffer if `[addr, addr + size)` overlaps DTCM RAM, and otherwise accepts it. The check keys off two constants compiled into the header itself (`CacheMaintenance.hpp:28-29`) -- not off the linker script:

| Constant | Value |
|---|---|
| `Stm32::DTCM_RAM_BASE` | `0x20000000` |
| `Stm32::DTCM_RAM_SIZE` | `0x20000` (128 KiB) |

Those match this project's linker script, which is the source they were derived from (`FprimeStm32BaremetalReference/Hardware/linker/STM32H753xx_FLASH.ld:56-64`):

| Region | Origin | Length | DMA-legal here? |
|---|---|---|---|
| `DTCM_RAM` | `0x20000000` | 128 K | **No** -- `AssertDmaSafe` rejects |
| `AXI_SRAM` | `0x24000000` | 512 K | Yes |
| `RAM_D2` | `0x30000000` | 288 K | Not rejected by the assert |
| `RAM_D3` | `0x38000000` | 64 K | Not rejected by the assert |
| `ITCMRAM` | `0x00000000` | 64 K | Not rejected by the assert |
| `FLASH` | `0x8000000` | 2048 K | Not rejected by the assert (read-only; legal as a TX source) |

Note the asymmetry: the assert is a *DTCM blacklist*, not an AXI_SRAM whitelist. Any address outside DTCM passes, whether or not the DMA controller can actually reach it. In practice this is sufficient because DTCM is the only region this project places data in besides AXI_SRAM: the linker puts `.data`/`.bss` in `>AXI_SRAM` (`:159-241`), and only the explicit `.dtcm_bss` section (plus the heap/stack) goes to `>DTCM_RAM` (`:217-229`, `:248-256`). A buffer therefore lands in DTCM only if its definition is tagged `ATTR_DTCM_BSS` (`FprimeStm32BaremetalReference/Hardware/config/include/PlatformMemory.hpp:11`) or it is a local on the stack -- **the stack lives in DTCM** (`_estack = ORIGIN(DTCM_RAM) + LENGTH(DTCM_RAM)`, `:67`), so a stack-local array is the most likely way to trip this assert.

**Why DTCM is unreachable.** DTCM ("Data Tightly-Coupled Memory") is wired directly to the Cortex-M7 core over a private bus, not onto the AXI/AHB fabric that the DMA controllers are masters on. It is fast for the CPU precisely because nothing else shares the path to it -- and that is the same reason a DMA engine cannot address it: there is no route from the DMA controller's bus to that memory. A `_DMA` transfer naming a DTCM address does not fault; it quietly transfers nothing useful.

**Failure mode: assertion, not an error return.** `AssertDmaSafe` is built from `FW_ASSERT`, so a DTCM buffer is a *hard assert* at the moment the transfer is started -- it does not surface as `SPI_OTHER_ERR`, does not emit `HalError`, and does not reach the completion port. The header states the rationale explicitly (`CacheMaintenance.hpp:31-35`): buffer placement is a programmer invariant, not externally supplied data, so a violation is a build/configuration bug rather than a runtime condition to degrade gracefully. (`AssertDmaSafe` also asserts `addr != nullptr`, and on a core without a D-cache the whole family compiles to a null-check-only no-op, `:59-74`.)

Cache maintenance carries an alignment requirement the assert does not check: `CleanDCacheForDma`/`InvalidateDCacheForDma` operate at the Cortex-M7's fixed 32-byte cache-line granularity, so an unaligned or non-multiple-of-32 buffer causes maintenance to touch adjacent memory. `Stm32UartDriver` satisfies this by declaring its own staging buffers `alignas(32)`; for SPI the buffers are the *caller's*, so it is the client component's responsibility.

**POLLED mode has none of these constraints.** `hwTransmitReceive()` never calls `AssertDmaSafe` or any cache function -- the CPU itself moves every byte, so the data is coherent by construction and any RAM region (DTCM included) is legal. This is what `Stm32TransferMode.hpp:15-16` records in the enumerators' own doc comments.

### 3.8 Shared-peripheral hazard: two instances on one bus

This is a known, deliberate characteristic of the current design, documented here so it is not rediscovered.

Two `Stm32SpiDriver` component instances may be opened against the **same** `SpiInstance`, each with its own chip-select pin. The reference deployment does exactly this on SPI5 (`ReferenceDeploymentTopology.cpp:91-92`, `:110-111`):

| Instance | Mode | CS pin | `timeoutMs` | Client |
|---|---|---|---|---|
| `Bmp280::bmpDriver` | `POLLED` | `GpioPort::F`, `GPIO_PIN_6` | 100 | BMP280 pressure/temperature, via `SpiWriteRead` |
| `Rfm9X::spiDriver` | `DMA` | `GpioPort::K`, `GPIO_PIN_0` | 100 | RFM9X LoRa radio, via `spiWriteReadAsync` |

Both share PF7/PF8/PF9 (SCK/MISO/MOSI) and the single `hspi5` HAL handle. `Stm32SpiDriver.hpp:104-112` documents the intent of `hwIsBusy()` for exactly this case, and that is accurate as far as it goes. The part worth being explicit about is what is *not* there:

- **There is no cross-instance lock.** The `m_guardedPortMutex` taken by a guarded port (and by `SpiReadWrite_handler()`'s manual `lock()`/`unLock()`) is a member of each component object. The two instances above have two unrelated mutexes; neither can block the other. See §3.1.
- **The only interlock is `hwIsBusy()`**, which reads `halHandle->State != HAL_SPI_STATE_READY` on the shared handle, checked *before* this instance asserts its CS.
- **The two paths treat a busy bus differently.** DMA rejects outright (§3.5 step 5). POLLED waits up to `m_timeoutMs` and then proceeds regardless (§3.4) -- the window in which a CS line could be asserted over a sibling's in-flight transfer.
- **`hwIsBusy()` is not atomic with respect to asserting CS.** Between the check passing and `hwSetCs(true)` executing, a sibling could in principle start a transfer. On this cooperative, non-preemptive executive the only thing that can run in that gap is an ISR, and this codebase's ISRs do not start SPI transfers -- they only latch flags (§3.6) -- so the gap is not reachable by a sibling *port call*. It is the cooperative-scheduling property, not a lock, that closes it.
- **Only one DMA-mode instance per peripheral** can be registered for ISR routing (§3.3).

The practical consequence is that the safety of two instances on one bus rests on the schedule, not on mutual exclusion: `bmpManager` runs at 1 Hz (`rateGroup_1Hz.RateGroupMemberOut[9]`) and `rfm9XManager` at 100 Hz (`rateGroup_100Hz.RateGroupMemberOut[0]`), both cooperatively, and `poll()` runs between executive passes rather than concurrently with any port call.

## 4. Usage

Note that `csPin` is a **bit mask**, not a pin index -- pass the HAL's `GPIO_PIN_n` macro, the same convention `Stm32GpioDriver::open()` uses.

```cpp
// configureTopology(), from the reference deployment. POLLED is the default.
const Fw::Success bmpDriverOpened = Bmp280::bmpDriver.open(
    Stm32::SpiInstance::Spi5, Stm32::GpioPort::F, GPIO_PIN_6,
    /* timeoutMs */ 100, Stm32::TransferMode::POLLED);

Fw::Buffer writeBuffer(regAddrAndDummyBytes, size);
Fw::Buffer readBuffer(responseBytes, size);  // same size as writeBuffer
Drv::SpiStatus status = Bmp280::bmpDriver.get_SpiWriteRead_InputPort(0)->invoke(writeBuffer, readBuffer);

// A second instance sharing the SAME bus with a different CS pin, opted into
// DMA explicitly (see §3.8 for what that sharing does and does not guarantee):
const Fw::Success rfm9XSpiOpened = Rfm9X::spiDriver.open(
    Stm32::SpiInstance::Spi5, Stm32::GpioPort::K, GPIO_PIN_0,
    /* timeoutMs */ 100, Stm32::TransferMode::DMA);

// Issuing a DMA-mode request: no return value, completion arrives later.
// Both buffers must be outside DTCM -- including not stack-locals (§3.7).
Rfm9X::spiDriver.get_spiWriteReadAsync_InputPort(0)->invoke(writeBuffer, readBuffer);
// ... the client component's own spiWriteReadAsyncComplete input port handler
//     receives (writeBuffer, readBuffer, status) once poll() delivers it.

// Main.cpp's cyclic-executive loop must call poll() every pass for any
// DMA-mode instance -- a no-op if nothing is in flight, so safe to call
// unconditionally even for a POLLED-mode instance:
Bmp280::bmpDriver.poll();
Rfm9X::spiDriver.poll();
```

Note that the caller owns the buffers passed to each port; the driver does not retain or deallocate them, and `writeBuffer`/`readBuffer` must be the same size (SPI's full-duplex contract -- one byte out for every byte in) for every port, sync or async.

To use a different SPI instance: enable it in `Stm32Config.hpp` (its `SPIn_INSTANCE` macro), regenerate the CubeMX project with that peripheral configured, then pass the matching `Stm32::SpiInstance` value to `open()` along with that instance's own chip-select pin.
