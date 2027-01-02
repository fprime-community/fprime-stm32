// ======================================================================
// \title  Stm32RtcDriver.hpp
// \author ivanlara
// \brief  hpp file for Stm32RtcDriver component implementation class
// ======================================================================

#ifndef Drv_Stm32RtcDriver_HPP
#define Drv_Stm32RtcDriver_HPP

#include "Fw/Types/SuccessEnumAc.hpp"
#include "fprime-stm32/Drv/STM32RtcDriver/Stm32RtcDriverComponentAc.hpp"
#include <config/Stm32Config.hpp>

namespace Stm32 {

//! Hardware-independent UTC calendar + sub-second snapshot crossing the HAL boundary
struct RtcCalendar {
    U16 year = 2000U;           //!< Full calendar year [2000, 2099]
    U8 month = 1U;              //!< Month [1, 12]
    U8 day = 1U;                //!< Day of month [1, 31]
    U8 weekday = 6U;            //!< ISO weekday: 1 = Monday .. 7 = Sunday
    U8 hours = 0U;              //!< Hours [0, 23]
    U8 minutes = 0U;            //!< Minutes [0, 59]
    U8 seconds = 0U;            //!< Seconds [0, 59]
    U32 subSeconds = 0U;        //!< Down-counting RTC_SSR value
    U32 secondFraction = 255U;  //!< Synchronous prescaler PREDIV_S
};

class Stm32RtcDriver final : public Stm32RtcDriverComponentBase {
  public:
    //! Magic value stored in RTC_BKP_DRx to confirm VBAT survived a power cycle
    static constexpr U32 BACKUP_MAGIC = 0xA5A55A5AU;

    //! Minimum UTC Unix timestamp representable by STM32 RTC (2000-01-01 00:00:00 UTC)
    static constexpr U64 MIN_RTC_UNIX_SEC = 946684800ULL;

    //! Maximum UTC Unix timestamp representable by STM32 RTC (2099-12-31 23:59:59 UTC)
    static constexpr U64 MAX_RTC_UNIX_SEC = 4102444799ULL;

    // ----------------------------------------------------------------------
    // Component construction and destruction
    // ----------------------------------------------------------------------

    //! Construct Stm32RtcDriver object
    explicit Stm32RtcDriver(const char* const compName  //!< The component name
    );

    //! Destroy Stm32RtcDriver object
    ~Stm32RtcDriver();

    // ----------------------------------------------------------------------
    // Public initialization API
    // ----------------------------------------------------------------------

    //! Initialize the driver, validate the RTC peripheral handle, and check VBAT persistence.
    //! Must be called after HAL_Init(), MX_RTC_Init(), and loadParameters().
    Fw::Success open(
        TimeBase timeBase = TimeBase::TB_WORKSTATION_TIME,  //!< TimeBase reported once synchronized
        U32 backupRegister = 0U                             //!< RTC_BKP_DRx index for VBAT validity marker
    );

    //! Returns true if the RTC recovered valid time from VBAT or was synchronized via setTime/SET_TIME
    bool isTimeSynced() const;

    // ----------------------------------------------------------------------
    // Pure calendar/math utilities (exposed for direct unit testing)
    // ----------------------------------------------------------------------

    //! Convert UTC calendar date/time to Unix seconds (O(1) integer math)
    static U64 calendarToUnixSeconds(const RtcCalendar& cal);

    //! Convert Unix seconds in [MIN_RTC_UNIX_SEC, MAX_RTC_UNIX_SEC] to UTC calendar fields (O(1) integer math)
    static bool unixSecondsToCalendar(U64 unixSeconds, RtcCalendar& calOut);

    //! Compute microseconds [0, 999999] from STM32 SubSeconds and SecondFraction (PREDIV_S)
    static U32 computeMicroseconds(U32 subSeconds, U32 secondFraction);

  private:
    // ----------------------------------------------------------------------
    // Handler implementations for typed input ports
    // ----------------------------------------------------------------------

    //! Handler implementation for setTime
    Stm32::RtcStatus setTime_handler(FwIndexType portNum,  //!< The port number
                                   U32 seconds,          //!< Seconds elapsed since active EpochOffsetUnixSec
                                   U32 useconds          //!< Microseconds [0, 999999]
                                   ) override;

    //! Handler implementation for timeGetPort (strictly read-only; safe when self-wired to timeCaller)
    void timeGetPort_handler(FwIndexType portNum,  //!< The port number
                             Fw::Time& time        //!< Reference to Time object
                             ) override;

    // ----------------------------------------------------------------------
    // Handler implementations for commands
    // ----------------------------------------------------------------------

    //! Handler implementation for command SET_TIME
    void SET_TIME_cmdHandler(FwOpcodeType opCode,  //!< The opcode
                             U32 cmdSeq,           //!< The command sequence number
                             U32 seconds,          //!< Seconds elapsed since active EpochOffsetUnixSec
                             U32 useconds          //!< Microseconds [0, 999999]
                             ) override;

    // ----------------------------------------------------------------------
    // Internal helpers
    // ----------------------------------------------------------------------

    //! Shared implementation for setTime port and SET_TIME command
    Stm32::RtcStatus applyTimeUpdate(U32 seconds, U32 useconds);

    //! Write and verify the backup validity marker
    bool updateBackupMarker(U32 value);

    //! Read active EpochOffsetUnixSec parameter (defaults safely to 0 before PrmDb is ready)
    U32 getEpochOffsetUnixSec();

    // ----------------------------------------------------------------------
    // Hardware abstraction boundary (Stm32RtcDriver.cpp / Stm32RtcDriverStub.cpp)
    // ----------------------------------------------------------------------

    //! Validate RTC peripheral availability and backup register bounds
    void hwValidateConfig(U32 backupRegister);

    //! Read current UTC calendar and sub-second registers from hardware RTC
    bool hwGetTime(RtcCalendar& calOut, U32& halStatusOut);

    //! Write UTC calendar time and date to hardware RTC
    bool hwSetTimeDate(const RtcCalendar& cal, RtcHalOp& failedOpOut, U32& halStatusOut);

    //! Read 32-bit value from configured RTC backup register
    U32 hwReadBackupReg(U32 backupRegister);

    //! Write 32-bit value to configured RTC backup register
    void hwWriteBackupReg(U32 backupRegister, U32 value);

    // ----------------------------------------------------------------------
    // Member state
    // ----------------------------------------------------------------------

    bool m_isOpen = false;
    bool m_timeSynced = false;
    TimeBase m_syncedTimeBase = TimeBase::TB_WORKSTATION_TIME;
    U32 m_backupRegister = 0U;
    U32 m_halErrorCount = 0U;
};

// ----------------------------------------------------------------------
// Host-native stub test control (defined only in Stm32RtcDriverStub.cpp)
// ----------------------------------------------------------------------
namespace Stm32RtcStub {

constexpr U32 MAX_BACKUP_REGS = 20U;

struct State {
    RtcCalendar calendar{};
    U32 backupRegs[MAX_BACKUP_REGS] = {};
    bool failGetTime = false;
    bool failSetTime = false;
    bool failSetDate = false;
    bool failBackupWrite = false;
    U32 injectedHalStatus = 1U;  //!< HAL_ERROR
};

//! Reset all simulated RTC registers and fault-injection flags to defaults
void reset();

//! Access mutable simulated RTC state from host unit tests
State& state();

}  // namespace Stm32RtcStub

}  // namespace Stm32

#endif