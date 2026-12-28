# Stm32::Stm32UartDriver

## 1. Introduction

`Stm32UartDriver` is a `Drv.ByteStreamDriver` for any STM32H7 USART/UART peripheral — which instance a given component instance owns is chosen at `open()` time via the `Stm32::UsartInstance` enum, not hardcoded to one board's wiring. On this reference deployment it is opened against **USART1** (PB14 TX / PB15 RX, routed to the STLINK-V3E virtual COM port on CN23), but the driver itself has no USART1-specific code path; see section 3.6 "Choosing a USART instance" for what a different board/project needs to add to use a different one. It implements the [`Drv.ByteStreamDriver`](https://github.com/nasa/fprime/blob/devel/Drv/Interfaces/ByteStreamDriver.fpp) interface in one of two modes, selected per instance at `open()` time (see §3.8):

- **DMA** (the default. This was the driver's only behavior before `TransferMode` existed, and the one real call site in this project, the USART1 comms link, relies on this default): ring-buffered, non-blocking idle-line DMA transfers, so the bare-metal cyclic executive never stalls waiting on serial I/O. The rest of this document (§3.1-3.7) describes this mode.
- **POLLED**: `send` calls a single blocking `HAL_UART_Transmit()` and does not return until it completes or times out; `poll()` drains whatever bytes are already in the peripheral via a zero-timeout `HAL_UART_Receive()` peek each pass instead of idle-line DMA. An explicit, opt-in trade-off for a low-rate/debug UART instance where a blocking `send` is acceptable -- see §3.8.

Unlike the framework's own POSIX byte-stream driver ([`Drv::PosixUartDriver`](https://github.com/nasa/fprime/blob/devel/Drv/PosixUartDriver/docs/sdd.md) -- the `Drv::LinuxUartDriver` this component originally started from has since been renamed upstream), there is no receive thread: the bare-metal execution model forbids RTOS threads, so every DMA start/completion decision, error recovery step, and `Fw::Buffer` ownership transfer happens from a single polled state machine, `poll()` -- a plain public method called directly from the cyclic executive every loop pass (see `Main.cpp`) rather than through a rate group, since a 1 Hz/0.5 Hz/0.25 Hz cadence would be far too slow for a byte-stream driver. The component's `run` port (`Svc.Sched`) is a separate, rate-group-driven entry point that only emits telemetry (see §3.1).

## 2. Requirements

| Name | Description | Validation |
|---|---|---|
| STM32-UART-COMP-001 | Shall implement the `Drv.ByteStreamDriver` interface | inspection |
| STM32-UART-COMP-002 | A DMA-mode instance shall never block the cyclic executive on TX or RX. A POLLED-mode instance explicitly trades this away: `send` blocks until its `HAL_UART_Transmit()` completes or times out | inspection |
| STM32-UART-COMP-003 | A DMA-mode instance shall use DMA for both TX and RX, with idle-line detection on RX; a POLLED-mode instance shall use direct blocking/zero-timeout HAL calls, with no DMA stream, cache maintenance, or ISR callback registration | inspection, test |
| STM32-UART-COMP-004 | Shall keep all DMA-visible buffers in AXI SRAM, not DTCM | inspection |
| STM32-UART-COMP-009 | Shall emit its telemetry channels from the rate-group-driven `run` port, independently of `poll()`'s cadence | inspection |
| STM32-UART-COMP-005 | Shall perform D-cache clean/invalidate around every DMA transfer | inspection |
| STM32-UART-COMP-006 | Shall recover from UART/DMA errors and transaction timeouts without hanging | test |
| STM32-UART-COMP-007 | Shall report telemetry for bytes sent/received and TX/RX error counts | inspection |
| STM32-UART-COMP-008 | Shall never perform F´ port calls or allocation from ISR context | inspection |
| STM32-UART-COMP-010 | A `sendAsync` buffer shall be held until the TX ring has room for it and returned from `poll()` | test |

## 3. Design

### 3.1 Port model

`import Drv.ByteStreamDriver` provides `send` (guarded input, returns `Drv::ByteStreamStatus`), `recvReturnIn` (guarded input), and the `recv`/`ready` outputs. `Stm32UartDriver.fpp` adds these ports of its own:

| Port | Kind | Type | Purpose |
|---|---|---|---|
| `sendAsync` | guarded input | `Fw.BufferSend` | send with flow control (see §3.2) |
| `sendAsyncReturn` | output | `Drv.ByteStreamData` | returns a `sendAsync` buffer with its status |
| `allocate` | output | `Fw.BufferGet` | obtain an `Fw::Buffer` for an inbound frame |
| `deallocate` | output | `Fw.BufferSend` | return a buffer handed back on `recvReturnIn` |
| `run` | sync input | `Svc.Sched` | telemetry emission only |

`run_handler()` writes the four telemetry channels and does nothing else; the DMA state machine lives in `poll()`. In the reference deployment `run` **is** connected, to `rateGroup_1Hz.RateGroupMemberOut[6]` (`topology.fpp`), while `poll()` is called every pass from `Main.cpp`'s loop.

Plus the standard special ports: `Log`, `Tlm`, `LogText`, `Time`. There are no commands and no parameters.

### 3.2 TX path

`send_handler()` copies the caller's `Fw::Buffer` into the `TX_RING_SIZE`-byte ring buffer (`m_txRing`) and returns immediately — `OP_OK` if the whole buffer fit, `SEND_RETRY` (with a throttled `TxRingFull` event) if it didn't, `OTHER_ERROR` if the buffer itself is invalid. No partial enqueue: either all of the caller's data is copied, or none of it is, so the caller's ownership-retention contract for `send` holds cleanly.

#### Flow control

`send` reports `OP_OK` as soon as the data is in the ring, so a client that produces frames faster than the baud rate, such as a file downlink through `Svc::ComStub`, fills the ring. `ComStub` retries `SEND_RETRY` immediately and then stops sending until `ready` is invoked again, which this driver only does in `open()`. Such a client should use the asynchronous ports instead:

```
comStub.drvAsyncSendOut   -> driver.sendAsync
driver.sendAsyncReturn    -> comStub.drvAsyncSendReturnIn
```

The driver holds one buffer at a time. `poll()` copies it into the ring once it fits and returns it through `sendAsyncReturn`, so the client runs no faster than the link and `send_handler()` never blocks. A buffer larger than the ring is returned with `SEND_RETRY`.

`poll()`'s `pollTx()` step drains the ring into the `TX_STAGING_SIZE`-byte, 32-byte-aligned staging buffer (`m_txStaging`), cleans the D-cache over that range (`Stm32::CleanDCacheForDma`), and calls `HAL_UART_Transmit_DMA()`. `HAL_UART_TxCpltCallback()` (ISR) only clears a `volatile` busy flag; `pollTx()` uses `Os::RawTime` to enforce a per-transfer watchdog sized from the chunk's own on-wire time and recovers (`HAL_UART_AbortTransmit`, `TxTimeout` event, `TxErrorCount` telemetry) if a transfer never completes.

The watchdog is not a fixed constant — it is recomputed for every chunk (`Stm32UartDriverCommon.cpp`'s `pollTx()`) from the configured baud rate:

```
onWireUs    = (chunkBytes * TX_BITS_PER_BYTE * 1e6) / baudRate
m_txTimeoutUs = onWireUs * TX_TIMEOUT_MARGIN + TX_TIMEOUT_SLACK_US
```

All sizes and timeout terms come from `Drv/config/UartDriverConfig.hpp` (namespace `Stm32::Stm32UartDriverConfig`), which also `static_assert`s each one non-zero and both staging sizes `<= 0xFFFF` (the HAL's `Size` parameter width):

| Constant | Value |
|---|---|
| `TX_RING_SIZE` | 4096 |
| `TX_STAGING_SIZE` | 1024 |
| `RX_RING_SIZE` | 4096 |
| `RX_STAGING_SIZE` | 1024 |
| `TX_BITS_PER_BYTE` | 10 (8N1 frame) |
| `TX_TIMEOUT_MARGIN` | 2 |
| `TX_TIMEOUT_SLACK_US` | 2000 |

### 3.3 RX path

The peripheral is kept continuously armed with `HAL_UARTEx_ReceiveToIdle_DMA()` into the `RX_STAGING_SIZE`-byte, 32-byte-aligned staging buffer (`m_rxStaging`). `HAL_UARTEx_RxEventCallback()` (ISR) only latches the received length and a `volatile` ready flag — it never touches F´ ports or the cache.

`poll()`'s `pollRx()` step, when that flag is set: invalidates the D-cache over the staging range, copies the bytes into the `RX_RING_SIZE`-byte ring buffer (`m_rxRing`, emitting a throttled `RxRingFull` event and counting an `RxErrorCount` if the ring has no room), and immediately re-arms `ReceiveToIdle_DMA` so no bytes are lost while the rest of the poll runs. It then drains whatever is queued in `m_rxRing` into one `allocate_out()`-obtained `Fw::Buffer` and forwards it via `recv_out()` with `OP_OK`; frame boundaries are the concern of the downstream `Svc::FrameAccumulator`/deframer, not this driver. If no buffer is available, a throttled `NoBuffers` event fires and the bytes stay queued for the next poll.

### 3.4 Error recovery

`HAL_UART_ErrorCallback()` (ISR) only latches the handle's `ErrorCode` and a pending flag. `poll()`'s `recoverUartError()` step (run first, before `pollRx()`/`pollTx()`) aborts any in-flight TX/RX DMA transfer, clears the HAL error state, increments `TxErrorCount`/`RxErrorCount` based on the specific error bits (ORE/FE/PE/NE vs. DMA error), emits `UartError`, and re-arms RX reception — the driver never silently retries forever or leaves USART1/DMA in a stuck state.

### 3.5 Cache maintenance and DMA-buffer placement

[`Core/CortexM7/CacheMaintenance.hpp`](https://github.com/fprime-community/fprime-stm32/blob/devel/fprime-stm32/Core/CortexM7/CacheMaintenance.hpp) wraps CMSIS `SCB_CleanDCache_by_Addr`/`SCB_InvalidateDCache_by_Addr` as `Stm32::CleanDCacheForDma()`/`Stm32::InvalidateDCacheForDma()`, and is included only by the real HAL boundary (`Stm32UartDriver.cpp`). Both staging buffers are declared `alignas(32)` and sized as multiples of 32 bytes so cache-line-granular maintenance never touches unrelated memory.

`hwStartTx()` cleans the D-cache over the TX staging range before `HAL_UART_Transmit_DMA()`; `hwInvalidateRxStaging()` invalidates the full RX staging range after an idle-line chunk lands. Unlike the SPI and I2C drivers, this driver does **not** call `Stm32::AssertDmaSafe()` — it never hands a caller-supplied buffer to a DMA call. The only DMA-visible memory is `m_txStaging`/`m_rxStaging`, which are plain non-`ATTR_DTCM_BSS` members and therefore land in `.bss` (`>AXI_SRAM`, `FprimeStm32BaremetalReference/Hardware/linker/STM32H753xx_FLASH.ld:231-241`), reachable by the DMA controller. See `Stm32SpiDriver`'s own [`docs/sdd.md`](https://github.com/fprime-community/fprime-stm32/blob/devel/fprime-stm32/Drv/STM32SpiDriver/docs/sdd.md) §3.7 for the DMA-safety rule that applies when a *caller's* buffer reaches a DMA call.

### 3.6 Choosing a USART instance

The header (`Stm32UartDriver.hpp`) declares a HAL-free `enum class UsartInstance { Usart1, Usart2, Usart3, Uart4, Uart5, Usart6, Uart7, Uart8 }` covering every USART/UART peripheral an STM32H753 has — no `USART_TypeDef*`/`IRQn_Type` in the header, same convention as `Stm32GpioDriver`'s `GpioPort`. `open()` takes a `UsartInstance` instead of a raw NVIC IRQ number, so a caller cannot pass a mismatched instance/IRQn pair — the IRQn is derived internally.

All of the instance-specific mapping lives in `Stm32UartDriver.cpp` (the real HAL boundary, never in `Stm32UartDriverCommon.cpp`):

- `toIrqn(UsartInstance)` is a complete switch over all 8 instances — this mapping is fixed by the chip's vector table, so it doesn't depend on what a given project has actually wired up.
- `toHalHandle(UsartInstance)` (maps to the real `UART_HandleTypeDef*`, e.g. `&huart1`) and `callInstanceInit(UsartInstance)` (calls the matching `MX_USARTn_UART_Init()`) resolve a handle only for instances whose `USARTn_UART_INSTANCE`/`UARTn_INSTANCE` macro is `true` in `Drv/config/Stm32Config.hpp`; everything else resolves to `nullptr` and `hwOpen()`'s `FW_ASSERT` catches it rather than silently doing nothing. This project's CubeMX-generated `FprimeStm32BaremetalReference/Hardware/stm32h753_hal/Core/Src/usart.c` declares only `huart1`/`MX_USART1_UART_Init()`, and the project's config override (`FprimeStm32BaremetalReference/config/fprime-stm32/Stm32Config.hpp`) enables only `USART1_UART_INSTANCE`.
- `open()` stores the requested `UsartInstance` as a HAL-free component member (`m_instance`); `hwStartTx()`/`hwAbortTx()`/`hwRestartRx()`/`hwAbortRx()`/`hwClearUartError()` re-resolve `toHalHandle(this->m_instance)` fresh on every call rather than caching the resolved `UART_HandleTypeDef*` anywhere. This is what lets two `Stm32UartDriver` instances -- one for the ground link on USART1, a second for an Iridium modem or other USART-based radio on USART2 -- be open at the same time with no shared mutable state.
- The HAL callbacks (`HAL_UART_TxCpltCallback`/etc.) can't use that same per-instance member directly, since the HAL hands them only a raw `huart` pointer with no instance/context — see §3.7 for how they resolve identity instead.

**Using a different instance on a different board:** generate that instance's CubeMX plumbing in your own project (a `huart2`/`MX_USART2_UART_Init()` in your `usart.c`, its DMA streams in `dma.c`, and a `USART2_IRQHandler` in your `stm32h7xx_it.c` calling `HAL_UART_IRQHandler(&huart2)` — the vectored IRQ handler name is fixed per instance by the chip, so this one step cannot be abstracted away), add the matching case to `toHalHandle()`/`callInstanceInit()`, and pass `Stm32::UsartInstance::Usart2` to `open()`. Nothing else in the driver changes.

### 3.7 Callback registry (multi-instance-safe)

The real HAL callbacks are plain C free functions with no user-context pointer -- only the raw `UART_HandleTypeDef*` the interrupt fired on -- so they can't use `this->m_instance` the way the rest of the HAL boundary does. `hwOpen()` registers `{halHandle, this}` into a small fixed-size table (`s_uartRegistry`, sized to `UsartInstance`'s own cardinality, indexed by the instance itself), and each callback does a short linear scan of that table (negligible ISR cost at 8 entries) to find which live `Stm32UartDriver` owns the handle it was given, then forwards to that instance. This is the same registry-table pattern `Stm32::STM32Timer` uses for its own single ISR callback (see its `docs/sdd.md` §2). Because the table is indexed by instance rather than a single shared pointer, opening a second driver instance against a *different* USART/UART peripheral never disturbs the first instance's callback routing -- the scenario this replaced a genuine bug in (a single `s_instance`/`s_huart` pair, silently overwritten by a second `open()` with no assert or link error to flag the mistake).

### 3.8 Choosing a transfer mode

`open(allocationSize, instance, preemptPriority, subPriority, baudRate, mode = TransferMode::DMA)` returns `Fw::Success` (`FAILURE` if `hwOpen()` fails; on success it emits `PortOpened` and, if connected, invokes `ready_out(0)`). `TransferMode` is defined in [`Drv/config/Stm32TransferMode.hpp`](https://github.com/fprime-community/fprime-stm32/blob/devel/fprime-stm32/Drv/config/Stm32TransferMode.hpp) and shared with the SPI and I2C drivers. It defaults to `DMA` here so every existing call site keeps its current, non-blocking behavior unchanged. `m_transferMode` is stored as a plain component member (not file-static state), so a `Stm32UartDriver` on USART1 can stay DMA-backed while a second instance on, say, a debug USART is opened POLLED -- each instance's `send_handler()`/`pollTx()`/`pollRx()` branch on its own `m_transferMode` independently.

Two details of `open()`'s signature are worth stating explicitly:

- **`preemptPriority`/`subPriority`** are the NVIC priority for *this instance's* global USART interrupt, passed through to `HAL_NVIC_SetPriority(toIrqn(instance), ...)` followed by `HAL_NVIC_EnableIRQ()` -- but only on the DMA path. A POLLED instance never reaches that code, so both arguments are ignored for it. The reference deployment passes `0, 0` (`ReferenceDeploymentTopology.cpp:33-34`).
- **`baudRate`** does **not** configure the peripheral. `hwOpen()` explicitly discards it (`(void)requestedBaudRate;`) because CubeMX fixes the frame/baud settings in the generated `usart.c` (USART1 at 115200, 8N1). The value is still required (`FW_ASSERT(m_baudRate > 0)`) and is cached as `m_baudRate` purely to size the TX watchdog (§3.2). `hwOpen()` reports the peripheral's *actual* configured baud back via `outActualBaudRate` (read from `halHandle->Init.BaudRate`), and that -- not the requested value -- is what the `PortOpened` event carries. Changing the on-wire baud means regenerating the CubeMX project, not changing this argument.

**DMA** instances behave exactly as described in §3.2-3.7: `hwOpen()` runs `MX_DMA_Init()`, `MX_USARTn_UART_Init()`, enables the instance's NVIC interrupt at the requested priority, registers it in `s_uartRegistry`, and arms the first `HAL_UARTEx_ReceiveToIdle_DMA()` (returning `false`, with a `HalError` event naming `ReceiveToIdle_DMA`, if that arm fails).

**POLLED** instances skip all of that -- `hwOpen()` only runs `MX_USARTn_UART_Init()` and returns; no DMA stream, no NVIC enable, no registry entry, so a POLLED instance's HAL callbacks (if any ever fired, which they won't without a DMA/IRQ setup) would simply find nothing registered. Instead:

- `send_handler()` bypasses `m_txRing`/`m_txStaging` entirely and calls `hwPolledTransmit()`, a single blocking `HAL_UART_Transmit()` bounded by the same on-wire-time watchdog formula (`TX_BITS_PER_BYTE`/`TX_TIMEOUT_MARGIN`/`TX_TIMEOUT_SLACK_US`, `UartDriverConfig.hpp`) DMA mode uses for its background watchdog -- here applied as the blocking call's actual timeout, since there is no `poll()` step left to recover a stuck transfer.
- `pollTx()` is a no-op: there is never anything queued to drain.
- `pollRx()` calls `hwPolledReceiveByte()` -- a zero-timeout `HAL_UART_Receive()` of one byte -- in a loop bounded by `RX_STAGING_SIZE` per `poll()` pass, stopping the moment no byte is available. Each byte lands in the same `m_rxRing` DMA mode uses, so the downstream drain-to-`recv_out()` logic is identical in both modes; only how bytes *enter* the ring differs.

Because `hwPolledReceiveByte()`'s timeout is 0 (an immediate peek, not a wait), `poll()` never blocks waiting for RX data in either mode -- the "never block the cyclic executive" property (STM32-UART-COMP-002) holds for RX in POLLED mode too. Only `send` blocks in POLLED mode, and only because a caller explicitly opted into it.

## 4. Usage

```cpp
// configureTopology(), after commsBufferManager sizing is known. DMA is the
// default -- unchanged from before TransferMode existed.
const Fw::Success comDriverOpened = comDriver.open(FW_COM_BUFFER_MAX_SIZE, Stm32::UsartInstance::Usart1, USART_IRQ_PREEMPT_PRIORITY, USART_IRQ_SUB_PRIORITY, BAUD_RATE);
    if(comDriverOpened == Fw::Success::FAILURE) {
        Fw::Logger::log("[ERROR] Failed to open UART\n");
    }

// A second, low-rate debug UART instance opted into POLLED explicitly:
const Fw::Success debugUartOpened = debugUartDriver.open(64, Stm32::UsartInstance::Usart2, 0, 0, 115200,
                                                           Stm32::TransferMode::POLLED);

// Main.cpp cyclic executive loop, every pass -- drives the DMA state machine:
ReferenceDeployment::comDriver.poll();

// Telemetry emission is separate, and comes from the rate group:
//   rateGroup_1Hz.RateGroupMemberOut[6] -> comDriver.run   (topology.fpp)
```

To use a different UART/USART instance: enable it in `Stm32Config.hpp` (its `USARTn_UART_INSTANCE`/`UARTn_INSTANCE` macro), regenerate the CubeMX project with that peripheral configured, then pass the matching `Stm32::UsartInstance` value to `open()`.

## 5. Events and telemetry

All IDs are relative to the component's base ID, from `Events.fppi`/`Telemetry.fppi`.

| Event | Severity | ID | Arguments | Throttle |
|---|---|---|---|---|
| `PortOpened` | activity high | 0 | `baud: U32` | — |
| `HalError` | warning high | 1 | `op: string size 24`, `status: I32` | 1 every 10 s |
| `UartError` | warning high | 2 | `errorCode: U32` | 1 every 10 s |
| `TxRingFull` | warning high | 3 | `requested: U32`, `available: U32` | 1 every 10 s |
| `RxRingFull` | warning high | 4 | `dropped: U32` | 1 every 10 s |
| `TxTimeout` | warning high | 5 | `elapsedUs: U32` | 1 every 10 s |
| `NoBuffers` | warning high | 6 | — | 1 every 10 s |

| Channel | Type | ID |
|---|---|---|
| `BytesSent` | `FwSizeType` | 0 |
| `BytesRecv` | `FwSizeType` | 1 |
| `TxErrorCount` | `U32` | 2 |
| `RxErrorCount` | `U32` | 3 |

The event format strings all name "USART1" literally, inherited from when this driver was USART1-only. They are not re-parameterized per instance, so a second instance's events read as USART1 regardless of which peripheral it owns.

## 6. Assumptions

- Only one `sendAsync` buffer may be in flight per driver instance at a time (between `sendAsync` and `sendAsyncReturn`). Submitting another buffer before `sendAsyncReturn` fires triggers `FW_ASSERT(!this->m_asyncPending)`. Submitting a new buffer from within the `sendAsyncReturn` callback is supported, since `m_asyncPending` is cleared first.
