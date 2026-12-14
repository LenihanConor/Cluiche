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
