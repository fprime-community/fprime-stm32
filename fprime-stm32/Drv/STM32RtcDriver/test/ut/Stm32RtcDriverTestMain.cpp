// ======================================================================
// \title  Stm32RtcDriverTestMain.cpp
// \author ivanlara
// \brief  cpp file for Stm32RtcDriver component test main function
// ======================================================================

#include "Stm32RtcDriverTester.hpp"
#include "gtest/gtest.h"

TEST(Nominal, CalendarMathRoundTrip) {
    Stm32::Stm32RtcDriverTester tester;
    tester.testCalendarMathRoundTrip();
}

TEST(Nominal, ComputeMicroseconds) {
    Stm32::Stm32RtcDriverTester tester;
    tester.testComputeMicroseconds();
}

TEST(Nominal, OpenColdBootAndUnsyncedTime) {
    Stm32::Stm32RtcDriverTester tester;
    tester.testOpenColdBootAndUnsyncedTime();
}

TEST(Nominal, OpenWarmBootVbatRecovery) {
    Stm32::Stm32RtcDriverTester tester;
    tester.testOpenWarmBootVbatRecovery();
}

TEST(Nominal, SetTimePortAndSubsecondRounding) {
    Stm32::Stm32RtcDriverTester tester;
    tester.testSetTimePortAndSubsecondRounding();
}

TEST(Nominal, SetTimeCommandAndValidation) {
    Stm32::Stm32RtcDriverTester tester;
    tester.testSetTimeCommandAndValidation();
}

TEST(Nominal, EpochOffsetIridiumEra2) {
    Stm32::Stm32RtcDriverTester tester;
    tester.testEpochOffsetIridiumEra2();
}

TEST(OffNominal, HalErrorHandling) {
    Stm32::Stm32RtcDriverTester tester;
    tester.testHalErrorHandling();
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}