// Hydrology pipeline: local passes. Task 10: P0 inputs and P2 glacier (AC 5, the P0 half of AC 3).
// Later local passes (tasks 11 to 20) append their tests here. Expected values are hand arithmetic in each test, never
// taken from production helpers. P3 is wired but Rig zeroes infil_rate, so surface water stays where P0 / P2 put it.
#include <gtest/gtest.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyPipeline.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestAccess.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestExecutors.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Hydrology;
    namespace HT = Draoi::HexWorld::Hydrology::Testing;
    namespace T = Draoi::HexWorld::Testing;

    struct Rig
    {
        HydrologySimulation sim;
        HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());
        // An absent temperature reads as 0, below freeze.threshold; these tests are not about freezing (P1 has its own suite).
        // P3 is wired: soil would absorb the surface water these tests read, so infil_rate is zeroed here (the soil suite restores it).
        Rig()
        {
            params.freezeRate = 0.0f;
            std::fill(std::begin(params.infilRate), std::end(params.infilRate), 0.0f);
            params.evapEtRate = params.evapSurfaceRate = 0.0f;   // P4 has its own suite (HydrologyPipelineEt)
            params.routingSurfaceRetention = 1.0e6f;   // P5 has its own suite (HydrologyPipelineRunoff): nothing runs off
            params.routingBaseflowRate = 0.0f;
            params.floodRechargeShare = 0.0f;   // P8 has its own suite (HydrologyPipelineFlood): meanFlow 0 would flood every river week
        }
        Dia::Core::Containers::String256 err;
        BiomeIndex ocean = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean);

        // Initialise seeds soil, ground water and river stores; these tests start from empty stores.
        bool Init(const HydrologyTerrain& t)
        {
            if (!sim.Initialise(t, params, T::ShippedBiomeRegistry(), err)) return false;
            HydrologyFields& f = F();
            for (uint32_t c = 0; c < f.CellCount(); ++c)
                f.soilMoisture[c] = f.groundWater[c] = f.riverStore[c] = f.riverFlow[c] = f.meanFlow[c] = 0.0f;
            sim.RebaselineStorage();
            return true;
        }
        HydrologyFields& F() { return HT::MutableFields(sim); }
    };

    HydrologyTerrain AllLand(HydrologyTerrain t)
    {
        const BiomeIndex land = T::ShippedBiomeRegistry().Role(BiomeRole::Fallback);
        for (uint32_t i = 0; i < t.biome.Size(); ++i) t.biome[i] = land;
        return t;
    }

    uint32_t At(const HydrologyTerrain& t, uint32_t x, uint32_t y) { return TestGridDetail::Idx(t, x, y); }

    // MakeBasinWithInflowAndOutflow: lake column x=1 rows 1..4 (beds below), all four cells open when the volume is 3 * scale.
    constexpr float kLakeBedSum = 31.5f;
    void SetLake(Rig& r, double volume)
    {
        const double s = r.params.basinDepthScale;
        HT::MutableBasins(r.sim).volume[0] = static_cast<float>(volume);
        HT::MutableBasins(r.sim).level[0] = static_cast<float>((volume / s + kLakeBedSum) / 4.0);
        r.sim.RebaselineStorage();
    }

    // Per-cell input arrays; every array is its own vector so a test sets only what it needs.
    struct Inputs
    {
        std::vector<float> water, temp, glacier, extra, influence;
        explicit Inputs(uint32_t n) : water(n, 0.0f), temp(n, 0.0f), glacier(n, 0.0f), extra(n, 0.0f), influence(n, 0.0f) {}
        WaterInput Make() const
        {
            WaterInput in;
            in.waterToGround = water.data();
            in.temperature = temp.data();
            in.glacierInput = glacier.data();
            in.extraWater = extra.data();
            in.groundWaterInfluence = influence.data();
            return in;
        }
    };

    void ExpectBalance(const WaterTotals& t)
    {
        const double out = t.seaOut + t.etOut + t.drawOut + t.basinEvapOut;
        const double scale = std::max({ t.in, out, 1.0 });
        EXPECT_LE(std::abs(t.error), 1e-4 * scale);
    }

    // Lake rig: lake cells (1,1..4) inundated at 3 * scale, no input except what the test sets.
    struct LakeRig
    {
        Rig r;
        HydrologyTerrain t;
        uint32_t n = 0;
        bool Init()
        {
            t = AllLand(MakeBasinWithInflowAndOutflow());
            n = static_cast<uint32_t>(t.width) * t.height;
            if (!r.Init(t)) return false;
            SetLake(r, 3.0 * r.params.basinDepthScale);
            return true;
        }
        void Step(const Inputs& in)
        {
            Dia::ParallelExecutor::SerialExecutor ex;
            r.sim.Step(r.params, in.Make(), ex);
        }
    };
}

// AC 5: waterToGround and positive extraWater land on non-inundated land cells' surface water; `in` counts every land cell.
TEST(HydrologyPipelineLocal, WaterToGroundAndPositiveExtraLandOnSurface)
{
    LakeRig L;
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    Inputs in(L.n);
    std::fill(in.water.begin(), in.water.end(), 0.3f);
    const uint32_t a = At(L.t, 6, 2), b = At(L.t, 7, 2);
    in.extra[a] = 0.2f;
    in.extra[b] = -0.5f;   // negative extra is Task 13: P0 neither applies nor counts it
    L.Step(in);
    EXPECT_NEAR(L.r.sim.Fields().surfaceWater[a], 0.3f + 0.2f, 1e-6);
    EXPECT_NEAR(L.r.sim.Fields().surfaceWater[At(L.t, 5, 5)], 0.3f, 1e-6);
    const double expectIn = L.n * static_cast<double>(0.3f) + static_cast<double>(0.2f);
    EXPECT_NEAR(L.r.sim.LastTotals().in, expectIn, 1e-4);
    ExpectBalance(L.r.sim.LastTotals());
}

// AC 5: on an inundated cell the same amount goes to the basin volume, not to the cell.
TEST(HydrologyPipelineLocal, InundatedCellAmountGoesToBasinVolume)
{
    LakeRig L;
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    const double s = L.r.params.basinDepthScale;
    Inputs in(L.n);
    for (uint32_t y = 1; y <= 4; ++y) in.water[At(L.t, 1, y)] = 1.0f;
    in.extra[At(L.t, 1, 2)] = 0.5f;
    L.Step(in);
    for (uint32_t y = 1; y <= 4; ++y) EXPECT_FLOAT_EQ(L.r.sim.Fields().surfaceWater[At(L.t, 1, y)], 0.0f) << "row " << y;
    EXPECT_NEAR(L.r.sim.Basins().volume[0], 3.0 * s + 4.5, 1e-3);
    EXPECT_NEAR(L.r.sim.LastTotals().in, 4.5, 1e-5);
    EXPECT_NEAR(L.r.sim.LastTotals().basinStore, 3.0 * s + 4.5, 1e-3);
    ExpectBalance(L.r.sim.LastTotals());
}

// AC 5: Ocean cells take nothing (no surface water, no `in`, no glacier mass).
TEST(HydrologyPipelineLocal, OceanCellsTakeNothing)
{
    LakeRig L;
    L.r.params.glacierMeltRate = 0.0f;
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    // Re-initialise with one Ocean cell (5,5), a flow sink away from the lake.
    HydrologyTerrain t = AllLand(MakeBasinWithInflowAndOutflow());
    const uint32_t sea = At(t, 5, 5);
    Dia::Core::Containers::DynamicArray<uint32_t> cells;
    cells.Reserve(4);
    cells.Add(sea);
    MarkOcean(t, cells, L.r.ocean);
    Rig r;
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    SetLake(r, 3.0 * r.params.basinDepthScale);
    Inputs in(L.n);
    std::fill(in.water.begin(), in.water.end(), 0.3f);
    in.extra[sea] = 0.4f;
    in.glacier[sea] = 0.7f;
    in.influence[sea] = 0.6f;
    Dia::ParallelExecutor::SerialExecutor ex;
    r.sim.Step(r.params, in.Make(), ex);
    EXPECT_FLOAT_EQ(r.sim.Fields().surfaceWater[sea], 0.0f);
    EXPECT_FLOAT_EQ(r.sim.Fields().groundWater[sea], 0.0f);
    EXPECT_FLOAT_EQ(r.sim.Fields().glacier[sea], 0.0f);
    EXPECT_NEAR(r.sim.LastTotals().in, (L.n - 1) * static_cast<double>(0.3f), 1e-4);
    ExpectBalance(r.sim.LastTotals());
}

// groundWaterInfluence > 0 adds to ground water and to `in`.
TEST(HydrologyPipelineLocal, PositiveInfluenceAddsToGroundWaterAndIn)
{
    LakeRig L;
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    Inputs in(L.n);
    const uint32_t x = At(L.t, 6, 3);
    in.influence[x] = 0.4f;
    L.Step(in);
    EXPECT_NEAR(L.r.sim.Fields().groundWater[x], 0.4f, 1e-6);
    EXPECT_NEAR(L.r.sim.LastTotals().in, 0.4, 1e-6);
    EXPECT_NEAR(L.r.sim.LastTotals().drawOut, 0.0, 1e-9);
    ExpectBalance(L.r.sim.LastTotals());
}

// groundWaterInfluence < 0 removes ground water clipped to what is there; removed to drawOut, shortfall to drawUnmet.
TEST(HydrologyPipelineLocal, NegativeInfluenceIsClippedToGroundWater)
{
    LakeRig L;
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    const uint32_t x = At(L.t, 6, 3), y = At(L.t, 7, 3);
    L.r.F().groundWater[x] = 0.25f;
    L.r.F().groundWater[y] = 0.05f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    in.influence[x] = -0.1f;   // fully met
    in.influence[y] = -0.2f;   // 0.05 available, 0.15 unmet
    L.Step(in);
    EXPECT_NEAR(L.r.sim.Fields().groundWater[x], 0.15f, 1e-6);
    EXPECT_NEAR(L.r.sim.Fields().groundWater[y], 0.0f, 1e-7);
    EXPECT_NEAR(L.r.sim.LastTotals().drawOut, 0.15, 1e-6);
    EXPECT_NEAR(L.r.sim.LastTotals().drawUnmet, 0.15, 1e-6);
    EXPECT_NEAR(L.r.sim.LastTotals().in, 0.0, 1e-9);
    ExpectBalance(L.r.sim.LastTotals());
}

// Inundated cells ignore groundWaterInfluence entirely: no ground water, no `in`, no draw, no unmet.
TEST(HydrologyPipelineLocal, InundatedCellsIgnoreInfluence)
{
    LakeRig L;
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    Inputs in(L.n);
    in.influence[At(L.t, 1, 1)] = 0.7f;
    in.influence[At(L.t, 1, 2)] = -0.7f;
    L.Step(in);
    EXPECT_FLOAT_EQ(L.r.sim.Fields().groundWater[At(L.t, 1, 1)], 0.0f);
    EXPECT_FLOAT_EQ(L.r.sim.Fields().groundWater[At(L.t, 1, 2)], 0.0f);
    EXPECT_NEAR(L.r.sim.LastTotals().in, 0.0, 1e-9);
    EXPECT_NEAR(L.r.sim.LastTotals().drawOut, 0.0, 1e-9);
    EXPECT_NEAR(L.r.sim.LastTotals().drawUnmet, 0.0, 1e-9);
    ExpectBalance(L.r.sim.LastTotals());
}

// P2: glacierInput adds to glacier mass exactly once per Step, and counts as new water.
TEST(HydrologyPipelineLocal, GlacierInputAddsExactlyOnce)
{
    LakeRig L;
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    Inputs in(L.n);
    const uint32_t x = At(L.t, 6, 3);
    in.glacier[x] = 0.6f;
    L.Step(in);
    EXPECT_NEAR(L.r.sim.Fields().glacier[x], 0.6f, 1e-6);
    EXPECT_NEAR(L.r.sim.LastTotals().in, 0.6, 1e-6);
    EXPECT_NEAR(L.r.sim.LastTotals().glacierStore, 0.6, 1e-6);
    ExpectBalance(L.r.sim.LastTotals());
    L.Step(in);
    EXPECT_NEAR(L.r.sim.Fields().glacier[x], 1.2f, 1e-6);
    EXPECT_NEAR(L.r.sim.LastTotals().in, 0.6, 1e-6);
    ExpectBalance(L.r.sim.LastTotals());
}

// P2: no melt at or below glacier.melt_threshold.
TEST(HydrologyPipelineLocal, NoMeltAtOrBelowThreshold)
{
    for (float temperature : { 0.5f, 0.3f })
    {
        LakeRig L;
        L.r.params.glacierMeltThreshold = 0.5f;
        L.r.params.glacierMeltRate = 0.2f;
        ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
        const uint32_t x = At(L.t, 6, 3);
        L.r.F().glacier[x] = 10.0f;
        L.r.sim.RebaselineStorage();
        Inputs in(L.n);
        in.temp[x] = temperature;
        L.Step(in);
        EXPECT_FLOAT_EQ(L.r.sim.Fields().glacier[x], 10.0f) << "T " << temperature;
        EXPECT_FLOAT_EQ(L.r.sim.Fields().surfaceWater[x], 0.0f) << "T " << temperature;
        ExpectBalance(L.r.sim.LastTotals());
    }
}

// P2: melt = rate * (T - threshold) * (glacier + floor), taken from the mass (after this week's input) onto the surface.
TEST(HydrologyPipelineLocal, MeltFollowsTheFormulaOntoSurfaceWater)
{
    LakeRig L;
    L.r.params.glacierMeltThreshold = 0.4f;
    L.r.params.glacierMeltRate = 0.2f;
    L.r.params.freezeIceMeltFloor = 1.5f;
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    const uint32_t x = At(L.t, 6, 3);
    L.r.F().glacier[x] = 4.0f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    in.temp[x] = 0.9f;
    in.glacier[x] = 6.0f;   // mass 10 when the melt is computed
    L.Step(in);
    const double melt = 0.2 * (static_cast<double>(0.9f) - static_cast<double>(0.4f)) * (10.0 + 1.5);   // 1.15
    EXPECT_NEAR(L.r.sim.Fields().glacier[x], 10.0 - melt, 1e-5);
    EXPECT_NEAR(L.r.sim.Fields().surfaceWater[x], melt, 1e-5);
    EXPECT_NEAR(L.r.sim.LastTotals().in, 6.0, 1e-6);   // melt is not new water
    ExpectBalance(L.r.sim.LastTotals());
}

// P2: melt never exceeds the glacier mass.
TEST(HydrologyPipelineLocal, MeltNeverExceedsMass)
{
    LakeRig L;
    L.r.params.glacierMeltThreshold = 0.1f;
    L.r.params.glacierMeltRate = 5.0f;
    L.r.params.freezeIceMeltFloor = 1.0f;
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    const uint32_t x = At(L.t, 6, 3);
    L.r.F().glacier[x] = 0.2f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    in.temp[x] = 0.9f;
    L.Step(in);
    EXPECT_NEAR(L.r.sim.Fields().glacier[x], 0.0f, 1e-7);
    EXPECT_NEAR(L.r.sim.Fields().surfaceWater[x], 0.2f, 1e-6);
    ExpectBalance(L.r.sim.LastTotals());
}

// P2: melt on an inundated cell goes to the basin (this week), not to the cell's surface.
TEST(HydrologyPipelineLocal, MeltOnInundatedCellGoesToBasin)
{
    LakeRig L;
    L.r.params.glacierMeltThreshold = 0.4f;
    L.r.params.glacierMeltRate = 0.2f;
    L.r.params.freezeIceMeltFloor = 1.5f;
    L.r.params.basinEvapRate = 0.0f;   // the lake would otherwise evaporate part of the melt this week
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    const double s = L.r.params.basinDepthScale;
    const uint32_t x = At(L.t, 1, 2);
    L.r.F().glacier[x] = 2.0f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    in.temp[x] = 0.9f;
    L.Step(in);
    const double melt = 0.2 * (static_cast<double>(0.9f) - static_cast<double>(0.4f)) * (2.0 + 1.5);   // 0.35
    EXPECT_NEAR(L.r.sim.Fields().glacier[x], 2.0 - melt, 1e-5);
    EXPECT_FLOAT_EQ(L.r.sim.Fields().surfaceWater[x], 0.0f);
    EXPECT_NEAR(L.r.sim.Basins().volume[0], 3.0 * s + melt, 1e-4);
    ExpectBalance(L.r.sim.LastTotals());
}

// Determinism: a 40 x 20 grid (several fixed local chunks) with a lake, every input kind and melt, 12 weeks, bit-identical
// at 1, 2, 7 and 16 ranges, with the serial executor and with the reverse-order executor.
TEST(HydrologyPipelineLocal, InputsAndGlacierBitIdenticalAcrossExecutors)
{
    struct Snapshot
    {
        std::vector<float> surface, ground, glacier, volume;
        double in = 0.0, drawOut = 0.0, drawUnmet = 0.0;
    };
    auto run = [](Dia::ParallelExecutor::IParallelExecutor& ex) {
        Rig r;
        r.params.glacierMeltThreshold = 0.3f;
        r.params.glacierMeltRate = 0.1f;
        r.params.freezeIceMeltFloor = 1.0f;
        HydrologyTerrain t = TestGridDetail::BlankSized(40, 20);
        const float beds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
        TestGridDetail::AddColumnBasin(t, 3, 1, 4, beds, 9.0f, true);
        t = AllLand(std::move(t));
        EXPECT_TRUE(r.Init(t)) << r.err.AsCStr();
        const uint32_t n = 40 * 20;
        for (uint32_t c = 0; c < n; ++c)
        {
            r.F().glacier[c] = 1.0f + static_cast<float>(c % 5);
            if (c % 3 != 0) r.F().groundWater[c] = 0.02f * static_cast<float>(c % 4);   // some cells can pay a negative influence
        }
        r.sim.RebaselineStorage();
        Snapshot s;
        for (uint32_t w = 0; w < 12; ++w)
        {
            Inputs in(n);
            for (uint32_t c = 0; c < n; ++c)
            {
                in.water[c] = 0.01f * static_cast<float>((c * 7 + w * 3) % 11);
                in.temp[c] = static_cast<float>((c * 5 + w) % 10) / 10.0f;
                in.glacier[c] = (c % 17 == 0) ? 0.3f : 0.0f;
                in.extra[c] = (c % 13 == 0) ? 0.2f : ((c % 29 == 0) ? -0.1f : 0.0f);
                in.influence[c] = (c % 19 == 0) ? 0.05f : ((c % 23 == 0) ? -0.04f : 0.0f);
            }
            r.sim.Step(r.params, in.Make(), ex);
            s.in += r.sim.LastTotals().in;
            s.drawOut += r.sim.LastTotals().drawOut;
            s.drawUnmet += r.sim.LastTotals().drawUnmet;
            ExpectBalance(r.sim.LastTotals());
        }
        for (uint32_t c = 0; c < n; ++c)
        {
            s.surface.push_back(r.sim.Fields().surfaceWater[c]);
            s.ground.push_back(r.sim.Fields().groundWater[c]);
            s.glacier.push_back(r.sim.Fields().glacier[c]);
        }
        s.volume.push_back(r.sim.Basins().volume[0]);
        return s;
    };
    Dia::ParallelExecutor::SerialExecutor serial;
    const Snapshot ref = run(serial);
    EXPECT_GT(ref.in, 0.0);
    EXPECT_GT(ref.drawOut, 0.0);
    auto expectSame = [&](const Snapshot& s, const char* what) {
        auto same = [&](const std::vector<float>& a, const std::vector<float>& b) {
            return a.size() == b.size() && 0 == std::memcmp(a.data(), b.data(), a.size() * sizeof(float));
        };
        EXPECT_TRUE(same(s.surface, ref.surface)) << what;
        EXPECT_TRUE(same(s.ground, ref.ground)) << what;
        EXPECT_TRUE(same(s.glacier, ref.glacier)) << what;
        EXPECT_TRUE(same(s.volume, ref.volume)) << what;
        EXPECT_EQ(0, std::memcmp(&s.in, &ref.in, sizeof(double))) << what;
        EXPECT_EQ(0, std::memcmp(&s.drawOut, &ref.drawOut, sizeof(double))) << what;
        EXPECT_EQ(0, std::memcmp(&s.drawUnmet, &ref.drawUnmet, sizeof(double))) << what;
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
// Task 11: P1 freeze and thaw (AC 4, 4a). Expected values are hand arithmetic from the spec formulas.
// Routing is held still (no release, no lake evaporation) so the stores a test reads are the P1 result; P3 to P5 are not wired.
namespace
{
    struct FreezeRig : LakeRig
    {
        FreezeRig(float threshold, float thawTemp, float rate, float thawRate, float floor)
        {
            r.params.freezeThreshold = threshold;
            r.params.freezeThawTemp = thawTemp;
            r.params.freezeRate = rate;
            r.params.freezeThawRate = thawRate;
            r.params.freezeIceMeltFloor = floor;
            r.params.routingHillslopeRelease = 0.0f;
            r.params.routingReleaseMin = 0.0f;
            r.params.routingReleaseSlope = 0.0f;
            r.params.routingReleaseFloor = 0.0f;
            r.params.basinEvapRate = 0.0f;
        }
        uint32_t Cell() const { return At(t, 6, 3); }
        float Surface() { return r.sim.Fields().surfaceWater[Cell()]; }
        float River() { return r.sim.Fields().riverStore[Cell()]; }
        float Ice() { return r.sim.Fields().ice[Cell()]; }
    };
}

// Below the threshold the share rate * (threshold - T) / threshold of surface and river water moves to ice.
TEST(HydrologyPipelineFreeze, ShareBelowThresholdMovesToIce)
{
    FreezeRig L(0.4f, 0.5f, 0.5f, 0.3f, 0.01f);
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    L.r.F().surfaceWater[L.Cell()] = 2.0f;
    L.r.F().riverStore[L.Cell()] = 1.0f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    in.temp[L.Cell()] = 0.1f;
    L.Step(in);
    const double share = 0.5 * (0.4 - static_cast<double>(0.1f)) / 0.4;   // 0.375
    EXPECT_NEAR(L.Surface(), 2.0 * (1.0 - share), 1e-5);
    EXPECT_NEAR(L.River(), 1.0 * (1.0 - share), 1e-5);
    EXPECT_NEAR(L.Ice(), 3.0 * share, 1e-5);
    EXPECT_NEAR(L.r.sim.LastTotals().iceStore, 3.0 * share, 1e-5);
    ExpectBalance(L.r.sim.LastTotals());
}

// A colder cell freezes a larger share; at T = 0 the share is `rate`.
TEST(HydrologyPipelineFreeze, ColderFreezesMore)
{
    FreezeRig L(0.4f, 0.5f, 0.8f, 0.3f, 0.01f);
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    const uint32_t a = At(L.t, 6, 3), b = At(L.t, 7, 3);
    L.r.F().surfaceWater[a] = 1.0f;
    L.r.F().surfaceWater[b] = 1.0f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    in.temp[a] = 0.3f;
    in.temp[b] = 0.0f;
    L.Step(in);
    EXPECT_NEAR(L.r.sim.Fields().ice[a], 0.8 * (0.4 - static_cast<double>(0.3f)) / 0.4, 1e-5);
    EXPECT_NEAR(L.r.sim.Fields().ice[b], 0.8, 1e-6);
    ExpectBalance(L.r.sim.LastTotals());
}

// Frozen water is not routed: with a full release rate the liquid share leaves the cell, the ice stays.
TEST(HydrologyPipelineFreeze, FrozenShareIsNotRouted)
{
    FreezeRig L(0.4f, 0.5f, 0.5f, 0.3f, 0.01f);
    L.r.params.routingHillslopeRelease = 1.0f;
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    L.r.F().riverStore[L.Cell()] = 1.0f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    in.temp[L.Cell()] = 0.0f;   // share = rate = 0.5
    L.Step(in);
    EXPECT_NEAR(L.Ice(), 0.5f, 1e-6);
    EXPECT_NEAR(L.River(), 0.0f, 1e-6);   // the liquid 0.5 was released downstream
    EXPECT_NEAR(L.r.sim.LastTotals().iceStore, 0.5, 1e-6);
    ExpectBalance(L.r.sim.LastTotals());
}

// Hysteresis: nothing changes between the two temperatures; freeze and thaw act just outside each bound.
TEST(HydrologyPipelineFreeze, HysteresisBetweenBoundsNothingChanges)
{
    for (float temperature : { 0.25f, 0.28f, 0.35f })   // at the threshold, between, at thaw_temp
    {
        FreezeRig L(0.25f, 0.35f, 0.5f, 0.6f, 0.01f);
        ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
        L.r.F().surfaceWater[L.Cell()] = 2.0f;
        L.r.F().riverStore[L.Cell()] = 1.0f;
        L.r.F().ice[L.Cell()] = 0.7f;
        L.r.sim.RebaselineStorage();
        Inputs in(L.n);
        in.temp[L.Cell()] = temperature;
        L.Step(in);
        EXPECT_FLOAT_EQ(L.Surface(), 2.0f) << "T " << temperature;
        EXPECT_FLOAT_EQ(L.River(), 1.0f) << "T " << temperature;
        EXPECT_FLOAT_EQ(L.Ice(), 0.7f) << "T " << temperature;
        ExpectBalance(L.r.sim.LastTotals());
    }
}

TEST(HydrologyPipelineFreeze, JustInsideEachBoundActs)
{
    {
        FreezeRig L(0.25f, 0.35f, 0.5f, 0.6f, 0.01f);
        ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
        L.r.F().surfaceWater[L.Cell()] = 1.0f;
        L.r.sim.RebaselineStorage();
        Inputs in(L.n);
        in.temp[L.Cell()] = 0.249f;
        L.Step(in);
        const double share = 0.5 * (0.25 - static_cast<double>(0.249f)) / 0.25;
        EXPECT_GT(L.Ice(), 0.0f);
        EXPECT_NEAR(L.Ice(), share, 1e-6);
    }
    {
        FreezeRig L(0.25f, 0.35f, 0.5f, 0.6f, 0.01f);
        ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
        L.r.F().ice[L.Cell()] = 1.0f;
        L.r.sim.RebaselineStorage();
        Inputs in(L.n);
        in.temp[L.Cell()] = 0.351f;
        L.Step(in);
        const double melt = 0.6 * (static_cast<double>(0.351f) - static_cast<double>(0.35f)) * (1.0 + static_cast<double>(0.01f));
        EXPECT_GT(melt, 0.0);
        EXPECT_NEAR(L.Ice(), 1.0 - melt, 1e-6);
        EXPECT_NEAR(L.Surface(), melt, 1e-6);
    }
}

// Thaw: melt = min(ice, thaw_rate * (T - thaw_temp) * (ice + floor)) moves from ice to surface water.
TEST(HydrologyPipelineFreeze, ThawFollowsTheFormula)
{
    FreezeRig L(0.25f, 0.35f, 0.5f, 0.3f, 0.5f);
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    L.r.F().ice[L.Cell()] = 2.0f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    in.temp[L.Cell()] = 0.65f;
    L.Step(in);
    const double melt = 0.3 * (static_cast<double>(0.65f) - static_cast<double>(0.35f)) * (2.0 + 0.5);   // 0.225
    EXPECT_NEAR(L.Ice(), 2.0 - melt, 1e-5);
    EXPECT_NEAR(L.Surface(), melt, 1e-5);
    EXPECT_NEAR(L.r.sim.LastTotals().in, 0.0, 1e-9);   // thaw is not new water
    ExpectBalance(L.r.sim.LastTotals());
}

// Melt never exceeds the ice mass, and a thin last layer melts completely in finite weeks.
TEST(HydrologyPipelineFreeze, ThinLastLayerMeltsInFiniteTime)
{
    FreezeRig L(0.25f, 0.35f, 0.5f, 0.2f, 0.02f);
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    L.r.F().ice[L.Cell()] = 0.5f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    in.temp[L.Cell()] = 0.6f;
    uint32_t weeks = 0;
    float previous = L.Ice();
    while (L.Ice() > 0.0f && weeks < 400)
    {
        L.Step(in);
        ++weeks;
        EXPECT_LE(L.Ice(), previous);
        previous = L.Ice();
        ExpectBalance(L.r.sim.LastTotals());
    }
    EXPECT_FLOAT_EQ(L.Ice(), 0.0f);
    EXPECT_LT(weeks, 400u);
    EXPECT_NEAR(L.Surface(), 0.5f, 1e-5);
}

// A huge thaw rate melts everything at once (clamped to the ice mass).
TEST(HydrologyPipelineFreeze, MeltIsClampedToIce)
{
    FreezeRig L(0.25f, 0.35f, 0.5f, 1.0f, 1.0f);
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    L.r.F().ice[L.Cell()] = 0.3f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    in.temp[L.Cell()] = 3.0f;
    L.Step(in);
    EXPECT_FLOAT_EQ(L.Ice(), 0.0f);
    EXPECT_NEAR(L.Surface(), 0.3f, 1e-6);
    ExpectBalance(L.r.sim.LastTotals());
}

// freeze.threshold == thaw_temp is legal: below freezes, above melts, equal does nothing; no NaN.
TEST(HydrologyPipelineFreeze, ThresholdEqualToThawTemp)
{
    const float cases[3] = { 0.29f, 0.3f, 0.31f };
    for (float temperature : cases)
    {
        FreezeRig L(0.3f, 0.3f, 0.5f, 0.6f, 0.01f);
        ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
        L.r.F().surfaceWater[L.Cell()] = 1.0f;
        L.r.F().ice[L.Cell()] = 1.0f;
        L.r.sim.RebaselineStorage();
        Inputs in(L.n);
        in.temp[L.Cell()] = temperature;
        L.Step(in);
        EXPECT_FALSE(std::isnan(L.Ice()));
        EXPECT_FALSE(std::isnan(L.Surface()));
        if (temperature < 0.3f)
        {
            const double share = 0.5 * (static_cast<double>(0.3f) - static_cast<double>(temperature)) / static_cast<double>(0.3f);
            EXPECT_NEAR(L.Ice(), 1.0 + share, 1e-5);
            EXPECT_NEAR(L.Surface(), 1.0 - share, 1e-5);
        }
        else if (temperature > 0.3f)
        {
            const double melt = 0.6 * (static_cast<double>(temperature) - static_cast<double>(0.3f)) * (1.0 + 0.01);
            EXPECT_NEAR(L.Ice(), 1.0 - melt, 1e-5);
            EXPECT_NEAR(L.Surface(), 1.0 + melt, 1e-5);
        }
        else
        {
            EXPECT_FLOAT_EQ(L.Ice(), 1.0f);
            EXPECT_FLOAT_EQ(L.Surface(), 1.0f);
        }
        ExpectBalance(L.r.sim.LastTotals());
    }
}

// freeze.threshold == 0 must not divide by zero: T < 0 is colder than the threshold, so the full rate freezes.
TEST(HydrologyPipelineFreeze, ZeroThresholdDoesNotDivideByZero)
{
    FreezeRig L(0.0f, 0.1f, 0.4f, 0.6f, 0.01f);
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    L.r.F().surfaceWater[L.Cell()] = 1.0f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    in.temp[L.Cell()] = -0.2f;
    L.Step(in);
    EXPECT_FALSE(std::isnan(L.Ice()));
    EXPECT_NEAR(L.Ice(), 0.4f, 1e-6);
    EXPECT_NEAR(L.Surface(), 0.6f, 1e-6);
    ExpectBalance(L.r.sim.LastTotals());
}

// A null temperature array reads as 0 (colder than any positive threshold).
TEST(HydrologyPipelineFreeze, NullTemperatureIsZero)
{
    FreezeRig L(0.4f, 0.5f, 0.5f, 0.3f, 0.01f);
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    L.r.F().surfaceWater[L.Cell()] = 1.0f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    WaterInput w = in.Make();
    w.temperature = nullptr;
    Dia::ParallelExecutor::SerialExecutor ex;
    L.r.sim.Step(L.r.params, w, ex);
    EXPECT_NEAR(L.Ice(), 0.5f, 1e-6);   // T = 0: share = rate
    EXPECT_NEAR(L.Surface(), 0.5f, 1e-6);
    ExpectBalance(L.r.sim.LastTotals());
}

// Ocean cells are untouched; inundated cells take no cell ice.
TEST(HydrologyPipelineFreeze, OceanAndInundatedCellsKeepNoIce)
{
    HydrologyTerrain t = AllLand(MakeBasinWithInflowAndOutflow());
    const uint32_t sea = At(t, 5, 5);
    Dia::Core::Containers::DynamicArray<uint32_t> cells;
    cells.Reserve(4);
    cells.Add(sea);
    Rig r;
    MarkOcean(t, cells, r.ocean);
    r.params.freezeThreshold = 0.4f;
    r.params.freezeRate = 0.5f;
    r.params.basinEvapRate = 0.0f;
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    SetLake(r, 3.0 * r.params.basinDepthScale);
    const uint32_t n = static_cast<uint32_t>(t.width) * t.height;
    r.F().surfaceWater[sea] = 1.0f;
    r.F().surfaceWater[At(t, 1, 2)] = 1.0f;
    r.sim.RebaselineStorage();
    Inputs in(n);   // T = 0 everywhere
    Dia::ParallelExecutor::SerialExecutor ex;
    r.sim.Step(r.params, in.Make(), ex);
    EXPECT_FLOAT_EQ(r.sim.Fields().ice[sea], 0.0f);
    EXPECT_FLOAT_EQ(r.sim.Fields().ice[At(t, 1, 2)], 0.0f);
    EXPECT_FLOAT_EQ(r.sim.Fields().ice[At(t, 6, 3)], 0.0f);   // nothing to freeze there
    EXPECT_EQ(r.sim.Fields().ice[At(t, 1, 2)], 0.0f);
}

// AC 4a: below the threshold on average the basin ice fraction rises at freeze.rate per week, clamps at 1, and the
// volume never changes.
TEST(HydrologyPipelineFreeze, BasinIceRisesAndClampsVolumeUnchanged)
{
    FreezeRig L(0.25f, 0.35f, 0.4f, 0.3f, 0.01f);
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    const float volume = L.r.sim.Basins().volume[0];
    Inputs in(L.n);
    in.temp[At(L.t, 1, 1)] = 0.1f;
    in.temp[At(L.t, 1, 2)] = 0.1f;
    in.temp[At(L.t, 1, 3)] = 0.1f;
    in.temp[At(L.t, 1, 4)] = 0.5f;   // mean 0.2 < 0.25 although one cell is warm
    const float expected[4] = { 0.4f, 0.8f, 1.0f, 1.0f };
    for (float e : expected)
    {
        L.Step(in);
        EXPECT_NEAR(L.r.sim.Basins().iceFraction[0], e, 1e-6);
        EXPECT_FLOAT_EQ(L.r.sim.Basins().volume[0], volume);
        EXPECT_GE(L.r.sim.Basins().iceFraction[0], 0.0f);
        EXPECT_LE(L.r.sim.Basins().iceFraction[0], 1.0f);
        ExpectBalance(L.r.sim.LastTotals());
    }
}

// AC 4a: above thaw_temp the fraction falls at thaw_rate, clamps at 0; between the bounds it holds.
TEST(HydrologyPipelineFreeze, BasinIceFallsClampsAndHolds)
{
    FreezeRig L(0.25f, 0.35f, 0.4f, 0.3f, 0.01f);
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    const float volume = L.r.sim.Basins().volume[0];
    HT::MutableBasins(L.r.sim).iceFraction[0] = 0.5f;
    Inputs mid(L.n), warm(L.n);
    for (uint32_t y = 1; y <= 4; ++y)
    {
        mid.temp[At(L.t, 1, y)] = 0.3f;
        warm.temp[At(L.t, 1, y)] = 0.6f;
    }
    L.Step(mid);
    EXPECT_FLOAT_EQ(L.r.sim.Basins().iceFraction[0], 0.5f);
    L.Step(warm);
    EXPECT_NEAR(L.r.sim.Basins().iceFraction[0], 0.2f, 1e-6);
    L.Step(warm);
    EXPECT_NEAR(L.r.sim.Basins().iceFraction[0], 0.0f, 1e-6);
    L.Step(warm);
    EXPECT_FLOAT_EQ(L.r.sim.Basins().iceFraction[0], 0.0f);
    EXPECT_FLOAT_EQ(L.r.sim.Basins().volume[0], volume);
}

// AC 4a: with no inundated cells the fraction falls (whatever the temperature).
TEST(HydrologyPipelineFreeze, BasinWithNoInundatedCellsFalls)
{
    FreezeRig L(0.25f, 0.35f, 0.4f, 0.3f, 0.01f);
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    HT::MutableBasins(L.r.sim).volume[0] = 0.0f;
    HT::MutableBasins(L.r.sim).level[0] = 0.0f;   // below every bed
    HT::MutableBasins(L.r.sim).iceFraction[0] = 0.5f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);   // T = 0 is below the threshold, but there is no water to freeze
    L.Step(in);
    EXPECT_NEAR(L.r.sim.Basins().iceFraction[0], 0.2f, 1e-6);
    EXPECT_FLOAT_EQ(L.r.sim.Basins().volume[0], 0.0f);
}

// Determinism: a 40 x 20 grid with a lake and mixed hot/cold temperatures, 14 weeks, bit-identical at 1, 2, 7, 16 ranges,
// serial and reverse.
TEST(HydrologyPipelineFreeze, BitIdenticalAcrossExecutors)
{
    struct Snapshot
    {
        std::vector<float> surface, river, ice, iceFraction, volume;
    };
    auto run = [](Dia::ParallelExecutor::IParallelExecutor& ex) {
        Rig r;
        r.params.freezeThreshold = 0.3f;
        r.params.freezeThawTemp = 0.4f;
        r.params.freezeRate = 0.35f;
        r.params.freezeThawRate = 0.25f;
        r.params.freezeIceMeltFloor = 0.05f;
        HydrologyTerrain t = TestGridDetail::BlankSized(40, 20);
        const float beds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
        TestGridDetail::AddColumnBasin(t, 3, 1, 4, beds, 9.0f, true);
        t = AllLand(std::move(t));
        EXPECT_TRUE(r.Init(t)) << r.err.AsCStr();
        const uint32_t n = 40 * 20;
        for (uint32_t c = 0; c < n; ++c)
        {
            r.F().surfaceWater[c] = 0.1f * static_cast<float>(c % 7);
            r.F().riverStore[c] = 0.05f * static_cast<float>(c % 5);
            r.F().ice[c] = 0.2f * static_cast<float>(c % 3);
        }
        r.sim.RebaselineStorage();
        for (uint32_t w = 0; w < 14; ++w)
        {
            Inputs in(n);
            for (uint32_t c = 0; c < n; ++c) in.temp[c] = static_cast<float>((c * 3 + w * 2) % 10) / 20.0f + (w < 7 ? 0.0f : 0.2f);
            r.sim.Step(r.params, in.Make(), ex);
            ExpectBalance(r.sim.LastTotals());
        }
        Snapshot s;
        for (uint32_t c = 0; c < n; ++c)
        {
            s.surface.push_back(r.sim.Fields().surfaceWater[c]);
            s.river.push_back(r.sim.Fields().riverStore[c]);
            s.ice.push_back(r.sim.Fields().ice[c]);
        }
        s.iceFraction.push_back(r.sim.Basins().iceFraction[0]);
        s.volume.push_back(r.sim.Basins().volume[0]);
        return s;
    };
    Dia::ParallelExecutor::SerialExecutor serial;
    const Snapshot ref = run(serial);
    float iceSum = 0.0f;
    for (float v : ref.ice) iceSum += v;
    EXPECT_GT(iceSum, 0.0f);
    auto expectSame = [&](const Snapshot& s, const char* what) {
        auto same = [&](const std::vector<float>& a, const std::vector<float>& b) {
            return a.size() == b.size() && 0 == std::memcmp(a.data(), b.data(), a.size() * sizeof(float));
        };
        EXPECT_TRUE(same(s.surface, ref.surface)) << what;
        EXPECT_TRUE(same(s.river, ref.river)) << what;
        EXPECT_TRUE(same(s.ice, ref.ice)) << what;
        EXPECT_TRUE(same(s.iceFraction, ref.iceFraction)) << what;
        EXPECT_TRUE(same(s.volume, ref.volume)) << what;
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
// Task 12: P3 infiltration, percolation, springs (AC 6). Expected values are hand arithmetic from the spec formulas:
//   infil = min(surfaceWater, rate, cap - soil), rate * frozen_ground_factor when T < freeze.threshold;
//   perc = percolation_rate * max(0, soil - field_capacity * cap); ground > gw_capacity: the excess returns to surfaceWater.
// Routing is held still, every cell is one biome with soilDepthMult `mult`, and the weather is warm unless a test says so.
namespace
{
    struct SoilRig : LakeRig
    {
        BiomeIndex biome = kNoBiome;
        float mult = 1.0f;
        SoilRig()
        {
            const HydrologyParameters shipped = MakeTestParameters(T::ShippedBiomeRegistry());
            std::memcpy(r.params.infilRate, shipped.infilRate, sizeof(r.params.infilRate));
            r.params.routingHillslopeRelease = 0.0f;
            r.params.routingReleaseMin = 0.0f;
            r.params.routingReleaseSlope = 0.0f;
            r.params.routingReleaseFloor = 0.0f;
            r.params.basinEvapRate = 0.0f;
        }
        bool InitBiome(BiomeIndex b, float depthMult)
        {
            biome = b;
            mult = depthMult;
            t = MakeBasinWithInflowAndOutflow();
            for (uint32_t i = 0; i < t.biome.Size(); ++i) { t.biome[i] = b; t.soilDepthMult[i] = depthMult; }
            n = static_cast<uint32_t>(t.width) * t.height;
            if (!r.Init(t)) return false;
            SetLake(r, 3.0 * r.params.basinDepthScale);
            return true;
        }
        uint32_t Cell() const { return At(t, 6, 3); }
        double Cap() const { return static_cast<double>(r.params.soilCapacity[biome]) * mult; }
        double Rate() const { return static_cast<double>(r.params.infilRate[biome]); }
        Inputs Warm() const
        {
            Inputs in(n);
            std::fill(in.temp.begin(), in.temp.end(), 0.9f);
            return in;
        }
        void Seed(float surface, float soil, float ground)
        {
            r.F().surfaceWater[Cell()] = surface;
            r.F().soilMoisture[Cell()] = soil;
            r.F().groundWater[Cell()] = ground;
            r.sim.RebaselineStorage();
        }
        float Soil() { return r.sim.Fields().soilMoisture[Cell()]; }
        float Ground() { return r.sim.Fields().groundWater[Cell()]; }
        float Surface() { return r.sim.Fields().surfaceWater[Cell()]; }
        // Land biomes that hold soil (Ocean and Lake have zero capacity and zero rate).
        static std::vector<BiomeIndex> SoilBiomes(const HydrologyParameters& p)
        {
            std::vector<BiomeIndex> out;
            for (BiomeIndex b = 0; b < T::ShippedBiomeRegistry().Count(); ++b)
                if (p.soilCapacity[b] > 0.0f && p.infilRate[b] > 0.0f) out.push_back(b);
            return out;
        }
    };
}

// One value per biome: plenty of surface water, empty soil, warm. Soil takes min(rate, cap); the rest of the soil
// (above field capacity) percolates at percolation_rate in the same pass.
TEST(HydrologyPipelineSoil, EveryBiomeInfiltratesAtItsOwnRateAndCapacity)
{
    SoilRig probe;
    const std::vector<BiomeIndex> biomes = SoilRig::SoilBiomes(probe.r.params);
    ASSERT_GE(biomes.size(), 3u);
    for (BiomeIndex b : biomes)
    {
        SoilRig L;
        ASSERT_TRUE(L.InitBiome(b, 1.0f)) << L.r.err.AsCStr();
        L.Seed(100.0f, 0.0f, 0.0f);
        L.Step(L.Warm());
        const double infil = std::min({ 100.0, L.Rate(), L.Cap() });
        const double fc = static_cast<double>(L.r.params.soilFieldCapacity) * L.Cap();
        const double perc = static_cast<double>(L.r.params.soilPercolationRate) * std::max(0.0, infil - fc);
        EXPECT_NEAR(L.Soil(), infil - perc, 1e-5) << "biome " << T::ShippedBiomeRegistry().Name(b);
        EXPECT_NEAR(L.Ground(), perc, 1e-5) << "biome " << T::ShippedBiomeRegistry().Name(b);
        EXPECT_NEAR(L.Surface(), 100.0 - infil, 1e-4) << "biome " << T::ShippedBiomeRegistry().Name(b);
        ExpectBalance(L.r.sim.LastTotals());
    }
}

// Soil fills to its capacity and no further, and surface water that does not fit stays on the surface.
TEST(HydrologyPipelineSoil, FillsToCapacityAndNoFurther)
{
    SoilRig L;
    const BiomeIndex b = SoilRig::SoilBiomes(L.r.params).front();
    L.r.params.soilPercolationRate = 0.0f;
    L.r.params.infilRate[b] = 10.0f * L.r.params.soilCapacity[b];   // the rate is not the limit
    ASSERT_TRUE(L.InitBiome(b, 1.0f)) << L.r.err.AsCStr();
    const double cap = L.Cap();
    L.Seed(static_cast<float>(cap) + 3.0f, static_cast<float>(cap) - 0.25f, 0.0f);
    L.Step(L.Warm());
    EXPECT_NEAR(L.Soil(), cap, 1e-5);
    EXPECT_NEAR(L.Surface(), cap + 3.0 - 0.25, 1e-4) << "only the 0.25 that fits leaves the surface";
    ExpectBalance(L.r.sim.LastTotals());
}

// Frozen ground (T < freeze.threshold) takes only frozen_ground_factor of the rate.
TEST(HydrologyPipelineSoil, FrozenGroundTakesTheFactorOfTheRate)
{
    SoilRig L;
    const BiomeIndex b = SoilRig::SoilBiomes(L.r.params).front();
    L.r.params.soilPercolationRate = 0.0f;
    L.r.params.soilFrozenGroundFactor = 0.25f;
    ASSERT_TRUE(L.InitBiome(b, 1.0f)) << L.r.err.AsCStr();
    L.Seed(100.0f, 0.0f, 0.0f);
    Inputs in = L.Warm();
    in.temp[L.Cell()] = L.r.params.freezeThreshold - 0.01f;   // below: frozen
    in.temp[At(L.t, 7, 3)] = L.r.params.freezeThreshold;      // at the threshold: not frozen
    L.r.F().surfaceWater[At(L.t, 7, 3)] = 100.0f;
    L.r.sim.RebaselineStorage();
    L.Step(in);
    EXPECT_NEAR(L.Soil(), 0.25 * std::min(L.Rate(), L.Cap()), 1e-6);
    EXPECT_NEAR(L.r.sim.Fields().soilMoisture[At(L.t, 7, 3)], std::min(L.Rate(), L.Cap()), 1e-6);
    ExpectBalance(L.r.sim.LastTotals());
}

// Percolation: nothing at or below field capacity; above it percolation_rate of the excess moves to ground water.
TEST(HydrologyPipelineSoil, PercolationThresholdAndRate)
{
    SoilRig L;
    const BiomeIndex b = SoilRig::SoilBiomes(L.r.params).front();
    L.r.params.soilFieldCapacity = 0.5f;
    L.r.params.soilPercolationRate = 0.2f;
    ASSERT_TRUE(L.InitBiome(b, 1.0f)) << L.r.err.AsCStr();
    const double cap = L.Cap();
    const uint32_t atFc = L.Cell(), above = At(L.t, 7, 3);
    L.r.F().soilMoisture[atFc] = static_cast<float>(0.5 * cap);
    L.r.F().soilMoisture[above] = static_cast<float>(0.9 * cap);
    L.r.sim.RebaselineStorage();
    L.Step(L.Warm());
    EXPECT_NEAR(L.r.sim.Fields().soilMoisture[atFc], 0.5 * cap, 1e-6);
    EXPECT_FLOAT_EQ(L.r.sim.Fields().groundWater[atFc], 0.0f);
    const double excess = 0.9 * cap - 0.5 * cap;
    EXPECT_NEAR(L.r.sim.Fields().groundWater[above], 0.2 * excess, 1e-5);
    EXPECT_NEAR(L.r.sim.Fields().soilMoisture[above], 0.9 * cap - 0.2 * excess, 1e-5);
    ExpectBalance(L.r.sim.LastTotals());
}

// Springs: ground water above gw_capacity returns as surface water and ground water is set to the capacity.
TEST(HydrologyPipelineSoil, SpringsReturnTheExcessToSurface)
{
    SoilRig L;
    const BiomeIndex b = SoilRig::SoilBiomes(L.r.params).front();
    L.r.params.soilGwCapacity = 1.5f;
    ASSERT_TRUE(L.InitBiome(b, 1.0f)) << L.r.err.AsCStr();
    const uint32_t below = At(L.t, 7, 3);
    L.Seed(0.0f, 0.0f, 2.25f);
    L.r.F().groundWater[below] = 1.5f;   // exactly at the capacity: nothing returns
    L.r.sim.RebaselineStorage();
    L.Step(L.Warm());
    EXPECT_FLOAT_EQ(L.Ground(), 1.5f);
    EXPECT_NEAR(L.Surface(), 0.75, 1e-6);
    EXPECT_FLOAT_EQ(L.r.sim.Fields().groundWater[below], 1.5f);
    EXPECT_FLOAT_EQ(L.r.sim.Fields().surfaceWater[below], 0.0f);
    ExpectBalance(L.r.sim.LastTotals());
}

// A spring's water was in ground water before percolation: percolation can push ground water over the capacity in one pass.
TEST(HydrologyPipelineSoil, PercolationIntoFullGroundWaterSprings)
{
    SoilRig L;
    const BiomeIndex b = SoilRig::SoilBiomes(L.r.params).front();
    L.r.params.soilGwCapacity = 1.0f;
    L.r.params.soilFieldCapacity = 0.0f;
    L.r.params.soilPercolationRate = 0.5f;
    ASSERT_TRUE(L.InitBiome(b, 1.0f)) << L.r.err.AsCStr();
    L.Seed(0.0f, static_cast<float>(L.Cap()), 0.8f);
    L.Step(L.Warm());
    const double perc = 0.5 * L.Cap();
    EXPECT_FLOAT_EQ(L.Ground(), 1.0f);
    EXPECT_NEAR(L.Surface(), 0.8 + perc - 1.0, 1e-5);
    EXPECT_NEAR(L.Soil(), L.Cap() - perc, 1e-5);
    ExpectBalance(L.r.sim.LastTotals());
}

// Inundated cells hold no land stores: P3 leaves them alone. Ocean cells too.
TEST(HydrologyPipelineSoil, InundatedAndOceanCellsAreUntouched)
{
    HydrologyTerrain t = MakeBasinWithInflowAndOutflow();
    SoilRig probe;
    const BiomeIndex b = SoilRig::SoilBiomes(probe.r.params).front();
    for (uint32_t i = 0; i < t.biome.Size(); ++i) t.biome[i] = b;
    const uint32_t sea = At(t, 5, 5);
    Dia::Core::Containers::DynamicArray<uint32_t> cells;
    cells.Reserve(4);
    cells.Add(sea);
    SoilRig L;
    MarkOcean(t, cells, L.r.ocean);
    ASSERT_TRUE(L.r.Init(t)) << L.r.err.AsCStr();
    SetLake(L.r, 3.0 * L.r.params.basinDepthScale);
    L.t = t;
    L.n = static_cast<uint32_t>(t.width) * t.height;
    L.r.F().surfaceWater[sea] = 1.0f;
    L.r.F().surfaceWater[At(t, 1, 2)] = 1.0f;
    L.r.sim.RebaselineStorage();
    L.Step(L.Warm());
    EXPECT_FLOAT_EQ(L.r.sim.Fields().soilMoisture[sea], 0.0f);
    EXPECT_FLOAT_EQ(L.r.sim.Fields().groundWater[sea], 0.0f);
    EXPECT_FLOAT_EQ(L.r.sim.Fields().surfaceWater[sea], 1.0f);
    for (uint32_t y = 1; y <= 4; ++y)
    {
        EXPECT_FLOAT_EQ(L.r.sim.Fields().soilMoisture[At(t, 1, y)], 0.0f) << "row " << y;
        EXPECT_FLOAT_EQ(L.r.sim.Fields().groundWater[At(t, 1, y)], 0.0f) << "row " << y;
    }
    ExpectBalance(L.r.sim.LastTotals());
}

// The same biome with soilDepthMult 1.0 and 0.4 caps at 1.0x and 0.4x the capacity.
TEST(HydrologyPipelineSoil, SoilDepthMultiplierScalesTheCapacity)
{
    for (float mult : { 1.0f, 0.4f })
    {
        SoilRig L;
        const BiomeIndex b = SoilRig::SoilBiomes(L.r.params).front();
        L.r.params.soilPercolationRate = 0.0f;
        L.r.params.infilRate[b] = 10.0f * L.r.params.soilCapacity[b];
        ASSERT_TRUE(L.InitBiome(b, mult)) << L.r.err.AsCStr();
        L.Seed(100.0f, 0.0f, 0.0f);
        L.Step(L.Warm());
        EXPECT_NEAR(L.Soil(), static_cast<double>(L.r.params.soilCapacity[b]) * static_cast<double>(mult), 1e-5) << "mult " << mult;
        ExpectBalance(L.r.sim.LastTotals());
    }
}

// Determinism: 40 x 20 grid (several local chunks), mixed biomes and depth multipliers, warm and cold cells, 14 weeks,
// bit-identical at 1, 2, 7, 16 ranges, serial and reverse. The balance closes every week.
TEST(HydrologyPipelineSoil, BitIdenticalAcrossExecutors)
{
    struct Snapshot
    {
        std::vector<float> surface, soil, ground;
    };
    auto run = [](Dia::ParallelExecutor::IParallelExecutor& ex) {
        SoilRig L;
        const std::vector<BiomeIndex> biomes = SoilRig::SoilBiomes(L.r.params);
        L.r.params.soilGwCapacity = 0.6f;
        HydrologyTerrain t = TestGridDetail::BlankSized(40, 20);
        const float beds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
        TestGridDetail::AddColumnBasin(t, 3, 1, 4, beds, 9.0f, true);
        const uint32_t n = 40 * 20;
        for (uint32_t c = 0; c < n; ++c)
        {
            t.biome[c] = biomes[c % biomes.size()];
            t.soilDepthMult[c] = 0.4f + 0.2f * static_cast<float>(c % 4);
        }
        EXPECT_TRUE(L.r.Init(t)) << L.r.err.AsCStr();
        for (uint32_t c = 0; c < n; ++c)
        {
            L.r.F().soilMoisture[c] = 0.05f * static_cast<float>(c % 9);
            L.r.F().groundWater[c] = 0.1f * static_cast<float>(c % 7);
        }
        L.r.sim.RebaselineStorage();
        for (uint32_t w = 0; w < 14; ++w)
        {
            Inputs in(n);
            for (uint32_t c = 0; c < n; ++c)
            {
                in.water[c] = 0.03f * static_cast<float>((c * 7 + w * 3) % 13);
                in.temp[c] = static_cast<float>((c * 3 + w) % 10) / 20.0f;   // 0 to 0.45, the threshold is inside the range
            }
            L.r.sim.Step(L.r.params, in.Make(), ex);
            ExpectBalance(L.r.sim.LastTotals());
        }
        Snapshot s;
        for (uint32_t c = 0; c < n; ++c)
        {
            s.surface.push_back(L.r.sim.Fields().surfaceWater[c]);
            s.soil.push_back(L.r.sim.Fields().soilMoisture[c]);
            s.ground.push_back(L.r.sim.Fields().groundWater[c]);
        }
        return s;
    };
    Dia::ParallelExecutor::SerialExecutor serial;
    const Snapshot ref = run(serial);
    double soilSum = 0.0, groundSum = 0.0;
    for (float v : ref.soil) soilSum += v;
    for (float v : ref.ground) groundSum += v;
    EXPECT_GT(soilSum, 0.0);
    EXPECT_GT(groundSum, 0.0);
    auto expectSame = [&](const Snapshot& s, const char* what) {
        auto same = [&](const std::vector<float>& a, const std::vector<float>& b) {
            return a.size() == b.size() && 0 == std::memcmp(a.data(), b.data(), a.size() * sizeof(float));
        };
        EXPECT_TRUE(same(s.surface, ref.surface)) << what;
        EXPECT_TRUE(same(s.soil, ref.soil)) << what;
        EXPECT_TRUE(same(s.ground, ref.ground)) << what;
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
// Task 13: P4 ET and sinks (AC 7, 8, 26 array contract, AC 3 sink half). Expected values are hand arithmetic from the spec:
//   etSoil = min(soil, et_rate * T * veg_factor[biome] * etMultiplier * soil);  etSurface = min(surface, surface_rate * T * surface)
//   (the surface term ignores the multiplier); draw (sinks.draw + negative extraWater) comes from surface, then soil, never
//   riverStore, clipped to what is there, the rest reported in drawUnmet; a draw on an inundated cell is entirely unmet.
// ET runs on the stores P3 leaves (infil_rate is zero here, so they are the seeded ones); routing is held still.
// The sum-of-providers and product-of-multipliers properties are tested at the application adapter (AC 26); the pipeline only sees
// the already-combined arrays, so no test here.
namespace
{
    struct EtRig : LakeRig
    {
        BiomeIndex a = kNoBiome, b = kNoBiome;   // every cell is biome a except (7,3), which is biome b
        EtRig()
        {
            r.params.routingHillslopeRelease = 0.0f;
            r.params.routingReleaseMin = 0.0f;
            r.params.routingReleaseSlope = 0.0f;
            r.params.routingReleaseFloor = 0.0f;
            r.params.basinEvapRate = 0.0f;
            r.params.soilPercolationRate = 0.0f;   // P3 would move soil above field capacity to ground water
            r.params.evapEtRate = 0.5f;
            r.params.evapSurfaceRate = 0.2f;
            const std::vector<BiomeIndex> biomes = Land(r.params);
            a = biomes[0];
            b = biomes[1];
            r.params.vegFactor[a] = 0.4f;
            r.params.vegFactor[b] = 1.0f;
        }
        static std::vector<BiomeIndex> Land(const HydrologyParameters& p)
        {
            std::vector<BiomeIndex> out;
            for (BiomeIndex x = 0; x < T::ShippedBiomeRegistry().Count(); ++x)
                if (p.soilCapacity[x] > 0.0f) out.push_back(x);
            return out;
        }
        bool InitEt()
        {
            t = MakeBasinWithInflowAndOutflow();
            for (uint32_t i = 0; i < t.biome.Size(); ++i) t.biome[i] = a;
            t.biome[At(t, 7, 3)] = b;
            n = static_cast<uint32_t>(t.width) * t.height;
            if (!r.Init(t)) return false;
            SetLake(r, 3.0 * r.params.basinDepthScale);
            return true;
        }
        uint32_t A() const { return At(t, 6, 3); }
        uint32_t B() const { return At(t, 7, 3); }
        void Seed(uint32_t c, float surface, float soil, float river = 0.0f)
        {
            r.F().surfaceWater[c] = surface;
            r.F().soilMoisture[c] = soil;
            r.F().riverStore[c] = river;
            r.sim.RebaselineStorage();
        }
        const HydrologyFields& Fl() { return r.sim.Fields(); }
        const WaterTotals& Tot() { return r.sim.LastTotals(); }
        // One Step with per-cell temperature, optional multiplier / draw / extra arrays.
        void StepWith(Inputs& in, const std::vector<float>* mult = nullptr, const std::vector<float>* draw = nullptr)
        {
            WaterInput w = in.Make();
            if (mult) w.sinks.etMultiplier = mult->data();
            if (draw) w.sinks.draw = draw->data();
            Dia::ParallelExecutor::SerialExecutor ex;
            r.sim.Step(r.params, w, ex);
        }
    };
}

TEST(HydrologyPipelineEt, ZeroTemperatureGivesExactlyZeroEt)
{
    EtRig L;
    ASSERT_TRUE(L.InitEt()) << L.r.err.AsCStr();
    L.Seed(L.A(), 1.0f, 2.0f);
    Inputs in(L.n);   // T = 0
    L.StepWith(in);
    EXPECT_EQ(L.Fl().surfaceWater[L.A()], 1.0f);
    EXPECT_EQ(L.Fl().soilMoisture[L.A()], 2.0f);
    EXPECT_EQ(L.Tot().etOut, 0.0);
    ExpectBalance(L.Tot());
}

TEST(HydrologyPipelineEt, SoilEtScalesWithVegFactorOfTheBiome)
{
    EtRig L;
    ASSERT_TRUE(L.InitEt()) << L.r.err.AsCStr();
    L.Seed(L.A(), 0.0f, 2.0f);
    L.r.F().soilMoisture[L.B()] = 2.0f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    in.temp[L.A()] = in.temp[L.B()] = 0.8f;
    L.StepWith(in);
    const double T8 = static_cast<double>(0.8f);
    const double lossA = 0.5 * T8 * 0.4 * 2.0;   // 0.32
    const double lossB = 0.5 * T8 * 1.0 * 2.0;   // 0.8
    EXPECT_NEAR(L.Fl().soilMoisture[L.A()], 2.0 - lossA, 1e-5);
    EXPECT_NEAR(L.Fl().soilMoisture[L.B()], 2.0 - lossB, 1e-5);
    EXPECT_NEAR(L.Tot().etOut, lossA + lossB, 1e-5);
    ExpectBalance(L.Tot());
}

TEST(HydrologyPipelineEt, EtMultiplierTwoRemovesTwiceTheNeutralEt)
{
    double neutralLoss = 0.0;
    for (float m : { 1.0f, 2.0f })
    {
        EtRig L;
        ASSERT_TRUE(L.InitEt()) << L.r.err.AsCStr();
        L.Seed(L.B(), 0.0f, 3.0f);
        Inputs in(L.n);
        in.temp[L.B()] = 0.5f;
        std::vector<float> mult(L.n, 1.0f);
        mult[L.B()] = m;
        L.StepWith(in, &mult);
        const double loss = 3.0 - static_cast<double>(L.Fl().soilMoisture[L.B()]);
        EXPECT_NEAR(loss, 0.5 * 0.5 * 1.0 * m * 3.0, 1e-5) << "mult " << m;   // 0.75 * m
        EXPECT_NEAR(L.Tot().etOut, loss, 1e-6);
        if (m == 1.0f) neutralLoss = loss;
        else EXPECT_NEAR(loss, 2.0 * neutralLoss, 1e-5);
        ExpectBalance(L.Tot());
    }
}

TEST(HydrologyPipelineEt, EtMultiplierIsClippedToWhatIsStored)
{
    EtRig L;
    ASSERT_TRUE(L.InitEt()) << L.r.err.AsCStr();
    L.r.params.evapEtRate = 0.6f;
    L.Seed(L.B(), 0.0f, 3.0f);
    Inputs in(L.n);
    in.temp[L.B()] = 0.9f;   // 0.6 * 0.9 = 0.54 of the soil; x2 = 1.08 > 1: clipped
    std::vector<float> mult(L.n, 1.0f);
    mult[L.B()] = 2.0f;
    L.StepWith(in, &mult);
    EXPECT_NEAR(L.Fl().soilMoisture[L.B()], 0.0f, 1e-6);
    EXPECT_NEAR(L.Tot().etOut, 3.0, 1e-5);
    ExpectBalance(L.Tot());
}

TEST(HydrologyPipelineEt, SurfaceEvaporationIgnoresTheMultiplier)
{
    for (float m : { 1.0f, 3.0f })
    {
        EtRig L;
        ASSERT_TRUE(L.InitEt()) << L.r.err.AsCStr();
        L.Seed(L.A(), 1.0f, 0.0f);
        Inputs in(L.n);
        in.temp[L.A()] = 0.5f;
        std::vector<float> mult(L.n, 1.0f);
        mult[L.A()] = m;
        L.StepWith(in, &mult);
        EXPECT_NEAR(L.Fl().surfaceWater[L.A()], 1.0 - 0.2 * 0.5 * 1.0, 1e-6) << "mult " << m;
        EXPECT_NEAR(L.Tot().etOut, 0.1, 1e-6);
        ExpectBalance(L.Tot());
    }
}

TEST(HydrologyPipelineEt, DrawComesFromSurfaceThenSoilNeverRiverStore)
{
    EtRig L;
    ASSERT_TRUE(L.InitEt()) << L.r.err.AsCStr();
    L.Seed(L.A(), 0.3f, 0.5f, 0.7f);
    Inputs in(L.n);   // T = 0: no ET
    std::vector<float> draw(L.n, 0.0f);
    draw[L.A()] = 0.6f;
    L.StepWith(in, nullptr, &draw);
    EXPECT_NEAR(L.Fl().surfaceWater[L.A()], 0.0f, 1e-6);
    EXPECT_NEAR(L.Fl().soilMoisture[L.A()], 0.2f, 1e-6);
    EXPECT_EQ(L.Fl().riverStore[L.A()], 0.7f);
    EXPECT_NEAR(L.Tot().drawOut, 0.6, 1e-6);
    EXPECT_NEAR(L.Tot().drawUnmet, 0.0, 1e-9);
    EXPECT_NEAR(L.Tot().in, 0.0, 1e-9);
    ExpectBalance(L.Tot());
}

TEST(HydrologyPipelineEt, DrawAboveStoredEmptiesBothAndReportsTheRest)
{
    EtRig L;
    ASSERT_TRUE(L.InitEt()) << L.r.err.AsCStr();
    L.Seed(L.A(), 0.3f, 0.5f, 0.7f);
    Inputs in(L.n);
    std::vector<float> draw(L.n, 0.0f);
    draw[L.A()] = 2.0f;
    L.StepWith(in, nullptr, &draw);
    EXPECT_NEAR(L.Fl().surfaceWater[L.A()], 0.0f, 1e-6);
    EXPECT_NEAR(L.Fl().soilMoisture[L.A()], 0.0f, 1e-6);
    EXPECT_EQ(L.Fl().riverStore[L.A()], 0.7f);
    EXPECT_NEAR(L.Tot().drawOut, 0.8, 1e-6);
    EXPECT_NEAR(L.Tot().drawUnmet, 1.2, 1e-6);
    ExpectBalance(L.Tot());
}

TEST(HydrologyPipelineEt, DrawOnInundatedCellIsEntirelyUnmet)
{
    EtRig L;
    ASSERT_TRUE(L.InitEt()) << L.r.err.AsCStr();
    const double volume = L.r.sim.Basins().volume[0];
    Inputs in(L.n);
    std::vector<float> draw(L.n, 0.0f);
    draw[At(L.t, 1, 2)] = 0.4f;
    L.StepWith(in, nullptr, &draw);
    EXPECT_NEAR(L.Tot().drawOut, 0.0, 1e-9);
    EXPECT_NEAR(L.Tot().drawUnmet, 0.4, 1e-6);
    EXPECT_NEAR(L.r.sim.Basins().volume[0], volume, 1e-4);
    ExpectBalance(L.Tot());
}

TEST(HydrologyPipelineEt, NegativeExtraWaterIsADrawWithTheSameRule)
{
    EtRig L;
    ASSERT_TRUE(L.InitEt()) << L.r.err.AsCStr();
    const uint32_t x = L.A(), y = L.B(), lake = At(L.t, 1, 2);
    L.Seed(x, 0.2f, 0.1f, 0.4f);
    L.r.F().surfaceWater[y] = 1.0f;
    L.r.F().soilMoisture[y] = 1.0f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    in.extra[x] = -0.5f;   // 0.3 available, 0.2 unmet
    in.extra[y] = -0.4f;   // plus a draw of 0.1: surface takes 0.5 in total
    in.extra[lake] = -0.25f;   // inundated: unmet
    std::vector<float> draw(L.n, 0.0f);
    draw[y] = 0.1f;
    L.StepWith(in, nullptr, &draw);
    EXPECT_NEAR(L.Fl().surfaceWater[x], 0.0f, 1e-6);
    EXPECT_NEAR(L.Fl().soilMoisture[x], 0.0f, 1e-6);
    EXPECT_EQ(L.Fl().riverStore[x], 0.4f);
    EXPECT_NEAR(L.Fl().surfaceWater[y], 0.5f, 1e-6);
    EXPECT_NEAR(L.Fl().soilMoisture[y], 1.0f, 1e-6);
    EXPECT_NEAR(L.Tot().drawOut, 0.3 + 0.5, 1e-6);
    EXPECT_NEAR(L.Tot().drawUnmet, 0.2 + 0.25, 1e-6);
    EXPECT_NEAR(L.Tot().in, 0.0, 1e-9);
    ExpectBalance(L.Tot());
}

TEST(HydrologyPipelineEt, OceanCellsAreUntouched)
{
    HydrologyTerrain t = AllLand(MakeBasinWithInflowAndOutflow());
    const uint32_t sea = At(t, 5, 5);
    Dia::Core::Containers::DynamicArray<uint32_t> cells;
    cells.Reserve(4);
    cells.Add(sea);
    EtRig L;
    MarkOcean(t, cells, L.r.ocean);
    L.t = t;
    L.n = static_cast<uint32_t>(t.width) * t.height;
    ASSERT_TRUE(L.r.Init(t)) << L.r.err.AsCStr();
    SetLake(L.r, 3.0 * L.r.params.basinDepthScale);
    L.r.F().surfaceWater[sea] = 1.0f;
    L.r.F().soilMoisture[sea] = 1.0f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    in.temp[sea] = 0.9f;
    in.extra[sea] = -0.5f;
    std::vector<float> draw(L.n, 0.0f);
    draw[sea] = 0.5f;
    L.StepWith(in, nullptr, &draw);
    EXPECT_EQ(L.Fl().surfaceWater[sea], 1.0f);
    EXPECT_EQ(L.Fl().soilMoisture[sea], 1.0f);
    EXPECT_EQ(L.Tot().etOut, 0.0);
    EXPECT_EQ(L.Tot().drawOut, 0.0);
    EXPECT_EQ(L.Tot().drawUnmet, 0.0);
}

namespace
{
    // Seeds a multi-chunk grid with stores and builds the weekly inputs; shared by the neutral-array and determinism tests.
    struct EtGrid
    {
        static constexpr uint32_t kN = 40 * 20;
        EtRig L;
        bool Init()
        {
            L.r.params.evapEtRate = 0.3f;
            L.r.params.evapSurfaceRate = 0.1f;
            HydrologyTerrain t = TestGridDetail::BlankSized(40, 20);
            const float beds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
            TestGridDetail::AddColumnBasin(t, 3, 1, 4, beds, 9.0f, true);
            for (uint32_t c = 0; c < kN; ++c) t.biome[c] = (c % 3 == 0) ? L.a : L.b;
            L.t = t;
            L.n = kN;
            if (!L.r.Init(t)) return false;
            for (uint32_t c = 0; c < kN; ++c)
            {
                L.r.F().surfaceWater[c] = 0.05f * static_cast<float>(c % 6);
                L.r.F().soilMoisture[c] = 0.1f * static_cast<float>(c % 5);
                L.r.F().riverStore[c] = 0.02f * static_cast<float>(c % 4);
            }
            L.r.sim.RebaselineStorage();
            return true;
        }
        static Inputs Week(uint32_t w)
        {
            Inputs in(kN);
            for (uint32_t c = 0; c < kN; ++c)
            {
                in.water[c] = 0.01f * static_cast<float>((c * 7 + w * 3) % 11);
                in.temp[c] = static_cast<float>((c * 5 + w) % 10) / 10.0f;
                in.extra[c] = (c % 31 == 0) ? -0.07f : 0.0f;
            }
            return in;
        }
    };
}

// AC 3 (sink half): null sink arrays behave as an explicit all-1 multiplier and an all-0 draw, bit for bit.
TEST(HydrologyPipelineEt, NullSinkArraysEqualExplicitNeutralArrays)
{
    auto run = [](bool explicitArrays) {
        EtGrid g;
        EXPECT_TRUE(g.Init()) << g.L.r.err.AsCStr();
        const std::vector<float> ones(EtGrid::kN, 1.0f), zeros(EtGrid::kN, 0.0f);
        std::vector<float> s;
        double etOut = 0.0, drawOut = 0.0, unmet = 0.0;
        for (uint32_t w = 0; w < 8; ++w)
        {
            Inputs in = EtGrid::Week(w);
            g.L.StepWith(in, explicitArrays ? &ones : nullptr, explicitArrays ? &zeros : nullptr);
            etOut += g.L.Tot().etOut;
            drawOut += g.L.Tot().drawOut;
            unmet += g.L.Tot().drawUnmet;
        }
        for (uint32_t c = 0; c < EtGrid::kN; ++c)
        {
            s.push_back(g.L.Fl().surfaceWater[c]);
            s.push_back(g.L.Fl().soilMoisture[c]);
            s.push_back(g.L.Fl().riverStore[c]);
        }
        s.push_back(g.L.r.sim.Basins().volume[0]);
        return std::make_tuple(s, etOut, drawOut, unmet);
    };
    const auto nullRun = run(false), explicitRun = run(true);
    EXPECT_GT(std::get<1>(nullRun), 0.0);
    EXPECT_GT(std::get<2>(nullRun), 0.0);
    const auto& a = std::get<0>(nullRun);
    const auto& b = std::get<0>(explicitRun);
    ASSERT_EQ(a.size(), b.size());
    EXPECT_EQ(0, std::memcmp(a.data(), b.data(), a.size() * sizeof(float)));
    EXPECT_EQ(0, std::memcmp(&std::get<1>(nullRun), &std::get<1>(explicitRun), sizeof(double)));
    EXPECT_EQ(0, std::memcmp(&std::get<2>(nullRun), &std::get<2>(explicitRun), sizeof(double)));
    EXPECT_EQ(0, std::memcmp(&std::get<3>(nullRun), &std::get<3>(explicitRun), sizeof(double)));
}

// The balance closes every week with ET, draws and negative extraWater all active (etOut and drawOut are out terms).
TEST(HydrologyPipelineEt, BalanceClosesEveryWeek)
{
    EtGrid g;
    ASSERT_TRUE(g.Init()) << g.L.r.err.AsCStr();
    std::vector<float> mult(EtGrid::kN), draw(EtGrid::kN);
    for (uint32_t c = 0; c < EtGrid::kN; ++c)
    {
        mult[c] = 0.5f + 0.5f * static_cast<float>(c % 4);
        draw[c] = (c % 11 == 0) ? 0.08f : 0.0f;
    }
    for (uint32_t w = 0; w < 10; ++w)
    {
        Inputs in = EtGrid::Week(w);
        g.L.StepWith(in, &mult, &draw);
        EXPECT_GT(g.L.Tot().etOut, 0.0) << "week " << w;
        EXPECT_GT(g.L.Tot().drawOut, 0.0) << "week " << w;
        ExpectBalance(g.L.Tot());
    }
}

// Determinism: multi-chunk grid, ET + multiplier + draws + negative extraWater, bit-identical at 1, 2, 7, 16 ranges, serial, reverse.
TEST(HydrologyPipelineEt, BitIdenticalAcrossExecutors)
{
    struct Snapshot
    {
        std::vector<float> surface, soil, river;
        double etOut = 0.0, drawOut = 0.0, drawUnmet = 0.0;
    };
    auto run = [](Dia::ParallelExecutor::IParallelExecutor& ex) {
        EtGrid g;
        EXPECT_TRUE(g.Init()) << g.L.r.err.AsCStr();
        std::vector<float> mult(EtGrid::kN), draw(EtGrid::kN);
        for (uint32_t c = 0; c < EtGrid::kN; ++c)
        {
            mult[c] = 0.5f + 0.5f * static_cast<float>(c % 4);
            draw[c] = (c % 11 == 0) ? 0.08f : 0.0f;
        }
        Snapshot s;
        for (uint32_t w = 0; w < 10; ++w)
        {
            Inputs in = EtGrid::Week(w);
            WaterInput wi = in.Make();
            wi.sinks.etMultiplier = mult.data();
            wi.sinks.draw = draw.data();
            g.L.r.sim.Step(g.L.r.params, wi, ex);
            s.etOut += g.L.Tot().etOut;
            s.drawOut += g.L.Tot().drawOut;
            s.drawUnmet += g.L.Tot().drawUnmet;
            ExpectBalance(g.L.Tot());
        }
        for (uint32_t c = 0; c < EtGrid::kN; ++c)
        {
            s.surface.push_back(g.L.Fl().surfaceWater[c]);
            s.soil.push_back(g.L.Fl().soilMoisture[c]);
            s.river.push_back(g.L.Fl().riverStore[c]);
        }
        return s;
    };
    Dia::ParallelExecutor::SerialExecutor serial;
    const Snapshot ref = run(serial);
    EXPECT_GT(ref.etOut, 0.0);
    EXPECT_GT(ref.drawOut, 0.0);
    auto expectSame = [&](const Snapshot& s, const char* what) {
        auto same = [&](const std::vector<float>& a, const std::vector<float>& b) {
            return a.size() == b.size() && 0 == std::memcmp(a.data(), b.data(), a.size() * sizeof(float));
        };
        EXPECT_TRUE(same(s.surface, ref.surface)) << what;
        EXPECT_TRUE(same(s.soil, ref.soil)) << what;
        EXPECT_TRUE(same(s.river, ref.river)) << what;
        EXPECT_EQ(0, std::memcmp(&s.etOut, &ref.etOut, sizeof(double))) << what;
        EXPECT_EQ(0, std::memcmp(&s.drawOut, &ref.drawOut, sizeof(double))) << what;
        EXPECT_EQ(0, std::memcmp(&s.drawUnmet, &ref.drawUnmet, sizeof(double))) << what;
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
// Task 14: P5 runoff and baseflow (AC 9) and the whole pipeline wired in order (AC 3 end to end).
//   runoff   = max(0, surfaceWater - routing.surface_retention)   surfaceWater -> the cell's own riverStore
//   baseflow = routing.baseflow_rate * groundWater                groundWater  -> the cell's own riverStore
// on every land cell that is not inundated; the cascade (P6) then routes it the same week. Expected values below are hand
// arithmetic on a 2 x 5 chain (cells 0..3 land rivers down column 0, cell 4 the Ocean mouth) with a uniform release k.
namespace
{
    constexpr uint32_t RC(uint32_t i) { return 2 * i; }   // chain cell i of MakeLongChain's 2-wide grid (column 0)

    struct RunoffRig
    {
        Rig r;
        HydrologyTerrain t;
        uint32_t n = 0;
        double k = 0.5;
        // Uniform release k on every river and hillslope cell; stores start empty; Ocean mouth at chain cell 4.
        bool Init(double release, float retention, float baseflow)
        {
            k = release;
            r.params.routingSurfaceRetention = retention;
            r.params.routingBaseflowRate = baseflow;
            r.params.routingReleaseMin = static_cast<float>(release);
            r.params.routingReleaseSlope = 0.0f;
            r.params.routingReleaseFloor = 0.05f;
            r.params.routingReleaseCeil = 0.95f;
            r.params.routingHillslopeRelease = static_cast<float>(release);
            r.params.soilGwCapacity = 1.0e6f;   // no springs: these tests are about P5
            t = AllLand(MakeLongChain(5, 1.0f));
            Dia::Core::Containers::DynamicArray<uint32_t> mouth;
            mouth.Reserve(4);
            mouth.Add(RC(4));
            MarkOcean(t, mouth, r.ocean);
            n = static_cast<uint32_t>(t.width) * t.height;
            return r.Init(t);
        }
        void Step(const WaterInput& in)
        {
            Dia::ParallelExecutor::SerialExecutor ex;
            r.sim.Step(r.params, in, ex);
        }
        const HydrologyFields& Fl() { return r.sim.Fields(); }
        const WaterTotals& Tot() { return r.sim.LastTotals(); }
    };

    // Independent hand loop for the chain: cell i flows into i + 1, the last land cell flows into the sea.
    struct HandRiver
    {
        std::vector<double> store, flow;
        double sea = 0.0, k;
        HandRiver(size_t landCells, double release) : store(landCells, 0.0), flow(landCells, 0.0), k(release) {}
        void Cascade()
        {
            double inflow = 0.0;
            for (size_t i = 0; i < store.size(); ++i)
            {
                const double total = store[i] + inflow;
                const double out = k * total;
                store[i] = total - out;
                flow[i] = out;
                inflow = out;
            }
            sea += inflow;
        }
    };
}

// AC 9: surface water at or below routing.surface_retention does not run off (and an empty ground store seeps nothing).
TEST(HydrologyPipelineRunoff, ZeroRunoffBelowSurfaceRetention)
{
    RunoffRig R;
    ASSERT_TRUE(R.Init(0.5, 0.5f, 0.1f)) << R.r.err.AsCStr();
    R.r.F().surfaceWater[RC(0)] = 0.3f;
    R.r.F().surfaceWater[RC(1)] = 0.5f;   // exactly the retention: max(0, 0) = 0
    R.r.F().surfaceWater[RC(2)] = 0.1f;
    R.r.F().surfaceWater[3] = 0.4f;       // a hillslope cell
    R.r.sim.RebaselineStorage();
    R.Step(WaterInput());
    EXPECT_EQ(R.Fl().surfaceWater[RC(0)], 0.3f);
    EXPECT_EQ(R.Fl().surfaceWater[RC(1)], 0.5f);
    EXPECT_EQ(R.Fl().surfaceWater[RC(2)], 0.1f);
    EXPECT_EQ(R.Fl().surfaceWater[3], 0.4f);
    for (uint32_t c = 0; c < R.n; ++c) EXPECT_EQ(R.Fl().riverStore[c], 0.0f) << "cell " << c;
    EXPECT_EQ(R.Tot().seaOut, 0.0);
    EXPECT_EQ(R.Tot().in, 0.0);
    ExpectBalance(R.Tot());
}

// AC 9: runoff above the retention equals max(0, surface - retention), lands in the cell's own riverStore (river and hillslope
// cells alike) and routes the same week; stores only move, so `in` is zero and the balance closes.
TEST(HydrologyPipelineRunoff, RunoffAboveRetentionMatchesHandFormulaAndRoutesSameWeek)
{
    RunoffRig R;
    ASSERT_TRUE(R.Init(0.5, 0.5f, 0.0f)) << R.r.err.AsCStr();
    HandRiver hand(4, 0.5);
    for (uint32_t i = 0; i < 4; ++i)
    {
        const float s = 0.6f + 0.1f * static_cast<float>(i);
        R.r.F().surfaceWater[RC(i)] = s;
        hand.store[i] = static_cast<double>(s) - 0.5;
    }
    R.r.F().surfaceWater[3] = 0.9f;   // hillslope cell beside chain cell 1: a land terminal (kFlowSink)
    const double hillRunoff = static_cast<double>(0.9f) - 0.5;
    R.r.sim.RebaselineStorage();
    R.Step(WaterInput());
    hand.Cascade();
    for (uint32_t i = 0; i < 4; ++i)
    {
        EXPECT_NEAR(R.Fl().surfaceWater[RC(i)], 0.5, 1e-6) << "cell " << i;
        EXPECT_NEAR(R.Fl().riverStore[RC(i)], hand.store[i], 1e-5) << "cell " << i;
        EXPECT_NEAR(R.Fl().riverFlow[RC(i)], hand.flow[i], 1e-5) << "cell " << i;
    }
    // Hillslope: runoff -> its own riverStore, released k of it; a land terminal keeps what it releases as surface water.
    EXPECT_NEAR(R.Fl().riverStore[3], hillRunoff * 0.5, 1e-5);
    EXPECT_NEAR(R.Fl().surfaceWater[3], 0.5 + hillRunoff * 0.5, 1e-5);
    EXPECT_EQ(R.Fl().riverFlow[3], 0.0f);   // not a river cell
    EXPECT_NEAR(R.Tot().seaOut, hand.sea, 1e-5);
    EXPECT_GT(R.Tot().seaOut, 0.0);
    EXPECT_EQ(R.Tot().in, 0.0);
    ExpectBalance(R.Tot());
}

// AC 9: baseflow (a share of ground water) keeps a river cell flowing for many weeks after the rain stops, decaying as
// ground' = ground * (1 - rate); the channel then routes it down the chain.
TEST(HydrologyPipelineRunoff, BaseflowKeepsARiverFlowingForManyWeeksAfterRainStops)
{
    RunoffRig R;
    const double b = 0.1;
    ASSERT_TRUE(R.Init(0.5, 1.0e6f, static_cast<float>(b))) << R.r.err.AsCStr();
    R.r.F().groundWater[RC(0)] = 1.0f;
    R.r.sim.RebaselineStorage();
    HandRiver hand(4, 0.5);
    double ground = 1.0;
    uint32_t flowingWeeks = 0;
    for (uint32_t w = 0; w < 40; ++w)
    {
        R.Step(WaterInput());
        const double base = b * ground;
        ground -= base;
        hand.store[0] += base;
        hand.Cascade();
        for (uint32_t i = 0; i < 4; ++i)
            EXPECT_NEAR(R.Fl().riverFlow[RC(i)], hand.flow[i], 1e-6 + 1e-4 * hand.flow[i]) << "week " << w << " cell " << i;
        EXPECT_NEAR(R.Fl().groundWater[RC(0)], ground, 1e-6 + 1e-4 * ground) << "week " << w;
        if (R.Fl().riverFlow[RC(3)] > 0.0f) ++flowingWeeks;
        EXPECT_EQ(R.Tot().in, 0.0);
        ExpectBalance(R.Tot());
    }
    EXPECT_EQ(flowingWeeks, 40u);   // still flowing at the mouth-most river cell 40 weeks after the last input
    EXPECT_GT(R.Fl().riverFlow[RC(0)], 0.0f);
}

// AC 9 / CH-A5-06: inundated and Ocean cells are untouched by runoff and baseflow; a land control cell is not.
TEST(HydrologyPipelineRunoff, InundatedAndOceanCellsAreUntouched)
{
    LakeRig L;
    L.r.params.routingSurfaceRetention = 0.0f;
    L.r.params.routingBaseflowRate = 0.5f;
    L.r.params.routingHillslopeRelease = 0.0f;   // a hillslope cell keeps what runs off into its channel store
    L.r.params.soilGwCapacity = 1.0e6f;
    HydrologyTerrain t = AllLand(MakeBasinWithInflowAndOutflow());
    const uint32_t sea = At(t, 5, 5), lake = At(t, 1, 2), plain = At(t, 6, 3);
    Dia::Core::Containers::DynamicArray<uint32_t> cells;
    cells.Reserve(4);
    cells.Add(sea);
    MarkOcean(t, cells, L.r.ocean);
    L.t = t;
    L.n = static_cast<uint32_t>(t.width) * t.height;
    ASSERT_TRUE(L.r.Init(t)) << L.r.err.AsCStr();
    SetLake(L.r, 3.0 * L.r.params.basinDepthScale);
    for (uint32_t c : { sea, lake, plain })
    {
        L.r.F().surfaceWater[c] = 1.0f;
        L.r.F().groundWater[c] = 1.0f;
    }
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);
    L.Step(in);
    const HydrologyFields& f = L.r.sim.Fields();
    for (uint32_t c : { sea, lake })
    {
        EXPECT_EQ(f.surfaceWater[c], 1.0f) << "cell " << c;
        EXPECT_EQ(f.groundWater[c], 1.0f) << "cell " << c;
        EXPECT_EQ(f.riverStore[c], 0.0f) << "cell " << c;
    }
    EXPECT_FLOAT_EQ(f.surfaceWater[plain], 0.0f);
    EXPECT_FLOAT_EQ(f.groundWater[plain], 0.5f);
    EXPECT_FLOAT_EQ(f.riverStore[plain], 1.5f);   // runoff 1.0 + baseflow 0.5, k = 0 keeps it all
    ExpectBalance(L.r.sim.LastTotals());
}

// Task 10 deferred: glacier melt joins surfaceWater in P2, runs off in P5 and reaches the sea in the SAME week.
TEST(HydrologyPipelineRunoff, GlacierMeltOnAChainCellReachesTheSeaTheSameWeek)
{
    RunoffRig R;
    ASSERT_TRUE(R.Init(0.5, 0.0f, 0.0f)) << R.r.err.AsCStr();
    R.r.params.glacierMeltThreshold = 0.4f;
    R.r.params.glacierMeltRate = 0.1f;
    R.r.F().glacier[RC(1)] = 2.0f;
    R.r.sim.RebaselineStorage();
    std::vector<float> temp(R.n, 0.6f);
    WaterInput in;
    in.temperature = temp.data();
    R.Step(in);
    const double melt = std::min(2.0, 0.1 * (0.6 - 0.4) * (2.0 + static_cast<double>(R.r.params.freezeIceMeltFloor)));
    ASSERT_GT(melt, 0.0);
    EXPECT_NEAR(R.Fl().glacier[RC(1)], 2.0 - melt, 1e-5);
    // cell 1 releases k of it, cell 2 k of that, cell 3 k of that into the sea: all in week 1.
    EXPECT_NEAR(R.Fl().riverFlow[RC(1)], melt * 0.5, 1e-5);
    EXPECT_NEAR(R.Fl().riverFlow[RC(3)], melt * 0.125, 1e-5);
    EXPECT_NEAR(R.Tot().seaOut, melt * 0.125, 1e-5);
    EXPECT_NEAR(R.Fl().surfaceWater[RC(1)], 0.0, 1e-6);
    ExpectBalance(R.Tot());
}

namespace
{
    // Full pipeline rig on the shipped default parameters: every pass that is implemented is on.
    struct FullRig
    {
        HydrologySimulation sim;
        HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());
        Dia::Core::Containers::String256 err;
        BiomeIndex ocean = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean);
        bool Init(const HydrologyTerrain& t) { return sim.Initialise(t, params, T::ShippedBiomeRegistry(), err); }
        static std::vector<BiomeIndex> Land(const HydrologyParameters& p) { return EtRig::Land(p); }
    };

    // One week of inputs: a rain script (every fifth week dry), a warm/cool temperature script that crosses freeze.threshold
    // (0.25), freeze.thaw_temp (0.32) and glacier.melt_threshold (0.4), and a little glacier input on a few cells.
    struct Script
    {
        std::vector<float> water, temp, glacier, zeros, ones;
        explicit Script(uint32_t n) : water(n), temp(n), glacier(n), zeros(n, 0.0f), ones(n, 1.0f) {}
        void Week(uint32_t w)
        {
            const uint32_t phase = w % 26;
            const float base = phase < 6 ? 0.10f : (phase < 12 ? 0.30f : 0.50f);
            for (uint32_t c = 0; c < water.size(); ++c)
            {
                water[c] = (w % 5 == 4) ? 0.0f : 0.02f * static_cast<float>((c * 7 + w * 3) % 11);
                temp[c] = base + 0.01f * static_cast<float>(c % 7);
                glacier[c] = (c % 97 == 0) ? 0.2f : 0.0f;
            }
        }
        WaterInput Null() const
        {
            WaterInput in;
            in.waterToGround = water.data();
            in.temperature = temp.data();
            in.glacierInput = glacier.data();
            return in;
        }
        WaterInput Neutral() const
        {
            WaterInput in = Null();
            in.extraWater = zeros.data();
            in.groundWaterInfluence = zeros.data();
            in.sinks.etMultiplier = ones.data();
            in.sinks.draw = zeros.data();
            return in;
        }
    };

    // 40 x 20 grid (several chunks): a lake basin with an inflow river and a river out through its spill cell into the Ocean,
    // a second river chain ending on land, and a mix of land biomes.
    struct FullGrid
    {
        static constexpr uint32_t kN = 40 * 20;
        FullRig f;
        HydrologyTerrain t;
        bool Init()
        {
            t = TestGridDetail::BlankSized(40, 20);
            const float beds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
            TestGridDetail::AddColumnBasin(t, 1, 1, 4, beds, 9.0f, true);
            t.isRiver[At(t, 1, 0)] = 1; t.flowDirection[At(t, 1, 0)] = 4;
            t.isRiver[At(t, 1, 5)] = 1; t.flowDirection[At(t, 1, 5)] = 4;
            const uint8_t dirs[9] = { 4, 4, 4, 4, 4, 4, 4, 4, 4 };
            TestGridDetail::AddRiverChain(t, 10, 0, dirs, 9);
            for (uint32_t i = 0; i < 10; ++i)
            {
                t.elevation[At(t, 10, i)] = 10.0f - 0.3f * static_cast<float>(i);
                t.bedElevation[At(t, 10, i)] = t.elevation[At(t, 10, i)];
            }
            t.elevation[At(t, 1, 6)] = t.bedElevation[At(t, 1, 6)] = 8.0f;
            const std::vector<BiomeIndex> land = FullRig::Land(f.params);
            for (uint32_t c = 0; c < kN; ++c) t.biome[c] = land[c % std::min<size_t>(3, land.size())];
            t.biome[At(t, 1, 6)] = f.ocean;
            if (!f.Init(t)) return false;
            SetLakeVolume(3.0 * f.params.basinDepthScale);
            return true;
        }
        void SetLakeVolume(double volume)
        {
            const double s = f.params.basinDepthScale;
            HT::MutableBasins(f.sim).volume[0] = static_cast<float>(volume);
            HT::MutableBasins(f.sim).level[0] = static_cast<float>((volume / s + kLakeBedSum) / 4.0);
            f.sim.RebaselineStorage();
        }
    };

    struct FullSnapshot
    {
        std::vector<float> floats;
        std::vector<double> totals;
        double maxIce = 0.0, sea = 0.0, et = 0.0;
    };

    // Every saved field, the basin state and the week's totals, as raw bytes to compare.
    void CaptureWeek(const HydrologySimulation& sim, FullSnapshot& s)
    {
        const WaterTotals& t = sim.LastTotals();
        for (double v : { t.in, t.seaOut, t.etOut, t.drawOut, t.drawUnmet, t.basinEvapOut, t.storage, t.error, t.soilStore,
                          t.groundStore, t.surfaceStore, t.riverStore, t.basinStore, t.iceStore, t.glacierStore })
            s.totals.push_back(v);
        s.maxIce = std::max(s.maxIce, t.iceStore);
        s.sea += t.seaOut;
        s.et += t.etOut;
    }

    void CaptureFinal(const HydrologySimulation& sim, FullSnapshot& s)
    {
        const HydrologyFields& f = sim.Fields();
        for (const auto* a : { &f.surfaceWater, &f.soilMoisture, &f.groundWater, &f.riverStore, &f.riverFlow, &f.meanFlow,
                               &f.ice, &f.glacier })
            for (uint32_t c = 0; c < a->Size(); ++c) s.floats.push_back((*a)[c]);
        for (uint32_t w = 0; w < sim.Basins().volume.Size(); ++w)
        {
            s.floats.push_back(sim.Basins().volume[w]);
            s.floats.push_back(sim.Basins().iceFraction[w]);
            s.floats.push_back(sim.Basins().level[w]);
        }
    }

    bool SameBits(const FullSnapshot& a, const FullSnapshot& b)
    {
        return a.floats.size() == b.floats.size() && a.totals.size() == b.totals.size() &&
               0 == std::memcmp(a.floats.data(), b.floats.data(), a.floats.size() * sizeof(float)) &&
               0 == std::memcmp(a.totals.data(), b.totals.data(), a.totals.size() * sizeof(double));
    }

    FullSnapshot RunFull(Dia::ParallelExecutor::IParallelExecutor& ex, bool neutralArrays, uint32_t weeks)
    {
        FullGrid g;
        EXPECT_TRUE(g.Init()) << g.f.err.AsCStr();
        Script script(FullGrid::kN);
        FullSnapshot s;
        for (uint32_t w = 0; w < weeks; ++w)
        {
            script.Week(w);
            WaterInput in = neutralArrays ? script.Neutral() : script.Null();
            in.week = static_cast<uint8_t>(w % 52);
            g.f.sim.Step(g.f.params, in, ex);
            ExpectBalance(g.f.sim.LastTotals());
            CaptureWeek(g.f.sim, s);
        }
        CaptureFinal(g.f.sim, s);
        return s;
    }
}

// AC 3 end to end: with every pass on, omitting extraWater, groundWaterInfluence and the sink arrays is bit-identical to
// passing explicit neutral arrays (0, 0, 1, 0), over 26 weeks of warm, cool and freezing weather and rain.
TEST(HydrologyPipelineFull, NullOptionalArraysEqualExplicitNeutralArraysOver26Weeks)
{
    Dia::ParallelExecutor::SerialExecutor ex;
    const FullSnapshot a = RunFull(ex, false, 26), b = RunFull(ex, true, 26);
    EXPECT_GT(a.sea, 0.0);       // the lake spills and the river reaches the sea
    EXPECT_GT(a.et, 0.0);
    EXPECT_GT(a.maxIce, 0.0);    // the freezing weeks froze something
    EXPECT_TRUE(SameBits(a, b));
}

// Every week balances on the combined chain + lake + sea grid with all passes on (shipped parameters).
TEST(HydrologyPipelineFull, ChainAndBasinBalanceEveryWeekWithAllPassesOn)
{
    Dia::ParallelExecutor::SerialExecutor ex;
    FullGrid g;
    ASSERT_TRUE(g.Init()) << g.f.err.AsCStr();
    Script script(FullGrid::kN);
    for (uint32_t w = 0; w < 52; ++w)
    {
        script.Week(w);
        g.f.sim.Step(g.f.params, script.Null(), ex);
        const WaterTotals& tot = g.f.sim.LastTotals();
        EXPECT_GT(tot.in, 0.0) << "week " << w;
        ExpectBalance(tot);
    }
}

namespace
{
    // Shipped parameters on a plain chain grid and on the three-lake chain grid; the week script is the same.
    void RunBalance(const HydrologyTerrain& t, bool setLakesFull)
    {
        FullRig f;
        ASSERT_TRUE(f.Init(t)) << f.err.AsCStr();
        if (setLakesFull)
        {
            const double s = f.params.basinDepthScale;
            const double beds[3] = { 8.0, 7.5, 8.2 };
            for (uint32_t w = 0; w < 3; ++w)
            {
                HT::MutableBasins(f.sim).volume[w] = static_cast<float>((9.0 - beds[w]) * s);
                HT::MutableBasins(f.sim).level[w] = 9.0f;
            }
        }
        f.sim.RebaselineStorage();
        const uint32_t n = static_cast<uint32_t>(t.width) * t.height;
        Script script(n);
        Dia::ParallelExecutor::SerialExecutor ex;
        double sea = 0.0;
        for (uint32_t w = 0; w < 26; ++w)
        {
            script.Week(w);
            f.sim.Step(f.params, script.Null(), ex);
            sea += f.sim.LastTotals().seaOut;
            ExpectBalance(f.sim.LastTotals());
        }
        EXPECT_GT(sea, 0.0);
    }
}

TEST(HydrologyPipelineFull, ChainBalancesEveryWeekWithAllPassesOn)
{
    HydrologyTerrain t = AllLand(MakeLongChain(8, 0.5f));
    Dia::Core::Containers::DynamicArray<uint32_t> mouth;
    mouth.Reserve(4);
    mouth.Add(RC(7));
    MarkOcean(t, mouth, T::ShippedBiomeRegistry().Role(BiomeRole::Ocean));
    RunBalance(t, false);
}

TEST(HydrologyPipelineFull, BasinChainBalancesEveryWeekWithAllPassesOn)
{
    HydrologyTerrain t = AllLand(MakeBasinChain3());
    Dia::Core::Containers::DynamicArray<uint32_t> mouth;
    mouth.Reserve(4);
    mouth.Add(At(t, 1, 7));
    MarkOcean(t, mouth, T::ShippedBiomeRegistry().Role(BiomeRole::Ocean));
    RunBalance(t, true);
}

// Determinism: all passes on, bit-identical at 1, 2, 7 and 16 ranges, serial and reverse, over 26 weeks.
TEST(HydrologyPipelineFull, BitIdenticalAcrossExecutorsOver26Weeks)
{
    Dia::ParallelExecutor::SerialExecutor serial;
    const FullSnapshot ref = RunFull(serial, false, 26);
    EXPECT_GT(ref.sea, 0.0);
    for (uint32_t ranges : { 1u, 2u, 7u, 16u })
    {
        HT::FixedRangeExecutor ex(ranges);
        EXPECT_TRUE(SameBits(RunFull(ex, false, 26), ref)) << ranges << " ranges";
    }
    HT::ReverseRangeExecutor rev;
    EXPECT_TRUE(SameBits(RunFull(rev, false, 26), ref)) << "reverse";
}

// ---------------------------------------------------------------------------------------------------------------------
// Task 15 follow-up: ice on an inundated cell stays on the cell and thaws into the basin (spec pass 7).
// Lake cells (1,1..4) are inundated at 3 * scale; freeze 0.25 / thaw 0.35, thaw rate 0.3, floor 0.5 (FreezeRig).
namespace
{
    constexpr float kIceThawBetween = 0.30f;   // between freeze.threshold (0.25) and freeze.thaw_temp (0.35): nothing happens
}

TEST(HydrologyPipelineIceThaw, IceOnInundatedCellStaysBelowThawTemp)
{
    FreezeRig L(0.25f, 0.35f, 0.5f, 0.3f, 0.5f);
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    const uint32_t lakeCell = At(L.t, 1, 2);
    L.r.F().ice[lakeCell] = 2.0f;
    L.r.sim.RebaselineStorage();
    const float volume = L.r.sim.Basins().volume[0];
    Inputs in(L.n);
    std::fill(in.temp.begin(), in.temp.end(), kIceThawBetween);
    L.Step(in);
    EXPECT_FLOAT_EQ(L.r.sim.Fields().ice[lakeCell], 2.0f);
    EXPECT_FLOAT_EQ(L.r.sim.Basins().volume[0], volume);
    ExpectBalance(L.r.sim.LastTotals());
}

TEST(HydrologyPipelineIceThaw, MeltOnInundatedCellGoesIntoBasinByTheFormula)
{
    FreezeRig L(0.25f, 0.35f, 0.5f, 0.3f, 0.5f);
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    const uint32_t lakeCell = At(L.t, 1, 2);
    L.r.F().ice[lakeCell] = 2.0f;
    L.r.sim.RebaselineStorage();
    const double volume = L.r.sim.Basins().volume[0];
    Inputs in(L.n);
    in.temp[lakeCell] = 0.65f;
    L.Step(in);
    const double melt = 0.3 * (static_cast<double>(0.65f) - static_cast<double>(0.35f)) * (2.0 + 0.5);   // 0.225
    EXPECT_NEAR(L.r.sim.Fields().ice[lakeCell], 2.0 - melt, 1e-5);
    EXPECT_NEAR(L.r.sim.Basins().volume[0], volume + melt, 1e-4);
    EXPECT_FLOAT_EQ(L.r.sim.Fields().surfaceWater[lakeCell], 0.0f);   // the melt is in the basin, not on the cell
    EXPECT_NEAR(L.r.sim.LastTotals().in, 0.0, 1e-9);                   // thaw is not new water
    ExpectBalance(L.r.sim.LastTotals());
}

TEST(HydrologyPipelineIceThaw, ThinLastLayerOnInundatedCellMeltsInFiniteTime)
{
    FreezeRig L(0.25f, 0.35f, 0.5f, 0.2f, 0.02f);
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    const uint32_t lakeCell = At(L.t, 1, 2);
    L.r.F().ice[lakeCell] = 0.5f;
    L.r.sim.RebaselineStorage();
    const double volume = L.r.sim.Basins().volume[0];
    Inputs in(L.n);
    in.temp[lakeCell] = 0.6f;
    uint32_t weeks = 0;
    float previous = L.r.sim.Fields().ice[lakeCell];
    while (L.r.sim.Fields().ice[lakeCell] > 0.0f && weeks < 400)
    {
        L.Step(in);
        ++weeks;
        EXPECT_LE(L.r.sim.Fields().ice[lakeCell], previous);
        previous = L.r.sim.Fields().ice[lakeCell];
        ExpectBalance(L.r.sim.LastTotals());
    }
    EXPECT_FLOAT_EQ(L.r.sim.Fields().ice[lakeCell], 0.0f);
    EXPECT_LT(weeks, 400u);
    EXPECT_NEAR(L.r.sim.Basins().volume[0], volume + 0.5, 1e-4);
}

TEST(HydrologyPipelineIceThaw, InundatedCellDoesNotFreezeItsOwnStores)
{
    FreezeRig L(0.25f, 0.35f, 0.5f, 0.3f, 0.5f);
    ASSERT_TRUE(L.Init()) << L.r.err.AsCStr();
    const uint32_t lakeCell = At(L.t, 1, 2);
    L.r.F().ice[lakeCell] = 1.0f;
    L.r.sim.RebaselineStorage();
    Inputs in(L.n);   // T = 0: far below the freeze threshold
    L.Step(in);
    EXPECT_FLOAT_EQ(L.r.sim.Fields().ice[lakeCell], 1.0f);
    ExpectBalance(L.r.sim.LastTotals());
}

TEST(HydrologyPipelineIceThaw, BitIdenticalAcrossExecutors)
{
    struct Snapshot
    {
        std::vector<float> ice, surface, volume;
    };
    auto run = [](Dia::ParallelExecutor::IParallelExecutor& ex) {
        FreezeRig L(0.25f, 0.35f, 0.4f, 0.3f, 0.2f);
        EXPECT_TRUE(L.Init()) << L.r.err.AsCStr();
        for (uint32_t c = 0; c < L.n; ++c) L.r.F().ice[c] = 0.3f * static_cast<float>(c % 4);
        for (uint32_t y = 1; y <= 4; ++y) L.r.F().ice[At(L.t, 1, y)] = 0.7f * static_cast<float>(y);
        L.r.sim.RebaselineStorage();
        for (uint32_t w = 0; w < 20; ++w)
        {
            Inputs in(L.n);
            for (uint32_t c = 0; c < L.n; ++c) in.temp[c] = static_cast<float>((c * 3 + w) % 10) / 12.0f + (w < 10 ? 0.0f : 0.2f);
            L.r.sim.Step(L.r.params, in.Make(), ex);
            ExpectBalance(L.r.sim.LastTotals());
        }
        Snapshot s;
        for (uint32_t c = 0; c < L.n; ++c)
        {
            s.ice.push_back(L.r.sim.Fields().ice[c]);
            s.surface.push_back(L.r.sim.Fields().surfaceWater[c]);
        }
        s.volume.push_back(L.r.sim.Basins().volume[0]);
        return s;
    };
    Dia::ParallelExecutor::SerialExecutor serial;
    const Snapshot ref = run(serial);
    auto same = [](const std::vector<float>& a, const std::vector<float>& b) {
        return a.size() == b.size() && 0 == std::memcmp(a.data(), b.data(), a.size() * sizeof(float));
    };
    auto expectSame = [&](const Snapshot& s, const char* what) {
        EXPECT_TRUE(same(s.ice, ref.ice)) << what;
        EXPECT_TRUE(same(s.surface, ref.surface)) << what;
        EXPECT_TRUE(same(s.volume, ref.volume)) << what;
    };
    for (uint32_t ranges : { 1u, 2u, 7u, 16u })
    {
        HT::FixedRangeExecutor ex(ranges);
        expectSame(run(ex), "fixed ranges");
    }
    HT::ReverseRangeExecutor rev;
    expectSame(run(rev), "reverse");
}

// ---- P10 glacier counters (water-pipeline task 20; AC 21) ----
namespace
{
    // Glacier counter rig: all-land floodplain-free grid, snow_floor 0.4, onset 3 years, check week 10, melt above T 0.5.
    struct GlacierCounterRig
    {
        Rig r;
        HydrologyTerrain t;
        uint32_t n = 0;
        std::vector<float> zero, temp, snow;
        GlacierCounterRig()
        {
            r.params.glacierSnowFloor = 0.4f;
            r.params.glacierOnsetYears = 3;
            r.params.glacierCheckWeek = 10;
            r.params.glacierMeltThreshold = 0.5f;
            r.params.glacierMeltRate = 0.1f;
            r.params.glacierBiomeMin = 0.5f;
        }
        bool Init()
        {
            t = AllLand(MakeBasinWithInflowAndOutflow());
            n = static_cast<uint32_t>(t.width) * t.height;
            zero.assign(n, 0.0f); temp.assign(n, 0.0f); snow.assign(n, 0.0f);
            return r.Init(t);
        }
        void Step(uint32_t week, Dia::ParallelExecutor::IParallelExecutor& ex, bool nullSnow = false)
        {
            WaterInput in;
            in.waterToGround = zero.data();
            in.temperature = temp.data();
            in.snowPack = nullSnow ? nullptr : snow.data();
            in.week = static_cast<uint8_t>(week);
            r.sim.Step(r.params, in, ex);
            ExpectBalance(r.sim.LastTotals());
        }
        void Step(uint32_t week) { Dia::ParallelExecutor::SerialExecutor ex; Step(week, ex); }
        // One 52-week year, every week stepped in order.
        void Year() { for (uint32_t w = 0; w < 52; ++w) Step(w); }
        uint16_t Years(uint32_t c) { return r.sim.Fields().snowYears[c]; }
        uint8_t Elig(uint32_t c) { return r.sim.Fields().glacierEligible[c]; }
    };
}

TEST(HydrologyPipelineGlacierCounters, UpdatesOncePerYearAtCheckWeek)
{
    GlacierCounterRig g;
    ASSERT_TRUE(g.Init()) << g.r.err.AsCStr();
    const uint32_t c = At(g.t, 6, 2);
    g.snow[c] = 0.9f;
    for (uint32_t w = 0; w < 10; ++w) { g.Step(w); EXPECT_EQ(g.Years(c), 0u) << "week " << w; }
    g.Step(10);
    EXPECT_EQ(g.Years(c), 1u);
    for (uint32_t w = 11; w < 52; ++w) g.Step(w);
    EXPECT_EQ(g.Years(c), 1u);
    for (uint32_t y = 2; y <= 5; ++y) { g.Year(); EXPECT_EQ(g.Years(c), y); }
}

TEST(HydrologyPipelineGlacierCounters, SnowFloorBoundaryAndReset)
{
    GlacierCounterRig g;
    ASSERT_TRUE(g.Init()) << g.r.err.AsCStr();
    const uint32_t atFloor = At(g.t, 6, 2), below = At(g.t, 7, 2), above = At(g.t, 6, 3);
    g.snow[atFloor] = 0.4f;                      // exactly at the floor counts
    g.snow[below] = std::nextafter(0.4f, 0.0f);  // just below does not
    g.snow[above] = 0.8f;
    g.r.F().snowYears[below] = 2;
    g.Year();
    EXPECT_EQ(g.Years(atFloor), 1u);
    EXPECT_EQ(g.Years(below), 0u);
    EXPECT_EQ(g.Years(above), 1u);
    g.snow[above] = 0.1f;                        // snow clears: reset
    g.Year();
    EXPECT_EQ(g.Years(atFloor), 2u);
    EXPECT_EQ(g.Years(above), 0u);
}

TEST(HydrologyPipelineGlacierCounters, EligibilityAtOnsetYearsAndOffWhenSnowClears)
{
    GlacierCounterRig g;
    ASSERT_TRUE(g.Init()) << g.r.err.AsCStr();
    const uint32_t c = At(g.t, 6, 2);
    g.snow[c] = 0.9f;
    g.Year(); g.Year();
    EXPECT_EQ(g.Years(c), 2u);
    EXPECT_EQ(g.Elig(c), 0u);          // onset_years - 1
    g.Year();
    EXPECT_EQ(g.Years(c), 3u);
    EXPECT_EQ(g.Elig(c), 1u);          // onset_years exactly
    g.Year();
    EXPECT_EQ(g.Elig(c), 1u);
    g.snow[c] = 0.0f;
    g.Year();
    EXPECT_EQ(g.Years(c), 0u);
    EXPECT_EQ(g.Elig(c), 0u);
}

TEST(HydrologyPipelineGlacierCounters, SeededEligibleCellStaysUntilSnowClears)
{
    GlacierCounterRig g;
    ASSERT_TRUE(g.Init()) << g.r.err.AsCStr();
    const uint32_t c = At(g.t, 6, 2);
    g.r.F().snowYears[c] = 3; g.r.F().glacierEligible[c] = 1;
    g.snow[c] = 0.4f;
    g.Year();
    EXPECT_EQ(g.Elig(c), 1u);
    g.snow[c] = 0.0f;
    g.Step(9);
    EXPECT_EQ(g.Elig(c), 1u);          // not the check week
    g.Step(10);
    EXPECT_EQ(g.Elig(c), 0u);
}

TEST(HydrologyPipelineGlacierCounters, SaturatesAtUint16Max)
{
    GlacierCounterRig g;
    ASSERT_TRUE(g.Init()) << g.r.err.AsCStr();
    const uint32_t c = At(g.t, 6, 2);
    g.r.F().snowYears[c] = 65535;
    g.snow[c] = 1.0f;
    g.Step(10);
    EXPECT_EQ(g.Years(c), 65535u);
}

TEST(HydrologyPipelineGlacierCounters, ExistingGlacierPersistsAndMeltsOffWeek)
{
    GlacierCounterRig g;
    ASSERT_TRUE(g.Init()) << g.r.err.AsCStr();
    const uint32_t c = At(g.t, 6, 2);
    g.r.F().glacier[c] = 2.0f;
    g.r.sim.RebaselineStorage();
    g.temp[c] = 1.0f;                  // above melt threshold
    g.snow[c] = 0.0f;
    g.Step(3);                         // off-week: counters untouched, glacier melts
    EXPECT_LT(g.r.sim.Fields().glacier[c], 2.0f);
    EXPECT_GT(g.r.sim.Fields().glacier[c], 0.0f);
    EXPECT_EQ(g.Years(c), 0u);
    const float mid = g.r.sim.Fields().glacier[c];
    g.Step(10);                        // check week: snow absent resets the counter; the mass stays and melts on
    EXPECT_LT(g.r.sim.Fields().glacier[c], mid);
    EXPECT_GT(g.r.sim.Fields().glacier[c], 0.0f);
}

TEST(HydrologyPipelineGlacierCounters, NoOtherWeekChangesCounters)
{
    GlacierCounterRig g;
    ASSERT_TRUE(g.Init()) << g.r.err.AsCStr();
    const uint32_t c = At(g.t, 6, 2), d = At(g.t, 7, 2);
    g.r.F().snowYears[d] = 2; g.r.F().glacierEligible[d] = 1;
    g.snow[c] = 0.9f;
    g.snow[d] = 0.0f;
    for (uint32_t w = 0; w < 52; ++w)
    {
        if (w == 10) continue;
        g.Step(w);
        EXPECT_EQ(g.Years(c), 0u) << "week " << w;
        EXPECT_EQ(g.Years(d), 2u) << "week " << w;
        EXPECT_EQ(g.Elig(d), 1u) << "week " << w;
    }
}

TEST(HydrologyPipelineGlacierCounters, EdgeCheckWeeks)
{
    for (int32_t cw : { 0, 51 })
    {
        SCOPED_TRACE(cw);
        GlacierCounterRig g;
        g.r.params.glacierCheckWeek = cw;
        ASSERT_TRUE(g.Init()) << g.r.err.AsCStr();
        const uint32_t c = At(g.t, 6, 2);
        g.snow[c] = 0.9f;
        g.Year();
        EXPECT_EQ(g.Years(c), 1u);
        g.Year();
        EXPECT_EQ(g.Years(c), 2u);
    }
}

TEST(HydrologyPipelineGlacierCounters, NullSnowPackReadsZero)
{
    GlacierCounterRig g;
    ASSERT_TRUE(g.Init()) << g.r.err.AsCStr();
    const uint32_t c = At(g.t, 6, 2);
    g.r.F().snowYears[c] = 2; g.r.F().glacierEligible[c] = 1;
    Dia::ParallelExecutor::SerialExecutor ex;
    g.Step(10, ex, true);
    EXPECT_EQ(g.Years(c), 0u);
    EXPECT_EQ(g.Elig(c), 0u);
}

namespace
{
    std::vector<uint16_t> RunGlacierCounterWorld(Dia::ParallelExecutor::IParallelExecutor& ex)
    {
        GlacierCounterRig g;
        EXPECT_TRUE(g.Init()) << g.r.err.AsCStr();
        std::vector<uint16_t> out;
        for (uint32_t y = 0; y < 4; ++y)
        {
            for (uint32_t c = 0; c < g.n; ++c) g.snow[c] = (y == 3 && c % 3 == 0) ? 0.0f : ((c * 7) % 5) * 0.2f;
            for (uint32_t w = 0; w < 52; ++w) g.Step(w, ex);
            for (uint32_t c = 0; c < g.n; ++c) { out.push_back(g.Years(c)); out.push_back(g.Elig(c)); }
        }
        return out;
    }
}

TEST(HydrologyPipelineGlacierCounters, IdenticalAtAnyRangeCount)
{
    Dia::ParallelExecutor::SerialExecutor serial;
    const std::vector<uint16_t> ref = RunGlacierCounterWorld(serial);
    EXPECT_FALSE(ref.empty());
    EXPECT_NE(std::count(ref.begin(), ref.end(), uint16_t(3)), 0);
    for (uint32_t ranges : { 1u, 2u, 7u, 16u })
    {
        HT::FixedRangeExecutor ex(ranges);
        EXPECT_TRUE(RunGlacierCounterWorld(ex) == ref) << "ranges " << ranges;
    }
    HT::ReverseRangeExecutor rev;
    EXPECT_TRUE(RunGlacierCounterWorld(rev) == ref) << "reverse";
}
