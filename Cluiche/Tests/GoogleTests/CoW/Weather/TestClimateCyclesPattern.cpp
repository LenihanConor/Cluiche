// A4 Climate Cycles, per-cell pattern weights and Initialise failure (climate-cycles.md AC 12).
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <DraoiHexWorldWeather/ClimateCycles.h>
#include <DraoiHexWorldWeather/Testing/ClimateTestCycles.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>

#include <cstring>
#include <string>

namespace
{
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;
    using Dia::Core::Containers::DynamicArray;
    using Dia::Core::StringCRC;

    // 4 x 3 terrain, latitude ramp: rows 0 / 1 / 2 have latitude 0 / 0.5 / 1.
    WeatherTerrain Terrain()
    {
        WT::HexTerrainOptions o;
        o.latitudeRamp = true;
        return WT::MakeHexTerrain(4, 3, o);
    }

    // Region id = column (0..3).
    void RegionsByColumn(DynamicArray<uint16_t>& r, uint32_t n, uint32_t width)
    {
        r.Reserve(n);
        for (uint32_t i = 0; i < n; ++i) { r.Add(static_cast<uint16_t>(i % width)); }
    }

    ClimateCycleSet SetOf(const ClimateCycleDef& a)
    {
        ClimateCycleSet s;
        s.cycles.Add(a);
        return s;
    }

    // Day 0: every SINE wave is 1, so tempOffset = amp * weight.
    ClimateOffsets EvalDay0(const ClimateCycles& c)
    {
        ClimateOffsets o;
        o.Resize(c.GetCellCount());
        c.Evaluate(0, o);
        return o;
    }
}

TEST(ClimateCyclesPattern, Ac12GlobalWeightIsOneEverywhereAndStoresNoPerCellArray)
{
    ClimateCycles c;
    ASSERT_TRUE(c.Initialise(SetOf(WT::MakeSineCycle("g", 100, 0.2f)), Terrain(), ClimateStartSpec(), 1));
    EXPECT_EQ(c.CellWeights(0), nullptr);
    const ClimateOffsets o = EvalDay0(c);
    for (uint32_t i = 0; i < o.tempOffset.Size(); ++i) { EXPECT_FLOAT_EQ(o.tempOffset[i], 0.2f); }
}

TEST(ClimateCyclesPattern, Ac12LatitudeWeightIsLinearBetweenEquatorAndPole)
{
    const WeatherTerrain t = Terrain();
    ClimateCycles c;
    ASSERT_TRUE(c.Initialise(SetOf(WT::MakeLatitudeCycle("lat", 100, 0.2f, 0.6f, 1.0f)), t, ClimateStartSpec(), 1));
    const float* w = c.CellWeights(0);
    ASSERT_NE(w, nullptr);
    for (uint32_t i = 0; i < t.latitude.Size(); ++i)
    {
        EXPECT_FLOAT_EQ(w[i], 0.6f + (1.0f - 0.6f) * t.latitude[i]);
    }
    EXPECT_FLOAT_EQ(w[0], 0.6f);    // latitude 0
    EXPECT_FLOAT_EQ(w[4], 0.8f);    // latitude 0.5
    EXPECT_FLOAT_EQ(w[8], 1.0f);    // latitude 1
}

TEST(ClimateCyclesPattern, Ac12LatitudeWeightScalesTheOffsetPerCell)
{
    ClimateCycles c;
    ASSERT_TRUE(c.Initialise(SetOf(WT::MakeLatitudeCycle("lat", 100, 0.2f, 0.5f, 1.0f)), Terrain(), ClimateStartSpec(), 1));
    const ClimateOffsets o = EvalDay0(c);
    EXPECT_NEAR(o.tempOffset[0], 0.1f, 1e-6);
    EXPECT_NEAR(o.tempOffset[4], 0.15f, 1e-6);
    EXPECT_NEAR(o.tempOffset[8], 0.2f, 1e-6);
}

TEST(ClimateCyclesPattern, Ac12RegionsWeightIsAInListedRegionsAndZeroElsewhere)
{
    const WeatherTerrain t = Terrain();
    DynamicArray<uint16_t> regions; RegionsByColumn(regions, 12, 4);
    ClimateCycles c;
    ASSERT_TRUE(c.Initialise(SetOf(WT::MakeRegionsCycle("reg", 100, 0.2f, 0.75f, { 1, 3 })), t, ClimateStartSpec(), 1, &regions));
    const float* w = c.CellWeights(0);
    ASSERT_NE(w, nullptr);
    for (uint32_t i = 0; i < 12; ++i)
    {
        const uint32_t col = i % 4;
        EXPECT_FLOAT_EQ(w[i], (col == 1 || col == 3) ? 0.75f : 0.0f) << "cell " << i;
    }
}

TEST(ClimateCyclesPattern, Ac12RegionIdAbsentFromRegionOfCellReturnsFalseAndNamesTheId)
{
    const WeatherTerrain t = Terrain();
    DynamicArray<uint16_t> regions; RegionsByColumn(regions, 12, 4);   // ids 0..3
    ClimateCycles c;
    const uint32_t warningsBefore = c.GetWarningCount();
    EXPECT_FALSE(c.Initialise(SetOf(WT::MakeRegionsCycle("reg", 100, 0.2f, 1.0f, { 1, 77 })), t, ClimateStartSpec(), 1, &regions));
    EXPECT_NE(std::string(c.GetLastError()).find("77"), std::string::npos) << c.GetLastError();
    EXPECT_GT(c.GetWarningCount(), warningsBefore);
}

TEST(ClimateCyclesPattern, Ac12RegionsCycleWithNoRegionOfCellReturnsFalse)
{
    ClimateCycles c;
    EXPECT_FALSE(c.Initialise(SetOf(WT::MakeRegionsCycle("reg", 100, 0.2f, 1.0f, { 1 })), Terrain(), ClimateStartSpec(), 1, nullptr));
    EXPECT_EQ(c.GetCycleCount(), 0u);
}

TEST(ClimateCyclesPattern, Ac12FailedInitialiseChangesNothingAndKeepsPreviousState)
{
    const WeatherTerrain t = Terrain();
    DynamicArray<uint16_t> regions; RegionsByColumn(regions, 12, 4);
    ClimateCycles c;
    ASSERT_TRUE(c.Initialise(SetOf(WT::MakeLatitudeCycle("lat", 100, 0.2f, 0.5f, 1.0f)), t, ClimateStartSpec(), 1));
    const ClimateOffsets before = EvalDay0(c);

    ClimateCycleSet bad;
    bad.cycles.Add(WT::MakeSineCycle("other", 50, 0.3f));
    bad.cycles.Add(WT::MakeRegionsCycle("reg", 100, 0.2f, 1.0f, { 99 }));
    EXPECT_FALSE(c.Initialise(bad, t, ClimateStartSpec(), 1, &regions));

    ASSERT_EQ(c.GetCycleCount(), 1u);
    EXPECT_TRUE(c.GetPhaseState(0).id == StringCRC("lat"));
    EXPECT_NE(c.CellWeights(0), nullptr);
    const ClimateOffsets after = EvalDay0(c);
    ASSERT_EQ(before.tempOffset.Size(), after.tempOffset.Size());
    EXPECT_EQ(0, std::memcmp(&before.tempOffset[0u], &after.tempOffset[0u], before.tempOffset.Size() * sizeof(float)));
}
