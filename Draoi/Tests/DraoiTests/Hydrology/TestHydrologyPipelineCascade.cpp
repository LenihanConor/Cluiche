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
