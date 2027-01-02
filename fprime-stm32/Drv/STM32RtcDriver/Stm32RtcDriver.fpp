module Stm32 {

    @ Return status for synchronous RTC time updates
    enum RtcStatus : U8 {
        OK = 0              @< RTC operation succeeded
        NOT_INITIALIZED = 1 @< open() has not been called
        INVALID_TIME = 2    @< Resulting UTC date outside STM32 RTC range (2000-2099) or useconds >= 1,000,000
        HAL_ERROR = 3       @< STM32 HAL RTC read/write call returned an error
    }

    @ Identifies which HAL operation failed in RtcHalError events
    enum RtcHalOp : U8 {
        GET_TIME = 0
        SET_TIME = 1
        SET_DATE = 2
        BACKUP_REG = 3
    }

    @ Port for onboard components to synchronize the RTC
    port RtcSetTime(
        seconds: U32   @< Seconds elapsed since active EpochOffsetUnixSec
        useconds: U32  @< Microseconds [0, 999999]
    ) -> RtcStatus

    @ Passive STM32 hardware RTC driver and Fw.Time provider
    passive component Stm32RtcDriver {

        # ----------------------------------------------------------------------
        # Driver Ports
        # ----------------------------------------------------------------------

        @ Standard F Prime time provider port (wired via `time connections instance rtcDriver`)
        sync input port timeGetPort: Fw.Time

        @ Onboard time-synchronization input port
        sync input port setTime: RtcSetTime

        # ----------------------------------------------------------------------
        # Commands
        # ----------------------------------------------------------------------

        @ Manually set the RTC clock relative to the active EpochOffsetUnixSec
        sync command SET_TIME(
            seconds: U32   @< Seconds elapsed since EpochOffsetUnixSec
            useconds: U32  @< Microseconds [0, 999999]
        )

        # ----------------------------------------------------------------------
        # Parameters
        # ----------------------------------------------------------------------

        @ Unix timestamp of the active mission/constellation epoch. Default 0 = standard Unix epoch.
        param EpochOffsetUnixSec: U32 default 0

        # ----------------------------------------------------------------------
        # Telemetry
        # ----------------------------------------------------------------------

        @ True if the backup marker was recovered at boot or the RTC was synchronized via setTime/SET_TIME
        telemetry TimeSynced: bool

        @ Last epoch-relative second value written to the RTC
        telemetry LastSyncSeconds: U32

        @ Cumulative count of STM32 HAL RTC read/write errors
        telemetry HalErrorCount: U32

        # ----------------------------------------------------------------------
        # Events
        # ----------------------------------------------------------------------

        @ Emitted in open() when the backup register magic marker is present
        event RtcRecoveredFromBackup(
            year: U16
            month: U8
            day: U8
            hour: U8
            minute: U8
            second: U8
        ) severity activity low format "RTC backup marker present: {}-{}-{} {}:{}:{}"

        @ Emitted in open() when the backup register marker is missing (cold boot / VBAT lost)
        event RtcBackupLost() severity warning high format "RTC backup marker missing; time unsynchronized"

        @ Emitted when the RTC is successfully updated via setTime port or SET_TIME command
        event RtcTimeSet(
            seconds: U32
            useconds: U32
        ) severity activity low format "RTC time set to {}.{} s"

        @ Emitted when a requested time falls outside STM32 hardware limits (2000-01-01 to 2099-12-31)
        event RtcInvalidTime(
            seconds: U32
            useconds: U32
        ) severity warning high format "Rejected invalid RTC time: {}.{} s"

        @ Emitted when SET_TIME is received before open()
        event RtcNotInitialized(
            seconds: U32
            useconds: U32
        ) severity warning high format "RTC not initialized; rejected time {}.{} s"

        @ Emitted when an STM32 HAL RTC call fails
        event RtcHalError(
            op: RtcHalOp
            halStatus: U32 @< HAL status, or actual register value for BACKUP_REG
        ) severity warning high format "RTC error on op {} (detail {})"

        # ----------------------------------------------------------------------
        # Standard F Prime Ports
        # ----------------------------------------------------------------------

        command recv port cmdIn
        command reg port cmdRegOut
        command resp port cmdResponseOut
        param get port prmGetOut
        param set port prmSetOut
        event port logOut
        text event port logTextOut
        telemetry port tlmOut
        time get port timeCaller
    }
}