// ======================================================================
// \title  Stm32RtcDriverTestMain.cpp
// \author ivanlara
// \brief  cpp file for Stm32RtcDriver component test main function
// ======================================================================

#include "Stm32RtcDriverTester.hpp"
#include "gtest/gtest.h"

TEST(Nominal, CalendarMathRoundTrip) {
    Drv::Stm32RtcDriverTester tester;
    tester.testCalendarMathRoundTrip();
}

TEST(Nominal, ComputeMicroseconds) {
    Drv::Stm32RtcDriverTester tester;
    tester.testComputeMicroseconds();
}

TEST(Nominal, OpenColdBootAndUnsyncedTime) {
    Drv::Stm32RtcDriverTester tester;
    tester.testOpenColdBootAndUnsyncedTime();
}

TEST(Nominal, OpenWarmBootVbatRecovery) {
    Drv::Stm32RtcDriverTester tester;
    tester.testOpenWarmBootVbatRecovery();
}

TEST(Nominal, SetTimePortAndSubsecondRounding) {
    Drv::Stm32RtcDriverTester tester;
    tester.testSetTimePortAndSubsecondRounding();
}

TEST(Nominal, SetTimeCommandAndValidation) {
    Drv::Stm32RtcDriverTester tester;
    tester.testSetTimeCommandAndValidation();
}

TEST(Nominal, EpochOffsetIridiumEra2) {
    Drv::Stm32RtcDriverTester tester;
    tester.testEpochOffsetIridiumEra2();
}

TEST(OffNominal, HalErrorHandling) {
    Drv::Stm32RtcDriverTester tester;
    tester.testHalErrorHandling();
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}