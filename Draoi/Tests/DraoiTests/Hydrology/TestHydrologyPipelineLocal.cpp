// Hydrology pipeline: local passes. Task 10: P0 inputs and P2 glacier (AC 5, the P0 half of AC 3).
// Later local passes (tasks 11 to 20) append their tests here. Expected values are hand arithmetic in each test, never
// taken from production helpers. P3 to P5 are not wired yet, so surface water stays where P0 / P2 put it.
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
        Rig() { params.freezeRate = 0.0f; }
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
