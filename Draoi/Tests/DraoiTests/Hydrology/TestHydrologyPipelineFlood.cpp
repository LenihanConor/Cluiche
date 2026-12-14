// Hydrology pipeline: P8 floodplain flags and recharge (water-pipeline task 17; ACs 18, 18a, 19) and the P8 mean flow and
// weeks counters (task 18; ACs 21a, 21b).
// Expected values are hand arithmetic in each test. The rig fixes the release rate at 0.5 for river cells, so a river cell
// holding riverStore S (no inflow) reads riverFlow = 0.5 S and keeps riverStore = 0.5 S after the cascade; the flood parameters
// are set explicitly so the tests do not depend on the shipped defaults. flood.mean_weeks is 1e9 here, so the running mean
// (updated first in P8, task 18) stays at its seeded value to float precision and the hand values below hold; the
// HydrologyPipelineCounters suite at the end of this file sets its own mean_weeks.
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
        Rig()
        {
            params.freezeRate = 0.0f;                                                       // P1 has its own suite
            std::fill(std::begin(params.infilRate), std::end(params.infilRate), 0.0f);      // P3 has its own suite
            params.evapEtRate = params.evapSurfaceRate = 0.0f;                              // P4 has its own suite
            params.routingSurfaceRetention = 1.0e6f;                                        // P5 has its own suite
            params.routingBaseflowRate = 0.0f;
            params.routingReleaseMin = 0.5f;                                                // river release rate k = 0.5 exactly
            params.routingReleaseSlope = 0.0f;
            params.routingReleaseFloor = 0.0f;
            params.routingReleaseCeil = 1.0f;
            params.floodBankfullFactor = 1.8f;
            params.floodMinFlow = 0.001f;
            params.floodFloodplainRise = 0.02f;
            params.floodRechargeShare = 0.3f;
            params.floodMeanWeeks = 1.0e9f;
        }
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
        // River cell `c` with a running mean `mean` and a channel store `store` (flow after the cascade = 0.5 * store).
        void Seed(uint32_t c, float mean, float store)
        {
            F().meanFlow[c] = mean;
            F().riverStore[c] = store;
            sim.RebaselineStorage();
        }
        void Step(Dia::ParallelExecutor::IParallelExecutor& ex)
        {
            std::vector<float> zero(F().CellCount(), 0.0f);
            WaterInput in;
            in.waterToGround = zero.data();
            in.temperature = zero.data();
            sim.Step(params, in, ex);
        }
        void Step()
        {
            Dia::ParallelExecutor::SerialExecutor ex;
            Step(ex);
        }
    };

    HydrologyTerrain AllLand(HydrologyTerrain t)
    {
        const BiomeIndex land = T::ShippedBiomeRegistry().Role(BiomeRole::Fallback);
        for (uint32_t i = 0; i < t.biome.Size(); ++i) t.biome[i] = land;
        return t;
    }

    uint32_t At(const HydrologyTerrain& t, uint32_t x, uint32_t y) { return TestGridDetail::Idx(t, x, y); }

    float LandSoilCapacity(const Rig& r) { return r.params.soilCapacity[T::ShippedBiomeRegistry().Role(BiomeRole::Fallback)]; }

    // Leaves `cell` with exactly `room` of soil room (capacity * mult = room).
    void LimitSoilRoom(HydrologyTerrain& t, const Rig& r, uint32_t cell, float room)
    {
        t.soilDepthMult[cell] = room / LandSoilCapacity(r);
    }

    void ExpectBalance(const WaterTotals& t)
    {
        const double out = t.seaOut + t.etOut + t.drawOut + t.basinEvapOut;
        const double scale = std::max({ t.in, out, 1.0 });
        EXPECT_LE(std::abs(t.error), 1e-4 * scale);
    }

    // R1 = (4,4); its neighbours by direction (see MakeFloodplain).
    uint32_t Nb(const HydrologyTerrain& t, uint32_t cell, uint32_t dir)
    {
        const Dia::Geometry2D::HexTopology topo(t.width, t.height);
        return topo.NeighbourAt(cell, dir);
    }
}

// AC 18: a river cell at steady flow (flow == its running mean, below bankfull_factor x mean) never floods.
TEST(HydrologyPipelineFlood, SteadyFlowNeverFloods)
{
    Rig r;
    const HydrologyTerrain t = AllLand(MakeFloodplain());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const uint32_t r1 = At(t, 4, 4);
    for (int week = 0; week < 4; ++week)
    {
        r.Seed(r1, 1.0f, 2.0f);   // flow = 1.0 = mean
        r.Step();
        EXPECT_FLOAT_EQ(r.sim.Fields().riverFlow[r1], 1.0f);
        for (uint32_t c = 0; c < r.sim.Fields().CellCount(); ++c)
            EXPECT_EQ(r.sim.Fields().flooded[c], 0) << "week " << week << " cell " << c;
        ExpectBalance(r.sim.LastTotals());
    }
}

// AC 18: a pulse above bankfull (flow 4 > 1.8 x mean 1) floods the river cell and every non-inundated neighbour at most
// floodplain_rise above it (level, 0.015 above, and lower ones); the neighbour 0.5 higher does not, nor does anything else.
TEST(HydrologyPipelineFlood, PulseFloodsRiverAndLowNeighbours)
{
    Rig r;
    const HydrologyTerrain t = AllLand(MakeFloodplain());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const uint32_t r1 = At(t, 4, 4);
    r.Seed(r1, 1.0f, 8.0f);
    r.Step();
    EXPECT_FLOAT_EQ(r.sim.Fields().riverFlow[r1], 4.0f);
    const uint32_t flooded[6] = { r1, Nb(t, r1, 0), Nb(t, r1, 1), Nb(t, r1, 3), Nb(t, r1, 4), Nb(t, r1, 5) };
    for (uint32_t c = 0; c < r.sim.Fields().CellCount(); ++c)
    {
        const bool expect = std::find(std::begin(flooded), std::end(flooded), c) != std::end(flooded);
        EXPECT_EQ(r.sim.Fields().flooded[c] != 0, expect) << "cell " << c;
    }
    EXPECT_EQ(r.sim.Fields().flooded[Nb(t, r1, 2)], 0);   // 10.5, higher than river + rise
    ExpectBalance(r.sim.LastTotals());
}

// AC 18: the flag clears the week after the flow drops back under bankfull.
TEST(HydrologyPipelineFlood, FlagClearsTheWeekAfter)
{
    Rig r;
    const HydrologyTerrain t = AllLand(MakeFloodplain());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const uint32_t r1 = At(t, 4, 4);
    r.Seed(r1, 1.0f, 8.0f);
    r.Step();
    EXPECT_EQ(r.sim.Fields().flooded[r1], 1);
    EXPECT_EQ(r.sim.Fields().flooded[Nb(t, r1, 0)], 1);
    r.Seed(r1, 1.0f, 2.0f);   // flow 1.0: under bankfull
    r.Step();
    for (uint32_t c = 0; c < r.sim.Fields().CellCount(); ++c) EXPECT_EQ(r.sim.Fields().flooded[c], 0) << "cell " << c;
    ExpectBalance(r.sim.LastTotals());
}

// AC 18: a neighbour that is inundated never floods (and takes no recharge). Lake column x=1 rows 1..4 at 3 x depth scale
// (level 8.625); the spill cell (1,5) is a river at elevation 9, its N neighbour (1,4) is inundated at elevation 9.
TEST(HydrologyPipelineFlood, InundatedNeighbourNeverFloods)
{
    Rig r;
    const HydrologyTerrain t = AllLand(MakeBasinWithInflowAndOutflow());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const double s = r.params.basinDepthScale;
    HT::MutableBasins(r.sim).volume[0] = static_cast<float>(3.0 * s);
    HT::MutableBasins(r.sim).level[0] = static_cast<float>((3.0 + 31.5) / 4.0);
    const uint32_t river = At(t, 1, 5), lake = At(t, 1, 4), below = At(t, 1, 6);
    r.Seed(river, 1.0f, 8.0f);
    r.Step();
    EXPECT_EQ(r.sim.Fields().flooded[river], 1);
    EXPECT_EQ(r.sim.Fields().flooded[below], 1);   // lower river neighbour, not inundated
    EXPECT_EQ(r.sim.Fields().flooded[lake], 0);
    EXPECT_FLOAT_EQ(r.sim.Fields().soilMoisture[lake], 0.0f);
    ExpectBalance(r.sim.LastTotals());
}

// AC 18: an Ocean neighbour never floods and takes no recharge.
TEST(HydrologyPipelineFlood, OceanNeighbourExcluded)
{
    Rig r;
    HydrologyTerrain t = AllLand(MakeFloodplain());
    const uint32_t r1 = At(t, 4, 4), sea = Nb(t, r1, 0);
    t.biome[sea] = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean);
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    r.Seed(r1, 1.0f, 8.0f);
    r.Step();
    EXPECT_EQ(r.sim.Fields().flooded[sea], 0);
    EXPECT_FLOAT_EQ(r.sim.Fields().soilMoisture[sea], 0.0f);
    EXPECT_EQ(r.sim.Fields().flooded[r1], 1);
    // The plain is now the river cell plus 4 neighbours (NE excluded, NW too high): 0.66 / 5 each.
    EXPECT_NEAR(r.sim.Fields().soilMoisture[r1], 0.66 / 5.0, 1e-5);
    ExpectBalance(r.sim.LastTotals());
}

// AC 18a: hand computation. mean 1, flow 4, bankfull 1.8, surplus 2.2, recharge = min(0.3 x 2.2, store 4) = 0.66 over the
// plain (river + NE, N, SW, S, SE = 6 cells) = 0.11 each, except NE whose soil room is only 0.05. Given = 0.05 + 5 x 0.11 =
// 0.60, so riverStore = 4 - 0.60 = 3.4; the soil of the NW (too high) cell stays 0.
TEST(HydrologyPipelineFlood, RechargeMatchesHandComputationWithSoilRoomLimit)
{
    Rig r;
    HydrologyTerrain t = AllLand(MakeFloodplain());
    const uint32_t r1 = At(t, 4, 4), ne = Nb(t, r1, 0);
    LimitSoilRoom(t, r, ne, 0.05f);
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    r.Seed(r1, 1.0f, 8.0f);
    r.Step();
    const HydrologyFields& f = r.sim.Fields();
    EXPECT_NEAR(f.soilMoisture[r1], 0.11, 1e-5);
    EXPECT_NEAR(f.soilMoisture[ne], 0.05, 1e-5);
    for (uint32_t d : { 1u, 3u, 4u, 5u }) EXPECT_NEAR(f.soilMoisture[Nb(t, r1, d)], 0.11, 1e-5) << "dir " << d;
    EXPECT_FLOAT_EQ(f.soilMoisture[Nb(t, r1, 2)], 0.0f);
    EXPECT_NEAR(f.riverStore[r1], 3.4, 1e-5);
    EXPECT_FLOAT_EQ(f.riverFlow[r1], 4.0f);
    ExpectBalance(r.sim.LastTotals());
}

// AC 18a: recharge is capped by riverStore. bankfull_factor 0.5, recharge_share 3.0, mean 1, store 2: flow 1, riverStore 1 after
// the cascade; surplus 0.5, share x surplus = 1.5 > riverStore 1, so recharge = 1 over 6 cells = 1/6 each; NE (room 0.05)
// takes 0.05, so given = 0.05 + 5/6 and riverStore = 1 - 0.05 - 5/6 = 0.116667.
TEST(HydrologyPipelineFlood, RechargeCappedByRiverStore)
{
    Rig r;
    r.params.floodBankfullFactor = 0.5f;
    r.params.floodRechargeShare = 3.0f;
    HydrologyTerrain t = AllLand(MakeFloodplain());
    const uint32_t r1 = At(t, 4, 4), ne = Nb(t, r1, 0);
    LimitSoilRoom(t, r, ne, 0.05f);
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    r.Seed(r1, 1.0f, 2.0f);
    r.Step();
    const HydrologyFields& f = r.sim.Fields();
    EXPECT_NEAR(f.soilMoisture[r1], 1.0 / 6.0, 1e-5);
    EXPECT_NEAR(f.soilMoisture[ne], 0.05, 1e-5);
    EXPECT_NEAR(f.riverStore[r1], 1.0 - 0.05 - 5.0 / 6.0, 1e-5);
    ExpectBalance(r.sim.LastTotals());
}

namespace
{
    // Two overlapping plains, both rivers pulsing, the shared cell S of R1 (4,5) limited to 0.05 of soil room, for `weeks`.
    // Returns the committed fields after the last week.
    struct Snapshot
    {
        std::vector<float> soil, store, flow, surface;
        std::vector<uint8_t> flooded;
        bool operator==(const Snapshot& o) const
        {
            return soil.size() == o.soil.size() && !std::memcmp(soil.data(), o.soil.data(), soil.size() * sizeof(float)) &&
                   !std::memcmp(store.data(), o.store.data(), store.size() * sizeof(float)) &&
                   !std::memcmp(flow.data(), o.flow.data(), flow.size() * sizeof(float)) &&
                   !std::memcmp(surface.data(), o.surface.data(), surface.size() * sizeof(float)) && flooded == o.flooded;
        }
    };

    Snapshot RunOverlap(Dia::ParallelExecutor::IParallelExecutor& ex, int weeks, Snapshot* afterWeek1 = nullptr)
    {
        Rig r;
        HydrologyTerrain t = AllLand(MakeFloodplain());
        const uint32_t r1 = At(t, 4, 4), r2 = At(t, 4, 6), shared = At(t, 4, 5);
        LimitSoilRoom(t, r, shared, 0.05f);
        EXPECT_TRUE(r.Init(t)) << r.err.AsCStr();
        Snapshot s;
        for (int w = 0; w < weeks; ++w)
        {
            r.Seed(r1, 1.0f, 8.0f);
            r.Seed(r2, 1.0f, 8.0f);
            r.Step(ex);
            const HydrologyFields& f = r.sim.Fields();
            const uint32_t n = f.CellCount();
            s.soil.assign(&f.soilMoisture[0], &f.soilMoisture[0] + n);
            s.store.assign(&f.riverStore[0], &f.riverStore[0] + n);
            s.flow.assign(&f.riverFlow[0], &f.riverFlow[0] + n);
            s.surface.assign(&f.surfaceWater[0], &f.surfaceWater[0] + n);
            s.flooded.assign(&f.flooded[0], &f.flooded[0] + n);
            ExpectBalance(r.sim.LastTotals());
            if (w == 0 && afterWeek1) *afterWeek1 = s;
        }
        return s;
    }
}

// AC 18a: two overlapping plains. R1 (lower cell id) runs first: its plain is 6 cells, 0.11 each, the shared cell (4,5) takes
// only its 0.05 room, riverStore 4 - 0.60 = 3.4. R2 then has recharge 0.66 over its 7 cells = 0.66/7 each, the shared cell
// is full and takes 0: given = 6 x 0.66/7, riverStore = 4 - 0.565714 = 3.434286. (Week one, from empty soil.)
TEST(HydrologyPipelineFlood, OverlappingPlainsHandComputation)
{
    Dia::ParallelExecutor::SerialExecutor ex;
    Snapshot week1;
    RunOverlap(ex, 1, &week1);
    const HydrologyTerrain t = AllLand(MakeFloodplain());
    const uint32_t r1 = At(t, 4, 4), r2 = At(t, 4, 6), shared = At(t, 4, 5);
    EXPECT_NEAR(week1.soil[shared], 0.05, 1e-5);
    EXPECT_NEAR(week1.soil[r1], 0.11, 1e-5);
    EXPECT_NEAR(week1.soil[r2], 0.66 / 7.0, 1e-5);
    EXPECT_NEAR(week1.store[r1], 3.4, 1e-5);
    EXPECT_NEAR(week1.store[r2], 4.0 - 6.0 * 0.66 / 7.0, 1e-5);
}

// AC 18a: the overlapping-plains result is bit-identical at 1, 2, 7, 16 ranges, Serial and Reverse.
TEST(HydrologyPipelineFlood, OverlappingPlainsIdenticalAtAnyRangeCount)
{
    Dia::ParallelExecutor::SerialExecutor serial;
    const Snapshot reference = RunOverlap(serial, 3);
    for (uint32_t ranges : { 1u, 2u, 7u, 16u })
    {
        HT::FixedRangeExecutor ex(ranges);
        EXPECT_TRUE(RunOverlap(ex, 3) == reference) << "ranges " << ranges;
    }
    HT::ReverseRangeExecutor rev;
    EXPECT_TRUE(RunOverlap(rev, 3) == reference) << "reverse";
}

// AC 19: a small stream and a large river, each given a pulse proportional to its own mean (3 x), both flood; the flag
// follows each cell's own mean, so the small stream's 0.03 flow floods against its 0.018 bankfull while the large river's
// 300 floods against 180. At their own steady flow neither floods.
TEST(HydrologyPipelineFlood, SmallStreamAndLargeRiverBothFlood)
{
    Rig r;
    const HydrologyTerrain t = AllLand(MakeSmallAndLargeRiver());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const uint32_t small = At(t, 1, 1), large = At(t, 7, 5);
    r.Seed(small, 0.01f, 0.02f);
    r.Seed(large, 100.0f, 200.0f);
    r.Step();
    EXPECT_EQ(r.sim.Fields().flooded[small], 0);   // flow == mean
    EXPECT_EQ(r.sim.Fields().flooded[large], 0);
    r.Seed(small, 0.01f, 0.06f);    // flow 0.03 = 3 x mean
    r.Seed(large, 100.0f, 600.0f);  // flow 300 = 3 x mean
    r.Step();
    EXPECT_FLOAT_EQ(r.sim.Fields().riverFlow[small], 0.03f);
    EXPECT_FLOAT_EQ(r.sim.Fields().riverFlow[large], 300.0f);
    EXPECT_EQ(r.sim.Fields().flooded[small], 1);
    EXPECT_EQ(r.sim.Fields().flooded[large], 1);
    ExpectBalance(r.sim.LastTotals());
}

// AC 18a: the balance closes every week over a run of pulses and dry weeks on the floodplain grid.
TEST(HydrologyPipelineFlood, BalanceClosesEveryWeekAcrossPulses)
{
    Rig r;
    HydrologyTerrain t = AllLand(MakeFloodplain());
    LimitSoilRoom(t, r, Nb(t, At(t, 4, 4), 3), 0.04f);
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const uint32_t r1 = At(t, 4, 4), r2 = At(t, 4, 6);
    const float stores[6] = { 8.0f, 2.0f, 12.0f, 9.0f, 0.5f, 20.0f };
    for (int week = 0; week < 6; ++week)
    {
        r.F().meanFlow[r1] = r.F().meanFlow[r2] = 1.0f;
        r.F().riverStore[r1] = stores[week];
        r.F().riverStore[r2] = stores[5 - week];
        r.sim.RebaselineStorage();
        r.Step();
        ExpectBalance(r.sim.LastTotals());
    }
}

// ---- P8 counters (task 18; ACs 21a, 21b) -------------------------------------------------------------------------------------

namespace
{
    struct CounterSnapshot
    {
        std::vector<float> mean, store;
        std::vector<uint16_t> low, glac, free;
        bool operator==(const CounterSnapshot& o) const
        {
            return !std::memcmp(mean.data(), o.mean.data(), mean.size() * sizeof(float)) &&
                   !std::memcmp(store.data(), o.store.data(), store.size() * sizeof(float)) && low == o.low && glac == o.glac &&
                   free == o.free;
        }
    };

    CounterSnapshot RunCounterWorld(Dia::ParallelExecutor::IParallelExecutor& ex, int weeks)
    {
        Rig r;
        r.params.floodMeanWeeks = 5.0f;
        r.params.riverLowFlowFraction = 0.5f;
        r.params.glacierBiomeMin = 0.5f;
        HydrologyTerrain t = AllLand(MakeFloodplain());
        EXPECT_TRUE(r.Init(t)) << r.err.AsCStr();
        const uint32_t r1 = At(t, 4, 4), r2 = At(t, 4, 6), ice = Nb(t, r1, 2);
        const float stores[7] = { 8.0f, 0.4f, 3.0f, 0.2f, 12.0f, 0.1f, 5.0f };
        const float glac[5] = { 0.6f, 0.5f, 0.2f, 0.0f, 0.9f };
        for (int w = 0; w < weeks; ++w)
        {
            r.F().riverStore[r1] = stores[w % 7];
            r.F().riverStore[r2] = stores[(w + 3) % 7];
            r.F().glacier[ice] = glac[w % 5];
            r.sim.RebaselineStorage();
            r.Step(ex);
            ExpectBalance(r.sim.LastTotals());
        }
        const HydrologyFields& f = r.sim.Fields();
        const uint32_t n = f.CellCount();
        CounterSnapshot s;
        s.mean.assign(&f.meanFlow[0], &f.meanFlow[0] + n);
        s.store.assign(&f.riverStore[0], &f.riverStore[0] + n);
        s.low.assign(&f.lowFlowWeeks[0], &f.lowFlowWeeks[0] + n);
        s.glac.assign(&f.glacierWeeks[0], &f.glacierWeeks[0] + n);
        s.free.assign(&f.glacierFreeWeeks[0], &f.glacierFreeWeeks[0] + n);
        return s;
    }

    // Rig for the counter tests: floodplain grid, no recharge, mean frozen unless the test sets mean_weeks.
    struct CounterRig : Rig
    {
        HydrologyTerrain t = AllLand(MakeFloodplain());
        uint32_t r1 = At(t, 4, 4);
        CounterRig()
        {
            params.floodRechargeShare = 0.0f;
            params.riverLowFlowFraction = 0.5f;
            params.glacierBiomeMin = 0.5f;
            params.freezeIceCrossingMin = 0.6f;
        }
        void SetStore(uint32_t c, float store)
        {
            F().riverStore[c] = store;
            sim.RebaselineStorage();
        }
    };
}

// The running mean follows meanFlow += alpha (flow - meanFlow), alpha = 1 - 0.5^(1/mean_weeks), from an empty start; the
// hand loop below is independent of the pipeline. Two half-lives; the flow each week is 0.5 x the seeded store.
TEST(HydrologyPipelineCounters, MeanFlowFollowsAlpha)
{
    for (float meanWeeks : { 4.0f, 10.0f })
    {
        CounterRig r;
        r.params.floodMeanWeeks = meanWeeks;
        ASSERT_TRUE(r.Init(r.t)) << r.err.AsCStr();
        const double alpha = 1.0 - std::pow(0.5, 1.0 / static_cast<double>(meanWeeks));
        const double stores[6] = { 2.0, 8.0, 0.0, 4.0, 4.0, 1.0 };
        double mean = 0.0;
        for (int w = 0; w < 6; ++w)
        {
            r.SetStore(r.r1, static_cast<float>(stores[w]));
            r.Step();
            mean += alpha * (0.5 * stores[w] - mean);
            EXPECT_NEAR(r.sim.Fields().meanFlow[r.r1], mean, 1e-5) << "mean_weeks " << meanWeeks << " week " << w;
            EXPECT_FLOAT_EQ(r.sim.Fields().meanFlow[Nb(r.t, r.r1, 2)], 0.0f);   // not a river cell: untouched
            ExpectBalance(r.sim.LastTotals());
        }
    }
}

// The mean is updated before the flood test: mean 0 and flow 4 with mean_weeks 1 (alpha 0.5) gives mean 2, bankfull 3.6, so
// flow 4 still floods; with mean_weeks 0.5 (alpha 0.75) the mean is 3, bankfull 5.4, and the same flow does not.
TEST(HydrologyPipelineCounters, BankfullJudgedOnUpdatedMean)
{
    for (float meanWeeks : { 1.0f, 0.5f })
    {
        CounterRig r;
        r.params.floodMeanWeeks = meanWeeks;
        r.params.floodBankfullFactor = 1.8f;
        ASSERT_TRUE(r.Init(r.t)) << r.err.AsCStr();
        r.SetStore(r.r1, 8.0f);
        r.Step();
        EXPECT_EQ(r.sim.Fields().flooded[r.r1], meanWeeks == 1.0f ? 1 : 0) << "mean_weeks " << meanWeeks;
    }
}

// AC 21a: non-frozen low flow increments; a recovered flow resets. Mean frozen at 1, fraction 0.5: flow 0.3 and 0.4 are low,
// flow 0.5 (exactly fraction x mean) is not low and resets, flow 0.2 starts again.
TEST(HydrologyPipelineCounters, LowFlowIncrementsAndResets)
{
    CounterRig r;
    r.params.floodMeanWeeks = 1.0e9f;
    ASSERT_TRUE(r.Init(r.t)) << r.err.AsCStr();
    r.F().meanFlow[r.r1] = 1.0f;
    const float stores[6] = { 0.6f, 0.8f, 1.0f, 0.4f, 0.8f, 8.0f };
    const uint16_t expect[6] = { 1, 2, 0, 1, 2, 0 };
    for (int w = 0; w < 6; ++w)
    {
        r.SetStore(r.r1, stores[w]);
        r.Step();
        EXPECT_EQ(r.sim.Fields().lowFlowWeeks[r.r1], expect[w]) << "week " << w;
        EXPECT_EQ(r.sim.Fields().lowFlowWeeks[Nb(r.t, r.r1, 2)], 0);
        ExpectBalance(r.sim.LastTotals());
    }
}

// AC 21a (CH-A5-02): a frozen week (ice >= ice_crossing_min) neither counts nor resets, whether the flow is low or recovered.
TEST(HydrologyPipelineCounters, FrozenWeekNeitherCountsNorResets)
{
    CounterRig r;
    r.params.floodMeanWeeks = 1.0e9f;
    ASSERT_TRUE(r.Init(r.t)) << r.err.AsCStr();
    r.F().meanFlow[r.r1] = 1.0f;
    r.SetStore(r.r1, 0.6f);
    r.Step();
    r.SetStore(r.r1, 0.6f);
    r.Step();
    ASSERT_EQ(r.sim.Fields().lowFlowWeeks[r.r1], 2);
    r.F().ice[r.r1] = 0.6f;   // exactly ice_crossing_min: frozen
    r.sim.RebaselineStorage();
    r.SetStore(r.r1, 0.6f);
    r.Step();                 // low flow, frozen: stays 2
    EXPECT_EQ(r.sim.Fields().lowFlowWeeks[r.r1], 2);
    r.SetStore(r.r1, 8.0f);
    r.Step();                 // recovered flow, frozen: stays 2 (no reset)
    EXPECT_EQ(r.sim.Fields().lowFlowWeeks[r.r1], 2);
    r.F().ice[r.r1] = 0.59f;  // just under: thawed
    r.sim.RebaselineStorage();
    r.SetStore(r.r1, 0.6f);
    r.Step();
    EXPECT_EQ(r.sim.Fields().lowFlowWeeks[r.r1], 3);
    r.SetStore(r.r1, 8.0f);
    r.Step();
    EXPECT_EQ(r.sim.Fields().lowFlowWeeks[r.r1], 0);
    ExpectBalance(r.sim.LastTotals());
}

// AC 21b: glacierWeeks / glacierFreeWeeks are exclusive with exactly one at 0 each week; exactly biome_min (0.5) is glaciated.
TEST(HydrologyPipelineCounters, GlacierWeeksAndFreeWeeksAreExclusive)
{
    CounterRig r;
    ASSERT_TRUE(r.Init(r.t)) << r.err.AsCStr();
    const uint32_t cell = Nb(r.t, r.r1, 2);
    const float glacier[7] = { 0.6f, 0.5f, 0.4f, 0.0f, 0.4999f, 0.5f, 0.7f };
    const uint16_t weeks[7] = { 1, 2, 0, 0, 0, 1, 2 };
    const uint16_t freeWeeks[7] = { 0, 0, 1, 2, 3, 0, 0 };
    for (int w = 0; w < 7; ++w)
    {
        r.F().glacier[cell] = glacier[w];
        r.sim.RebaselineStorage();
        r.Step();
        const HydrologyFields& f = r.sim.Fields();
        EXPECT_EQ(f.glacierWeeks[cell], weeks[w]) << "week " << w;
        EXPECT_EQ(f.glacierFreeWeeks[cell], freeWeeks[w]) << "week " << w;
        EXPECT_TRUE(f.glacierWeeks[cell] == 0 || f.glacierFreeWeeks[cell] == 0);
        EXPECT_TRUE(f.glacierWeeks[cell] != 0 || f.glacierFreeWeeks[cell] != 0);
        ExpectBalance(r.sim.LastTotals());
    }
}

// Ocean cells are skipped: neither glacier counter moves there.
TEST(HydrologyPipelineCounters, OceanCellsKeepTheirCounters)
{
    CounterRig r;
    const uint32_t sea = Nb(r.t, r.r1, 0);
    r.t.biome[sea] = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean);
    ASSERT_TRUE(r.Init(r.t)) << r.err.AsCStr();
    for (int w = 0; w < 3; ++w) r.Step();
    EXPECT_EQ(r.sim.Fields().glacierWeeks[sea], 0);
    EXPECT_EQ(r.sim.Fields().glacierFreeWeeks[sea], 0);
    EXPECT_EQ(r.sim.Fields().glacierFreeWeeks[Nb(r.t, r.r1, 2)], 3);
}

// The balance closes every week and the counters are bit-identical at 1, 2, 7, 16 ranges, Serial and Reverse.
TEST(HydrologyPipelineCounters, IdenticalAtAnyRangeCount)
{
    Dia::ParallelExecutor::SerialExecutor serial;
    const CounterSnapshot reference = RunCounterWorld(serial, 14);
    for (uint32_t ranges : { 1u, 2u, 7u, 16u })
    {
        HT::FixedRangeExecutor ex(ranges);
        EXPECT_TRUE(RunCounterWorld(ex, 14) == reference) << "ranges " << ranges;
    }
    HT::ReverseRangeExecutor rev;
    EXPECT_TRUE(RunCounterWorld(rev, 14) == reference) << "reverse";
}
