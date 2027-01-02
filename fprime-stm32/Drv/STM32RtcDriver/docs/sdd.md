# Stm32::Stm32RtcDriver Software Design Document

## 1. Introduction

`Stm32::Stm32RtcDriver` is a passive, family-portable STM32 hardware Real-Time Clock (RTC) driver and `Fw.Time` provider for bare-metal F´ deployments in `lib/fprime-stm32`. It wraps the ST HAL RTC peripheral (`HAL_RTC_*`) behind a hardware-independent boundary so the component compiles and runs host-native GTest unit tests without an ARM/CMSIS toolchain while targeting STM32H7 and STM32F4 MCUs.

### 1.1 Scope & Role in Timing Architecture

`Stm32RtcDriver` provides persistent wall-clock / mission-epoch timestamps (`Fw.Time`) for events, telemetry, and time-tagged command sequencing. It does **not** replace:

* **`STM32Timer`**: drives the bare-metal cyclic executive's periodic rate groups (`Svc.Cycle`).
* **`Os::RawTime` (TIM2)**: provides a monotonic microsecond counter for OSAL and driver timeouts.

---

## 2. Requirements

| ID | Requirement |
| :--- | :--- |
| **RTC-REQ-001** | The component shall implement the `Fw.Time` (`timeGetPort`) interface as a `passive` component with zero task/queue heap or stack overhead. |
| **RTC-REQ-002** | The component shall store calendar time in UTC (`2000-01-01` to `2099-12-31`) inside the STM32 RTC hardware registers and convert between UTC calendar fields and Unix seconds in $O(1)$ integer time without floating-point arithmetic or unbounded loops. |
| **RTC-REQ-003** | The component shall support a configurable epoch offset (`EpochOffsetUnixSec`, defaulting to `0` for the Unix epoch `1970-01-01 00:00:00 UTC`) exposed as an F´ parameter so deployments can operate in Unix time or a mission/constellation epoch. |
| **RTC-REQ-004** | The component shall compute sub-second microseconds from the STM32 RTC `SubSeconds` and `SecondFraction` registers using 64-bit integer arithmetic. |
| **RTC-REQ-005** | The component shall allow synchronizing the RTC both programmatically from onboard components (`setTime` port) and manually from ground (`SET_TIME` command). |
| **RTC-REQ-006** | The component shall use a configurable 32-bit STM32 RTC backup register (`RTC_BKP_DRx`) magic marker (`0xA5A55A5A`) to report whether time was previously synchronized. The marker alone does not establish that the clock continued to run. |
| **RTC-REQ-007** | The component shall isolate all ST HAL calls into a replaceable hardware boundary (`Common` / `Real` / `Stub` split) so host unit tests run via `fprime-util check` with no `#ifdef BUILD_UT` in production code. |
| **RTC-REQ-008** | The component shall resolve `&hrtc` via `Stm32Config.hpp` (`RTC_INSTANCE`) and assert on misconfiguration rather than caching file-static HAL pointers. |

---

## 3. Design

### 3.1 Architecture & Component Kind

`Stm32RtcDriver` is a **`passive`** component. In `lib/fprime-stm32`'s single-stack bare-metal cyclic executive, `Fw.Time` callers invoke `timeGetPort` synchronously inline when emitting events or telemetry. RTC register reads complete in microseconds without blocking loops, making a passive design optimal for RAM and latency.

> **WARNING:** `setTime` and `SET_TIME` block the caller. If the RTC oscillator has stopped, the HAL waits 1 s before returning an error (up to 4 s across all four waits in one update), and no rate group runs meanwhile. Never call `setTime` while holding an `Os::Mutex` or from a `guarded` port: the STM32 mutex masks interrupts, so the HAL timeout cannot expire.

```mermaid
flowchart LR
    Iridium["Onboard Time Source<br/>"] -->|setTime : Stm32.RtcSetTime| RTC["Stm32::Stm32RtcDriver<br/>(passive)"]
    GDS["Ground / CmdDispatcher"] -->|SET_TIME / PRM_SET| RTC
    PrmDb["Svc.PrmDb"] <-->|EpochOffsetUnixSec| RTC
    RTC -->|timeGetPort : Fw.Time| Consumers["Deployment Components<br/>(Events, Tlm, CmdSequencer)"]

    subgraph HAL ["Hardware Boundary (Real .cpp / Host Stub)"]
        RTC <-->|hwGetTime / hwSetTimeDate| HW_RTC["STM32 RTC<br/>(UTC Calendar + SSR)"]
        RTC <-->|hwReadBackupReg / hwWriteBackupReg| BKP["RTC_BKP_DRx<br/>(VBAT Domain)"]
    end
```

### 3.2 Initialization (`open()`)

The deployment topology must call `open()` after `HAL_Init()`, clock initialization, `MX_RTC_Init()`, and parameter loading:

```cpp
Fw::Success open(
    TimeBase timeBase = TimeBase::TB_WORKSTATION_TIME,
    U32 backupRegister = 0U
);
```

* **`timeBase`**: The `TimeBase` tagged onto `Fw::Time` once the RTC is synchronized (e.g., `TB_WORKSTATION_TIME` for Unix UTC, or `TB_PROC_TIME` for a mission-relative epoch).
* **`backupRegister`**: Index of the STM32 RTC backup register (`RTC_BKP_DR0` .. `RTC_BKP_DR19` on F4, up to `DR31` on H7) used to store the `0xA5A55A5A` validity marker. Making this configurable avoids collisions with crash-forensics or bootloader backup-register usage.

### 3.3 Time Representation, Epoch Offset & Microsecond Math

* **Hardware Storage**: The STM32 RTC hardware registers always store **UTC calendar time**, mapping hardware year `00..99` to `2000..2099`.
* **Epoch Offset**: When writing time via `setTime(seconds, useconds)` or `SET_TIME(seconds, useconds)`, the driver computes:
  $$\text{utcUnixSec} = \text{EpochOffsetUnixSec} + \text{seconds}$$
  and converts `utcUnixSec` to UTC `(year, month, day, hour, minute, second)` in $O(1)$ integer arithmetic (Howard Hinnant's civil-from-days algorithm). Values outside `2000-01-01 00:00:00` (`946684800`) through `2099-12-31 23:59:59` (`4102444799`), or `useconds >= 1,000,000`, are rejected with `RtcStatus::INVALID_TIME`.
* **Reading Time (`timeGetPort`)**: The driver calls `HAL_RTC_GetTime()` immediately followed by `HAL_RTC_GetDate()` (mandatory on STM32 to unlock the shadow registers), converts UTC calendar fields to `utcUnixSec`, and computes:
  $$\text{epochSec} = \begin{cases} \text{utcUnixSec} - \text{EpochOffsetUnixSec} & \text{if } \text{utcUnixSec} \ge \text{EpochOffsetUnixSec} \\ 0 & \text{otherwise} \end{cases}$$
* **Sub-second Microseconds**: Computed from `RTC_TimeTypeDef::SubSeconds` (down-counter) and `SecondFraction` (`PREDIV_S`) using 64-bit integer math to avoid overflow and floating point:
  $$\text{useconds} = \frac{(\text{SecondFraction} - \text{SubSeconds}) \times 1{,}000{,}000}{\text{SecondFraction} + 1}$$
  If `SubSeconds > SecondFraction` (which can momentarily occur during RTC shift/calibration operations), `useconds` is clamped to `0`.

> **WARNING:** Before the RTC reaches the configured epoch, seconds are clamped to zero while subseconds continue to
> cycle; timestamps are not monotonic. A runtime epoch change or time update can also step time or change its
> `TimeBase`. Deployments must coordinate these operations with time-dependent consumers and sequences; the time-step
> policy requires design-owner approval.

### 3.4 VBAT Persistence & Boot Recovery

Before updating the RTC, the driver clears and verifies the configured `RTC_BKP_DRx` register. After a successful
update it writes and verifies the 32-bit magic value `0xA5A55A5A`. A mismatch reports `HAL_ERROR` and leaves the driver
unsynchronized. If marker clearing fails, the RTC update is not attempted.

On startup, `open()` reads `RTC_BKP_DRx`:
* **Marker present (`0xA5A55A5A`)**: `m_timeSynced` is set to `true`, `TimeSynced` telemetry is updated, `RtcRecoveredFromBackup` is emitted with the current UTC date/time, and `timeGetPort` immediately tags timestamps with the configured `timeBase`.
* **Marker absent (cold boot / VBAT lost)**: `m_timeSynced` remains `false`, `RtcBackupLost` is emitted, and `timeGetPort` reads the hardware RTC tagged `TimeBase::TB_NONE` until synchronized via `setTime` or `SET_TIME`. The epoch-underflow and time-step limitations in §3.3 apply.

> **WARNING:** The marker proves only that the backup register retained its value, not that the oscillator ran
> continuously. An RTC clock source that is not powered by VBAT (such as LSI or HSE on STM32F4) can stop during
> main-power loss while retaining the marker. Verify the board's clock and power configuration; resynchronize after
> outages when continuous RTC operation is not guaranteed. The driver does not detect a stalled oscillator, and HAL
> reads can return success for a stopped clock.
> If clearing a stale marker fails, it can remain present across a reset; correct the backup-register fault before
> trusting recovered time.

```mermaid
sequenceDiagram
    participant Main as Main / Topology
    participant Cube as MX_RTC_Init()
    participant RTC as Stm32RtcDriver
    participant HW as STM32 RTC + VBAT BKP
    participant Sync as Ground

    Main->>Cube: Initialize RTC peripheral
    Cube->>HW: Read RTC_BKP_DRx
    alt Marker == 0xA5A55A5A (VBAT survived)
        Cube-->>Main: Skip reset (preserve time)
    else Marker absent (Cold boot)
        Cube->>HW: Init default calendar
    end

    Main->>RTC: open(timeBase, backupReg)
    RTC->>HW: hwReadBackupReg(backupReg)
    alt Marker == 0xA5A55A5A
        RTC->>RTC: m_timeSynced = true<br/>emit RtcRecoveredFromBackup
    else Marker absent
        RTC->>RTC: m_timeSynced = false (TB_NONE)<br/>emit RtcBackupLost
    end

    Sync->>RTC: setTime(seconds, useconds) / SET_TIME
    RTC->>RTC: utcUnix = EpochOffsetUnixSec + seconds<br/>Convert UTC & validate [2000..2099]
    RTC->>HW: hwSetTimeDate(UTC)
    RTC->>HW: hwWriteBackupReg(backupReg, 0xA5A55A5A)
    RTC->>RTC: m_timeSynced = true (use timeBase)<br/>emit RtcTimeSet
```

### 3.5 Self-Wired `timeCaller` & Reentrancy

In deployments that wire `time connections instance rtcDriver`, `Stm32RtcDriver.timeCaller` connects back to `Stm32RtcDriver.timeGetPort`. To guarantee zero recursion or deadlock:

* `timeGetPort_handler` **never** emits events or writes telemetry. Its only lock is the autocoded parameter mutex taken by `paramGet_EpochOffsetUnixSec`, which on STM32 masks interrupts while held and asserts if re-entered.
* If `hwGetTime()` fails inside `timeGetPort_handler`, it returns `Fw::Time::ZERO` (and increments an internal counter) rather than emitting `RtcHalError` mid-timestamp lookup.

### 3.6 Hardware Abstraction & Host Testing Split

Following `lib/fprime-stm32` driver conventions, the implementation splits into three source files sharing one HAL-free header (`Stm32RtcDriver.hpp`):

| File | Built On | Responsibility |
| :--- | :--- | :--- |
| `Stm32RtcDriverCommon.cpp` | All platforms (target + host) | F´ port/command handlers, $O(1)$ calendar math, microsecond math, parameter reads, telemetry/event logic. |
| `Stm32RtcDriver.cpp` | `stm32*` targets | Includes CubeMX's `rtc.h`, resolves `&hrtc` via `RTC_INSTANCE`, implements `hwGetTime()`, `hwSetTimeDate()`, `hwReadBackupReg()`, `hwWriteBackupReg()`. |
| `Stm32RtcDriverStub.cpp` | Host (`Linux`/`Darwin`) | In-memory simulated RTC clock and backup register array with fault-injection hooks for GTest unit tests. |

---

## 4. Interface Specification

### 4.1 Ports

| Name | Direction | Kind | Type | Description |
| :--- | :--- | :--- | :--- | :--- |
| `timeGetPort` | Input | `sync` | `Fw.Time` | Standard F´ time provider port. |
| `setTime` | Input | `sync` | `Stm32.RtcSetTime` | Synchronous time update from onboard components. Returns `Stm32.RtcStatus`. |
| `cmdIn` / `cmdRegOut` / `cmdResponseOut` | Standard | — | F´ Command | Command dispatch and response ports. |
| `prmGetOut` / `prmSetOut` | Standard | — | F´ Param | Parameter database interface for `EpochOffsetUnixSec`. |
| `logOut` / `logTextOut` | Standard | — | F´ Event | Event reporting ports. |
| `tlmOut` | Standard | — | F´ Telemetry | Telemetry channel output port. |
| `timeCaller` | Output | `sync` | `Fw.Time` | Timestamps for this component's own events and telemetry. |

### 4.2 Custom Types

* **`Stm32.RtcStatus` (`U8`)**: `OK = 0`, `NOT_INITIALIZED = 1`, `INVALID_TIME = 2`, `HAL_ERROR = 3`
* **`Stm32.RtcHalOp` (`U8`)**: `GET_TIME = 0`, `SET_TIME = 1`, `SET_DATE = 2`, `BACKUP_REG = 3`

### 4.3 Commands

| Mnemonic | Arguments | Kind | Description |
| :--- | :--- | :--- | :--- |
| `SET_TIME` | `seconds: U32`, `useconds: U32` | `sync` | Sets the RTC to `EpochOffsetUnixSec + seconds`, writes the VBAT backup marker, and marks time synchronized. |
| `EPOCH_OFFSET_UNIX_SEC_PRM_SET` | `val: U32` | Autocoded | Updates `EpochOffsetUnixSec` in RAM. |
| `EPOCH_OFFSET_UNIX_SEC_PRM_SAVE` | — | Autocoded | Persists `EpochOffsetUnixSec` to `Svc.PrmDb`. |

### 4.4 Parameters

| Name | Type | Default | Description |
| :--- | :--- | :--- | :--- |
| `EpochOffsetUnixSec` | `U32` | `0` | Unix timestamp (seconds since `1970-01-01 00:00:00 UTC`) of the active mission/constellation epoch. |

### 4.5 Telemetry

| Channel | Type | Description |
| :--- | :--- | :--- |
| `TimeSynced` | `bool` | `true` if recovered from VBAT at boot or synchronized via `setTime`/`SET_TIME`. |
| `LastSyncSeconds` | `U32` | Last epoch-relative `seconds` value written to the RTC. |
| `HalErrorCount` | `U32` | Cumulative count of STM32 HAL RTC read/write errors. |

### 4.6 Events

| Event | Severity | Arguments | Description |
| :--- | :--- | :--- | :--- |
| `RtcRecoveredFromBackup` | `ACTIVITY_LO` | `year, month, day, hour, minute, second` | Emitted in `open()` when `RTC_BKP_DRx == 0xA5A55A5A`. |
| `RtcBackupLost` | `WARNING_HI` | — | Emitted in `open()` when backup marker is absent (cold boot / VBAT lost). |
| `RtcTimeSet` | `ACTIVITY_LO` | `seconds, useconds` | Emitted after a successful `setTime` port call or `SET_TIME` command. |
| `RtcInvalidTime` | `WARNING_HI` | `seconds, useconds` | Emitted when input `useconds >= 1,000,000` or resulting UTC date is outside `2000–2099`. |
| `RtcNotInitialized` | `WARNING_HI` | `seconds, useconds` | Emitted when `SET_TIME` is received before `open()`. |
| `RtcHalError` | `WARNING_HI` | `op: RtcHalOp, halStatus: U32` | Emitted on a HAL error or backup-marker readback mismatch. For `BACKUP_REG`, `halStatus` is the actual register value. Read failures inside `timeGetPort` emit no event (§3.5); they only increment `HalErrorCount`. |

---

## 5. Configuration & Hardware Integration

### 5.1 Enabling the Peripheral (`Stm32Config.hpp`)

`fprime-stm32/Drv/config/Stm32Config.hpp` defaults `RTC_INSTANCE` to `false`. Consuming projects enable it in their project-level override (`config/fprime-stm32/Stm32Config.hpp`):

```cpp
#define RTC_INSTANCE true
```

When `RTC_INSTANCE` is `false`, `Drv/CMakeLists.txt` does not add the `STM32RtcDriver` module, so a topology that instantiates the driver fails at build time. `open()` additionally asserts on a `nullptr` handle from `toHalHandle()`.

### 5.2 CubeMX `.ioc` & `MX_RTC_Init()` Guard

1. Enable **RTC** (Activate Clock Source + Activate Calendar) in STM32CubeMX and select **LSE** (32.768 kHz external crystal) as the RTC clock source for flight accuracy (LSI may be used for bench bring-up).
2. Enable **Generate peripheral initialization as a pair of `.c/.h` files per peripheral** so CubeMX generates `rtc.h` exposing `extern RTC_HandleTypeDef hrtc;`.
3. **Critical VBAT guard**: By default, CubeMX calls `HAL_RTC_SetTime()` and `HAL_RTC_SetDate()` inside `MX_RTC_Init()`, which overwrites coin-cell-backed time on every reset. Add this guard inside CubeMX's preserved user-code block in `Hardware/<board>_hal/Core/Src/rtc.c`:

```c
/* USER CODE BEGIN Check_RTC_BKUP */
if (HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR0) == 0xA5A55A5AU) {
    /* RTC already initialized and survived power cycle via VBAT; keep current time */
    return;
}
/* USER CODE END Check_RTC_BKUP */
```

*(Match `RTC_BKP_DR0` to the `backupRegister` index passed to `open()`.)*

For LSI or HSE, do not assume VBAT keeps the RTC clock running during a main-power outage; see §3.4.

### 5.3 Topology Wiring

Replace `osTime` with `rtcDriver` in the deployment's `topology.fpp`:

```fpp
time connections instance rtcDriver
```

In `Topology.cpp`, call `rtcDriver.open(...)` from `setupTopology()` after `loadParameters()` and before `startTasks()`. Do not call it from `configureTopology()`, which runs before parameters are loaded.

---

## 6. Verification & Unit Testing

Host-native GTest unit tests live in `fprime-stm32/Drv/STM32RtcDriver/test/ut/` and run via `fprime-util check` without an ARM toolchain. Required test coverage includes:

* **Calendar conversion round-trip**: `2000-01-01 00:00:00`, `2099-12-31 23:59:59`, leap years (`2000-02-29`, `2024-02-29`), non-leap century/years (`2023-02-28` → `2023-03-01`), and rejection of out-of-range dates (`1999`, `2100`).
* **Epoch offset math**: Unix epoch (`0`) and non-zero mission epochs, including `utcUnixSec < EpochOffsetUnixSec` underflow clamping.
* **Sub-second math**: `SubSeconds == SecondFraction` (`0 µs`), `SubSeconds == 0` (max sub-second), midpoint values, and `SubSeconds > SecondFraction` clamp.
* **VBAT recovery**: `open()` with magic marker pre-populated vs. cleared, verifying `TimeBase` transition (`TB_NONE` → configured `timeBase`) and emitted events/telemetry.
* **HAL fault injection**: Stub errors on `hwGetTime`, the time and date halves of `hwSetTimeDate`, and backup register writes verify `RtcStatus::HAL_ERROR`, `HalErrorCount`, and `RtcHalError` events.

---

## 7. Known Limitations

* **Hardware Year Range (`2000–2099`)**: STM32 RTC hardware stores a 2-digit BCD/binary year (`00–99`). Dates before `2000-01-01` or after `2099-12-31` are rejected.
* **Sub-second Write Granularity**: `HAL_RTC_SetTime()` does not write `SubSeconds` directly to `RTC_SSR`; entering RTC initialization mode resets `RTC_SSR` to `PREDIV_S`. Consequently, `setTime`/`SET_TIME` validates `useconds < 1,000,000` (and rounds to the nearest second if `useconds >= 500,000`), while sub-second alignment is bounded to $\pm 0.5\text{ s}$ unless `HAL_RTCEx_SetSynchroShift()` is added in a future revision.
* **Sub-second Read Step Size**: Microsecond resolution depends on CubeMX prescalers (`PREDIV_A = 127, PREDIV_S = 255` yields ~3.9 ms steps; `PREDIV_A = 0, PREDIV_S = 32767` yields ~30.5 µs steps at slightly higher VBAT current).
* **No Hardware RTC Alarms in v1**: Alarm A/B interrupts and low-power Stop/Standby wakeup are out of scope for v1; time-tagged mission actions should use F´ command sequencing over `Fw.Time`.
* **Parameter Persistence Dependency**: `EpochOffsetUnixSec` persistence across resets relies on `Svc.PrmDb` being backed by non-volatile storage; if a deployment uses RAM-only `MicroFs`, the compiled FPP `default` value is restored on reboot. **WARNING:** if the RTC itself survives that reset, `TimeSynced` stays `true` and reported time jumps forward by the lost offset under the same `TimeBase` (1,399,818,235 s for Iridium ERA2). In such deployments, set `EpochOffsetUnixSec` again after every reset before relying on time.