// SimRunner bake prechecks (wind): ridge_crosses_wind, lowlands_downstream on hand-built worlds.
#include <gtest/gtest.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorld/CellVocabulary.h>
#include <DraoiHexWorld/WorldStructure.h>
#include <DraoiHexWorldSimRunner/Bake/Prechecks.h>

using namespace Draoi::HexWorld::SimRunner::Bake;
using Draoi::HexWorld::WaterSource;
using Draoi::HexWorld::WorldStructure;
namespace TF = Draoi::HexWorld::TerrainFlag;

namespace
{
    constexpr float kPi = 3.14159265358979f;
    constexpr float kNE = kPi / 6.0f;          // exactly d0 (not a tie)
    constexpr float kNW = 5.0f * kPi / 6.0f;   // d2

    // All land, elevation 0.5 (neither ridge nor lowland).
    WorldStructure MakeLand(int w, int h)
    {
        WorldStructure ws;
        ws.Resize({w, h});
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                auto& c = ws.At(x, y);
                c.waterSource = WaterSource::None;
                c.landmass = 1;
                c.elevation = 0.5f;
            }
        return ws;
    }

    void SetRidge(WorldStructure& ws, int x, int y, float elev = 0.8f)
    {
        auto& c = ws.At(x, y);
        c.terrainFlags = static_cast<uint8_t>(c.terrainFlags | TF::Ridge);
        c.elevation = elev;
    }

    // Vertical crest in column x, rows y0..y0+len-1.
    void Crest(WorldStructure& ws, int x, int y0, int len, float elev = 0.8f)
    {
        for (int i = 0; i < len; ++i) SetRidge(ws, x, y0 + i, elev);
    }

    Thresholds Low1()
    {
        Thresholds t;
        t.minLowlandCells = 1;
        return t;
    }

    uint32_t Idx(const WorldStructure& ws, int x, int y) { return static_cast<uint32_t>(y * ws.dimensions.width + x); }
}

TEST(SimRunnerBakeWindPrechecks, RidgeAcrossWindPassesWithCrestLength)
{
    for (float angle : {0.0f, kPi, kNE, kNW})
    {
        WorldStructure ws = MakeLand(30, 30);
        Crest(ws, 14, 5, 8);
        const PrecheckResult r = CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{angle});
        EXPECT_TRUE(r.passed) << angle;
        EXPECT_TRUE(r.id == kRidgeCrossesWind);
        EXPECT_DOUBLE_EQ(r.measured, 8.0) << angle;
        EXPECT_DOUBLE_EQ(r.threshold, 6.0);
        EXPECT_DOUBLE_EQ(r.margin, 2.0);
    }
}

TEST(SimRunnerBakeWindPrechecks, RidgeParallelToWindFailsWithNothingCrossed)
{
    // Wind d0 (NE): a crest stepping along d0 is parallel to the wind.
    WorldStructure ws = MakeLand(30, 30);
    const Dia::Geometry2D::HexTopology topo(30, 30);
    uint32_t cur = Idx(ws, 8, 20);
    for (int i = 0; i < 8; ++i)
    {
        SetRidge(ws, static_cast<int>(cur % 30), static_cast<int>(cur / 30));
        cur = topo.NeighbourAt(cur, 0);
        ASSERT_NE(cur, Dia::Geometry2D::kNoCell);
    }
    const PrecheckResult r = CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{kNE});
    EXPECT_FALSE(r.passed);
    EXPECT_DOUBLE_EQ(r.measured, 0.0);   // end cells have the crest itself on one side
    EXPECT_DOUBLE_EQ(r.margin, -6.0);
}

TEST(SimRunnerBakeWindPrechecks, EastWestRowRidgeFails)
{
    // A horizontal crest along an east wind: never reaches the threshold.
    WorldStructure ws = MakeLand(30, 30);
    for (int x = 5; x < 15; ++x) SetRidge(ws, x, 10);
    EXPECT_FALSE(CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{0.0f}).passed);
    EXPECT_FALSE(CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{kPi}).passed);
}

TEST(SimRunnerBakeWindPrechecks, CrestSizeBoundary)
{
    WorldStructure shortCrest = MakeLand(30, 30);
    Crest(shortCrest, 14, 5, 5);   // minRidgeCells - 1
    const PrecheckResult s = CheckRidgeCrossesWind(shortCrest, Thresholds{}, WindInput{kNE});
    EXPECT_FALSE(s.passed);
    EXPECT_DOUBLE_EQ(s.measured, 0.0);

    WorldStructure exact = MakeLand(30, 30);
    Crest(exact, 14, 5, 6);
    const PrecheckResult e = CheckRidgeCrossesWind(exact, Thresholds{}, WindInput{kNE});
    EXPECT_TRUE(e.passed);
    EXPECT_DOUBLE_EQ(e.measured, 6.0);
    EXPECT_DOUBLE_EQ(e.margin, 0.0);
}

TEST(SimRunnerBakeWindPrechecks, RidgeBelowElevationDoesNotCount)
{
    WorldStructure ws = MakeLand(30, 30);
    Crest(ws, 14, 5, 8, 0.59f);
    const PrecheckResult r = CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{kNE});
    EXPECT_FALSE(r.passed);
    EXPECT_DOUBLE_EQ(r.measured, 0.0);

    // One low cell splits the crest: 7 cells -> 3 + 4, neither reaches 6.
    WorldStructure split = MakeLand(30, 30);
    Crest(split, 14, 5, 8);
    split.At(14, 8).elevation = 0.5f;
    EXPECT_DOUBLE_EQ(CheckRidgeCrossesWind(split, Thresholds{}, WindInput{kNE}).measured, 0.0);

    // Exactly at ridgeElevation counts.
    WorldStructure atElev = MakeLand(30, 30);
    Crest(atElev, 14, 5, 6, 0.6f);
    EXPECT_TRUE(CheckRidgeCrossesWind(atElev, Thresholds{}, WindInput{kNE}).passed);
}

TEST(SimRunnerBakeWindPrechecks, WaterBesideCrestIsNotCrossed)
{
    WorldStructure ws = MakeLand(30, 30);
    Crest(ws, 14, 5, 7);
    const Dia::Geometry2D::HexTopology topo(30, 30);
    const uint32_t down = topo.NeighbourAt(Idx(ws, 14, 8), 0);
    ws.Cells()[down].waterSource = WaterSource::Ocean;
    const PrecheckResult r = CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{kNE});
    EXPECT_DOUBLE_EQ(r.measured, 6.0);
    EXPECT_TRUE(r.passed);

    // Water upwind also uncrosses it: now 5 crossed, below threshold.
    const uint32_t up = topo.NeighbourAt(Idx(ws, 14, 9), 3);
    ws.Cells()[up].waterSource = WaterSource::Lake;
    const PrecheckResult r2 = CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{kNE});
    EXPECT_DOUBLE_EQ(r2.measured, 5.0);
    EXPECT_FALSE(r2.passed);
}

TEST(SimRunnerBakeWindPrechecks, WindAngleWrapSnapsTheSame)
{
    WorldStructure ws = MakeLand(30, 30);
    Crest(ws, 14, 5, 8);
    const double east = CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{0.0f}).measured;
    EXPECT_DOUBLE_EQ(east, CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{2.0f * kPi}).measured);
    EXPECT_DOUBLE_EQ(east, CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{-2.0f * kPi}).measured);
    const double west = CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{kPi}).measured;
    EXPECT_DOUBLE_EQ(west, CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{-kPi}).measured);
    EXPECT_DOUBLE_EQ(west, CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{3.0f * kPi}).measured);

    // Same lowlands result for wrapped NE angles.
    for (int x = 15; x < 22; ++x) for (int y = 0; y < 30; ++y) ws.At(x, y).elevation = 0.1f;
    const double ne = CheckLowlandsDownstream(ws, Low1(), WindInput{kNE}).measured;
    EXPECT_GT(ne, 0.0);
    EXPECT_DOUBLE_EQ(ne, CheckLowlandsDownstream(ws, Low1(), WindInput{kNE + 2.0f * kPi}).measured);
    EXPECT_DOUBLE_EQ(ne, CheckLowlandsDownstream(ws, Low1(), WindInput{kNE - 2.0f * kPi}).measured);
}

TEST(SimRunnerBakeWindPrechecks, LowlandsCountedOnlyDownwind)
{
    for (float angle : {0.0f, kPi})
    {
        // Lowlands block on the downwind side only.
        WorldStructure down = MakeLand(40, 30);
        Crest(down, 20, 5, 8);
        const int lo = angle == 0.0f ? 21 : 14, hi = angle == 0.0f ? 27 : 19;
        for (int x = lo; x <= hi; ++x) for (int y = 0; y < 30; ++y) down.At(x, y).elevation = 0.1f;
        const PrecheckResult r = CheckLowlandsDownstream(down, Low1(), WindInput{angle});
        EXPECT_TRUE(r.passed) << angle;
        EXPECT_TRUE(r.id == kLowlandsDownstream);
        EXPECT_GT(r.measured, 0.0);

        // Same lowlands mirrored to the upwind side: zero.
        WorldStructure up = MakeLand(40, 30);
        Crest(up, 20, 5, 8);
        const int ulo = angle == 0.0f ? 13 : 21, uhi = angle == 0.0f ? 19 : 27;
        for (int x = ulo; x <= uhi; ++x) for (int y = 0; y < 30; ++y) up.At(x, y).elevation = 0.1f;
        const PrecheckResult u = CheckLowlandsDownstream(up, Low1(), WindInput{angle});
        EXPECT_FALSE(u.passed) << angle;
        EXPECT_DOUBLE_EQ(u.measured, 0.0) << angle;
    }
}

TEST(SimRunnerBakeWindPrechecks, LowlandsStepBoundary)
{
    // Wind d0: a lowland cell exactly lowlandSteps along d0 from a ridge cell counts, one further does not.
    const Dia::Geometry2D::HexTopology topo(40, 40);
    for (int steps : {8, 9})
    {
        WorldStructure ws = MakeLand(40, 40);
        Crest(ws, 10, 25, 6);
        uint32_t cur = Idx(ws, 10, 30);   // last crest cell
        for (int i = 0; i < steps; ++i) cur = topo.NeighbourAt(cur, 0);
        ASSERT_NE(cur, Dia::Geometry2D::kNoCell);
        ws.Cells()[cur].elevation = 0.1f;
        const PrecheckResult r = CheckLowlandsDownstream(ws, Low1(), WindInput{kNE});
        EXPECT_DOUBLE_EQ(r.measured, steps == 8 ? 1.0 : 0.0) << steps;
        EXPECT_EQ(r.passed, steps == 8) << steps;
    }
}

TEST(SimRunnerBakeWindPrechecks, LowlandsThresholdBoundaryAndElevation)
{
    WorldStructure ws = MakeLand(40, 40);
    Crest(ws, 10, 25, 6);
    const Dia::Geometry2D::HexTopology topo(40, 40);
    // Three lowland cells one step downwind of the ridge.
    int placed = 0;
    for (int y = 25; y <= 30 && placed < 3; ++y)
    {
        ws.Cells()[topo.NeighbourAt(Idx(ws, 10, y), 0)].elevation = 0.1f;
        ++placed;
    }
    Thresholds t;
    t.minLowlandCells = 3;
    const PrecheckResult at = CheckLowlandsDownstream(ws, t, WindInput{kNE});
    EXPECT_TRUE(at.passed);
    EXPECT_DOUBLE_EQ(at.measured, 3.0);
    EXPECT_DOUBLE_EQ(at.margin, 0.0);
    t.minLowlandCells = 4;
    EXPECT_FALSE(CheckLowlandsDownstream(ws, t, WindInput{kNE}).passed);

    // Elevation exactly lowlandElevation is not lowland.
    ws.Cells()[topo.NeighbourAt(Idx(ws, 10, 25), 0)].elevation = 0.4f;
    t.minLowlandCells = 1;
    EXPECT_DOUBLE_EQ(CheckLowlandsDownstream(ws, t, WindInput{kNE}).measured, 2.0);
}

TEST(SimRunnerBakeWindPrechecks, LowlandWaterIsNotCounted)
{
    WorldStructure ws = MakeLand(40, 40);
    Crest(ws, 10, 25, 6);
    const Dia::Geometry2D::HexTopology topo(40, 40);
    auto& c = ws.Cells()[topo.NeighbourAt(Idx(ws, 10, 27), 0)];
    c.elevation = 0.0f;
    c.waterSource = WaterSource::Lake;
    // The ridge cells beside the lake lose their crossing; the rest still cross but the lake is not counted.
    EXPECT_DOUBLE_EQ(CheckLowlandsDownstream(ws, Low1(), WindInput{kNE}).measured, 0.0);
}

TEST(SimRunnerBakeWindPrechecks, NoRidgeFailsBoth)
{
    WorldStructure ws = MakeLand(30, 30);
    for (int y = 0; y < 30; ++y) for (int x = 0; x < 30; ++x) ws.At(x, y).elevation = 0.1f;
    const PrecheckResult a = CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{0.0f});
    const PrecheckResult b = CheckLowlandsDownstream(ws, Thresholds{}, WindInput{0.0f});
    EXPECT_FALSE(a.passed);
    EXPECT_DOUBLE_EQ(a.measured, 0.0);
    EXPECT_DOUBLE_EQ(a.margin, -6.0);
    EXPECT_FALSE(b.passed);
    EXPECT_DOUBLE_EQ(b.measured, 0.0);
    EXPECT_DOUBLE_EQ(b.margin, -20.0);
}

TEST(SimRunnerBakeWindPrechecks, EmptyWorldFailsBothWithoutCrash)
{
    const WorldStructure ws;
    const PrecheckResult a = CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{0.0f});
    const PrecheckResult b = CheckLowlandsDownstream(ws, Thresholds{}, WindInput{0.0f});
    EXPECT_FALSE(a.passed);
    EXPECT_FALSE(b.passed);
    EXPECT_DOUBLE_EQ(a.measured, 0.0);
    EXPECT_DOUBLE_EQ(b.measured, 0.0);
}

// ---- gap audit: degenerate worlds and negative angles ----------------------------------------------------------------

TEST(SimRunnerBakeWindPrechecks, OneCellAndAllOceanWorldsFailBothWithoutCrash)
{
    WorldStructure one;
    one.Resize({1, 1});
    one.At(0, 0).waterSource = WaterSource::None;
    one.At(0, 0).landmass = 1;
    one.At(0, 0).elevation = 0.9f;
    one.At(0, 0).terrainFlags = static_cast<uint8_t>(TF::Ridge);

    WorldStructure ocean;
    ocean.Resize({30, 20});
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 30; ++x)
        {
            ocean.At(x, y).waterSource = WaterSource::Ocean;
            ocean.At(x, y).landmass = 0;
        }

    for (float angle : {0.0f, kPi, -kPi / 2.0f, 2.0f * kPi})
    {
        for (const WorldStructure* ws : {&one, &ocean})
        {
            const PrecheckResult a = CheckRidgeCrossesWind(*ws, Thresholds{}, WindInput{angle});
            const PrecheckResult b = CheckLowlandsDownstream(*ws, Thresholds{}, WindInput{angle});
            EXPECT_FALSE(a.passed) << angle;
            EXPECT_FALSE(b.passed) << angle;
            EXPECT_DOUBLE_EQ(a.measured, 0.0);
            EXPECT_DOUBLE_EQ(b.measured, 0.0);
        }
    }
}

TEST(SimRunnerBakeWindPrechecks, NegativeAngleMatchesItsPositiveEquivalent)
{
    WorldStructure ws = MakeLand(30, 30);
    Crest(ws, 14, 5, 8);
    for (int x = 15; x < 22; ++x) for (int y = 0; y < 30; ++y) ws.At(x, y).elevation = 0.1f;
    const float quarter = kPi / 2.0f;
    EXPECT_DOUBLE_EQ(CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{-quarter}).measured,
                     CheckRidgeCrossesWind(ws, Thresholds{}, WindInput{3.0f * quarter}).measured);
    EXPECT_DOUBLE_EQ(CheckLowlandsDownstream(ws, Low1(), WindInput{-quarter}).measured,
                     CheckLowlandsDownstream(ws, Low1(), WindInput{3.0f * quarter}).measured);
}
