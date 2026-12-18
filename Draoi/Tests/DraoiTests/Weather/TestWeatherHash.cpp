// A4 Living Weather row 2: the deterministic weather hash.
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/WeatherHash.h>

#include <cstdint>

using Draoi::HexWorld::Weather::WeatherHash64;
using Draoi::HexWorld::Weather::WeatherHashUnit;

// Golden values were computed once by an independent SplitMix64 implementation and pinned: a change here is a save-compatibility break.
TEST(WeatherHash, GoldenValuesArePinned)
{
    EXPECT_EQ(WeatherHash64(0, 0, 0), 0x238275bc38fcbe91ull);
    EXPECT_EQ(WeatherHash64(1, 0, 0), 0xb18a02f46d8d86c3ull);
    EXPECT_EQ(WeatherHash64(0, 1, 0), 0x44e5b98100c67fb0ull);
    EXPECT_EQ(WeatherHash64(0, 0, 1), 0x2f32a78496c67c60ull);
    EXPECT_EQ(WeatherHash64(12345, 364, 2059), 0x9cb7fa232c3dc8e8ull);
    EXPECT_EQ(WeatherHash64(0xFFFFFFFFFFFFFFFFull, 0xFFFFFFFFull, 0xFFFFFFFFull), 0x6929a5a817aa4459ull);
    EXPECT_DOUBLE_EQ(WeatherHashUnit(12345, 364, 2059), 0.6121822677489411);
}

TEST(WeatherHash, SameInputsGiveTheSameOutput)
{
    for (uint64_t i = 0; i < 64; ++i)
    {
        EXPECT_EQ(WeatherHash64(i, i * 7, i * 13), WeatherHash64(i, i * 7, i * 13));
        EXPECT_EQ(WeatherHashUnit(i, i * 7, i * 13), WeatherHashUnit(i, i * 7, i * 13));
    }
}

TEST(WeatherHash, SeedDayAndCellEachChangeTheOutput)
{
    const uint64_t base = WeatherHash64(42, 100, 500);
    EXPECT_NE(base, WeatherHash64(43, 100, 500));
    EXPECT_NE(base, WeatherHash64(42, 101, 500));
    EXPECT_NE(base, WeatherHash64(42, 100, 501));
    EXPECT_NE(WeatherHash64(1, 2, 3), WeatherHash64(3, 2, 1));   // the inputs are not interchangeable
}

TEST(WeatherHash, UnitIsInHalfOpenRange)
{
    for (uint64_t cell = 0; cell < 5000; ++cell)
    {
        const double v = WeatherHashUnit(7, 364, cell);
        EXPECT_GE(v, 0.0);
        EXPECT_LT(v, 1.0);
    }
    EXPECT_LT(WeatherHashUnit(0xFFFFFFFFFFFFFFFFull, 0xFFFFFFFFFFFFFFFFull, 0xFFFFFFFFFFFFFFFFull), 1.0);
}

TEST(WeatherHash, UnitSpreadsAcrossBuckets)
{
    const uint32_t kBuckets = 10;
    const uint32_t kSamples = 20000;
    uint32_t counts[kBuckets] = {};
    for (uint32_t cell = 0; cell < kSamples; ++cell)
        ++counts[static_cast<uint32_t>(WeatherHashUnit(99, 52, cell) * kBuckets)];
    for (uint32_t b = 0; b < kBuckets; ++b)
    {
        EXPECT_GT(counts[b], kSamples / kBuckets / 2u) << "bucket " << b;     // loose bound: no empty or starved bucket
        EXPECT_LT(counts[b], kSamples / kBuckets * 2u) << "bucket " << b;
    }
}
