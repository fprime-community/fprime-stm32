
####
# STM32H7 bare-metal OSAL implementations. OSAL backends are family-specific
# and mutually exclusive, so this subdirectory is only ever relevant on the
# stm32h7 platform.
####
restrict_platforms(stm32h7)

register_os_implementation(Task Stm32H7 FprimeStm32 fprime-baremetal_Os_TaskRunner)
register_fprime_module(
    Os_Mutex_Stm32H7_Implementation
    SOURCES "${CMAKE_CURRENT_LIST_DIR}/Mutex.cpp" "${FPRIME_FRAMEWORK_PATH}/Os/Stub/ConditionVariable.cpp"
    HEADERS "${CMAKE_CURRENT_LIST_DIR}/Mutex.hpp"
    DEPENDS Fw_Time Fw_Types Os_Mutex FprimeStm32
)
register_fprime_implementation(
    Os_Mutex_Stm32H7
    IMPLEMENTS Os_Mutex
    INTERFACE
    CONFIGURATION_HEADERS
        "${CMAKE_CURRENT_LIST_DIR}/selection/MutexSelection.hpp"
        "${FPRIME_FRAMEWORK_PATH}/Os/Stub/selection/ConditionVariableSelection.hpp"
)
target_link_libraries(Os_Mutex_Stm32H7 INTERFACE Os_Mutex_Stm32H7_Implementation)
append_list_property(Os_Mutex_Stm32H7_Implementation TARGET Os_Mutex_Stm32H7 PROPERTY FPRIME_DEPENDENCIES)
register_os_implementation(RawTime Stm32H7 FprimeStm32)
register_os_implementation(Queue Stm32H7 FprimeStm32)
