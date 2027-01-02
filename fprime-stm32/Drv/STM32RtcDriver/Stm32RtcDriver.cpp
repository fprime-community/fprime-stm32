// ======================================================================
// \title  Stm32RtcDriver.cpp
// \author ivanlara
// \brief  STM32 HAL boundary for Stm32RtcDriver (family-portable via rtc.h)
// ======================================================================

#include "fprime-stm32/Drv/STM32RtcDriver/Stm32RtcDriver.hpp"

#include "Fw/Types/Assert.hpp"
#include "rtc.h"

namespace Stm32 {

namespace {

RTC_HandleTypeDef* toHalHandle() {
#if RTC_INSTANCE
    return &hrtc;
#else
    return nullptr;
#endif
}

}  // namespace

void Stm32RtcDriver::hwValidateConfig(U32 backupRegister) {
    RTC_HandleTypeDef* const halHandle = toHalHandle();
    FW_ASSERT(halHandle != nullptr);
    FW_ASSERT(halHandle->Instance != nullptr);
    FW_ASSERT(backupRegister < RTC_BKP_NUMBER, static_cast<FwAssertArgType>(backupRegister));
}

bool Stm32RtcDriver::hwGetTime(RtcCalendar& calOut, U32& halStatusOut) {
    RTC_HandleTypeDef* const halHandle = toHalHandle();
    FW_ASSERT(halHandle != nullptr);

    RTC_TimeTypeDef sTime{};
    RTC_DateTypeDef sDate{};

    const HAL_StatusTypeDef timeStatus = HAL_RTC_GetTime(halHandle, &sTime, RTC_FORMAT_BIN);
    // STM32 requires calling HAL_RTC_GetDate immediately after HAL_RTC_GetTime to unlock shadow registers
    const HAL_StatusTypeDef dateStatus = HAL_RTC_GetDate(halHandle, &sDate, RTC_FORMAT_BIN);

    if (timeStatus != HAL_OK) {
        halStatusOut = static_cast<U32>(timeStatus);
        return false;
    }
    if (dateStatus != HAL_OK) {
        halStatusOut = static_cast<U32>(dateStatus);
        return false;
    }

    calOut.year = static_cast<U16>(2000U + sDate.Year);
    calOut.month = sDate.Month;
    calOut.day = sDate.Date;
    calOut.weekday = sDate.WeekDay;
    calOut.hours = sTime.Hours;
    calOut.minutes = sTime.Minutes;
    calOut.seconds = sTime.Seconds;
    calOut.subSeconds = sTime.SubSeconds;
    calOut.secondFraction = sTime.SecondFraction;
    halStatusOut = static_cast<U32>(HAL_OK);
    return true;
}

bool Stm32RtcDriver::hwSetTimeDate(const RtcCalendar& cal, RtcHalOp& failedOpOut, U32& halStatusOut) {
    RTC_HandleTypeDef* const halHandle = toHalHandle();
    FW_ASSERT(halHandle != nullptr);

    RTC_TimeTypeDef sTime{};
    sTime.Hours = cal.hours;
    sTime.Minutes = cal.minutes;
    sTime.Seconds = cal.seconds;
    sTime.SubSeconds = 0U;
    sTime.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
    sTime.StoreOperation = RTC_STOREOPERATION_RESET;

    const HAL_StatusTypeDef timeStatus = HAL_RTC_SetTime(halHandle, &sTime, RTC_FORMAT_BIN);
    if (timeStatus != HAL_OK) {
        failedOpOut = RtcHalOp::SET_TIME;
        halStatusOut = static_cast<U32>(timeStatus);
        return false;
    }

    RTC_DateTypeDef sDate{};
    sDate.Year = static_cast<U8>(cal.year - 2000U);
    sDate.Month = cal.month;
    sDate.Date = cal.day;
    sDate.WeekDay = cal.weekday;

    const HAL_StatusTypeDef dateStatus = HAL_RTC_SetDate(halHandle, &sDate, RTC_FORMAT_BIN);
    if (dateStatus != HAL_OK) {
        failedOpOut = RtcHalOp::SET_DATE;
        halStatusOut = static_cast<U32>(dateStatus);
        return false;
    }

    halStatusOut = static_cast<U32>(HAL_OK);
    return true;
}

U32 Stm32RtcDriver::hwReadBackupReg(U32 backupRegister) {
    RTC_HandleTypeDef* const halHandle = toHalHandle();
    FW_ASSERT(halHandle != nullptr);
    FW_ASSERT(backupRegister < RTC_BKP_NUMBER, static_cast<FwAssertArgType>(backupRegister));
    return HAL_RTCEx_BKUPRead(halHandle, backupRegister);
}

void Stm32RtcDriver::hwWriteBackupReg(U32 backupRegister, U32 value) {
    RTC_HandleTypeDef* const halHandle = toHalHandle();
    FW_ASSERT(halHandle != nullptr);
    FW_ASSERT(backupRegister < RTC_BKP_NUMBER, static_cast<FwAssertArgType>(backupRegister));
    HAL_RTCEx_BKUPWrite(halHandle, backupRegister, value);
}

}  // namespace Stm32