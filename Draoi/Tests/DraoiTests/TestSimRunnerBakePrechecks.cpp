// SimRunner bake prechecks (shape): ocean_present, coast_band, interior_far_from_water on hand-built worlds.
#include <gtest/gtest.h>

#include <DraoiHexWorld/WorldStructure.h>
#include <DraoiHexWorldSimRunner/Bake/Prechecks.h>

using namespace Draoi::HexWorld::SimRunner::Bake;
using Draoi::HexWorld::WaterSource;
using Draoi::HexWorld::WorldStructure;

namespace
{
    // Land everywhere except columns x < oceanColumns, which are ocean.
    WorldStructure MakeWorld(int w, int h, int oceanColumns)
    {
        WorldStructure ws;
        ws.Resize({w, h});
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                auto& c = ws.At(x, y);
                const bool ocean = x < oceanColumns;
                c.waterSource = ocean ? WaterSource::Ocean : WaterSource::None;
                c.landmass    = ocean ? 0 : 1;
            }
        }
        return ws;
    }

    // Ocean everywhere except an island of land columns [x0,x1] rows [y0,y1].
    WorldStructure MakeIsland(int w, int h, int x0, int x1, int y0, int y1)
    {
        WorldStructure ws;
        ws.Resize({w, h});
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                const bool land = x >= x0 && x <= x1 && y >= y0 && y <= y1;
                ws.At(x, y).waterSource = land ? WaterSource::None : WaterSource::Ocean;
                ws.At(x, y).landmass    = land ? 1 : 0;
            }
        }
        return ws;
    }
}

TEST(SimRunnerBakePrechecks, OceanPresentPasses)
{
    const WorldStructure ws = MakeWorld(30, 20, 15);   // 300 ocean cells
    const PrecheckResult r = CheckOceanPresent(ws, Thresholds{});
    EXPECT_TRUE(r.passed);
    EXPECT_TRUE(r.id == kOceanPresent);
    EXPECT_DOUBLE_EQ(r.measured, 300.0);
    EXPECT_DOUBLE_EQ(r.threshold, 200.0);
    EXPECT_DOUBLE_EQ(r.margin, 100.0);
}

TEST(SimRunnerBakePrechecks, OceanPresentFailsOnAllLand)
{
    const WorldStructure ws = MakeWorld(30, 20, 0);
    const PrecheckResult r = CheckOceanPresent(ws, Thresholds{});
    EXPECT_FALSE(r.passed);
    EXPECT_TRUE(r.id == kOceanPresent);
    EXPECT_DOUBLE_EQ(r.measured, 0.0);
    EXPECT_DOUBLE_EQ(r.margin, -200.0);
}

TEST(SimRunnerBakePrechecks, OceanPresentBoundaryAndJustBelow)
{
    // 10 columns x 20 rows = 200 ocean cells exactly.
    const PrecheckResult at = CheckOceanPresent(MakeWorld(30, 20, 10), Thresholds{});
    EXPECT_TRUE(at.passed);
    EXPECT_DOUBLE_EQ(at.measured, 200.0);
    EXPECT_DOUBLE_EQ(at.margin, 0.0);

    const PrecheckResult below = CheckOceanPresent(MakeWorld(30, 20, 9), Thresholds{});
    EXPECT_FALSE(below.passed);
    EXPECT_DOUBLE_EQ(below.measured, 180.0);
    EXPECT_DOUBLE_EQ(below.margin, -20.0);
}

TEST(SimRunnerBakePrechecks, OceanPresentCustomThresholdFlips)
{
    Thresholds t;
    t.minOceanCells = 100;
    const PrecheckResult r = CheckOceanPresent(MakeWorld(30, 20, 9), t);   // 180 ocean
    EXPECT_TRUE(r.passed);
    EXPECT_DOUBLE_EQ(r.threshold, 100.0);
}

TEST(SimRunnerBakePrechecks, OceanCountsOnlyOceanNotLakes)
{
    WorldStructure ws = MakeWorld(30, 20, 0);
    for (int x = 0; x < 30; ++x)
    {
        ws.At(x, 0).waterSource = WaterSource::Lake;
    }
    const PrecheckResult r = CheckOceanPresent(ws, Thresholds{});
    EXPECT_DOUBLE_EQ(r.measured, 0.0);
    EXPECT_FALSE(r.passed);
}

TEST(SimRunnerBakePrechecks, CoastBandPasses)
{
    const WorldStructure ws = MakeWorld(40, 30, 10);   // land columns 10 and 11 are within 2 steps
    const PrecheckResult r = CheckCoastBand(ws, Thresholds{});
    EXPECT_TRUE(r.passed);
    EXPECT_TRUE(r.id == kCoastBand);
    EXPECT_DOUBLE_EQ(r.measured, 60.0);
    EXPECT_DOUBLE_EQ(r.threshold, 40.0);
    EXPECT_DOUBLE_EQ(r.margin, 20.0);
}

TEST(SimRunnerBakePrechecks, CoastBandFailsWithoutWater)
{
    const WorldStructure ws = MakeWorld(40, 30, 0);   // all land, deep inland everywhere
    const PrecheckResult r = CheckCoastBand(ws, Thresholds{});
    EXPECT_FALSE(r.passed);
    EXPECT_TRUE(r.id == kCoastBand);
    EXPECT_DOUBLE_EQ(r.measured, 0.0);
    EXPECT_DOUBLE_EQ(r.margin, -40.0);
}

TEST(SimRunnerBakePrechecks, CoastBandFailsWhenOnlyAPuddleTouchesLand)
{
    WorldStructure ws = MakeWorld(40, 30, 0);
    ws.At(0, 0).waterSource = WaterSource::Ocean;
    ws.At(0, 0).landmass    = 0;
    const PrecheckResult r = CheckCoastBand(ws, Thresholds{});
    EXPECT_FALSE(r.passed);
    EXPECT_GT(r.measured, 0.0);
    EXPECT_LT(r.measured, 40.0);
    EXPECT_LT(r.margin, 0.0);
}

TEST(SimRunnerBakePrechecks, CoastBandBoundary)
{
    Thresholds t;
    t.minCoastCells = 60;
    const PrecheckResult at = CheckCoastBand(MakeWorld(40, 30, 10), t);
    EXPECT_TRUE(at.passed);
    EXPECT_DOUBLE_EQ(at.margin, 0.0);

    t.minCoastCells = 61;
    const PrecheckResult over = CheckCoastBand(MakeWorld(40, 30, 10), t);
    EXPECT_FALSE(over.passed);
    EXPECT_DOUBLE_EQ(over.margin, -1.0);
}

TEST(SimRunnerBakePrechecks, CoastBandCustomBandStepsFlips)
{
    Thresholds t;
    t.coastBandSteps = 1;   // only column 10: 30 cells < 40
    const PrecheckResult r = CheckCoastBand(MakeWorld(40, 30, 10), t);
    EXPECT_FALSE(r.passed);
    EXPECT_DOUBLE_EQ(r.measured, 30.0);
}

TEST(SimRunnerBakePrechecks, CoastBandCountsLakeAndRiverAsWater)
{
    WorldStructure ws = MakeWorld(40, 30, 0);
    for (int y = 0; y < 30; ++y)
    {
        ws.At(5, y).waterSource = WaterSource::River;
    }
    const PrecheckResult r = CheckCoastBand(ws, Thresholds{});
    EXPECT_TRUE(r.passed);
    // River column 5: land columns 3,4,6,7 within 2 steps = 4 * 30.
    EXPECT_DOUBLE_EQ(r.measured, 120.0);
}

TEST(SimRunnerBakePrechecks, InteriorPassesOnBroadContinent)
{
    const WorldStructure ws = MakeWorld(40, 30, 5);   // land columns 5..39; interior x >= 10
    const PrecheckResult r = CheckInteriorFarFromWater(ws, Thresholds{});
    EXPECT_TRUE(r.passed);
    EXPECT_TRUE(r.id == kInteriorFarFromWater);
    EXPECT_DOUBLE_EQ(r.measured, 30.0 * 30.0);
    EXPECT_DOUBLE_EQ(r.threshold, 30.0);
    EXPECT_GE(r.margin, 0.0);
}

TEST(SimRunnerBakePrechecks, InteriorFailsOnNarrowIsland)
{
    const WorldStructure ws = MakeIsland(20, 20, 8, 11, 5, 14);
    const PrecheckResult r = CheckInteriorFarFromWater(ws, Thresholds{});
    EXPECT_FALSE(r.passed);
    EXPECT_TRUE(r.id == kInteriorFarFromWater);
    EXPECT_DOUBLE_EQ(r.measured, 0.0);
    EXPECT_DOUBLE_EQ(r.margin, -30.0);
}

TEST(SimRunnerBakePrechecks, InteriorBoundary)
{
    Thresholds t;
    t.minInteriorCells = 900;
    const PrecheckResult at = CheckInteriorFarFromWater(MakeWorld(40, 30, 5), t);
    EXPECT_TRUE(at.passed);
    EXPECT_DOUBLE_EQ(at.margin, 0.0);

    t.minInteriorCells = 901;
    const PrecheckResult over = CheckInteriorFarFromWater(MakeWorld(40, 30, 5), t);
    EXPECT_FALSE(over.passed);
    EXPECT_DOUBLE_EQ(over.margin, -1.0);
}

TEST(SimRunnerBakePrechecks, InteriorCustomThresholdsFlipIsland)
{
    Thresholds t;
    t.interiorMinDistance = 2;
    t.minInteriorCells    = 10;
    const PrecheckResult r = CheckInteriorFarFromWater(MakeIsland(20, 20, 8, 11, 5, 14), t);
    EXPECT_TRUE(r.passed);
    EXPECT_GE(r.measured, 10.0);
}

TEST(SimRunnerBakePrechecks, InteriorCountsLandOnly)
{
    // All ocean: no land cells, so no interior.
    const PrecheckResult r = CheckInteriorFarFromWater(MakeIsland(20, 20, 100, 100, 100, 100), Thresholds{});
    EXPECT_FALSE(r.passed);
    EXPECT_DOUBLE_EQ(r.measured, 0.0);
}

TEST(SimRunnerBakePrechecks, EmptyWorldFailsAllThreeWithoutCrash)
{
    WorldStructure ws;
    ws.Resize({0, 0});
    const Thresholds t;
    const PrecheckResult o = CheckOceanPresent(ws, t);
    const PrecheckResult c = CheckCoastBand(ws, t);
    const PrecheckResult i = CheckInteriorFarFromWater(ws, t);
    EXPECT_FALSE(o.passed);
    EXPECT_FALSE(c.passed);
    EXPECT_FALSE(i.passed);
    EXPECT_DOUBLE_EQ(o.measured, 0.0);
    EXPECT_DOUBLE_EQ(c.measured, 0.0);
    EXPECT_DOUBLE_EQ(i.measured, 0.0);
}

TEST(SimRunnerBakePrechecks, DefaultThresholdsAndIds)
{
    const Thresholds t;
    EXPECT_EQ(t.minOceanCells, 200);
    EXPECT_EQ(t.minCoastCells, 40);
    EXPECT_EQ(t.coastBandSteps, 2);
    EXPECT_EQ(t.minInteriorCells, 30);
    EXPECT_EQ(t.interiorMinDistance, 6);
    EXPECT_FLOAT_EQ(t.ridgeElevation, 0.6f);
    EXPECT_EQ(t.minRidgeCells, 6);
    EXPECT_FLOAT_EQ(t.lowlandElevation, 0.4f);
    EXPECT_EQ(t.minLowlandCells, 20);
    EXPECT_EQ(t.lowlandSteps, 8);
    EXPECT_EQ(t.minRidgeSeparation, 3);
    EXPECT_TRUE(kOceanPresent == Dia::Core::StringCRC("ocean_present"));
    EXPECT_TRUE(kCoastBand == Dia::Core::StringCRC("coast_band"));
    EXPECT_TRUE(kInteriorFarFromWater == Dia::Core::StringCRC("interior_far_from_water"));
    EXPECT_TRUE(kRidgeCrossesWind == Dia::Core::StringCRC("ridge_crosses_wind"));
    EXPECT_TRUE(kLowlandsDownstream == Dia::Core::StringCRC("lowlands_downstream"));
}

// ---- degenerate worlds through every precheck (gap audit) ------------------------------------------------------------

namespace
{
    WorldStructure OneCell(WaterSource water)
    {
        WorldStructure ws;
        ws.Resize({1, 1});
        ws.At(0, 0).waterSource = water;
        ws.At(0, 0).landmass    = water == WaterSource::None ? 1 : 0;
        return ws;
    }

    WorldStructure AllOcean(int w, int h) { return MakeIsland(w, h, 100, 100, 100, 100); }
}

TEST(SimRunnerBakePrechecks, OneCellWorldsFailAllThreeWithoutCrash)
{
    const Thresholds t;
    for (WaterSource water : {WaterSource::None, WaterSource::Ocean})
    {
        const WorldStructure ws = OneCell(water);
        EXPECT_FALSE(CheckOceanPresent(ws, t).passed);
        EXPECT_FALSE(CheckCoastBand(ws, t).passed);
        EXPECT_FALSE(CheckInteriorFarFromWater(ws, t).passed);
        EXPECT_DOUBLE_EQ(CheckOceanPresent(ws, t).measured, water == WaterSource::Ocean ? 1.0 : 0.0);
    }
}

TEST(SimRunnerBakePrechecks, AllOceanWorldFailsCoastAndInteriorButPassesOcean)
{
    const WorldStructure ws = AllOcean(30, 20);   // 600 ocean cells, no land at all
    const Thresholds t;
    const PrecheckResult o = CheckOceanPresent(ws, t);
    EXPECT_TRUE(o.passed);
    EXPECT_DOUBLE_EQ(o.measured, 600.0);
    const PrecheckResult c = CheckCoastBand(ws, t);
    EXPECT_FALSE(c.passed);
    EXPECT_DOUBLE_EQ(c.measured, 0.0);
    EXPECT_DOUBLE_EQ(c.margin, -40.0);
    EXPECT_FALSE(CheckInteriorFarFromWater(ws, t).passed);
}

TEST(SimRunnerBakePrechecks, AllLandWorldHasNoOceanNoCoastButAnInterior)
{
    const WorldStructure ws = MakeWorld(30, 20, 0);
    const Thresholds t;
    EXPECT_FALSE(CheckOceanPresent(ws, t).passed);
    EXPECT_FALSE(CheckCoastBand(ws, t).passed);
    const PrecheckResult i = CheckInteriorFarFromWater(ws, t);
    EXPECT_TRUE(i.passed);   // no water anywhere: every land cell is far from it
    EXPECT_DOUBLE_EQ(i.measured, 600.0);
}
