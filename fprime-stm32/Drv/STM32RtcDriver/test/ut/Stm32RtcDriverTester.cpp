// ======================================================================
// \title  Stm32RtcDriverTester.cpp
// \author ivanlara
// \brief  cpp file for Stm32RtcDriver component test harness implementation class
// ======================================================================

#include "Stm32RtcDriverTester.hpp"

namespace Stm32 {

// ----------------------------------------------------------------------
// Construction and destruction
// ----------------------------------------------------------------------

Stm32RtcDriverTester::Stm32RtcDriverTester()
    : Stm32RtcDriverGTestBase("Stm32RtcDriverTester", Stm32RtcDriverTester::MAX_HISTORY_SIZE),
      component("Stm32RtcDriver") {
    Stm32::Stm32RtcStub::reset();
    this->initComponents();
    this->connectPorts();
}

Stm32RtcDriverTester::~Stm32RtcDriverTester() {}

// ----------------------------------------------------------------------
// Tests
// ----------------------------------------------------------------------

void Stm32RtcDriverTester::testCalendarMathRoundTrip() {
    struct TestCase {
        U64 unixSec;
        U16 year;
        U8 month;
        U8 day;
        U8 weekday;
        U8 hours;
        U8 minutes;
        U8 seconds;
    };

    const TestCase cases[] = {
        // Minimum STM32 RTC boundary: 2000-01-01 00:00:00 UTC (Saturday = 6)
        {Stm32RtcDriver::MIN_RTC_UNIX_SEC, 2000U, 1U, 1U, 6U, 0U, 0U, 0U},
        // Century leap day (2000 is divisible by 400): 2000-02-29 12:34:56 UTC (Tuesday = 2)
        {951827696ULL, 2000U, 2U, 29U, 2U, 12U, 34U, 56U},
        // Iridium ERA2 epoch: 2014-05-11 14:23:55 UTC (Sunday = 7)
        {1399818235ULL, 2014U, 5U, 11U, 7U, 14U, 23U, 55U},
        // Non-leap year Feb 28 end -> Mar 1 rollover
        {1677628799ULL, 2023U, 2U, 28U, 2U, 23U, 59U, 59U},
        {1677628800ULL, 2023U, 3U, 1U, 3U, 0U, 0U, 0U},
        // Standard leap day: 2024-02-29 00:00:00 UTC (Thursday = 4)
        {1709164800ULL, 2024U, 2U, 29U, 4U, 0U, 0U, 0U},
        // Maximum STM32 RTC boundary: 2099-12-31 23:59:59 UTC (Thursday = 4)
        {Stm32RtcDriver::MAX_RTC_UNIX_SEC, 2099U, 12U, 31U, 4U, 23U, 59U, 59U},
    };

    for (const auto& tc : cases) {
        RtcCalendar cal{};
        ASSERT_TRUE(Stm32RtcDriver::unixSecondsToCalendar(tc.unixSec, cal));
        ASSERT_EQ(cal.year, tc.year);
        ASSERT_EQ(cal.month, tc.month);
        ASSERT_EQ(cal.day, tc.day);
        ASSERT_EQ(cal.weekday, tc.weekday);
        ASSERT_EQ(cal.hours, tc.hours);
        ASSERT_EQ(cal.minutes, tc.minutes);
        ASSERT_EQ(cal.seconds, tc.seconds);
        ASSERT_EQ(Stm32RtcDriver::calendarToUnixSeconds(cal), tc.unixSec);
    }

    // Reject dates outside STM32 hardware range [2000-01-01, 2099-12-31]
    RtcCalendar invalidCal{};
    ASSERT_FALSE(Stm32RtcDriver::unixSecondsToCalendar(Stm32RtcDriver::MIN_RTC_UNIX_SEC - 1ULL, invalidCal));
    ASSERT_FALSE(Stm32RtcDriver::unixSecondsToCalendar(Stm32RtcDriver::MAX_RTC_UNIX_SEC + 1ULL, invalidCal));
}

void Stm32RtcDriverTester::testComputeMicroseconds() {
    // Default LSE prescaler: PREDIV_S = 255
    ASSERT_EQ(Stm32RtcDriver::computeMicroseconds(255U, 255U), 0U);
    ASSERT_EQ(Stm32RtcDriver::computeMicroseconds(0U, 255U), 996093U);
    ASSERT_EQ(Stm32RtcDriver::computeMicroseconds(128U, 255U), 496093U);
    // Out-of-range SubSeconds > SecondFraction (e.g., during calibration shift) clamps to 0
    ASSERT_EQ(Stm32RtcDriver::computeMicroseconds(256U, 255U), 0U);

    // Fine LSE prescaler: PREDIV_S = 32767 (~30.5 us step)
    ASSERT_EQ(Stm32RtcDriver::computeMicroseconds(32767U, 32767U), 0U);
    ASSERT_EQ(Stm32RtcDriver::computeMicroseconds(0U, 32767U), 999969U);
    ASSERT_EQ(Stm32RtcDriver::computeMicroseconds(16384U, 32767U), 499969U);

    // 1 MHz HSE/20 bench prescaler example: PREDIV_S = 7999
    ASSERT_EQ(Stm32RtcDriver::computeMicroseconds(4000U, 7999U), 499875U);
}

void Stm32RtcDriverTester::testOpenColdBootAndUnsyncedTime() {
    // Calls before open() must fail gracefully without touching hardware
    ASSERT_FALSE(this->component.isTimeSynced());
    ASSERT_EQ(this->invoke_to_setTime(0, 1709164800U, 0U), Stm32::RtcStatus::NOT_INITIALIZED);
    this->sendCmd_SET_TIME(TEST_INSTANCE_ID, 1U, 1709164800U, 0U);
    ASSERT_CMD_RESPONSE_SIZE(1);
    ASSERT_CMD_RESPONSE(0, Stm32RtcDriverComponentBase::OPCODE_SET_TIME, 1U, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_EVENTS_RtcNotInitialized_SIZE(1);
    ASSERT_EVENTS_RtcNotInitialized(0, 1709164800U, 0U);

    Fw::Time preOpenTime(TimeBase::TB_WORKSTATION_TIME, 0U, 123U, 456U);
    this->invoke_to_timeGetPort(0, preOpenTime);
    ASSERT_EQ(preOpenTime.getTimeBase(), TimeBase::TB_NONE);
    ASSERT_EQ(preOpenTime.getSeconds(), 0U);
    ASSERT_EQ(preOpenTime.getUSeconds(), 0U);

    // Cold boot: backup register 5 has no magic marker
    this->clearHistory();
    ASSERT_EQ(this->component.open(TimeBase::TB_WORKSTATION_TIME, 5U), Fw::Success::SUCCESS);
    ASSERT_FALSE(this->component.isTimeSynced());
    ASSERT_TLM_SIZE(1);
    ASSERT_TLM_TimeSynced_SIZE(1);
    ASSERT_TLM_TimeSynced(0, false);
    ASSERT_EVENTS_SIZE(1);
    ASSERT_EVENTS_RtcBackupLost_SIZE(1);

    // Unsynchronized timeGetPort still reads advancing hardware RTC but tags TB_NONE
    auto& st = Stm32::Stm32RtcStub::state();
    st.calendar.year = 2000U;
    st.calendar.month = 1U;
    st.calendar.day = 1U;
    st.calendar.hours = 0U;
    st.calendar.minutes = 0U;
    st.calendar.seconds = 42U;
    st.calendar.subSeconds = 128U;
    st.calendar.secondFraction = 255U;

    Fw::Time now;
    this->invoke_to_timeGetPort(0, now);
    ASSERT_EQ(now.getTimeBase(), TimeBase::TB_NONE);
    ASSERT_EQ(now.getSeconds(), static_cast<U32>(Stm32RtcDriver::MIN_RTC_UNIX_SEC + 42ULL));
    ASSERT_EQ(now.getUSeconds(), 496093U);
}

void Stm32RtcDriverTester::testOpenWarmBootVbatRecovery() {
    auto& st = Stm32::Stm32RtcStub::state();
    st.backupRegs[19U] = Stm32RtcDriver::BACKUP_MAGIC;
    st.calendar.year = 2026U;
    st.calendar.month = 5U;
    st.calendar.day = 15U;
    st.calendar.weekday = 5U;
    st.calendar.hours = 10U;
    st.calendar.minutes = 20U;
    st.calendar.seconds = 30U;
    st.calendar.subSeconds = 255U;
    st.calendar.secondFraction = 255U;

    this->clearHistory();
    ASSERT_EQ(this->component.open(TimeBase::TB_WORKSTATION_TIME, 19U), Fw::Success::SUCCESS);
    ASSERT_TRUE(this->component.isTimeSynced());
    ASSERT_TLM_SIZE(1);
    ASSERT_TLM_TimeSynced_SIZE(1);
    ASSERT_TLM_TimeSynced(0, true);
    ASSERT_EVENTS_SIZE(1);
    ASSERT_EVENTS_RtcRecoveredFromBackup_SIZE(1);
    ASSERT_EVENTS_RtcRecoveredFromBackup(0, 2026U, 5U, 15U, 10U, 20U, 30U);

    Fw::Time now;
    this->invoke_to_timeGetPort(0, now);
    ASSERT_EQ(now.getTimeBase(), TimeBase::TB_WORKSTATION_TIME);
    ASSERT_EQ(now.getSeconds(), 1778840430U);
    ASSERT_EQ(now.getUSeconds(), 0U);
}

void Stm32RtcDriverTester::testSetTimePortAndSubsecondRounding() {
    constexpr U32 BACKUP_REG = 3U;
    ASSERT_EQ(this->component.open(TimeBase::TB_WORKSTATION_TIME, BACKUP_REG), Fw::Success::SUCCESS);

    // 2024-02-29 00:00:00.250000 UTC (< 500,000 us -> no rounding up)
    this->clearHistory();
    ASSERT_EQ(this->invoke_to_setTime(0, 1709164800U, 250000U), Stm32::RtcStatus::OK);
    ASSERT_TRUE(this->component.isTimeSynced());
    ASSERT_EQ(Stm32::Stm32RtcStub::state().backupRegs[BACKUP_REG], Stm32RtcDriver::BACKUP_MAGIC);
    ASSERT_EQ(Stm32::Stm32RtcStub::state().calendar.year, 2024U);
    ASSERT_EQ(Stm32::Stm32RtcStub::state().calendar.month, 2U);
    ASSERT_EQ(Stm32::Stm32RtcStub::state().calendar.day, 29U);
    ASSERT_EQ(Stm32::Stm32RtcStub::state().calendar.weekday, 4U);
    ASSERT_EQ(Stm32::Stm32RtcStub::state().calendar.seconds, 0U);

    ASSERT_TLM_TimeSynced_SIZE(1);
    ASSERT_TLM_TimeSynced(0, true);
    ASSERT_TLM_LastSyncSeconds_SIZE(1);
    ASSERT_TLM_LastSyncSeconds(0, 1709164800U);
    ASSERT_EVENTS_SIZE(1);
    ASSERT_EVENTS_RtcTimeSet_SIZE(1);
    ASSERT_EVENTS_RtcTimeSet(0, 1709164800U, 250000U);

    Fw::Time now;
    this->invoke_to_timeGetPort(0, now);
    ASSERT_EQ(now.getTimeBase(), TimeBase::TB_WORKSTATION_TIME);
    ASSERT_EQ(now.getSeconds(), 1709164800U);
    ASSERT_EQ(now.getUSeconds(), 0U);

    // >= 500,000 us rounds up to nearest whole second
    this->clearHistory();
    ASSERT_EQ(this->invoke_to_setTime(0, 1709164800U, 500000U), Stm32::RtcStatus::OK);
    ASSERT_EQ(Stm32::Stm32RtcStub::state().calendar.seconds, 1U);
    ASSERT_TLM_LastSyncSeconds_SIZE(1);
    ASSERT_TLM_LastSyncSeconds(0, 1709164801U);
    ASSERT_EVENTS_RtcTimeSet_SIZE(1);
    ASSERT_EVENTS_RtcTimeSet(0, 1709164800U, 500000U);

    this->invoke_to_timeGetPort(0, now);
    ASSERT_EQ(now.getSeconds(), 1709164801U);
}

void Stm32RtcDriverTester::testSetTimeCommandAndValidation() {
    ASSERT_EQ(this->component.open(TimeBase::TB_WORKSTATION_TIME, 0U), Fw::Success::SUCCESS);

    // Valid SET_TIME command
    this->clearHistory();
    this->sendCmd_SET_TIME(TEST_INSTANCE_ID, 1U, 1709164800U, 123456U);
    ASSERT_CMD_RESPONSE_SIZE(1);
    ASSERT_CMD_RESPONSE(0, Stm32RtcDriverComponentBase::OPCODE_SET_TIME, 1U, Fw::CmdResponse::OK);
    ASSERT_EVENTS_SIZE(1);
    ASSERT_EVENTS_RtcTimeSet_SIZE(1);
    ASSERT_EVENTS_RtcTimeSet(0, 1709164800U, 123456U);

    // Invalid microseconds (>= 1,000,000)
    this->clearHistory();
    this->sendCmd_SET_TIME(TEST_INSTANCE_ID, 2U, 1709164800U, 1000000U);
    ASSERT_CMD_RESPONSE_SIZE(1);
    ASSERT_CMD_RESPONSE(0, Stm32RtcDriverComponentBase::OPCODE_SET_TIME, 2U, Fw::CmdResponse::VALIDATION_ERROR);
    ASSERT_EVENTS_SIZE(1);
    ASSERT_EVENTS_RtcInvalidTime_SIZE(1);
    ASSERT_EVENTS_RtcInvalidTime(0, 1709164800U, 1000000U);

    // Invalid date before 2000-01-01
    this->clearHistory();
    const U32 before2000 = static_cast<U32>(Stm32RtcDriver::MIN_RTC_UNIX_SEC - 1ULL);
    this->sendCmd_SET_TIME(TEST_INSTANCE_ID, 3U, before2000, 0U);
    ASSERT_CMD_RESPONSE_SIZE(1);
    ASSERT_CMD_RESPONSE(0, Stm32RtcDriverComponentBase::OPCODE_SET_TIME, 3U, Fw::CmdResponse::VALIDATION_ERROR);
    ASSERT_EVENTS_SIZE(1);
    ASSERT_EVENTS_RtcInvalidTime_SIZE(1);
    ASSERT_EVENTS_RtcInvalidTime(0, before2000, 0U);

    // Invalid date after 2099-12-31 (using non-zero EpochOffsetUnixSec so both values fit in U32)
    constexpr U32 IRIDIUM_ERA2 = 1399818235U;
    this->paramSet_EpochOffsetUnixSec(IRIDIUM_ERA2, Fw::ParamValid::VALID);
    this->component.loadParameters();

    this->clearHistory();
    const U32 past2099 = static_cast<U32>((Stm32RtcDriver::MAX_RTC_UNIX_SEC + 1ULL) - IRIDIUM_ERA2);
    this->sendCmd_SET_TIME(TEST_INSTANCE_ID, 4U, past2099, 0U);
    ASSERT_CMD_RESPONSE_SIZE(1);
    ASSERT_CMD_RESPONSE(0, Stm32RtcDriverComponentBase::OPCODE_SET_TIME, 4U, Fw::CmdResponse::VALIDATION_ERROR);
    ASSERT_EVENTS_SIZE(1);
    ASSERT_EVENTS_RtcInvalidTime_SIZE(1);
    ASSERT_EVENTS_RtcInvalidTime(0, past2099, 0U);
}

void Stm32RtcDriverTester::testEpochOffsetIridiumEra2() {
    constexpr U32 IRIDIUM_ERA2 = 1399818235U;  // 2014-05-11 14:23:55 UTC
    this->paramSet_EpochOffsetUnixSec(IRIDIUM_ERA2, Fw::ParamValid::VALID);
    this->component.loadParameters();

    ASSERT_EQ(this->component.open(TimeBase::TB_PROC_TIME, 0U), Fw::Success::SUCCESS);

    // Setting epoch-relative time 0 writes 2014-05-11 14:23:55 UTC to STM32 hardware registers
    this->clearHistory();
    ASSERT_EQ(this->invoke_to_setTime(0, 0U, 0U), Stm32::RtcStatus::OK);
    const auto& cal = Stm32::Stm32RtcStub::state().calendar;
    ASSERT_EQ(cal.year, 2014U);
    ASSERT_EQ(cal.month, 5U);
    ASSERT_EQ(cal.day, 11U);
    ASSERT_EQ(cal.hours, 14U);
    ASSERT_EQ(cal.minutes, 23U);
    ASSERT_EQ(cal.seconds, 55U);

    Fw::Time now;
    this->invoke_to_timeGetPort(0, now);
    ASSERT_EQ(now.getTimeBase(), TimeBase::TB_PROC_TIME);
    ASSERT_EQ(now.getSeconds(), 0U);

    // Setting +1000 s after ERA2 reads back as 1000 s
    ASSERT_EQ(this->invoke_to_setTime(0, 1000U, 0U), Stm32::RtcStatus::OK);
    this->invoke_to_timeGetPort(0, now);
    ASSERT_EQ(now.getSeconds(), 1000U);

    // Updating EpochOffsetUnixSec to 0 at runtime exposes raw UTC Unix seconds without touching HW RTC
    this->clearHistory();
    this->paramSet_EpochOffsetUnixSec(0U, Fw::ParamValid::VALID);
    this->paramSend_EpochOffsetUnixSec(TEST_INSTANCE_ID, 10U);
    ASSERT_CMD_RESPONSE_SIZE(1);
    ASSERT_EQ(this->cmdResponseHistory->at(0).response, Fw::CmdResponse::OK);

    this->invoke_to_timeGetPort(0, now);
    ASSERT_EQ(now.getSeconds(), IRIDIUM_ERA2 + 1000U);

    // Underflow clamp: if HW RTC is earlier than EpochOffsetUnixSec, clamp to 0 instead of wrapping
    this->paramSet_EpochOffsetUnixSec(IRIDIUM_ERA2, Fw::ParamValid::VALID);
    this->paramSend_EpochOffsetUnixSec(TEST_INSTANCE_ID, 11U);
    auto& st = Stm32::Stm32RtcStub::state();
    st.calendar.year = 2000U;
    st.calendar.month = 1U;
    st.calendar.day = 1U;
    st.calendar.hours = 0U;
    st.calendar.minutes = 0U;
    st.calendar.seconds = 0U;

    this->invoke_to_timeGetPort(0, now);
    ASSERT_EQ(now.getSeconds(), 0U);
}

void Stm32RtcDriverTester::testHalErrorHandling() {
    auto& st = Stm32::Stm32RtcStub::state();

    // 1. Warm boot open() fails if HAL_RTC_GetTime fails
    st.backupRegs[0U] = Stm32RtcDriver::BACKUP_MAGIC;
    st.failGetTime = true;
    st.injectedHalStatus = 1U;

    this->clearHistory();
    ASSERT_EQ(this->component.open(TimeBase::TB_WORKSTATION_TIME, 0U), Fw::Success::FAILURE);
    ASSERT_FALSE(this->component.isTimeSynced());
    ASSERT_TLM_TimeSynced_SIZE(1);
    ASSERT_TLM_TimeSynced(0, false);
    ASSERT_TLM_HalErrorCount_SIZE(1);
    ASSERT_TLM_HalErrorCount(0, 1U);
    ASSERT_EVENTS_SIZE(1);
    ASSERT_EVENTS_RtcHalError_SIZE(1);
    ASSERT_EVENTS_RtcHalError(0, Stm32::RtcHalOp::GET_TIME, 1U);

    // 2. timeGetPort on HAL read error must be strictly read-only (zero events, zero telemetry)
    this->clearHistory();
    Fw::Time errTime(TimeBase::TB_WORKSTATION_TIME, 0U, 999U, 999U);
    this->invoke_to_timeGetPort(0, errTime);
    ASSERT_EQ(errTime.getTimeBase(), TimeBase::TB_NONE);
    ASSERT_EQ(errTime.getSeconds(), 0U);
    ASSERT_EQ(errTime.getUSeconds(), 0U);
    ASSERT_EVENTS_SIZE(0);
    ASSERT_TLM_SIZE(0);

    // 3. setTime HAL_RTC_SetTime error reports HAL_ERROR and does not write backup magic
    st.failGetTime = false;
    st.backupRegs[0U] = 0U;
    st.failSetTime = true;
    st.injectedHalStatus = 3U;

    this->clearHistory();
    ASSERT_EQ(this->invoke_to_setTime(0, 1709164800U, 0U), Stm32::RtcStatus::HAL_ERROR);
    ASSERT_EQ(st.backupRegs[0U], 0U);
    ASSERT_FALSE(this->component.isTimeSynced());
    ASSERT_TLM_HalErrorCount_SIZE(1);
    ASSERT_TLM_HalErrorCount(0, 3U);  // 1 (open) + 1 (timeGetPort) + 1 (setTime)
    ASSERT_EVENTS_SIZE(1);
    ASSERT_EVENTS_RtcHalError_SIZE(1);
    ASSERT_EVENTS_RtcHalError(0, Stm32::RtcHalOp::SET_TIME, 3U);

    // 4. A date failure after setting the time invalidates an already synchronized clock
    st.failSetTime = false;
    ASSERT_EQ(this->invoke_to_setTime(0, 1709164800U, 0U), Stm32::RtcStatus::OK);
    ASSERT_TRUE(this->component.isTimeSynced());
    ASSERT_EQ(st.backupRegs[0U], Stm32RtcDriver::BACKUP_MAGIC);

    st.failBackupWrite = true;
    this->clearHistory();
    ASSERT_EQ(this->invoke_to_setTime(0, 1709254865U, 0U), Stm32::RtcStatus::HAL_ERROR);
    ASSERT_FALSE(this->component.isTimeSynced());
    ASSERT_EQ(st.backupRegs[0U], Stm32RtcDriver::BACKUP_MAGIC);
    ASSERT_EQ(st.calendar.day, 29U);
    ASSERT_EQ(st.calendar.hours, 0U);
    ASSERT_EVENTS_RtcHalError_SIZE(1);
    ASSERT_EVENTS_RtcHalError(0, Stm32::RtcHalOp::BACKUP_REG, Stm32RtcDriver::BACKUP_MAGIC);

    st.failBackupWrite = false;
    ASSERT_EQ(this->invoke_to_setTime(0, 1709164800U, 0U), Stm32::RtcStatus::OK);
    ASSERT_TRUE(this->component.isTimeSynced());
    st.failSetDate = true;
    st.injectedHalStatus = 2U;

    this->clearHistory();
    this->sendCmd_SET_TIME(TEST_INSTANCE_ID, 7U, 1709254865U, 0U);
    ASSERT_CMD_RESPONSE_SIZE(1);
    ASSERT_CMD_RESPONSE(0, Stm32RtcDriverComponentBase::OPCODE_SET_TIME, 7U, Fw::CmdResponse::EXECUTION_ERROR);
    ASSERT_TLM_HalErrorCount_SIZE(1);
    ASSERT_TLM_HalErrorCount(0, 5U);
    ASSERT_FALSE(this->component.isTimeSynced());
    ASSERT_EQ(st.backupRegs[0U], 0U);
    ASSERT_TLM_TimeSynced_SIZE(1);
    ASSERT_TLM_TimeSynced(0, false);
    ASSERT_EQ(st.calendar.year, 2024U);
    ASSERT_EQ(st.calendar.month, 2U);
    ASSERT_EQ(st.calendar.day, 29U);
    ASSERT_EQ(st.calendar.hours, 1U);
    ASSERT_EQ(st.calendar.minutes, 1U);
    ASSERT_EQ(st.calendar.seconds, 5U);
    ASSERT_EVENTS_SIZE(1);
    ASSERT_EVENTS_RtcHalError_SIZE(1);
    ASSERT_EVENTS_RtcHalError(0, Stm32::RtcHalOp::SET_DATE, 2U);

    // 5. A marker that does not persist is reported as an error
    st.failSetDate = false;
    st.failBackupWrite = true;
    this->clearHistory();
    ASSERT_EQ(this->invoke_to_setTime(0, 1709164800U, 0U), Stm32::RtcStatus::HAL_ERROR);
    ASSERT_FALSE(this->component.isTimeSynced());
    ASSERT_EQ(st.backupRegs[0U], 0U);
    ASSERT_TLM_TimeSynced_SIZE(1);
    ASSERT_TLM_TimeSynced(0, false);
    ASSERT_TLM_HalErrorCount_SIZE(1);
    ASSERT_TLM_HalErrorCount(0, 6U);
    ASSERT_EVENTS_RtcHalError_SIZE(1);
    ASSERT_EVENTS_RtcHalError(0, Stm32::RtcHalOp::BACKUP_REG, 0U);
}

}  // namespace Stm32