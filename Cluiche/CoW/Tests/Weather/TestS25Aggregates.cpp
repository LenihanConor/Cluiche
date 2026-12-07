// Weather testbed Aggregates tests (Feature 2, AC 3).
#include <gtest/gtest.h>

#include <Shared/Weather/WeatherTestbed/WeatherTestbedAggregates.h>

#include <DraoiHexWorldSimRunner/Testing/ScriptedTrace.h>
#include <DraoiHexWorldWeather/SmoothedWeather.h>

#include <cmath>
#include <cstring>

using namespace CoW::WeatherTestbed;
namespace SR = Draoi::HexWorld::SimRunner;
using SR::Testing::ScriptedTrace;

namespace
{
const SR::LayerId kA("test.a");

// Awkward values so float-accumulation and double-accumulation differ.
float ValueOf(uint32_t c) { return 0.1f * static_cast<float>(c % 7) + 1.0e-3f * static_cast<float>(c) + 1.0f / 3.0f; }

ScriptedTrace MakeTrace(uint32_t cells)
{
    ScriptedTrace t(cells, 2);
    for (uint32_t c = 0; c < cells; ++c)
    {
        char nm[16];
        snprintf(nm, sizeof(nm), "c%u", c);
        t.DefineCells(nm, {c});
        t.Set(kA, nm, 1, ValueOf(c));
    }
    return t;
}

bool SameBits(double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; }
}  // namespace

TEST(WeatherAggregates, ThresholdMatchesDraooiConstant)
{
    EXPECT_EQ(kSnowCoverPercentThreshold, 0.1f);
    EXPECT_EQ(kSnowCoverPercentThreshold, Draoi::HexWorld::Weather::kSnowCoverThreshold);
}

TEST(WeatherAggregates, MeanGlobalMatchesReferenceLoopBitForBit)
{
    ScriptedTrace t = MakeTrace(257);
    double ref = 0.0;
    for (uint32_t c = 0; c < 257; ++c) ref += static_cast<double>(ValueOf(c));
    ref /= 257.0;
    EXPECT_TRUE(SameBits(MeanGlobal(t, kA, 1), ref));
    EXPECT_EQ(MeanGlobal(t, kA, 1), ref);
}

TEST(WeatherAggregates, MeanGlobalIsRepeatable)
{
    ScriptedTrace t = MakeTrace(100);
    EXPECT_TRUE(SameBits(MeanGlobal(t, kA, 1), MeanGlobal(t, kA, 1)));
}

TEST(WeatherAggregates, MeanGlobalOfEmptyWorldIsZeroNotNaN)
{
    ScriptedTrace t(0, 1);
    const double m = MeanGlobal(t, kA, 1);
    EXPECT_FALSE(std::isnan(m));
    EXPECT_EQ(m, 0.0);
}

TEST(WeatherAggregates, MeanOverCellsMatchesReferenceAndUsesOnlyListedCells)
{
    ScriptedTrace t = MakeTrace(50);
    Dia::Core::Containers::DynamicArray<uint32_t> cells;
    cells.Reserve(50);
    double ref = 0.0;
    uint32_t k = 0;
    for (uint32_t c = 3; c < 50; c += 4)
    {
        cells.Add(c);
        ref += static_cast<double>(ValueOf(c));
        ++k;
    }
    ref /= static_cast<double>(k);
    EXPECT_TRUE(SameBits(MeanOverCells(t, kA, 1, cells), ref));
}

TEST(WeatherAggregates, MeanOverCellsEmptyListIsZeroNotNaN)
{
    ScriptedTrace t = MakeTrace(5);
    Dia::Core::Containers::DynamicArray<uint32_t> none;
    const double m = MeanOverCells(t, kA, 1, none);
    EXPECT_FALSE(std::isnan(m));
    EXPECT_EQ(m, 0.0);
}

TEST(WeatherAggregates, MeanOverCellsSkipsOutOfRangeIndices)
{
    ScriptedTrace t = MakeTrace(5);
    Dia::Core::Containers::DynamicArray<uint32_t> cells;
    cells.Reserve(2);
    cells.Add(1u);
    cells.Add(99u);
    EXPECT_EQ(MeanOverCells(t, kA, 1, cells), static_cast<double>(ValueOf(1)));
}

TEST(WeatherAggregates, MeanPerRegionMatchesReferenceAndReportsEmptyRegion)
{
    ScriptedTrace t = MakeTrace(30);
    // Regions 0, 1 and 3 populated; region 2 is empty.
    for (uint32_t c = 0; c < 30; ++c) t.SetRegion(c, (c % 3 == 2) ? 3u : (c % 3));
    RegionMeans out;
    MeanPerRegion(t, kA, 1, out);
    ASSERT_EQ(out.mean.Size(), 4u);
    ASSERT_EQ(out.count.Size(), 4u);
    for (uint32_t r : {0u, 1u, 3u})
    {
        double ref = 0.0;
        uint32_t k = 0;
        for (uint32_t c = 0; c < 30; ++c)
        {
            const uint32_t reg = (c % 3 == 2) ? 3u : (c % 3);
            if (reg != r) continue;
            ref += static_cast<double>(ValueOf(c));
            ++k;
        }
        ref /= static_cast<double>(k);
        EXPECT_EQ(out.count[r], k);
        EXPECT_TRUE(SameBits(out.mean[r], ref)) << "region " << r;
    }
    EXPECT_EQ(out.count[2], 0u);
    EXPECT_TRUE(std::isnan(out.mean[2]));
}

TEST(WeatherAggregates, MeanPerRegionSingleRegionEqualsGlobal)
{
    ScriptedTrace t = MakeTrace(40);
    RegionMeans out;
    MeanPerRegion(t, kA, 1, out);
    ASSERT_EQ(out.mean.Size(), 1u);
    EXPECT_EQ(out.count[0], 40u);
    EXPECT_TRUE(SameBits(out.mean[0], MeanGlobal(t, kA, 1)));
}

TEST(WeatherAggregates, SnowCoverageBoundaryIsStrict)
{
    ScriptedTrace t(4, 1);
    t.DefineCells("exact", {0}).DefineCells("above", {1}).DefineCells("below", {2}).DefineCells("high", {3});
    t.Set(kA, "exact", 1, 0.1f);
    t.Set(kA, "above", 1, std::nextafter(0.1f, 1.0f));
    t.Set(kA, "below", 1, std::nextafter(0.1f, 0.0f));
    t.Set(kA, "high", 1, 5.0f);
    // Cells 1 and 3 are snow; 0 (exactly 0.1f) and 2 are not.
    EXPECT_EQ(SnowCoveragePercent(t, kA, 1), 50.0);
}

TEST(WeatherAggregates, SnowCoverageExactlyThresholdIsNotSnow)
{
    ScriptedTrace t(3, 1);
    t.DefineCellRange("all", 0, 3);
    t.Set(kA, "all", 1, 0.1f);
    EXPECT_EQ(SnowCoveragePercent(t, kA, 1), 0.0);
}

TEST(WeatherAggregates, SnowCoverageDenominatorIsAllCells)
{
    ScriptedTrace t(8, 1);
    t.DefineCells("s", {0, 1});
    t.Set(kA, "s", 1, 1.0f);
    EXPECT_EQ(SnowCoveragePercent(t, kA, 1), 25.0);
    t.DefineCellRange("everything", 0, 8);
    t.Set(kA, "everything", 1, 1.0f);
    EXPECT_EQ(SnowCoveragePercent(t, kA, 1), 100.0);
}

TEST(WeatherAggregates, SnowCoverageOfEmptyWorldIsZeroNotNaN)
{
    ScriptedTrace t(0, 1);
    const double p = SnowCoveragePercent(t, kA, 1);
    EXPECT_FALSE(std::isnan(p));
    EXPECT_EQ(p, 0.0);
}
