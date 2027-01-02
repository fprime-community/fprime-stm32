// ======================================================================
// \title  Stm32RtcDriverCommon.cpp
// \author ivanlara
// \brief  Hardware-independent implementation for Stm32RtcDriver
// ======================================================================

#include "fprime-stm32/Drv/STM32RtcDriver/Stm32RtcDriver.hpp"

namespace Stm32 {

constexpr U32 Stm32RtcDriver::BACKUP_MAGIC;
constexpr U64 Stm32RtcDriver::MIN_RTC_UNIX_SEC;
constexpr U64 Stm32RtcDriver::MAX_RTC_UNIX_SEC;

namespace {

constexpr U32 MAX_USECONDS = 999999U;
constexpr U32 HALF_SECOND_USECONDS = 500000U;
constexpr U64 SECONDS_PER_DAY = 86400ULL;
constexpr U64 SECONDS_PER_HOUR = 3600ULL;
constexpr U64 SECONDS_PER_MINUTE = 60ULL;

//! Howard Hinnant's O(1) civil-to-days conversion (days since 1970-01-01)
I64 daysFromCivil(I64 y, U32 m, U32 d) {
    y -= (m <= 2U) ? 1LL : 0LL;
    const I64 era = (y >= 0LL ? y : y - 399LL) / 400LL;
    const U64 yoe = static_cast<U64>(y - era * 400LL);
    const U64 mp = (m > 2U) ? static_cast<U64>(m - 3U) : static_cast<U64>(m + 9U);
    const U64 doy = (153ULL * mp + 2ULL) / 5ULL + static_cast<U64>(d) - 1ULL;
    const U64 doe = yoe * 365ULL + yoe / 4ULL - yoe / 100ULL + doy;
    return era * 146097LL + static_cast<I64>(doe) - 719468LL;
}

//! Howard Hinnant's O(1) days-to-civil conversion (days since 1970-01-01)
void civilFromDays(I64 z, U16& yearOut, U8& monthOut, U8& dayOut) {
    z += 719468LL;
    const I64 era = (z >= 0LL ? z : z - 146096LL) / 146097LL;
    const U64 doe = static_cast<U64>(z - era * 146097LL);
    const U64 yoe = (doe - doe / 1460ULL + doe / 36524ULL - doe / 146096ULL) / 365ULL;
    const I64 y = static_cast<I64>(yoe) + era * 400LL;
    const U64 doy = doe - (365ULL * yoe + yoe / 4ULL - yoe / 100ULL);
    const U64 mp = (5ULL * doy + 2ULL) / 153ULL;
    const U64 d = doy - (153ULL * mp + 2ULL) / 5ULL + 1ULL;
    const U64 m = (mp < 10ULL) ? (mp + 3ULL) : (mp - 9ULL);
    yearOut = static_cast<U16>(y + ((m <= 2ULL) ? 1LL : 0LL));
    monthOut = static_cast<U8>(m);
    dayOut = static_cast<U8>(d);
}

//! ISO weekday (1 = Monday .. 7 = Sunday) from days since 1970-01-01 (Thursday = 4)
U8 isoWeekdayFromDays(I64 daysSince1970) {
    const I64 shifted = (daysSince1970 + 3LL) % 7LL;
    const I64 nonNegative = (shifted < 0LL) ? (shifted + 7LL) : shifted;
    return static_cast<U8>(nonNegative + 1LL);
}

}  // namespace

// ----------------------------------------------------------------------
// Component construction and destruction
// ----------------------------------------------------------------------

Stm32RtcDriver::Stm32RtcDriver(const char* const compName) : Stm32RtcDriverComponentBase(compName) {}

Stm32RtcDriver::~Stm32RtcDriver() {}

// ----------------------------------------------------------------------
// Public initialization API
// ----------------------------------------------------------------------

Fw::Success Stm32RtcDriver::open(TimeBase timeBase, U32 backupRegister) {
    this->hwValidateConfig(backupRegister);

    this->m_syncedTimeBase = timeBase;
    this->m_backupRegister = backupRegister;
    this->m_isOpen = true;

    const U32 marker = this->hwReadBackupReg(this->m_backupRegister);
    if (marker != BACKUP_MAGIC) {
        this->m_timeSynced = false;
        this->tlmWrite_TimeSynced(false);
        this->log_WARNING_HI_RtcBackupLost();
        return Fw::Success::SUCCESS;
    }

    RtcCalendar cal{};
    U32 halStatus = 0U;
    if (!this->hwGetTime(cal, halStatus)) {
        this->m_timeSynced = false;
        this->m_halErrorCount++;
        this->tlmWrite_TimeSynced(false);
        this->tlmWrite_HalErrorCount(this->m_halErrorCount);
        this->log_WARNING_HI_RtcHalError(RtcHalOp::GET_TIME, halStatus);
        return Fw::Success::FAILURE;
    }

    this->m_timeSynced = true;
    this->tlmWrite_TimeSynced(true);
    this->log_ACTIVITY_LO_RtcRecoveredFromBackup(
        cal.year, cal.month, cal.day, cal.hours, cal.minutes, cal.seconds);
    return Fw::Success::SUCCESS;
}

bool Stm32RtcDriver::isTimeSynced() const {
    return this->m_timeSynced;
}

// ----------------------------------------------------------------------
// Pure calendar/math utilities
// ----------------------------------------------------------------------

U64 Stm32RtcDriver::calendarToUnixSeconds(const RtcCalendar& cal) {
    const I64 days = daysFromCivil(static_cast<I64>(cal.year), cal.month, cal.day);
    if (days < 0LL) {
        return 0ULL;
    }
    return static_cast<U64>(days) * SECONDS_PER_DAY +
           static_cast<U64>(cal.hours) * SECONDS_PER_HOUR +
           static_cast<U64>(cal.minutes) * SECONDS_PER_MINUTE +
           static_cast<U64>(cal.seconds);
}

bool Stm32RtcDriver::unixSecondsToCalendar(U64 unixSeconds, RtcCalendar& calOut) {
    if ((unixSeconds < MIN_RTC_UNIX_SEC) || (unixSeconds > MAX_RTC_UNIX_SEC)) {
        return false;
    }

    const I64 days = static_cast<I64>(unixSeconds / SECONDS_PER_DAY);
    U64 rem = unixSeconds % SECONDS_PER_DAY;

    civilFromDays(days, calOut.year, calOut.month, calOut.day);
    calOut.weekday = isoWeekdayFromDays(days);
    calOut.hours = static_cast<U8>(rem / SECONDS_PER_HOUR);
    rem %= SECONDS_PER_HOUR;
    calOut.minutes = static_cast<U8>(rem / SECONDS_PER_MINUTE);
    calOut.seconds = static_cast<U8>(rem % SECONDS_PER_MINUTE);
    calOut.subSeconds = 0U;
    calOut.secondFraction = 0U;
    return true;
}

U32 Stm32RtcDriver::computeMicroseconds(U32 subSeconds, U32 secondFraction) {
    if (subSeconds > secondFraction) {
        return 0U;
    }
    const U64 numerator = static_cast<U64>(secondFraction - subSeconds) * 1000000ULL;
    const U64 denominator = static_cast<U64>(secondFraction) + 1ULL;
    return static_cast<U32>(numerator / denominator);
}

// ----------------------------------------------------------------------
// Handler implementations for typed input ports
// ----------------------------------------------------------------------

Stm32::RtcStatus Stm32RtcDriver::setTime_handler(FwIndexType portNum, U32 seconds, U32 useconds) {
    (void)portNum;
    return this->applyTimeUpdate(seconds, useconds);
}

void Stm32RtcDriver::timeGetPort_handler(FwIndexType portNum, Fw::Time& time) {
    (void)portNum;

    if (!this->m_isOpen) {
        time.set(TimeBase::TB_NONE, 0U, 0U, 0U);
        return;
    }

    RtcCalendar cal{};
    U32 halStatus = 0U;
    if (!this->hwGetTime(cal, halStatus)) {
        // No events or telemetry here: timeCaller may be wired back to this port. Only the error counter changes.
        this->m_halErrorCount++;
        time.set(TimeBase::TB_NONE, 0U, 0U, 0U);
        return;
    }

    const U64 utcUnixSec = Stm32RtcDriver::calendarToUnixSeconds(cal);
    const U64 epochOffset = static_cast<U64>(this->getEpochOffsetUnixSec());
    const U32 epochSec = (utcUnixSec >= epochOffset)
                             ? static_cast<U32>(utcUnixSec - epochOffset)
                             : 0U;
    const U32 useconds = Stm32RtcDriver::computeMicroseconds(cal.subSeconds, cal.secondFraction);
    const TimeBase activeBase = this->m_timeSynced ? this->m_syncedTimeBase : TimeBase(TimeBase::TB_NONE);
    time.set(activeBase, 0U, epochSec, useconds);
}

// ----------------------------------------------------------------------
// Handler implementations for commands
// ----------------------------------------------------------------------

void Stm32RtcDriver::SET_TIME_cmdHandler(FwOpcodeType opCode, U32 cmdSeq, U32 seconds, U32 useconds) {
    const Stm32::RtcStatus status = this->applyTimeUpdate(seconds, useconds);

    Fw::CmdResponse response = Fw::CmdResponse::OK;
    if (status == Stm32::RtcStatus::INVALID_TIME) {
        response = Fw::CmdResponse::VALIDATION_ERROR;
    } else if (status != Stm32::RtcStatus::OK) {
        if (status == Stm32::RtcStatus::NOT_INITIALIZED) {
            this->log_WARNING_HI_RtcNotInitialized(seconds, useconds);
        }
        response = Fw::CmdResponse::EXECUTION_ERROR;
    }

    this->cmdResponse_out(opCode, cmdSeq, response);
}

// ----------------------------------------------------------------------
// Internal helpers
// ----------------------------------------------------------------------

Stm32::RtcStatus Stm32RtcDriver::applyTimeUpdate(U32 seconds, U32 useconds) {
    if (!this->m_isOpen) {
        return Stm32::RtcStatus::NOT_INITIALIZED;
    }

    if (useconds > MAX_USECONDS) {
        this->log_WARNING_HI_RtcInvalidTime(seconds, useconds);
        return Stm32::RtcStatus::INVALID_TIME;
    }

    const U64 epochOffset = static_cast<U64>(this->getEpochOffsetUnixSec());
    const U64 roundedAdd = (useconds >= HALF_SECOND_USECONDS) ? 1ULL : 0ULL;
    const U64 utcUnixSec = epochOffset + static_cast<U64>(seconds) + roundedAdd;

    RtcCalendar cal{};
    if (!Stm32RtcDriver::unixSecondsToCalendar(utcUnixSec, cal)) {
        this->log_WARNING_HI_RtcInvalidTime(seconds, useconds);
        return Stm32::RtcStatus::INVALID_TIME;
    }

    if (!this->updateBackupMarker(0U)) {
        return Stm32::RtcStatus::HAL_ERROR;
    }

    RtcHalOp failedOp = RtcHalOp::SET_TIME;
    U32 halStatus = 0U;
    if (!this->hwSetTimeDate(cal, failedOp, halStatus)) {
        this->m_halErrorCount++;
        this->tlmWrite_HalErrorCount(this->m_halErrorCount);
        this->m_timeSynced = false;
        this->tlmWrite_TimeSynced(false);
        this->log_WARNING_HI_RtcHalError(failedOp, halStatus);
        return Stm32::RtcStatus::HAL_ERROR;
    }

    if (!this->updateBackupMarker(BACKUP_MAGIC)) {
        return Stm32::RtcStatus::HAL_ERROR;
    }
    this->m_timeSynced = true;

    this->tlmWrite_TimeSynced(true);
    this->tlmWrite_LastSyncSeconds(static_cast<U32>(utcUnixSec - epochOffset));
    this->log_ACTIVITY_LO_RtcTimeSet(seconds, useconds);
    return Stm32::RtcStatus::OK;
}

bool Stm32RtcDriver::updateBackupMarker(U32 value) {
    this->hwWriteBackupReg(this->m_backupRegister, value);
    const U32 marker = this->hwReadBackupReg(this->m_backupRegister);
    if (marker != value) {
        this->m_timeSynced = false;
        this->m_halErrorCount++;
        this->tlmWrite_TimeSynced(false);
        this->tlmWrite_HalErrorCount(this->m_halErrorCount);
        this->log_WARNING_HI_RtcHalError(RtcHalOp::BACKUP_REG, marker);
        return false;
    }
    return true;
}

U32 Stm32RtcDriver::getEpochOffsetUnixSec() {
    Fw::ParamValid valid = Fw::ParamValid::INVALID;
    const U32 offset = this->paramGet_EpochOffsetUnixSec(valid);
    if ((valid == Fw::ParamValid::VALID) || (valid == Fw::ParamValid::DEFAULT)) {
        return offset;
    }
    return 0U;
}

}  // namespace Stm32