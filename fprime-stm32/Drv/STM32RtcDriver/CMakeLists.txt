####
# F Prime CMakeLists.txt:
####
if (FPRIME_PLATFORM MATCHES "^stm32" AND NOT STM32_FORCE_STUBBED_DRIVERS)
    set(STM32_RTC_DRIVER_IMPL_SOURCE "${CMAKE_CURRENT_LIST_DIR}/Stm32RtcDriver.cpp")
    set(STM32_RTC_DRIVER_IMPL_DEPENDS FprimeStm32 FprimeStm32Config)
else()
    set(STM32_RTC_DRIVER_IMPL_SOURCE "${CMAKE_CURRENT_LIST_DIR}/Stm32RtcDriverStub.cpp")
    set(STM32_RTC_DRIVER_IMPL_DEPENDS FprimeStm32Config)
endif()

register_fprime_module(
  AUTOCODER_INPUTS
    "${CMAKE_CURRENT_LIST_DIR}/Stm32RtcDriver.fpp"
  SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/Stm32RtcDriverCommon.cpp"
    "${STM32_RTC_DRIVER_IMPL_SOURCE}"
  HEADERS
    "${CMAKE_CURRENT_LIST_DIR}/Stm32RtcDriver.hpp"
  DEPENDS
    ${STM32_RTC_DRIVER_IMPL_DEPENDS}
)

register_fprime_ut(
    AUTOCODER_INPUTS
        "${CMAKE_CURRENT_LIST_DIR}/Stm32RtcDriver.fpp"
    SOURCES
        "${CMAKE_CURRENT_LIST_DIR}/Stm32RtcDriverCommon.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/Stm32RtcDriverStub.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/test/ut/Stm32RtcDriverTestMain.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/test/ut/Stm32RtcDriverTester.cpp"
    DEPENDS
        STest # For rules-based testing
    UT_AUTO_HELPERS
)