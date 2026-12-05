#include <gtest/gtest.h>
#include <Os/RawTime.hpp>
#include <cstdint>
#include <limits>
#ifdef TEST_Stm32H7
#include <fprime-stm32/Os/Stm32H7/RawTime.hpp>
#else
#include <fprime-stm32/Os/Stm32F4/RawTime.hpp>
#endif

namespace {
std::uint64_t clockMicroseconds = 0;
using RawTime = Os::RawTimeCommon<Os::Stm32::RawTime::Stm32RawTime>;
}  // namespace

extern "C" std::uint64_t Stm32_GetSystemMicroseconds() {
    return clockMicroseconds;
}

TEST(Stm32RawTime, CopiesAndCalculatesIntervals) {
    RawTime earlier(Os::RAWTIME_DEFAULT);
    clockMicroseconds = 750000;
    ASSERT_EQ(earlier.now(), RawTime::OP_OK);
    RawTime later = earlier;
    clockMicroseconds = 2250001;
    ASSERT_EQ(later.now(), RawTime::OP_OK);

    Fw::TimeInterval interval;
    ASSERT_EQ(later.getTimeInterval(earlier, interval), RawTime::OP_OK);
    EXPECT_EQ(interval.getSeconds(), 1U);
    EXPECT_EQ(interval.getUSeconds(), 500001U);

    U32 microseconds = 0;
    ASSERT_EQ(later.getDiffUsec(earlier, microseconds), RawTime::OP_OK);
    EXPECT_EQ(microseconds, 1500001U);
}

TEST(Stm32RawTime, DifferenceReportsOverflow) {
    RawTime earlier;
    clockMicroseconds = 0;
    ASSERT_EQ(earlier.now(), RawTime::OP_OK);
    RawTime later;
    clockMicroseconds = 4294967296ULL;
    ASSERT_EQ(later.now(), RawTime::OP_OK);

    U32 microseconds = 0;
    ASSERT_EQ(later.getDiffUsec(earlier, microseconds), RawTime::OP_OVERFLOW);
    EXPECT_EQ(microseconds, std::numeric_limits<U32>::max());
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
