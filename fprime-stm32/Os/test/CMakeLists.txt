add_custom_target("${FPRIME_CURRENT_MODULE}")

foreach(FAMILY IN ITEMS Stm32H7 Stm32F4)
    register_fprime_ut(
        ${FAMILY}RawTimeTest
        SOURCES
            "${CMAKE_CURRENT_LIST_DIR}/RawTimeTest.cpp"
            "${CMAKE_CURRENT_LIST_DIR}/../${FAMILY}/RawTime.cpp"
        DEPENDS Os Fw_Time Fw_Types
    )
    if (TARGET ${FAMILY}RawTimeTest)
        string(TOLOWER "${FAMILY}" FAMILY_LOWER)
        target_include_directories(${FAMILY}RawTimeTest PRIVATE
            "${CMAKE_CURRENT_LIST_DIR}/../../Templates/${FAMILY_LOWER}/Hardware/config/include")
        target_compile_definitions(${FAMILY}RawTimeTest PRIVATE "TEST_${FAMILY}")
    endif()
endforeach()
