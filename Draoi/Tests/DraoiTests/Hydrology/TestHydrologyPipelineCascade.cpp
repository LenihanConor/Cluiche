// Hydrology pipeline: P6 cascade for cell nodes (water-pipeline task 8). AC 10, 10a, 11, 12.
// Stores are set through Testing::MutableFields; P0/P5 are not wired yet, so the pulse is placed directly in riverStore.
// Known answers come from independent hand loops in this file (out = k * (store + inflow)), never from production helpers.
#include <gtest/gtest.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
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
    // Cell id of chain cell i on MakeLongChain's 2-wide grid (column 0).
    constexpr uint32_t C(uint32_t i) { return 2 * i; }

    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Hydrology;
    namespace HT = Draoi::HexWorld::Hydrology::Testing;
    namespace T = Draoi::HexWorld::Testing;

    constexpr float kFloor = 0.05f, kCeil = 0.95f;

    struct Rig
    {
        HydrologySimulation sim;
        HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());
        // An absent temperature reads as 0, below freeze.threshold; these tests are not about freezing (P1 has its own suite).
        // P3 is wired: these tests are not about soil, so soil takes nothing from the surface.
        Rig()
        {
            params.freezeRate = 0.0f;
            std::fill(std::begin(params.infilRate), std::end(params.infilRate), 0.0f);
            params.routingSurfaceRetention = 1.0e6f;   // P5 has its own suite (HydrologyPipelineRunoff): nothing runs off
            params.routingBaseflowRate = 0.0f;
            params.floodRechargeShare = 0.0f;   // P8 has its own suite (HydrologyPipelineFlood): meanFlow 0 would flood every river week
        }
        Dia::Core::Containers::String256 err;
        BiomeIndex ocean = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean);

        // Every river cell releases exactly k (slope 0); hillslope cells too.
        void SetK(float k)
        {
            params.routingReleaseMin = k;
            params.routingReleaseSlope = 0.0f;
            params.routingReleaseFloor = kFloor;
            params.routingReleaseCeil = kCeil;
            params.routingHillslopeRelease = k;
        }
        // Initialise seeds river stores from the terrain; the cascade tests start from empty rivers.
        bool Init(const HydrologyTerrain& t)
        {
            if (!sim.Initialise(t, params, T::ShippedBiomeRegistry(), err)) return false;
            HydrologyFields& f = F();
            for (uint32_t c = 0; c < f.CellCount(); ++c) f.riverStore[c] = f.riverFlow[c] = f.meanFlow[c] = 0.0f;
            sim.RebaselineStorage();
            return true;
        }
        HydrologyFields& F() { return HT::MutableFields(sim); }
        void Step(Dia::ParallelExecutor::IParallelExecutor& ex)
        {
            sim.Step(params, WaterInput(), ex);
        }
    };

    HydrologyTerrain AllLand(HydrologyTerrain t)
    {
        const BiomeIndex land = T::ShippedBiomeRegistry().Role(BiomeRole::Fallback);
        for (uint32_t i = 0; i < t.biome.Size(); ++i) t.biome[i] = land;
        return t;
    }

    // Every cell becomes a land biome (grid builders default to biome 0, which may be the Ocean role), then `cell` the Ocean.
    HydrologyTerrain OceanMouth(HydrologyTerrain t, BiomeIndex ocean, uint32_t cell)
    {
        t = AllLand(std::move(t));
        Dia::Core::Containers::DynamicArray<uint32_t> cells;
        cells.Reserve(8);
        cells.Add(cell);
        MarkOcean(t, cells, ocean);
        return t;
    }

    // Independent hand loop for a uniform chain: cell i flows into i + 1, the last cell is the terminal (kept or sea).
    struct HandChain
    {
        std::vector<double> store, flow;
        double sea = 0.0, kept = 0.0;
        double k;
        bool oceanMouth;
        HandChain(uint32_t n, double kk, bool mouthIsOcean) : store(n, 0.0), flow(n, 0.0), k(kk), oceanMouth(mouthIsOcean) {}
        void Week()
        {
            const size_t n = store.size();
            double inflow = 0.0;
            const size_t landCells = oceanMouth ? n - 1 : n;
            for (size_t i = 0; i < landCells; ++i)
            {
                const double total = store[i] + inflow;
                const double out = k * total;
                store[i] = total - out;
                flow[i] = out;
                inflow = out;
            }
            if (oceanMouth) sea += inflow; else kept += inflow;
        }
    };

    void ExpectBalance(const WaterTotals& t)
    {
        const double scale = std::max({ t.in, t.seaOut, 1.0 });
        EXPECT_LE(std::abs(t.error), 1e-4 * scale);
    }

    double SumStoresOf(const HydrologySimulation& sim, uint32_t landCells)
    {
        double s = 0.0;
        for (uint32_t i = 0; i < landCells; ++i) s += sim.Fields().riverStore[C(i)] + sim.Fields().surfaceWater[C(i)];
        return s;
    }
}

// AC 10: the pulse at the head reaches every cell down to the mouth within the same Step, attenuated by k per cell.
TEST(HydrologyPipelineCascade, PulseReachesMouthSameWeekAttenuatedByProductOfK)
{
    for (float k : { 0.5f, 0.85f })
    {
        Rig r;
        r.SetK(k);
        const uint32_t n = 40;
        ASSERT_TRUE(r.Init(OceanMouth(MakeLongChain(n, 0.5f), r.ocean, C(n - 1)))) << r.err.AsCStr();
        const double P = 1000.0;
        r.F().riverStore[C(0)] = static_cast<float>(P);
        r.sim.RebaselineStorage();
        Dia::ParallelExecutor::SerialExecutor ex;
        r.Step(ex);
        // Cell i receives the cascade of cells 0..i-1 in the same week: flow_i = P * k^(i+1).
        for (uint32_t i = 0; i < n - 1; ++i)
        {
            const double expect = P * std::pow(static_cast<double>(k), i + 1);
            EXPECT_GT(r.sim.Fields().riverFlow[C(i)], 0.0f) << "cell " << i;
            EXPECT_NEAR(r.sim.Fields().riverFlow[C(i)], expect, 1e-4 * expect + 1e-9) << "cell " << i << " k " << k;
        }
        EXPECT_FLOAT_EQ(r.sim.Fields().riverFlow[C(n - 1)], 0.0f);   // the Ocean cell never accumulates
        EXPECT_FLOAT_EQ(r.sim.Fields().riverStore[C(n - 1)], 0.0f);
    }
}

// AC 10: after the peak the tail decays; the head cell releases k * (1 - k)^(w - 1) * P in week w.
TEST(HydrologyPipelineCascade, TailDecaysAfterThePeak)
{
    Rig r;
    r.SetK(0.5f);
    ASSERT_TRUE(r.Init(OceanMouth(MakeLongChain(40, 0.5f), r.ocean, C(39)))) << r.err.AsCStr();
    r.F().riverStore[C(0)] = 1000.0f;
    r.sim.RebaselineStorage();
    Dia::ParallelExecutor::SerialExecutor ex;
    float prevHead = 1e30f;
    for (uint32_t w = 1; w <= 12; ++w)
    {
        r.Step(ex);
        const float head = r.sim.Fields().riverFlow[C(0)];
        EXPECT_NEAR(head, 1000.0 * 0.5 * std::pow(0.5, w - 1), 1e-3) << "week " << w;
        EXPECT_LT(head, prevHead) << "week " << w;
        prevHead = head;
    }
}

// AC 10: the pulse reaches seaOut in full as weeks grow, with the weekly balance closed every week (Ocean cells hold nothing).
TEST(HydrologyPipelineCascade, PulseReachesSeaOutInFullAndBalances)
{
    for (float k : { 0.5f, 0.85f })
    {
        Rig r;
        r.SetK(k);
        const uint32_t n = 40;
        ASSERT_TRUE(r.Init(OceanMouth(MakeLongChain(n, 0.5f), r.ocean, C(n - 1)))) << r.err.AsCStr();
        const double P = 1000.0;
        r.F().riverStore[C(0)] = static_cast<float>(P);
        r.sim.RebaselineStorage();
        Dia::ParallelExecutor::SerialExecutor ex;
        double sea = 0.0;
        for (uint32_t w = 0; w < 300; ++w)
        {
            r.Step(ex);
            sea += r.sim.LastTotals().seaOut;
            ExpectBalance(r.sim.LastTotals());
            EXPECT_NEAR(r.sim.LastTotals().riverStore + r.sim.LastTotals().surfaceStore, SumStoresOf(r.sim, n), 1e-3) << "week " << w;
        }
        EXPECT_NEAR(sea, P, 1e-4 * P) << "k " << k;
        EXPECT_NEAR(r.sim.LastTotals().riverStore + r.sim.LastTotals().surfaceStore, 0.0, 1e-2) << "k " << k;
    }
}

// AC 10: a land terminal (flow sink) keeps the water as surfaceWater; nothing reaches the sea.
TEST(HydrologyPipelineCascade, LandTerminalKeepsWaterAsSurfaceWater)
{
    Rig r;
    r.SetK(0.5f);
    ASSERT_TRUE(r.Init(AllLand(MakeLongChain(6, 0.5f)))) << r.err.AsCStr();
    r.F().riverStore[C(0)] = 100.0f;
    r.sim.RebaselineStorage();
    Dia::ParallelExecutor::SerialExecutor ex;
    double sea = 0.0;
    for (uint32_t w = 0; w < 200; ++w)
    {
        r.Step(ex);
        sea += r.sim.LastTotals().seaOut;
        ExpectBalance(r.sim.LastTotals());
    }
    EXPECT_EQ(sea, 0.0);
    EXPECT_NEAR(r.sim.Fields().surfaceWater[C(5)], 100.0, 1e-2);
    EXPECT_NEAR(SumStoresOf(r.sim, 6), 100.0, 1e-2);
}

// AC 10a: the centre of mass of the stored pulse advances k / (1 - k) cells per week (k = 0.5 and 0.85).
TEST(HydrologyPipelineCascade, CentreOfMassAdvancesKOverOneMinusKPerWeek)
{
    struct Case { float k; uint32_t weeks; };
    for (const Case c : { Case{ 0.5f, 10 }, Case{ 0.85f, 4 } })
    {
        Rig r;
        r.SetK(c.k);
        const uint32_t n = 400;   // long enough that the pulse never reaches the end
        ASSERT_TRUE(r.Init(AllLand(MakeLongChain(n, 0.1f)))) << r.err.AsCStr();
        r.F().riverStore[C(0)] = 1000.0f;
        r.sim.RebaselineStorage();
        Dia::ParallelExecutor::SerialExecutor ex;
        for (uint32_t w = 0; w < c.weeks; ++w) r.Step(ex);
        double mass = 0.0, moment = 0.0;
        for (uint32_t i = 0; i < n; ++i)
        {
            mass += r.sim.Fields().riverStore[C(i)];
            moment += static_cast<double>(i) * r.sim.Fields().riverStore[C(i)];
        }
        const double perWeek = c.k / (1.0 - c.k);
        EXPECT_NEAR(moment / mass, perWeek * c.weeks, 0.02 * perWeek * c.weeks) << "k " << c.k;
    }
}

// AC 10a: the sim equals an independent out = k * (store + inflow) hand loop, cell by cell, with a non-uniform start.
TEST(HydrologyPipelineCascade, MatchesIndependentHandLoopCellByCell)
{
    for (float k : { 0.5f, 0.85f, 0.2f })
    {
        Rig r;
        r.SetK(k);
        const uint32_t n = 40;
        ASSERT_TRUE(r.Init(OceanMouth(MakeLongChain(n, 0.5f), r.ocean, C(n - 1)))) << r.err.AsCStr();
        HandChain hand(n, k, true);
        for (uint32_t i = 0; i < n - 1; ++i)
        {
            const float v = 10.0f * static_cast<float>((i * 7) % 5);
            r.F().riverStore[C(i)] = v;
            hand.store[i] = v;
        }
        r.sim.RebaselineStorage();
        Dia::ParallelExecutor::SerialExecutor ex;
        double sea = 0.0;
        for (uint32_t w = 0; w < 25; ++w)
        {
            r.Step(ex);
            hand.Week();
            sea += r.sim.LastTotals().seaOut;
            for (uint32_t i = 0; i < n - 1; ++i)
            {
                EXPECT_NEAR(r.sim.Fields().riverStore[C(i)], hand.store[i], 1e-4 * std::abs(hand.store[i]) + 1e-4)
                    << "store cell " << i << " week " << w << " k " << k;
                EXPECT_NEAR(r.sim.Fields().riverFlow[C(i)], hand.flow[i], 1e-4 * std::abs(hand.flow[i]) + 1e-4)
                    << "flow cell " << i << " week " << w << " k " << k;
            }
        }
        EXPECT_NEAR(sea, hand.sea, 1e-4 * std::max(hand.sea, 1.0)) << "k " << k;
    }
}

// AC 11: two tributaries feeding one cell give the same result whichever carries which store; matches a hand loop.
TEST(HydrologyPipelineCascade, ConfluenceResultIndependentOfTributaryOrder)
{
    const HydrologyTerrain base = MakeConfluence();
    const Dia::Geometry2D::HexTopology topo(base.width, base.height);
    const uint32_t target = TestGridDetail::Idx(base, 4, 4);
    const uint32_t down = topo.NeighbourAt(target, 4);
    const uint32_t feeders[2] = { topo.NeighbourAt(target, 1), topo.NeighbourAt(target, 2) };

    struct Result { float targetFlow, downFlow, downStore, targetStore; };
    auto run = [&](float a, float b, bool reverseExecutor) {
        Rig r;
        r.SetK(0.6f);
        EXPECT_TRUE(r.Init(AllLand(base))) << r.err.AsCStr();
        r.F().riverStore[feeders[0]] = a;
        r.F().riverStore[feeders[1]] = b;
        r.sim.RebaselineStorage();
        HT::ReverseRangeExecutor rev;
        Dia::ParallelExecutor::SerialExecutor ser;
        Dia::ParallelExecutor::IParallelExecutor& ex = reverseExecutor
            ? static_cast<Dia::ParallelExecutor::IParallelExecutor&>(rev)
            : static_cast<Dia::ParallelExecutor::IParallelExecutor&>(ser);
        r.Step(ex);
        return Result{ r.sim.Fields().riverFlow[target], r.sim.Fields().riverFlow[down], r.sim.Fields().riverStore[down],
                       r.sim.Fields().riverStore[target] };
    };
    const Result ab = run(30.0f, 70.0f, false);
    const Result ba = run(70.0f, 30.0f, false);
    const Result abRev = run(30.0f, 70.0f, true);
    EXPECT_EQ(ab.targetFlow, ba.targetFlow);
    EXPECT_EQ(ab.downFlow, ba.downFlow);
    EXPECT_EQ(ab.downStore, ba.downStore);
    EXPECT_EQ(ab.targetFlow, abRev.targetFlow);
    EXPECT_EQ(ab.downFlow, abRev.downFlow);

    const double k = 0.6;
    const double tTotal = k * 30.0 + k * 70.0;           // both feeders release k of their store into the target
    EXPECT_NEAR(ab.targetFlow, k * tTotal, 1e-4);
    EXPECT_NEAR(ab.targetStore, tTotal - k * tTotal, 1e-4);
    EXPECT_NEAR(ab.downFlow, k * (k * tTotal), 1e-4);
}

// AC 12: with everything else equal, larger drops deliver a higher same-week fraction to the end of the chain.
TEST(HydrologyPipelineCascade, SteeperChainDeliversHigherSameWeekFraction)
{
    Rig r;
    r.params.routingReleaseMin = 0.1f;
    r.params.routingReleaseSlope = 0.3f;
    r.params.routingReleaseFloor = kFloor;
    r.params.routingReleaseCeil = kCeil;
    ASSERT_TRUE(r.Init(AllLand(MakeSteepAndFlatChains()))) << r.err.AsCStr();
    const HydrologyTerrain& t = r.sim.Terrain();
    const uint32_t steepHead = TestGridDetail::Idx(t, 2, 0), flatHead = TestGridDetail::Idx(t, 6, 0);
    const uint32_t steepEnd = TestGridDetail::Idx(t, 2, 3), flatEnd = TestGridDetail::Idx(t, 6, 3);
    r.F().riverStore[steepHead] = 100.0f;
    r.F().riverStore[flatHead] = 100.0f;
    r.sim.RebaselineStorage();
    Dia::ParallelExecutor::SerialExecutor ex;
    r.Step(ex);
    const float steep = r.sim.Fields().riverFlow[steepEnd], flat = r.sim.Fields().riverFlow[flatEnd];
    EXPECT_GT(steep, flat);
    // Hand value: k = clamp(0.1 + 0.3 * drop) per cell; the last cell has drop 0.
    auto fraction = [](double drop) {
        const double k = std::clamp(0.1 + 0.3 * drop, 0.05, 0.95);
        return k;
    };
    const double steepExpect = 100.0 * fraction(2.0) * fraction(2.0) * fraction(2.0) * fraction(0.0);
    const double flatExpect = 100.0 * fraction(0.1) * fraction(0.1) * fraction(0.1) * fraction(0.0);
    EXPECT_NEAR(steep, steepExpect, 1e-4 * steepExpect + 1e-6);
    EXPECT_NEAR(flat, flatExpect, 1e-4 * flatExpect + 1e-6);
}

// Determinism: bit-identical fields and seaOut at 1, 2, 7 and 16 ranges, serially, and in reverse order. Two chains plus
// every other cell as its own tree, a store everywhere, one Ocean mouth.
TEST(HydrologyPipelineCascade, BitIdenticalAcrossExecutors)
{
    struct Snapshot
    {
        std::vector<float> store, flow, surface;
        double sea = 0.0;
    };
    auto run = [](Dia::ParallelExecutor::IParallelExecutor& ex) {
        Rig r;
        r.SetK(0.7f);
        HydrologyTerrain t = AllLand(MakeTwoChains());
        const uint32_t mouth = TestGridDetail::Idx(t, 6, 3);
        t = OceanMouth(std::move(t), r.ocean, mouth);
        EXPECT_TRUE(r.Init(t)) << r.err.AsCStr();
        const uint32_t n = static_cast<uint32_t>(t.width) * t.height;
        for (uint32_t c = 0; c < n; ++c) r.F().riverStore[c] = 1.0f + 0.37f * static_cast<float>((c * 13) % 11);
        r.sim.RebaselineStorage();
        Snapshot s;
        for (uint32_t w = 0; w < 12; ++w)
        {
            r.Step(ex);
            s.sea += r.sim.LastTotals().seaOut;
        }
        for (uint32_t c = 0; c < n; ++c)
        {
            s.store.push_back(r.sim.Fields().riverStore[c]);
            s.flow.push_back(r.sim.Fields().riverFlow[c]);
            s.surface.push_back(r.sim.Fields().surfaceWater[c]);
        }
        return s;
    };
    Dia::ParallelExecutor::SerialExecutor serial;
    const Snapshot ref = run(serial);
    EXPECT_GT(ref.sea, 0.0);
    auto expectSame = [&](const Snapshot& s, const char* what) {
        ASSERT_EQ(s.store.size(), ref.store.size()) << what;
        EXPECT_EQ(0, std::memcmp(s.store.data(), ref.store.data(), s.store.size() * sizeof(float))) << what;
        EXPECT_EQ(0, std::memcmp(s.flow.data(), ref.flow.data(), s.flow.size() * sizeof(float))) << what;
        EXPECT_EQ(0, std::memcmp(s.surface.data(), ref.surface.data(), s.surface.size() * sizeof(float))) << what;
        EXPECT_EQ(0, std::memcmp(&s.sea, &ref.sea, sizeof(double))) << what;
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
// Task 9: basin nodes. Expected values come from hand arithmetic in each test (capacity = sum(spill - bed) * depthScale,
// level above every bed = (V / depthScale + sum(beds)) / cellCount), never from BasinCurve.

namespace
{
    // MakeBasinWithInflowAndOutflow: lake column x=1 rows 1..4, beds below, spill 9 at (1,5), inflow river cell (1,0).
    constexpr float kLakeBeds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
    constexpr float kLakeBedSum = 31.5f;
    uint32_t At(const HydrologyTerrain& t, uint32_t x, uint32_t y) { return TestGridDetail::Idx(t, x, y); }

    // Sets basin 0's committed volume and level (all four lake cells open, level above every bed).
    void SetLake(Rig& r, double volume)
    {
        const double s = r.params.basinDepthScale;
        HT::MutableBasins(r.sim).volume[0] = static_cast<float>(volume);
        HT::MutableBasins(r.sim).level[0] = static_cast<float>((volume / s + kLakeBedSum) / 4.0);
        r.sim.RebaselineStorage();
    }
}

// AC 13: inflow into a basin fills it and raises its level along the capacity curve.
TEST(HydrologyPipelineCascade, BasinInflowFillsAndRaisesLevelAlongCurve)
{
    Rig r;
    r.SetK(0.5f);
    const HydrologyTerrain t = AllLand(MakeBasinWithInflowAndOutflow());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    ASSERT_EQ(r.sim.WorkingBasins().Size(), 1u);
    const double s = r.params.basinDepthScale;
    ASSERT_GT(s, 0.0);
    SetLake(r, 3.0 * s);                                  // level 8.625, above every bed
    const double P = 0.8 * s, k = 0.5;
    r.F().riverStore[At(t, 1, 0)] = static_cast<float>(P);
    r.sim.RebaselineStorage();
    Dia::ParallelExecutor::SerialExecutor ex;
    r.Step(ex);
    const double expectVolume = 3.0 * s + k * P;          // 3.4 s, below the capacity of 4.5 s
    EXPECT_NEAR(r.sim.Basins().volume[0], expectVolume, 1e-4 * expectVolume);
    EXPECT_NEAR(r.sim.Basins().level[0], (expectVolume / s + kLakeBedSum) / 4.0, 1e-4);   // 8.725
    EXPECT_NEAR(r.sim.Fields().riverFlow[At(t, 1, 0)], k * P, 1e-4 * k * P);
    EXPECT_FLOAT_EQ(r.sim.Fields().riverStore[At(t, 1, 5)], 0.0f);   // nothing reached the spill cell
    ExpectBalance(r.sim.LastTotals());
    EXPECT_NEAR(r.sim.LastTotals().basinStore, expectVolume, 1e-4 * expectVolume);
}

// AC 13a: above capacity the overflow leaves through the spill cell the same week and the volume is the capacity.
TEST(HydrologyPipelineCascade, BasinOverflowLeavesThroughSpillCellSameWeek)
{
    Rig r;
    r.SetK(0.5f);
    const HydrologyTerrain t = AllLand(MakeBasinWithInflowAndOutflow());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const double s = r.params.basinDepthScale;
    const double capacity = (1.0 + 1.5 + 1.5 + 0.5) * s;   // sum(9 - bed) * s = 4.5 s
    SetLake(r, 4.4 * s);
    const double P = 1.0 * s, k = 0.5;
    r.F().riverStore[At(t, 1, 0)] = static_cast<float>(P);
    r.sim.RebaselineStorage();
    Dia::ParallelExecutor::SerialExecutor ex;
    r.Step(ex);
    const double overflow = 4.4 * s + k * P - capacity;     // 0.4 s
    EXPECT_NEAR(r.sim.Basins().volume[0], capacity, 1e-4 * capacity);
    EXPECT_NEAR(r.sim.Basins().level[0], 9.0, 1e-4);
    // Spill cell (1,5) is a river cell: out = k * overflow this very week, the rest stays in its river store.
    EXPECT_NEAR(r.sim.Fields().riverFlow[At(t, 1, 5)], k * overflow, 1e-4 * overflow);
    EXPECT_NEAR(r.sim.Fields().riverStore[At(t, 1, 5)], (1.0 - k) * overflow, 1e-4 * overflow);
    // (1,6) is the land terminal: it received k * overflow, released k of it, kept the rest and the released share as surface water.
    EXPECT_NEAR(r.sim.Fields().surfaceWater[At(t, 1, 6)], k * k * overflow, 1e-4 * overflow);
    ExpectBalance(r.sim.LastTotals());
}

// AC 13c: water on a dry basin's footprint follows the in-basin directions to the pit and never crosses to the spill.
TEST(HydrologyPipelineCascade, DryBasinFootprintWaterReachesPitAndDoesNotCrossToSpill)
{
    Rig r;
    r.SetK(0.5f);
    const HydrologyTerrain t = AllLand(MakeDryBasinCrossedBySpillDirections());   // WG directions all S, pit at (3,3)
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const double s = r.params.basinDepthScale, k = 0.5, P = 100.0;
    // P7 (task 15) moves the stores of a newly inundated footprint cell into the volume; clear Initialise's seeds so this test
    // keeps measuring only the routed water.
    for (uint32_t j = 0; j < t.basins[0].cellCount; ++j)
    {
        const uint32_t cell = t.basinCells[t.basins[0].firstCell + j];
        r.F().surfaceWater[cell] = r.F().soilMoisture[cell] = r.F().groundWater[cell] = r.F().riverStore[cell] = 0.0f;
    }
    r.F().riverStore[At(t, 3, 1)] = static_cast<float>(P);
    r.sim.RebaselineStorage();
    Dia::ParallelExecutor::SerialExecutor ex;
    r.Step(ex);
    // (3,1) releases k P into (3,2); (3,2) releases k^2 P into the pit, which enters the basin volume. The level then clears
    // every footprint bed, so P7 also moves what (3,2) kept ((1 - k) k P) into the volume: k P in all.
    const double expectVolume = k * P;
    EXPECT_NEAR(r.sim.Basins().volume[0], expectVolume, 1e-4 * expectVolume);
    // Beds 7, 8, 8, 8 lie below the level: V = s * (4 L - 31) for 8 < L < 8.5.
    const double expectLevel = (expectVolume / s + 31.0) / 4.0;
    ASSERT_GT(expectLevel, 8.0);
    ASSERT_LT(expectLevel, 8.5);
    EXPECT_NEAR(r.sim.Basins().level[0], expectLevel, 1e-4);
    const uint32_t spill = At(t, 3, 7);
    EXPECT_FLOAT_EQ(r.sim.Fields().riverStore[spill], 0.0f);
    EXPECT_FLOAT_EQ(r.sim.Fields().surfaceWater[spill], 0.0f);
    EXPECT_FLOAT_EQ(r.sim.Fields().riverFlow[spill], 0.0f);
    ExpectBalance(r.sim.LastTotals());
}

// AC 14: a tiny depression is never inundated and routes at the World Generation directions.
TEST(HydrologyPipelineCascade, TinyDepressionRoutesAtWorldGenerationDirections)
{
    Rig r;
    r.SetK(0.5f);
    HydrologyTerrain t = AllLand(MakeTinyDepressions());   // basin 0: column x=1 rows 1..2, dropped; spill cell (1,3)
    t.flowDirection[At(t, 1, 1)] = 4;
    t.flowDirection[At(t, 1, 2)] = 4;
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EXPECT_EQ(r.sim.BasinKindOf(At(t, 1, 1)), BasinKind::None);
    EXPECT_EQ(r.sim.BasinKindOf(At(t, 1, 2)), BasinKind::None);
    r.F().riverStore[At(t, 1, 1)] = 100.0f;
    r.sim.RebaselineStorage();
    Dia::ParallelExecutor::SerialExecutor ex;
    r.Step(ex);
    EXPECT_EQ(r.sim.Inundated()[At(t, 1, 1)], 0);
    EXPECT_EQ(r.sim.Inundated()[At(t, 1, 2)], 0);
    EXPECT_NEAR(r.sim.Fields().riverStore[At(t, 1, 1)], 50.0, 1e-3);
    EXPECT_NEAR(r.sim.Fields().riverStore[At(t, 1, 2)], 25.0, 1e-3);
    EXPECT_NEAR(r.sim.Fields().riverStore[At(t, 1, 3)], 12.5, 1e-3);
    EXPECT_NEAR(r.sim.Fields().surfaceWater[At(t, 1, 3)], 12.5, 1e-3);
    ExpectBalance(r.sim.LastTotals());
}

namespace
{
    // MakeBasinChain3 with the mouth (1,7) an Ocean cell; K = 0.5; every lake at its capacity (level = spill height 9).
    struct ChainRig
    {
        Rig r;
        HydrologyTerrain t;
        double cap[3] = { 0, 0, 0 };
        bool Init()
        {
            r.SetK(0.5f);
            t = OceanMouth(MakeBasinChain3(), r.ocean, At(MakeBasinChain3(), 1, 7));
            if (!r.Init(t)) return false;
            const double s = r.params.basinDepthScale;
            cap[0] = (9.0 - 8.0) * s;
            cap[1] = (9.0 - 7.5) * s;
            cap[2] = (9.0 - 8.2) * s;
            for (uint32_t w = 0; w < 3; ++w)
            {
                HT::MutableBasins(r.sim).volume[w] = static_cast<float>(cap[w]);
                HT::MutableBasins(r.sim).level[w] = 9.0f;
            }
            r.sim.RebaselineStorage();
            return true;
        }
    };
}

// AC 17: three basins in series, all at spill, pass an inflow pulse to the sea in one week.
TEST(HydrologyPipelineCascade, ThreeBasinsInSeriesAtSpillPassPulseToSeaSameWeek)
{
    ChainRig c;
    ASSERT_TRUE(c.Init()) << c.r.err.AsCStr();
    ASSERT_EQ(c.r.sim.WorkingBasins().Size(), 3u);
    const double P = 100.0, k = 0.5;
    c.r.F().riverStore[At(c.t, 1, 0)] = static_cast<float>(P);
    c.r.sim.RebaselineStorage();
    Dia::ParallelExecutor::SerialExecutor ex;
    c.r.Step(ex);
    // (1,0) -> A: kP over; A spills it to (1,2) which releases k of it; and so on: k^4 P reaches the sea this week.
    EXPECT_NEAR(c.r.sim.LastTotals().seaOut, P * std::pow(k, 4), 1e-4);
    for (uint32_t w = 0; w < 3; ++w)
    {
        EXPECT_NEAR(c.r.sim.Basins().volume[w], c.cap[w], 1e-4 * c.cap[w]) << "basin " << w;
        EXPECT_NEAR(c.r.sim.Basins().level[w], 9.0, 1e-4) << "basin " << w;
    }
    EXPECT_NEAR(c.r.sim.Fields().riverFlow[At(c.t, 1, 2)], P * k * k, 1e-4);
    EXPECT_NEAR(c.r.sim.Fields().riverFlow[At(c.t, 1, 4)], P * k * k * k, 1e-4);
    EXPECT_NEAR(c.r.sim.Fields().riverFlow[At(c.t, 1, 6)], P * k * k * k * k, 1e-4);
}

// Balance on the basin-chain grid every week (through totals) and the pulse drains to the sea in the end.
TEST(HydrologyPipelineCascade, BasinChainBalancesEveryWeekAndDrainsToSea)
{
    ChainRig c;
    ASSERT_TRUE(c.Init()) << c.r.err.AsCStr();
    c.r.F().riverStore[At(c.t, 1, 0)] = 100.0f;
    c.r.sim.RebaselineStorage();
    Dia::ParallelExecutor::SerialExecutor ex;
    double sea = 0.0;
    for (uint32_t w = 0; w < 80; ++w)
    {
        c.r.Step(ex);
        sea += c.r.sim.LastTotals().seaOut;
        const WaterTotals& tot = c.r.sim.LastTotals();
        EXPECT_LE(std::abs(tot.error), 1e-4 * std::max({ tot.in, tot.seaOut, tot.storage, 1.0 })) << "week " << w;
    }
    EXPECT_NEAR(sea, 100.0, 1e-2);
}

// Basin evaporation: basin.evap_rate * mean T over the inundated cells * inundatedCount * (1 - iceFraction), to basinEvapOut.
TEST(HydrologyPipelineCascade, BasinEvaporationUsesOpenCellsAndMeanTemperature)
{
    for (float ice : { 0.0f, 0.5f })
    {
        Rig r;
        r.SetK(0.5f);
        r.params.basinEvapRate = 0.05f;
        r.params.freezeThawRate = 0.0f;   // P1 would thaw the preset basin ice at this temperature; keep it for the evaporation check
        const HydrologyTerrain t = AllLand(MakeBasinWithInflowAndOutflow());
        ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
        const double s = r.params.basinDepthScale;
        SetLake(r, 3.0 * s);
        HT::MutableBasins(r.sim).iceFraction[0] = ice;
        const uint32_t n = static_cast<uint32_t>(t.width) * t.height;
        std::vector<float> temp(n, 0.9f);
        const float lakeT[4] = { 0.2f, 0.4f, 0.6f, 0.8f };   // mean over the four inundated cells = 0.5
        for (uint32_t i = 0; i < 4; ++i) temp[At(t, 1, 1 + i)] = lakeT[i];
        WaterInput in;
        in.temperature = temp.data();
        Dia::ParallelExecutor::SerialExecutor ex;
        r.sim.Step(r.params, in, ex);
        const double expectEvap = 0.05 * 0.5 * (4.0 * (1.0 - ice));   // 0.1 and 0.05
        EXPECT_NEAR(r.sim.LastTotals().basinEvapOut, expectEvap, 1e-5) << "ice " << ice;
        EXPECT_NEAR(r.sim.Basins().volume[0], 3.0 * s - expectEvap, 1e-4) << "ice " << ice;
        ExpectBalance(r.sim.LastTotals());
    }
}

// Basin evaporation is clipped to the volume in the basin.
TEST(HydrologyPipelineCascade, BasinEvaporationIsClippedToVolume)
{
    Rig r;
    r.SetK(0.5f);
    r.params.basinEvapRate = 0.05f;
    const HydrologyTerrain t = AllLand(MakeBasinWithInflowAndOutflow());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    HT::MutableBasins(r.sim).volume[0] = 0.04f;
    HT::MutableBasins(r.sim).level[0] = 8.6f;   // above every bed, so all four cells are inundated
    r.sim.RebaselineStorage();
    const uint32_t n = static_cast<uint32_t>(t.width) * t.height;
    std::vector<float> temp(n, 0.5f);
    WaterInput in;
    in.temperature = temp.data();
    Dia::ParallelExecutor::SerialExecutor ex;
    r.sim.Step(r.params, in, ex);
    EXPECT_NEAR(r.sim.LastTotals().basinEvapOut, 0.04, 1e-6);   // wanted 0.05 * 0.5 * 4 = 0.1
    EXPECT_NEAR(r.sim.Basins().volume[0], 0.0, 1e-6);
    ExpectBalance(r.sim.LastTotals());
}

// Water seeded on an inundated cell (Task 6b seeds river cells on lake footprints) stays in storage: neither lost nor counted twice.
TEST(HydrologyPipelineCascade, WaterSeededOnInundatedCellStaysInStorage)
{
    // Twin rigs, identical but for 7 units of river water on inundated footprint cell (1,2): storage differs by exactly 7.
    Rig seeded, plain;
    const HydrologyTerrain t = AllLand(MakeBasinWithInflowAndOutflow());
    for (Rig* r : { &seeded, &plain })
    {
        r->SetK(0.5f);
        ASSERT_TRUE(r->Init(t)) << r->err.AsCStr();
        SetLake(*r, 3.0 * r->params.basinDepthScale);
    }
    seeded.F().riverStore[At(t, 1, 2)] = 7.0f;
    seeded.sim.RebaselineStorage();
    Dia::ParallelExecutor::SerialExecutor ex;
    for (uint32_t w = 0; w < 3; ++w)
    {
        seeded.Step(ex);
        plain.Step(ex);
        EXPECT_FLOAT_EQ(seeded.sim.Fields().riverStore[At(t, 1, 2)], 7.0f);
        EXPECT_NEAR(seeded.sim.LastTotals().storage - plain.sim.LastTotals().storage, 7.0, 1e-4);
        EXPECT_NEAR(seeded.sim.LastTotals().basinStore, plain.sim.LastTotals().basinStore, 1e-6);
        ExpectBalance(seeded.sim.LastTotals());
    }
}

// Determinism: the basin chain plus a store on every other cell, evaporation on, bit-identical at any executor split.
TEST(HydrologyPipelineCascade, BasinChainBitIdenticalAcrossExecutors)
{
    struct Snapshot
    {
        std::vector<float> store, flow, surface, volume, level;
        double sea = 0.0, evap = 0.0;
    };
    auto run = [](Dia::ParallelExecutor::IParallelExecutor& ex) {
        ChainRig c;
        c.r.params.basinEvapRate = 0.02f;
        EXPECT_TRUE(c.Init()) << c.r.err.AsCStr();
        const uint32_t n = static_cast<uint32_t>(c.t.width) * c.t.height;
        for (uint32_t i = 0; i < n; ++i) c.r.F().riverStore[i] = 1.0f + 0.37f * static_cast<float>((i * 13) % 11);
        c.r.sim.RebaselineStorage();
        std::vector<float> temp(n, 0.6f);
        WaterInput in;
        in.temperature = temp.data();
        Snapshot s;
        for (uint32_t w = 0; w < 12; ++w)
        {
            c.r.sim.Step(c.r.params, in, ex);
            s.sea += c.r.sim.LastTotals().seaOut;
            s.evap += c.r.sim.LastTotals().basinEvapOut;
        }
        for (uint32_t i = 0; i < n; ++i)
        {
            s.store.push_back(c.r.sim.Fields().riverStore[i]);
            s.flow.push_back(c.r.sim.Fields().riverFlow[i]);
            s.surface.push_back(c.r.sim.Fields().surfaceWater[i]);
        }
        for (uint32_t w = 0; w < 3; ++w)
        {
            s.volume.push_back(c.r.sim.Basins().volume[w]);
            s.level.push_back(c.r.sim.Basins().level[w]);
        }
        return s;
    };
    Dia::ParallelExecutor::SerialExecutor serial;
    const Snapshot ref = run(serial);
    EXPECT_GT(ref.sea, 0.0);
    EXPECT_GT(ref.evap, 0.0);
    auto expectSame = [&](const Snapshot& s, const char* what) {
        auto same = [&](const std::vector<float>& a, const std::vector<float>& b) {
            return a.size() == b.size() && 0 == std::memcmp(a.data(), b.data(), a.size() * sizeof(float));
        };
        EXPECT_TRUE(same(s.store, ref.store)) << what;
        EXPECT_TRUE(same(s.flow, ref.flow)) << what;
        EXPECT_TRUE(same(s.surface, ref.surface)) << what;
        EXPECT_TRUE(same(s.volume, ref.volume)) << what;
        EXPECT_TRUE(same(s.level, ref.level)) << what;
        EXPECT_EQ(0, std::memcmp(&s.sea, &ref.sea, sizeof(double))) << what;
        EXPECT_EQ(0, std::memcmp(&s.evap, &ref.evap, sizeof(double))) << what;
    };
    for (uint32_t ranges : { 1u, 2u, 7u, 16u })
    {
        HT::FixedRangeExecutor ex(ranges);
        expectSame(run(ex), "fixed ranges");
    }
    HT::ReverseRangeExecutor rev;
    expectSame(run(rev), "reverse");
}
