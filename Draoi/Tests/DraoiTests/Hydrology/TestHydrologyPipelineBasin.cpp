// Hydrology pipeline: BasinCurve edge tests (water-pipeline task 7, AC 13 curve half). The curve itself is Feature 1's.
#include <gtest/gtest.h>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/BasinCurve.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestAccess.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestExecutors.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

namespace
{
    using namespace Draoi::HexWorld::Hydrology;

    constexpr float kSpill = 9.0f;

    // A dry column basin with the given beds and spill height 9, plus its curve at `depthScale`.
    struct CurveRig
    {
        HydrologyTerrain terrain;
        BasinCurve curve;
        std::vector<float> beds;
        float depthScale = 0.0f;
        CurveRig(std::vector<float> bedList, float scale) : beds(std::move(bedList)), depthScale(scale)
        {
            terrain = TestGridDetail::Blank();
            TestGridDetail::AddColumnBasin(terrain, 3, 1, static_cast<uint32_t>(beds.size()), beds.data(), kSpill, false);
            curve.Build(terrain, terrain.basins[0], depthScale);
        }
        // Independent hand sum: sum over cells with bed < spill of (spill - bed) * depthScale.
        float HandCapacity() const
        {
            float sum = 0.0f;
            for (float b : beds) if (b < kSpill) sum += (kSpill - b) * depthScale;
            return sum;
        }
    };
}

TEST(HydrologyPipelineBasin, CapacityEqualsHandSumWithDepthScale)
{
    for (float scale : { 20.0f, 3.0f, 0.5f })
    {
        CurveRig rig({ 8.0f, 7.5f, 7.5f, 8.5f }, scale);
        EXPECT_NEAR(rig.curve.Capacity(), rig.HandCapacity(), 1e-4f * std::max(1.0f, rig.HandCapacity())) << "scale " << scale;
        EXPECT_NEAR(rig.curve.Capacity(), 4.5f * scale, 1e-4f * std::max(1.0f, 4.5f * scale));   // (1 + 1.5 + 1.5 + 0.5) * scale
        EXPECT_FLOAT_EQ(rig.curve.SpillHeight(), kSpill);
        EXPECT_FLOAT_EQ(rig.curve.LowestBed(), 7.5f);
    }
}

TEST(HydrologyPipelineBasin, LevelForVolumeIsMonotoneAndBounded)
{
    CurveRig rig({ 8.0f, 7.0f, 7.5f, 8.5f, 8.0f }, 20.0f);
    const float cap = rig.curve.Capacity();
    float prev = rig.curve.LevelForVolume(-5.0f);
    EXPECT_FLOAT_EQ(prev, rig.curve.LowestBed());
    for (int i = 0; i <= 240; ++i)
    {
        const float v = cap * 1.2f * static_cast<float>(i) / 240.0f;
        const float level = rig.curve.LevelForVolume(v);
        EXPECT_GE(level, prev) << "volume " << v;
        EXPECT_GE(level, rig.curve.LowestBed());
        EXPECT_LE(level, kSpill);
        prev = level;
    }
}

TEST(HydrologyPipelineBasin, LevelInterpolatesBetweenSortedBeds)
{
    // Sorted beds 7, 7.5, 8, 8.5, 8 -> 7, 7.5, 8, 8, 8.5. Scale 2 keeps the hand arithmetic exact.
    const float s = 2.0f;
    CurveRig rig({ 8.0f, 7.0f, 7.5f, 8.5f, 8.0f }, s);
    // Segment 7..7.5 has 1 cell wet: volume = (L - 7) * s.
    EXPECT_NEAR(rig.curve.LevelForVolume(0.25f * s), 7.25f, 1e-5f);
    // Segment 7.5..8 has 2 cells wet: volume = 0.5 * s + 2 * s * (L - 7.5).
    EXPECT_NEAR(rig.curve.LevelForVolume(0.5f * s + 2.0f * s * 0.1f), 7.6f, 1e-5f);
    // Segment 8..8.5 has 4 cells wet (two beds at 8): volume = 0.5 s + 2 s * 0.5 + 4 s (L - 8)... = 1.5 s + 4 s x.
    EXPECT_NEAR(rig.curve.LevelForVolume(1.5f * s + 4.0f * s * 0.125f), 8.125f, 1e-5f);
    // Segment 8.5..9 has 5 cells wet: volume = 1.5 s + 4 s * 0.5 + 5 s x.
    EXPECT_NEAR(rig.curve.LevelForVolume(3.5f * s + 5.0f * s * 0.2f), 8.7f, 1e-5f);
    // Round trip with VolumeForLevel across the whole curve.
    for (float level : { 7.1f, 7.5f, 7.9f, 8.0f, 8.3f, 8.5f, 8.9f })
        EXPECT_NEAR(rig.curve.LevelForVolume(rig.curve.VolumeForLevel(level)), level, 1e-4f) << "level " << level;
}

TEST(HydrologyPipelineBasin, EqualBedsGiveOneLinearSegment)
{
    CurveRig rig({ 8.0f, 8.0f, 8.0f, 8.0f }, 5.0f);
    EXPECT_NEAR(rig.curve.Capacity(), 4.0f * 1.0f * 5.0f, 1e-4f);
    EXPECT_NEAR(rig.curve.LevelForVolume(rig.curve.Capacity() * 0.5f), 8.5f, 1e-5f);
    EXPECT_NEAR(rig.curve.LevelForVolume(rig.curve.Capacity() * 0.25f), 8.25f, 1e-5f);
    EXPECT_NEAR(rig.curve.VolumeForLevel(8.5f), rig.curve.Capacity() * 0.5f, 1e-4f);
    EXPECT_FLOAT_EQ(rig.curve.LevelForVolume(0.0f), 8.0f);
    float prev = 0.0f;
    for (int i = 0; i <= 40; ++i)
    {
        const float level = rig.curve.LevelForVolume(rig.curve.Capacity() * static_cast<float>(i) / 40.0f);
        EXPECT_GE(level, prev);
        prev = level;
    }
}

TEST(HydrologyPipelineBasin, OneCellBasin)
{
    CurveRig rig({ 8.0f }, 20.0f);
    EXPECT_NEAR(rig.curve.Capacity(), 20.0f, 1e-4f);
    EXPECT_FLOAT_EQ(rig.curve.LowestBed(), 8.0f);
    EXPECT_NEAR(rig.curve.LevelForVolume(5.0f), 8.25f, 1e-5f);
    EXPECT_NEAR(rig.curve.LevelForVolume(20.0f), kSpill, 1e-5f);
    EXPECT_NEAR(rig.curve.VolumeForLevel(8.5f), 10.0f, 1e-4f);
}

TEST(HydrologyPipelineBasin, VolumeAboveCapacityClampsAtSpillHeight)
{
    CurveRig rig({ 8.0f, 7.5f, 7.5f, 8.5f }, 20.0f);
    const float cap = rig.curve.Capacity();
    EXPECT_FLOAT_EQ(rig.curve.LevelForVolume(cap), kSpill);
    EXPECT_FLOAT_EQ(rig.curve.LevelForVolume(cap * 1.0001f + 1.0f), kSpill);
    EXPECT_FLOAT_EQ(rig.curve.LevelForVolume(cap * 100.0f), kSpill);
    EXPECT_FLOAT_EQ(rig.curve.VolumeForLevel(kSpill + 3.0f), cap);
    EXPECT_FLOAT_EQ(rig.curve.VolumeForLevel(rig.curve.LowestBed() - 3.0f), 0.0f);
    EXPECT_FLOAT_EQ(rig.curve.LevelForVolume(0.0f), rig.curve.LowestBed());
}

TEST(HydrologyPipelineBasin, BedsAboveSpillHeightContributeNothing)
{
    // Beds 9.5 and 9.0 are at or above the spill height 9: only the 8.0 cell holds water.
    CurveRig rig({ 9.5f, 8.0f, 9.0f }, 4.0f);
    EXPECT_NEAR(rig.curve.Capacity(), 1.0f * 4.0f, 1e-5f);
    EXPECT_NEAR(rig.curve.Capacity(), rig.HandCapacity(), 1e-5f);
    EXPECT_NEAR(rig.curve.LevelForVolume(2.0f), 8.5f, 1e-5f);
    EXPECT_FLOAT_EQ(rig.curve.LevelForVolume(rig.curve.Capacity() * 2.0f), kSpill);
}

// ---------------------------------------------------------------------------------------------------------------------
// Task 15: P7 basin level, inundation, open water, dry-down (AC 13b, 15, 21c). Lake footprints are the column basins of the
// shared grids: beds {8.0, 7.5, 7.5, 8.5} at rows 1..4, spill height 9, so with s = basin.depth_scale the volume at which the level
// reaches each bed is V(7.5) = 0, V(8.0) = s, V(8.5) = 2.5 s, capacity 4.5 s (hand arithmetic; HandLevel below repeats it).

namespace
{
    namespace HT = Draoi::HexWorld::Hydrology::Testing;
    namespace T = Draoi::HexWorld::Testing;
    using Draoi::HexWorld::BiomeIndex;
    using Draoi::HexWorld::BiomeRole;

    uint32_t At(const HydrologyTerrain& t, uint32_t x, uint32_t y) { return TestGridDetail::Idx(t, x, y); }
    constexpr float kBeds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };   // rows 1..4 of a footprint column

    // Independent hand level for a footprint with the given beds and spill height (segment by segment).
    double HandLevel(double volume, double s, std::vector<double> beds, double spill)
    {
        std::sort(beds.begin(), beds.end());
        double done = 0.0;
        for (size_t i = 0; i < beds.size(); ++i)
        {
            const double next = i + 1 < beds.size() ? std::min(beds[i + 1], spill) : spill;
            const double wet = static_cast<double>(i + 1);
            const double seg = wet * std::max(0.0, next - beds[i]) * s;
            if (volume <= done + seg) return beds[i] + (volume - done) / (wet * s);
            done += seg;
        }
        return spill;
    }
    double HandLevelColumn(double volume, double s) { return HandLevel(volume, s, { 8.0, 7.5, 7.5, 8.5 }, 9.0); }
    bool HandInundated(double bed, double level) { return bed < level; }

    struct BasinRig
    {
        HydrologySimulation sim;
        HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());
        Dia::Core::Containers::String256 err;
        BiomeIndex ocean = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean);
        BiomeIndex land = T::ShippedBiomeRegistry().Role(BiomeRole::Fallback);
        BiomeIndex lake = T::ShippedBiomeRegistry().Role(BiomeRole::Lake);
        HydrologyTerrain terrain;
        std::vector<uint32_t> lakeColumns;   // footprint columns (x) given the Lake biome before Initialise
        uint32_t n = 0;
        std::vector<float> rain, temp, draw;
        BasinRig()
        {
            // Absent temperature reads 0 (below freeze.threshold): no freezing here, no soil or runoff unless a test asks.
            params.freezeRate = 0.0f;
            params.freezeThawRate = 0.0f;
            std::fill(std::begin(params.infilRate), std::end(params.infilRate), 0.0f);
            params.routingSurfaceRetention = 1.0e6f;
            params.routingBaseflowRate = 0.0f;
            params.floodRechargeShare = 0.0f;   // P8 has its own suite (HydrologyPipelineFlood): meanFlow 0 would flood every river week
            params.basinEvapRate = 0.0f;
            params.routingReleaseMin = 0.5f;
            params.routingReleaseSlope = 0.0f;
            params.routingReleaseFloor = 0.05f;
            params.routingReleaseCeil = 0.95f;
            params.routingHillslopeRelease = 0.5f;
        }
        double S() const { return params.basinDepthScale; }
        // Every cell a Fallback land biome; `ocean` cells (if any) Ocean.
        bool Init(HydrologyTerrain t, const std::vector<uint32_t>& oceanCells = {})
        {
            for (uint32_t i = 0; i < t.biome.Size(); ++i) t.biome[i] = land;
            for (uint32_t x : lakeColumns)
                for (uint32_t y = 1; y <= 4; ++y) t.biome[At(t, x, y)] = lake;
            Dia::Core::Containers::DynamicArray<uint32_t> cells;
            cells.Reserve(8);
            for (uint32_t c : oceanCells) cells.Add(c);
            if (cells.Size()) MarkOcean(t, cells, ocean);
            terrain = std::move(t);
            if (!sim.Initialise(terrain, params, T::ShippedBiomeRegistry(), err)) return false;
            HydrologyFields& f = F();
            for (uint32_t c = 0; c < f.CellCount(); ++c) f.riverStore[c] = f.riverFlow[c] = f.meanFlow[c] = 0.0f;
            n = f.CellCount();
            rain.assign(n, 0.0f);
            temp.assign(n, 0.0f);
            draw.assign(n, 0.0f);
            sim.RebaselineStorage();
            return true;
        }
        HydrologyFields& F() { return HT::MutableFields(sim); }
        BasinState& B() { return HT::MutableBasins(sim); }
        // Sets committed basin `w` to `volume`, its level from the hand curve of a column footprint.
        void SetColumnBasin(uint32_t w, double volume)
        {
            B().volume[w] = static_cast<float>(volume);
            B().level[w] = static_cast<float>(HandLevelColumn(volume, S()));
            sim.RebaselineStorage();
        }
        void Step(Dia::ParallelExecutor::IParallelExecutor& ex, bool useTemp = true)
        {
            WaterInput in;
            in.waterToGround = rain.data();
            in.temperature = useTemp ? temp.data() : nullptr;
            in.sinks.draw = draw.data();
            sim.Step(params, in, ex);
        }
    };

    // |error| <= 1e-4 * max(in, out, 1) with out = every named outflow.
    void ExpectBalanced(const WaterTotals& t, const char* what = "")
    {
        const double out = t.seaOut + t.etOut + t.drawOut + t.basinEvapOut;
        EXPECT_LE(std::abs(t.error), 1e-4 * std::max({ t.in, out, 1.0 })) << what << " error " << t.error;
    }
}

// AC 13b: a cell that becomes inundated moves its land stores into the volume (level follows the new volume), the balance closes.
TEST(HydrologyPipelineBasinLevel, NewlyInundatedCellMovesLandStoresIntoVolume)
{
    BasinRig r;
    const HydrologyTerrain t = MakeBasinWithInflowAndOutflow();
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    ASSERT_EQ(r.sim.WorkingBasins().Size(), 1u);
    const double s = r.S();
    ASSERT_GT(s, 0.0);
    r.SetColumnBasin(0, 0.5 * s);                    // level 7.75: only the two 7.5 beds (rows 2 and 3) are inundated
    const uint32_t c = At(t, 1, 1);                  // bed 8.0, exposed
    r.F().surfaceWater[c] = 0.30f; r.F().soilMoisture[c] = 0.20f; r.F().groundWater[c] = 0.10f; r.F().riverStore[c] = 0.05f;
    r.F().ice[c] = 0.4f;                             // ice stays on the cell
    r.sim.RebaselineStorage();
    r.rain[At(t, 1, 2)] = static_cast<float>(0.5 * s + 1.0);   // inundated cell: rain goes straight into the volume
    Dia::ParallelExecutor::SerialExecutor ex;
    r.Step(ex, false);
    // Cascade volume 0.5 s + 0.5 s + 1 = s + 1, level above 8.0 so the cell is newly inundated and its 0.65 joins: V = s + 1.65.
    const double v = s + 1.65;
    EXPECT_NEAR(r.sim.Basins().volume[0], v, 1e-4);
    EXPECT_NEAR(r.sim.Basins().level[0], 8.0 + 1.65 / (3.0 * s), 1e-4);   // 3 cells wet above bed 8.0
    EXPECT_FLOAT_EQ(r.sim.Fields().surfaceWater[c], 0.0f);
    EXPECT_FLOAT_EQ(r.sim.Fields().soilMoisture[c], 0.0f);
    EXPECT_FLOAT_EQ(r.sim.Fields().groundWater[c], 0.0f);
    EXPECT_FLOAT_EQ(r.sim.Fields().riverStore[c], 0.0f);
    EXPECT_FLOAT_EQ(r.sim.Fields().ice[c], 0.4f);
    EXPECT_EQ(r.sim.Fields().inundatedWeeks[c], 1u);
    EXPECT_EQ(r.sim.Fields().inundatedWeeks[At(t, 1, 4)], 0u);       // bed 8.5 is still above the level
    EXPECT_FLOAT_EQ(r.sim.Fields().openWater[c], 1.0f);
    EXPECT_NEAR(r.sim.LastTotals().basinStore, v, 1e-4);
    EXPECT_NEAR(r.sim.LastTotals().in, 0.5 * s + 1.0, 1e-4);
    ExpectBalanced(r.sim.LastTotals());
    // Next Step rebuilds the bytes from the committed level: the cell is inundated now.
    r.rain[At(t, 1, 2)] = 0.0f;
    r.Step(ex, false);
    EXPECT_EQ(r.sim.Inundated()[c], 1);
    EXPECT_EQ(r.sim.InundatedCounts()[0], 3u);
}

// Absorbing a store raises the level, which can inundate the next cell the same week (both stores end up in the volume).
TEST(HydrologyPipelineBasinLevel, AbsorbedWaterCanInundateFurtherCellsSameStep)
{
    BasinRig r;
    const HydrologyTerrain t = MakeBasinWithInflowAndOutflow();
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const double s = r.S();
    ASSERT_GT(4.5 * s, 1.01 * s + 43.0);             // the hand numbers below stay under capacity
    r.SetColumnBasin(0, 0.99 * s);                   // level just below 8.0: rows 2 and 3 inundated
    const uint32_t a = At(t, 1, 1), b = At(t, 1, 4); // beds 8.0 and 8.5
    r.F().surfaceWater[a] = 40.0f;
    r.F().soilMoisture[b] = 3.0f;
    r.sim.RebaselineStorage();
    r.rain[At(t, 1, 2)] = static_cast<float>(0.02 * s);
    Dia::ParallelExecutor::SerialExecutor ex;
    r.Step(ex, false);
    // Cascade volume 1.01 s clears bed 8.0: row 1 joins (+40), the level is then above bed 8.5, so row 4 joins too (+3).
    const double v = 1.01 * s + 43.0;
    EXPECT_FLOAT_EQ(r.sim.Fields().surfaceWater[a], 0.0f);
    EXPECT_FLOAT_EQ(r.sim.Fields().soilMoisture[b], 0.0f);
    EXPECT_NEAR(r.sim.Basins().volume[0], v, 1e-3);
    EXPECT_NEAR(r.sim.Basins().level[0], HandLevelColumn(v, s), 1e-4);
    EXPECT_EQ(r.sim.Fields().inundatedWeeks[b], 1u);
    ExpectBalanced(r.sim.LastTotals());
}

// AC 13b: an inundated cell's soil, infiltration, ET, runoff and flood flag do not change; its rain goes into the volume.
TEST(HydrologyPipelineBasinLevel, InundatedCellKeepsItsStoresAndRainGoesToVolume)
{
    BasinRig r;
    r.params.infilRate[r.land] = 1.0f;
    r.params.evapEtRate = 0.5f;
    r.params.evapSurfaceRate = 0.5f;
    r.params.vegFactor[r.land] = 1.0f;
    r.params.routingSurfaceRetention = 0.0f;
    r.params.routingBaseflowRate = 0.5f;
    const HydrologyTerrain t = MakeBasinWithInflowAndOutflow();
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const double s = r.S();
    r.SetColumnBasin(0, 1.5 * s);                    // level 8.1667: rows 1..3 inundated, row 4 (bed 8.5) exposed
    const uint32_t wet = At(t, 1, 2), dry = At(t, 5, 5);   // dry: plain land far from the basin
    HydrologyFields& f = r.F();
    f.surfaceWater[wet] = 0.2f; f.soilMoisture[wet] = 0.7f; f.groundWater[wet] = 0.3f; f.riverStore[wet] = 0.1f;
    f.flooded[wet] = 1;
    for (uint32_t c = 0; c < f.CellCount(); ++c) f.groundWater[c] = 0.0f;   // Initialise's ground seed would run off into the basin
    f.groundWater[wet] = 0.3f;
    f.surfaceWater[dry] = 0.5f;                      // contrast: the same rates do act on a land cell
    r.sim.RebaselineStorage();
    r.rain[wet] = 2.0f;
    r.draw[wet] = 0.4f;
    std::fill(r.temp.begin(), r.temp.end(), 0.5f);
    Dia::ParallelExecutor::SerialExecutor ex;
    r.Step(ex);
    const HydrologyFields& g = r.sim.Fields();
    EXPECT_FLOAT_EQ(g.surfaceWater[wet], 0.2f);
    EXPECT_FLOAT_EQ(g.soilMoisture[wet], 0.7f);
    EXPECT_FLOAT_EQ(g.groundWater[wet], 0.3f);
    EXPECT_FLOAT_EQ(g.riverStore[wet], 0.1f);
    EXPECT_EQ(g.flooded[wet], 1);
    EXPECT_NEAR(r.sim.Basins().volume[0], 1.5 * s + 2.0, 1e-4);   // the rain, nothing else (basin.evap_rate is 0)
    EXPECT_NEAR(r.sim.LastTotals().drawUnmet, 0.4, 1e-6);
    EXPECT_GT(g.soilMoisture[dry], 0.0f);            // the land cell did infiltrate
    EXPECT_LT(g.surfaceWater[dry], 0.5f);
    ExpectBalanced(r.sim.LastTotals());
}

// AC 13b, 15: a newly exposed cell starts empty (water still on it joins the volume, so the balance closes), the level drops
// with evaporation, and the counters follow the biome rule.
TEST(HydrologyPipelineBasinLevel, DryDownExposesCellsAndCountsOnlyUnderLakeBiome)
{
    BasinRig r;
    r.params.basinEvapRate = 2.5f;
    r.lakeColumns = { 1 };                           // lake-biome footprint; the column at x=4 keeps the land biome
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    ASSERT_EQ(r.sim.WorkingBasins().Size(), 3u);
    ASSERT_NE(r.sim.LakeBiome(), Draoi::HexWorld::kNoBiome);
    EXPECT_EQ(r.sim.LakeBiome(), r.lake);
    const double s = r.S();
    const double e = 2.5, T0 = 0.5;
    r.SetColumnBasin(0, 2.6 * s);                    // 52: all four cells inundated, level 8.525
    r.SetColumnBasin(1, 2.6 * s);
    for (uint32_t x : { 1u, 4u })
    {
        const uint32_t top = At(t, x, 4);            // bed 8.5, the first to dry
        r.F().riverStore[top] = 2.0f;                // seeded water on an inundated cell
        r.F().inundatedWeeks[top] = 9;
    }
    r.sim.RebaselineStorage();
    std::fill(r.temp.begin(), r.temp.end(), static_cast<float>(T0));
    Dia::ParallelExecutor::SerialExecutor ex;

    // Hand model per lake: open cells counted from last week's level; evaporation e * T * open; absorbed seed on first exposure.
    double volume = 2.6 * s;
    bool seedTaken = false;
    uint32_t exposedLake[4] = {}, inundatedLake[4] = {};
    for (uint32_t week = 1; week <= 14; ++week)
    {
        const double levelBefore = HandLevelColumn(volume, s);
        uint32_t open = 0;
        for (float bed : kBeds) if (HandInundated(bed, levelBefore)) ++open;
        volume -= std::min(e * T0 * open, volume);
        if (!seedTaken && !HandInundated(8.5, HandLevelColumn(volume, s))) { volume += 2.0; seedTaken = true; }
        r.Step(ex);
        const double level = HandLevelColumn(volume, s);
        EXPECT_NEAR(r.sim.Basins().volume[0], volume, 1e-3) << "week " << week;
        EXPECT_NEAR(r.sim.Basins().volume[1], volume, 1e-3) << "week " << week;
        EXPECT_NEAR(r.sim.Basins().level[0], level, 1e-4) << "week " << week;
        for (uint32_t i = 0; i < 4; ++i)
        {
            const bool in = HandInundated(kBeds[i], level);
            inundatedLake[i] = in ? inundatedLake[i] + 1 : 0;
            exposedLake[i] = !in ? exposedLake[i] + 1 : 0;
            const uint32_t lakeCell = At(t, 1, 1 + i), landCell = At(t, 4, 1 + i);
            EXPECT_EQ(r.sim.Fields().exposedWeeks[lakeCell], exposedLake[i]) << "week " << week << " row " << i;
            EXPECT_EQ(r.sim.Fields().exposedWeeks[landCell], 0u) << "non-lake biome never counts, week " << week << " row " << i;
            EXPECT_EQ(r.sim.Fields().inundatedWeeks[lakeCell], inundatedLake[i]) << "week " << week;
            EXPECT_EQ(r.sim.Fields().inundatedWeeks[landCell], inundatedLake[i]) << "week " << week;
            if (!in) { EXPECT_FLOAT_EQ(r.sim.Fields().riverStore[lakeCell], 0.0f) << "exposed cell starts empty"; }
        }
        ExpectBalanced(r.sim.LastTotals(), "dry-down");
    }
    // Hard numbers: week 1 evaporation 5 (4 open cells) leaves 47; row 4 exposed, its seed 2 joins: 49, level 8 + 29/60.
    EXPECT_TRUE(seedTaken);
    EXPECT_GE(exposedLake[3], 1u);
    EXPECT_GE(exposedLake[0], 1u);    // by week 14 the 8.0 bed is dry too
}

// AC 15 (refill): a refill resets exposedWeeks and counts inundatedWeeks again; hard numbers for a fixed sequence.
TEST(HydrologyPipelineBasinLevel, RefillResetsExposedWeeksAndCountsInundatedWeeks)
{
    BasinRig r;
    r.params.basinEvapRate = 2.5f;
    r.lakeColumns = { 1 };
    const HydrologyTerrain t = MakeBasinWithInflowAndOutflow();
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const double s = r.S();
    r.SetColumnBasin(0, 2.6 * s);                    // 52
    std::fill(r.temp.begin(), r.temp.end(), 0.5f);
    Dia::ParallelExecutor::SerialExecutor ex;
    const uint32_t top = At(t, 1, 4), low = At(t, 1, 2);
    // Week 1: 4 open cells evaporate 2.5 * 0.5 * 4 = 5 -> V = 47, level 8.45: row 4 (8.5) exposed.
    r.Step(ex);
    EXPECT_NEAR(r.sim.Basins().volume[0], 47.0, 1e-3);
    EXPECT_NEAR(r.sim.Basins().level[0], 8.0 + 27.0 / (3.0 * s), 1e-4);
    EXPECT_EQ(r.sim.Fields().exposedWeeks[top], 1u);
    EXPECT_EQ(r.sim.Fields().inundatedWeeks[top], 0u);
    EXPECT_EQ(r.sim.Fields().inundatedWeeks[low], 1u);
    // Week 2: 3 open cells evaporate 3.75 -> 43.25.
    r.Step(ex);
    EXPECT_NEAR(r.sim.Basins().volume[0], 43.25, 1e-3);
    EXPECT_EQ(r.sim.Fields().exposedWeeks[top], 2u);
    EXPECT_EQ(r.sim.Fields().inundatedWeeks[low], 2u);
    // Refill: 20 of rain on an inundated cell, 3 open cells evaporate 3.75 first: V = 43.25 + 20 - 3.75 = 59.5 > V(8.5) = 50.
    r.rain[low] = 20.0f;
    r.Step(ex);
    EXPECT_NEAR(r.sim.Basins().volume[0], 59.5, 1e-3);
    EXPECT_EQ(r.sim.Fields().exposedWeeks[top], 0u);
    EXPECT_EQ(r.sim.Fields().inundatedWeeks[top], 1u);
    EXPECT_EQ(r.sim.Fields().inundatedWeeks[low], 3u);
    ExpectBalanced(r.sim.LastTotals());
}

// AC 13b, 15 (balance): fill -> spill -> dry-down -> refill with stores on the footprint, every week closes.
TEST(HydrologyPipelineBasinLevel, BalanceHoldsThroughFillSpillDryDownRefill)
{
    BasinRig r;
    r.params.basinEvapRate = 2.4f;
    r.lakeColumns = { 1 };
    const HydrologyTerrain t = MakeBasinWithInflowAndOutflow();
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const double s = r.S();
    r.SetColumnBasin(0, 0.5 * s);
    for (uint32_t y : { 1u, 4u })
    {
        r.F().surfaceWater[At(t, 1, y)] = 0.5f;
        r.F().soilMoisture[At(t, 1, y)] = 0.25f;
        r.F().riverStore[At(t, 1, y)] = 0.125f;
    }
    r.sim.RebaselineStorage();
    std::fill(r.temp.begin(), r.temp.end(), 0.5f);
    Dia::ParallelExecutor::SerialExecutor ex;
    bool sawSpill = false, sawExposed = false;
    for (uint32_t week = 0; week < 34; ++week)
    {
        if (week == 19)                              // water on a cell that dried out; the refill must take it into the volume
        {
            r.F().surfaceWater[At(t, 1, 4)] = 0.7f;
            r.sim.RebaselineStorage();
        }
        const bool fill = week < 9 || (week >= 20 && week < 28);
        r.rain[At(t, 1, 2)] = fill ? 14.0f : 0.0f;
        r.Step(ex);
        const WaterTotals& tot = r.sim.LastTotals();
        ExpectBalanced(tot, "sequence");
        EXPECT_NEAR(tot.basinStore, r.sim.Basins().volume[0], 1e-5);
        if (r.sim.Basins().volume[0] >= 4.5 * s - 1e-3) sawSpill = true;
        if (r.sim.Fields().exposedWeeks[At(t, 1, 4)] > 0) sawExposed = true;
        for (uint32_t y : { 1u, 4u })
            if (r.sim.Inundated()[At(t, 1, y)]) EXPECT_FLOAT_EQ(r.sim.Fields().soilMoisture[At(t, 1, y)], 0.0f) << "week " << week;
    }
    EXPECT_TRUE(sawSpill);
    EXPECT_TRUE(sawExposed);
}

// AC 21c: open water per cell kind.
TEST(HydrologyPipelineBasinLevel, OpenWaterByCellKind)
{
    for (float minFlow : { 1.0f, 8.0f })
    {
        BasinRig r;
        r.params.wetnessRiverOpenWater = 0.6f;
        r.params.floodMinFlow = minFlow;
        const HydrologyTerrain base = MakeBasinWithInflowAndOutflow();
        const uint32_t mouth = At(base, 1, 6);
        ASSERT_TRUE(r.Init(base, { mouth })) << r.err.AsCStr();
        const double s = r.S();
        r.SetColumnBasin(0, 1.5 * s);                // rows 1..3 inundated, row 4 exposed
        r.B().iceFraction[0] = 0.25f;
        const uint32_t headRiver = At(base, 1, 0), spillRiver = At(base, 1, 5);
        r.F().riverStore[headRiver] = 8.0f;          // k = 0.5 -> riverFlow 4
        r.F().meanFlow[headRiver] = 10.0f;
        r.F().riverStore[spillRiver] = 6.0f;         // -> riverFlow 3
        r.F().meanFlow[spillRiver] = 1.5f;
        r.sim.RebaselineStorage();
        Dia::ParallelExecutor::SerialExecutor ex;
        r.Step(ex, false);
        const HydrologyFields& f = r.sim.Fields();
        ASSERT_NEAR(f.riverFlow[headRiver], 4.0f, 1e-5f);
        ASSERT_NEAR(f.riverFlow[spillRiver], 3.0f, 1e-5f);
        EXPECT_NEAR(f.openWater[headRiver], 0.6 * std::min(1.0, 4.0 / std::max(10.0, double(minFlow))), 1e-5) << minFlow;   // 0.24
        EXPECT_NEAR(f.openWater[spillRiver], 0.6 * std::min(1.0, 3.0 / std::max(1.5, double(minFlow))), 1e-5) << minFlow;   // 0.6 / 0.225
        EXPECT_NEAR(f.openWater[At(base, 1, 2)], 0.75, 1e-6);   // inundated: 1 - iceFraction
        EXPECT_NEAR(f.openWater[At(base, 1, 1)], 0.75, 1e-6);
        EXPECT_FLOAT_EQ(f.openWater[At(base, 1, 4)], 0.0f);     // exposed footprint cell, not a river
        EXPECT_FLOAT_EQ(f.openWater[At(base, 5, 5)], 0.0f);     // plain land
        EXPECT_FLOAT_EQ(f.openWater[mouth], 1.0f);              // Ocean
        ExpectBalanced(r.sim.LastTotals());
    }
}

// Determinism: a fill / dry-down / refill sequence on the two-lakes grid is bit-identical at any executor split.
TEST(HydrologyPipelineBasinLevel, BitIdenticalAcrossExecutorsOverFillAndDryDown)
{
    struct Snapshot
    {
        std::vector<float> surface, soil, ground, river, openWater, volume, level;
        std::vector<uint16_t> inundated, exposed;
        double basinEvap = 0.0;
    };
    auto run = [](Dia::ParallelExecutor::IParallelExecutor& ex) {
        BasinRig r;
        r.params.basinEvapRate = 1.0f;
        r.lakeColumns = { 1 };
        const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
        EXPECT_TRUE(r.Init(t)) << r.err.AsCStr();
        const double s = r.S();
        r.SetColumnBasin(0, 0.4 * s);
        r.SetColumnBasin(1, 3.0 * s);
        for (uint32_t i = 0; i < r.n; ++i)
        {
            r.F().surfaceWater[i] = 0.1f + 0.01f * static_cast<float>(i % 7);
            r.F().riverStore[i] = 0.05f * static_cast<float>((i * 5) % 3);
        }
        r.sim.RebaselineStorage();
        std::fill(r.temp.begin(), r.temp.end(), 0.5f);
        Snapshot sn;
        for (uint32_t week = 0; week < 30; ++week)
        {
            const bool fill = week < 8 || (week >= 18 && week < 22);
            r.rain[At(t, 1, 2)] = fill ? 12.0f : 0.0f;
            r.rain[At(t, 4, 3)] = week < 5 ? 3.0f : 0.0f;
            r.Step(ex);
            sn.basinEvap += r.sim.LastTotals().basinEvapOut;
        }
        const HydrologyFields& f = r.sim.Fields();
        for (uint32_t i = 0; i < r.n; ++i)
        {
            sn.surface.push_back(f.surfaceWater[i]); sn.soil.push_back(f.soilMoisture[i]); sn.ground.push_back(f.groundWater[i]);
            sn.river.push_back(f.riverStore[i]); sn.openWater.push_back(f.openWater[i]);
            sn.inundated.push_back(f.inundatedWeeks[i]); sn.exposed.push_back(f.exposedWeeks[i]);
        }
        for (uint32_t w = 0; w < r.sim.WorkingBasins().Size(); ++w)
        {
            sn.volume.push_back(r.sim.Basins().volume[w]);
            sn.level.push_back(r.sim.Basins().level[w]);
        }
        return sn;
    };
    Dia::ParallelExecutor::SerialExecutor serial;
    const Snapshot ref = run(serial);
    EXPECT_GT(ref.basinEvap, 0.0);
    auto same = [](const auto& a, const auto& b) {
        return a.size() == b.size() && 0 == std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0]));
    };
    auto expectSame = [&](const Snapshot& s, const char* what) {
        EXPECT_TRUE(same(s.surface, ref.surface)) << what;
        EXPECT_TRUE(same(s.soil, ref.soil)) << what;
        EXPECT_TRUE(same(s.ground, ref.ground)) << what;
        EXPECT_TRUE(same(s.river, ref.river)) << what;
        EXPECT_TRUE(same(s.openWater, ref.openWater)) << what;
        EXPECT_TRUE(same(s.volume, ref.volume)) << what;
        EXPECT_TRUE(same(s.level, ref.level)) << what;
        EXPECT_TRUE(same(s.inundated, ref.inundated)) << what;
        EXPECT_TRUE(same(s.exposed, ref.exposed)) << what;
        EXPECT_EQ(0, std::memcmp(&s.basinEvap, &ref.basinEvap, sizeof(double))) << what;
    };
    for (uint32_t ranges : { 1u, 2u, 7u, 16u })
    {
        HT::FixedRangeExecutor ex(ranges);
        expectSame(run(ex), "fixed ranges");
    }
    HT::ReverseRangeExecutor rev;
    expectSame(run(rev), "reverse");
}

// ---------------------------------------------------------------------------------------------------------------------
// Task 16: lake-only worlds (basinsFromLakesOnly, AC 16 level and makeup half). Each lake's volume is pinned at its capacity (4.5 s on
// the column footprint), inflow passes straight through to the spill cell the same week, and the evaporation the lake cannot take
// without dropping below capacity is `fixedLakeMakeup`, which is also counted in `in`. Lake A is column x=1 (spill cell (1,5)),
// lake B column x=4 (spill cell (4,5)). Evaporation per lake and week = basin.evap_rate * meanT * openCells (hand arithmetic).
namespace
{
    struct LakeOnlyRig : BasinRig
    {
        uint32_t spillA = 0, spillB = 0;
        HydrologyTerrain t;
        explicit LakeOnlyRig(float evapRate = 0.0f)
        {
            params.basinEvapRate = evapRate;
            lakeColumns = { 1, 4 };
            t = MakeLakesOnlyWorld();
            spillA = At(t, 1, 5);
            spillB = At(t, 4, 5);
        }
        bool Init() { return BasinRig::Init(t); }
        double Capacity() const { return 4.5 * static_cast<double>(params.basinDepthScale); }
        double SpillStore(uint32_t cell) { return static_cast<double>(F().surfaceWater[cell]) + static_cast<double>(F().riverStore[cell]); }
        void WarmLake(uint32_t column, float temperature)
        {
            for (uint32_t y = 1; y <= 4; ++y) temp[At(t, column, y)] = temperature;
        }
        void ExpectPinned(const char* what)
        {
            const double cap = Capacity();
            for (uint32_t w = 0; w < sim.WorkingBasins().Size(); ++w)
            {
                EXPECT_FLOAT_EQ(sim.Basins().volume[w], static_cast<float>(cap)) << what << " basin " << w;
                EXPECT_FLOAT_EQ(sim.Basins().level[w], kSpill) << what << " basin " << w;
            }
        }
    };
}

TEST(HydrologyPipelineLakeOnly, LakeNeverChangesLevelOver52WeeksOfRainDroughtAndWarmth)
{
    LakeOnlyRig r(2.0f);
    ASSERT_TRUE(r.Init()) << r.err.AsCStr();
    ASSERT_EQ(r.sim.WorkingBasins().Size(), 2u);
    Dia::ParallelExecutor::SerialExecutor ex;
    for (uint32_t week = 0; week < 52; ++week)
    {
        const float rainA = week < 13 ? 12.0f : (week < 26 ? 0.0f : (week < 39 ? 1.0f : 0.0f));
        r.rain[At(r.t, 1, 2)] = rainA;
        r.rain[At(r.t, 4, 3)] = (week % 5 == 0) ? 20.0f : 0.0f;
        r.WarmLake(1, 0.3f + 0.6f * static_cast<float>(week % 13) / 12.0f);   // 0.3 .. 0.9
        r.WarmLake(4, week < 26 ? 0.9f : 0.0f);
        r.Step(ex);
        r.ExpectPinned("week");
        for (uint32_t y = 1; y <= 4; ++y)
        {
            EXPECT_TRUE(r.sim.Inundated()[At(r.t, 1, y)]) << week;
            EXPECT_TRUE(r.sim.Inundated()[At(r.t, 4, y)]) << week;
        }
        ExpectBalanced(r.sim.LastTotals(), "52 weeks");
    }
}

TEST(HydrologyPipelineLakeOnly, InflowPassesStraightThroughToTheSpillCellTheSameWeek)
{
    LakeOnlyRig r(0.0f);
    ASSERT_TRUE(r.Init()) << r.err.AsCStr();
    Dia::ParallelExecutor::SerialExecutor ex;
    for (float rain : { 7.0f, 3.0f, 0.5f })
    {
        const double beforeA = r.SpillStore(r.spillA), beforeB = r.SpillStore(r.spillB);
        r.rain[At(r.t, 1, 2)] = rain;
        r.Step(ex);
        EXPECT_NEAR(r.SpillStore(r.spillA) - beforeA, rain, 1e-5) << rain;   // spill = inflow, no evaporation
        EXPECT_NEAR(r.SpillStore(r.spillB) - beforeB, 0.0, 1e-9) << rain;
        EXPECT_DOUBLE_EQ(r.sim.LastTotals().fixedLakeMakeup, 0.0);
        EXPECT_DOUBLE_EQ(r.sim.LastTotals().basinEvapOut, 0.0);
        r.ExpectPinned("passthrough");
        ExpectBalanced(r.sim.LastTotals(), "passthrough");
    }
}

// Lake A at T = 0.5 over four open cells with evap_rate 2: evap = 2 * 0.5 * 4 = 4 per week. Rain R on a lake cell: the lake
// takes max(0, 4 - R) from the imaginary source and spills max(0, R - 4).
TEST(HydrologyPipelineLakeOnly, EvaporationShortfallIsFixedLakeMakeupAndCountsInIn)
{
    struct Case { float rain; double makeup, spill; };
    for (const Case c : { Case{ 0.0f, 4.0, 0.0 }, Case{ 1.5f, 2.5, 0.0 }, Case{ 4.0f, 0.0, 0.0 }, Case{ 6.0f, 0.0, 2.0 } })
    {
        LakeOnlyRig r(2.0f);
        ASSERT_TRUE(r.Init()) << r.err.AsCStr();
        r.WarmLake(1, 0.5f);
        r.rain[At(r.t, 1, 2)] = c.rain;
        Dia::ParallelExecutor::SerialExecutor ex;
        const double before = r.SpillStore(r.spillA);
        r.Step(ex);
        const WaterTotals& tot = r.sim.LastTotals();
        EXPECT_NEAR(tot.basinEvapOut, 4.0, 1e-6) << c.rain;
        EXPECT_NEAR(tot.fixedLakeMakeup, c.makeup, 1e-6) << c.rain;
        EXPECT_NEAR(tot.in, static_cast<double>(c.rain) + c.makeup, 1e-6) << c.rain;
        EXPECT_NEAR(r.SpillStore(r.spillA) - before, c.spill, 1e-6) << c.rain;
        r.ExpectPinned("shortfall");
        ExpectBalanced(tot, "shortfall");
    }
}

TEST(HydrologyPipelineLakeOnly, InflowAboveEvaporationHasNoMakeup)
{
    LakeOnlyRig r(2.0f);
    ASSERT_TRUE(r.Init()) << r.err.AsCStr();
    r.WarmLake(1, 0.5f);
    r.rain[At(r.t, 1, 2)] = 9.0f;
    Dia::ParallelExecutor::SerialExecutor ex;
    for (uint32_t week = 0; week < 4; ++week)
    {
        const double before = r.SpillStore(r.spillA);
        r.Step(ex);
        EXPECT_DOUBLE_EQ(r.sim.LastTotals().fixedLakeMakeup, 0.0) << week;
        EXPECT_NEAR(r.SpillStore(r.spillA) - before, 5.0, 1e-5) << week;   // 9 in, 4 evaporated
        ExpectBalanced(r.sim.LastTotals(), "no makeup");
    }
}

// A volume that starts below capacity (a phase seed or a restore) is refilled from the same source and counted the same way.
TEST(HydrologyPipelineLakeOnly, VolumeStartingBelowCapacityIsRefilledAsMakeup)
{
    LakeOnlyRig r(0.0f);
    ASSERT_TRUE(r.Init()) << r.err.AsCStr();
    r.B().volume[0] = static_cast<float>(0.5 * r.Capacity());
    r.sim.RebaselineStorage();
    Dia::ParallelExecutor::SerialExecutor ex;
    r.Step(ex);
    EXPECT_NEAR(r.sim.LastTotals().fixedLakeMakeup, 0.5 * r.Capacity(), 1e-4);
    EXPECT_NEAR(r.sim.LastTotals().in, 0.5 * r.Capacity(), 1e-4);
    r.ExpectPinned("refill");
    ExpectBalanced(r.sim.LastTotals(), "refill");
    r.Step(ex);
    EXPECT_DOUBLE_EQ(r.sim.LastTotals().fixedLakeMakeup, 0.0);
}

TEST(HydrologyPipelineLakeOnly, BitIdenticalAcrossExecutors)
{
    struct Snapshot
    {
        std::vector<float> surface, river, volume, level, openWater;
        double makeup = 0.0, evap = 0.0, in = 0.0;
    };
    auto run = [](Dia::ParallelExecutor::IParallelExecutor& ex) {
        LakeOnlyRig r(1.3f);
        EXPECT_TRUE(r.Init()) << r.err.AsCStr();
        Snapshot sn;
        for (uint32_t week = 0; week < 30; ++week)
        {
            r.rain[At(r.t, 1, 2)] = (week % 7 < 3) ? 6.5f : 0.0f;
            r.rain[At(r.t, 4, 3)] = (week % 4 == 0) ? 11.0f : 0.0f;
            r.WarmLake(1, 0.2f + 0.05f * static_cast<float>(week % 9));
            r.WarmLake(4, 0.7f);
            r.Step(ex);
            sn.makeup += r.sim.LastTotals().fixedLakeMakeup;
            sn.evap += r.sim.LastTotals().basinEvapOut;
            sn.in += r.sim.LastTotals().in;
        }
        const HydrologyFields& f = r.sim.Fields();
        for (uint32_t i = 0; i < r.n; ++i)
        {
            sn.surface.push_back(f.surfaceWater[i]); sn.river.push_back(f.riverStore[i]); sn.openWater.push_back(f.openWater[i]);
        }
        for (uint32_t w = 0; w < 2; ++w) { sn.volume.push_back(r.sim.Basins().volume[w]); sn.level.push_back(r.sim.Basins().level[w]); }
        return sn;
    };
    Dia::ParallelExecutor::SerialExecutor serial;
    const Snapshot ref = run(serial);
    EXPECT_GT(ref.makeup, 0.0);
    auto same = [](const auto& a, const auto& b) {
        return a.size() == b.size() && 0 == std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0]));
    };
    auto expectSame = [&](const Snapshot& s, const char* what) {
        EXPECT_TRUE(same(s.surface, ref.surface)) << what;
        EXPECT_TRUE(same(s.river, ref.river)) << what;
        EXPECT_TRUE(same(s.openWater, ref.openWater)) << what;
        EXPECT_TRUE(same(s.volume, ref.volume)) << what;
        EXPECT_TRUE(same(s.level, ref.level)) << what;
        EXPECT_EQ(0, std::memcmp(&s.makeup, &ref.makeup, sizeof(double))) << what;
        EXPECT_EQ(0, std::memcmp(&s.evap, &ref.evap, sizeof(double))) << what;
        EXPECT_EQ(0, std::memcmp(&s.in, &ref.in, sizeof(double))) << what;
    };
    for (uint32_t ranges : { 1u, 2u, 7u, 16u })
    {
        HT::FixedRangeExecutor ex(ranges);
        expectSame(run(ex), "fixed ranges");
    }
    HT::ReverseRangeExecutor rev;
    expectSame(run(rev), "reverse");
}
