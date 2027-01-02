// ======================================================================
// \title  Stm32RtcDriverStub.cpp
// \author ivanlara
// \brief  Host-native stub implementing Stm32RtcDriver HAL boundary
// ======================================================================

#include "fprime-stm32/Drv/STM32RtcDriver/Stm32RtcDriver.hpp"

#include "Fw/Types/Assert.hpp"

namespace Stm32 {
namespace Stm32RtcStub {

namespace {
State g_state{};
}  // namespace

void reset() {
    g_state = State{};
}

State& state() {
    return g_state;
}

}  // namespace Stm32RtcStub

void Stm32RtcDriver::hwValidateConfig(U32 backupRegister) {
    FW_ASSERT(backupRegister < Stm32RtcStub::MAX_BACKUP_REGS, static_cast<FwAssertArgType>(backupRegister));
}

bool Stm32RtcDriver::hwGetTime(RtcCalendar& calOut, U32& halStatusOut) {
    const auto& st = Stm32RtcStub::state();
    if (st.failGetTime) {
        halStatusOut = st.injectedHalStatus;
        return false;
    }
    calOut = st.calendar;
    halStatusOut = 0U;
    return true;
}

bool Stm32RtcDriver::hwSetTimeDate(const RtcCalendar& cal, RtcHalOp& failedOpOut, U32& halStatusOut) {
    auto& st = Stm32RtcStub::state();
    if (st.failSetTime) {
        failedOpOut = RtcHalOp::SET_TIME;
        halStatusOut = st.injectedHalStatus;
        return false;
    }
    st.calendar.hours = cal.hours;
    st.calendar.minutes = cal.minutes;
    st.calendar.seconds = cal.seconds;
    // Entering STM32 RTC init mode resets SSR back to SecondFraction (0 us)
    st.calendar.subSeconds = st.calendar.secondFraction;
    if (st.failSetDate) {
        failedOpOut = RtcHalOp::SET_DATE;
        halStatusOut = st.injectedHalStatus;
        return false;
    }
    st.calendar.year = cal.year;
    st.calendar.month = cal.month;
    st.calendar.day = cal.day;
    st.calendar.weekday = cal.weekday;
    halStatusOut = 0U;
    return true;
}

U32 Stm32RtcDriver::hwReadBackupReg(U32 backupRegister) {
    FW_ASSERT(backupRegister < Stm32RtcStub::MAX_BACKUP_REGS, static_cast<FwAssertArgType>(backupRegister));
    return Stm32RtcStub::state().backupRegs[backupRegister];
}

void Stm32RtcDriver::hwWriteBackupReg(U32 backupRegister, U32 value) {
    FW_ASSERT(backupRegister < Stm32RtcStub::MAX_BACKUP_REGS, static_cast<FwAssertArgType>(backupRegister));
    if (!Stm32RtcStub::state().failBackupWrite) {
        Stm32RtcStub::state().backupRegs[backupRegister] = value;
    }
}

}  // namespace Stm32