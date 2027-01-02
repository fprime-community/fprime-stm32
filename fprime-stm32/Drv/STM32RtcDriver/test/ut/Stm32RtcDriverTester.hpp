// ======================================================================
// \title  Stm32RtcDriverTester.hpp
// \author ivanlara
// \brief  hpp file for Stm32RtcDriver component test harness implementation class
// ======================================================================

#ifndef Drv_Stm32RtcDriverTester_HPP
#define Drv_Stm32RtcDriverTester_HPP

#include "fprime-stm32/Drv/STM32RtcDriver/Stm32RtcDriver.hpp"
#include "fprime-stm32/Drv/STM32RtcDriver/Stm32RtcDriverGTestBase.hpp"

namespace Stm32 {

class Stm32RtcDriverTester final : public Stm32RtcDriverGTestBase {
  public:
    // ----------------------------------------------------------------------
    // Constants
    // ----------------------------------------------------------------------

    //! Maximum size of histories storing events, telemetry, and port outputs
    static constexpr FwSizeType MAX_HISTORY_SIZE = 32;

    //! Instance ID supplied to the component instance under test
    static constexpr FwEnumStoreType TEST_INSTANCE_ID = 0;

  public:
    // ----------------------------------------------------------------------
    // Construction and destruction
    // ----------------------------------------------------------------------

    //! Construct object Stm32RtcDriverTester
    Stm32RtcDriverTester();

    //! Destroy object Stm32RtcDriverTester
    ~Stm32RtcDriverTester();

  public:
    // ----------------------------------------------------------------------
    // Tests
    // ----------------------------------------------------------------------

    //! Verify O(1) UTC calendar <-> Unix timestamp conversions and 2000-2099 bounds
    void testCalendarMathRoundTrip();

    //! Verify 64-bit sub-second to microsecond conversion across prescalers and clamping
    void testComputeMicroseconds();

    //! Verify pre-open guards, cold boot (missing VBAT marker), and TB_NONE reporting
    void testOpenColdBootAndUnsyncedTime();

    //! Verify warm boot VBAT recovery from a configurable backup register
    void testOpenWarmBootVbatRecovery();

    //! Verify setTime port updates, VBAT marker write, and >= 500,000 us rounding
    void testSetTimePortAndSubsecondRounding();

    //! Verify SET_TIME command success and validation errors (useconds and year bounds)
    void testSetTimeCommandAndValidation();

    //! Verify EpochOffsetUnixSec (Iridium ERA2), underflow clamp, and runtime parameter update
    void testEpochOffsetIridiumEra2();

    //! Verify HAL error reporting and strictly read-only timeGetPort behavior on HAL failure
    void testHalErrorHandling();

  private:
    // ----------------------------------------------------------------------
    // Helper functions (connectPorts and initComponents autocoded by UT_AUTO_HELPERS)
    // ----------------------------------------------------------------------

    //! Connect ports
    void connectPorts();

    //! Initialize components
    void initComponents();

  private:
    // ----------------------------------------------------------------------
    // Member variables
    // ----------------------------------------------------------------------

    //! The component under test
    Stm32RtcDriver component;
};

}  // namespace Stm32

#endif