// Hydrology pipeline: P9 passability and counts (water-pipeline task 19; AC 20 and the lake-only half of AC 16).
// Passability is derived from this week's committed state after P8 (fresh flood flags): first match wins, Frozen beats Deep, a
// protected deep cell is Fordable, a flooded cell is Wet, anything else Dry. Counts: floodedCells, deepCells, glacierCells.
#include <gtest/gtest.h>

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
#include <vector>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Hydrology;
    namespace HT = Draoi::HexWorld::Hydrology::Testing;
    namespace T = Draoi::HexWorld::Testing;

    constexpr Passability kDry = Passability::Dry, kWet = Passability::Wet, kFord = Passability::Fordable,
                          kDeep = Passability::Deep, kFrozen = Passability::Frozen;

    struct Rig
    {
        HydrologySimulation sim;
        HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());
        Dia::Core::Containers::String256 err;
        Rig()
        {
            params.freezeRate = 0.0f;
            params.freezeThawRate = 0.0f;
            std::fill(std::begin(params.infilRate), std::end(params.infilRate), 0.0f);
            params.evapEtRate = params.evapSurfaceRate = 0.0f;
            params.routingSurfaceRetention = 1.0e6f;
            params.routingBaseflowRate = 0.0f;
            params.routingReleaseMin = 0.5f;
            params.routingReleaseSlope = 0.0f;
            params.routingReleaseFloor = 0.0f;
            params.routingReleaseCeil = 1.0f;
            params.floodBankfullFactor = 1.8f;
            params.floodMinFlow = 0.001f;
            params.floodFloodplainRise = 0.02f;
            params.floodRechargeShare = 0.0f;
            params.floodMeanWeeks = 1.0e9f;
            params.basinEvapRate = 0.0f;
            params.basinFordDepth = 0.5f * params.basinDepthScale;   // depth (level - bed) * depthScale > this is Deep
            params.freezeIceCrossingMin = 0.5f;
            params.glacierBiomeMin = 0.5f;
        }
        bool Init(HydrologyTerrain t)
        {
            const BiomeIndex land = T::ShippedBiomeRegistry().Role(BiomeRole::Fallback);
            for (uint32_t i = 0; i < t.biome.Size(); ++i) t.biome[i] = land;
            terrain = std::move(t);
            if (!sim.Initialise(terrain, params, T::ShippedBiomeRegistry(), err)) return false;
            HydrologyFields& f = F();
            for (uint32_t c = 0; c < f.CellCount(); ++c)
                f.soilMoisture[c] = f.groundWater[c] = f.riverStore[c] = f.riverFlow[c] = f.meanFlow[c] = 0.0f;
            sim.RebaselineStorage();
            return true;
        }
        HydrologyFields& F() { return HT::MutableFields(sim); }
        BasinState& B() { return HT::MutableBasins(sim); }
        uint32_t At(uint32_t x, uint32_t y) const { return TestGridDetail::Idx(terrain, x, y); }
        // Basin 0 holds 3 x depthScale of water: level 8.625 on the column bed { 8, 7.5, 7.5, 8.5 } (depths .625, 1.125, 1.125, .125).
        void FillBasin0()
        {
            B().volume[0] = static_cast<float>(3.0 * params.basinDepthScale);
            B().level[0] = static_cast<float>((3.0 + 31.5) / 4.0);
            sim.RebaselineStorage();
        }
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
        Passability P(uint32_t c) const { return static_cast<Passability>(sim.Fields().passability[c]); }
        HydrologyTerrain terrain;
    };

    void ExpectBalance(const WaterTotals& t)
    {
        const double out = t.seaOut + t.etOut + t.drawOut + t.basinEvapOut;
        EXPECT_LE(std::abs(t.error), 1e-4 * std::max({ t.in, out, 1.0 }));
    }

    void Protect(HydrologyTerrain& t, uint32_t cell) { t.isProtected[cell] = 1; }
}

// AC 20: every row of the truth table, first match wins. Each row is its own hand-built state on the lake-with-river grid
// (lake column x=1 rows 1..4, level 8.625; cell depths x depthScale = .625, 1.125, 1.125, .125; ford_depth 0.5 x depthScale).
TEST(HydrologyPipelinePassability, TruthTable)
{
    struct Row { const char* name; bool protect12; bool riverInLake; float iceFraction; float riverIce; float dryIce; uint32_t x, y; Passability expect; };
    const Row rows[] = {
        // name                          prot   riverInLake iceFrac riverIce dryIce  cell    expect
        { "deeper than ford -> Deep",       false, false, 0.0f, 0.0f, 0.0f, 1, 1, kDeep },
        { "protected at depth -> Fordable", true,  false, 0.0f, 0.0f, 0.0f, 1, 2, kFord },
        { "unprotected same depth -> Deep", false, false, 0.0f, 0.0f, 0.0f, 1, 2, kDeep },
        { "shallower -> Fordable",          false, false, 0.0f, 0.0f, 0.0f, 1, 4, kFord },
        { "ice fraction at min -> Frozen",  false, false, 0.5f, 0.0f, 0.0f, 1, 1, kFrozen },
        { "frozen beats protected Ford",    true,  false, 0.5f, 0.0f, 0.0f, 1, 2, kFrozen },
        { "ice fraction below min -> Deep", false, false, 0.49f, 0.0f, 0.0f, 1, 1, kDeep },
        { "river ice at min -> Frozen",     false, false, 0.0f, 0.5f, 0.0f, 1, 0, kFrozen },
        { "river ice below min -> Dry",     false, false, 0.0f, 0.49f, 0.0f, 1, 0, kDry },
        { "dry land with ice -> Dry",       false, false, 0.0f, 0.0f, 0.9f, 6, 6, kDry },
        { "plain dry -> Dry",               false, false, 0.0f, 0.0f, 0.0f, 6, 6, kDry },
    };
    for (const Row& row : rows)
    {
        SCOPED_TRACE(row.name);
        Rig r;
        HydrologyTerrain t = MakeBasinWithInflowAndOutflow();
        const uint32_t cell = TestGridDetail::Idx(t, row.x, row.y);
        if (row.protect12) Protect(t, TestGridDetail::Idx(t, 1, 2));
        if (row.riverInLake) t.isRiver[TestGridDetail::Idx(t, 1, 3)] = 1;
        ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
        r.FillBasin0();
        r.B().iceFraction[0] = row.iceFraction;
        if (row.riverIce > 0.0f) r.F().ice[row.riverInLake ? r.At(1, 3) : r.At(1, 0)] = row.riverIce;
        if (row.dryIce > 0.0f) r.F().ice[r.At(6, 6)] = row.dryIce;
        r.sim.RebaselineStorage();
        r.Step();
        EXPECT_EQ(r.P(cell), row.expect);
        ExpectBalance(r.sim.LastTotals());
    }
}

// AC 20: a flooded cell is Wet this week, from this week's fresh flag (not last week's); a cell the flood misses stays Dry.
TEST(HydrologyPipelinePassability, FloodFlagGivesWetFromThisWeeksFlag)
{
    Rig r;
    ASSERT_TRUE(r.Init(MakeFloodplain())) << r.err.AsCStr();
    const uint32_t r1 = r.At(4, 4);
    r.Seed(r1, 1.0f, 8.0f);
    r.Step();   // first week: the pulse floods; the committed flag was 0 before this Step
    const HydrologyFields& f = r.sim.Fields();
    uint32_t wet = 0;
    for (uint32_t c = 0; c < f.CellCount(); ++c)
    {
        EXPECT_EQ(r.P(c), f.flooded[c] != 0 ? kWet : kDry) << "cell " << c;
        wet += r.P(c) == kWet;
    }
    EXPECT_EQ(wet, 6u);
    EXPECT_EQ(r.sim.LastTotals().floodedCells, 6u);
    EXPECT_EQ(r.sim.LastTotals().deepCells, 0u);
    r.Seed(r1, 1.0f, 2.0f);   // flow back under bankfull: Wet clears the same week
    r.Step();
    for (uint32_t c = 0; c < f.CellCount(); ++c) EXPECT_EQ(r.P(c), kDry) << "cell " << c;
    EXPECT_EQ(r.sim.LastTotals().floodedCells, 0u);
    ExpectBalance(r.sim.LastTotals());
}

// AC 20: Frozen beats Deep for a lake (a river cell cannot sit inside a basin footprint: Initialise rejects it, so a river's
// ice only ever competes with Dry/Wet; see TruthTable); a protected deep
// cell stays Fordable until the lake freezes, then Frozen.
TEST(HydrologyPipelinePassability, FrozenBeatsDeepAndProtectedStaysFordableUntilFrozen)
{
    Rig r;
    HydrologyTerrain t = MakeBasinWithInflowAndOutflow();
    Protect(t, TestGridDetail::Idx(t, 1, 2));
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    r.FillBasin0();
    r.Step();
    EXPECT_EQ(r.P(r.At(1, 1)), kDeep);
    EXPECT_EQ(r.P(r.At(1, 2)), kFord);
    EXPECT_EQ(r.sim.LastTotals().deepCells, 2u);   // (1,1) and (1,3)
    r.B().iceFraction[0] = 0.75f;
    r.Step();
    for (uint32_t y = 1; y <= 4; ++y) EXPECT_EQ(r.P(r.At(1, y)), kFrozen) << "row " << y;
    EXPECT_EQ(r.sim.LastTotals().deepCells, 0u);
    r.B().iceFraction[0] = 0.0f;
    r.Step();
    EXPECT_EQ(r.P(r.At(1, 1)), kDeep);
    ExpectBalance(r.sim.LastTotals());
}

// AC 16 (lake-only half): in a lakes-only world every lake cell is Deep, a protected one Fordable, and Frozen beats Deep.
TEST(HydrologyPipelinePassability, LakeOnlyWorldDeepFordableFrozen)
{
    Rig r;
    HydrologyTerrain t = MakeLakesOnlyWorld();
    Protect(t, TestGridDetail::Idx(t, 1, 2));
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    r.Step();
    for (uint32_t y = 1; y <= 4; ++y)
    {
        EXPECT_EQ(r.P(r.At(1, y)), y == 2 ? kFord : kDeep) << "lake A row " << y;
        EXPECT_EQ(r.P(r.At(4, y)), kDeep) << "lake B row " << y;
    }
    EXPECT_EQ(r.P(r.At(1, 5)), kDry);   // spill cell outside the footprint
    EXPECT_EQ(r.sim.LastTotals().deepCells, 7u);
    r.B().iceFraction[1] = 0.5f;        // lake B freezes
    r.Step();
    for (uint32_t y = 1; y <= 4; ++y) EXPECT_EQ(r.P(r.At(4, y)), kFrozen) << "lake B row " << y;
    EXPECT_EQ(r.P(r.At(1, 1)), kDeep);
    EXPECT_EQ(r.sim.LastTotals().deepCells, 3u);
    ExpectBalance(r.sim.LastTotals());
}

// AC 20: glacierCells counts cells with glacier >= biome_min (a value exactly at the minimum counts).
TEST(HydrologyPipelinePassability, GlacierCellsEqualHandCount)
{
    Rig r;
    ASSERT_TRUE(r.Init(MakeFloodplain())) << r.err.AsCStr();
    const float glac[6] = { 0.5f, 0.9f, 0.7f, 0.49f, 0.0f, 2.0f };
    const uint32_t cells[6] = { r.At(0, 0), r.At(2, 0), r.At(3, 3), r.At(5, 5), r.At(7, 7), r.At(8, 2) };
    for (int i = 0; i < 6; ++i) r.F().glacier[cells[i]] = glac[i];
    r.sim.RebaselineStorage();
    r.Step();
    uint32_t hand = 0;
    for (uint32_t c = 0; c < r.sim.Fields().CellCount(); ++c) hand += r.sim.Fields().glacier[c] >= r.params.glacierBiomeMin;
    EXPECT_EQ(hand, 4u);
    EXPECT_EQ(r.sim.LastTotals().glacierCells, 4u);
    ExpectBalance(r.sim.LastTotals());
}

// AC 20: counts are consistent with the committed passability and flags.
TEST(HydrologyPipelinePassability, CountsMatchCommittedState)
{
    Rig r;
    HydrologyTerrain t = MakeBasinWithInflowAndOutflow();
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    r.FillBasin0();
    r.Seed(r.At(1, 5), 1.0f, 8.0f);
    r.Step();
    const HydrologyFields& f = r.sim.Fields();
    uint32_t flooded = 0, deep = 0;
    for (uint32_t c = 0; c < f.CellCount(); ++c)
    {
        flooded += f.flooded[c] != 0;
        deep += f.passability[c] == static_cast<uint8_t>(kDeep);
    }
    EXPECT_GT(flooded, 0u);
    EXPECT_EQ(r.sim.LastTotals().floodedCells, flooded);
    EXPECT_EQ(r.sim.LastTotals().deepCells, deep);
    EXPECT_EQ(deep, 3u);   // (1,1), (1,2), (1,3): unprotected, deeper than ford_depth
    ExpectBalance(r.sim.LastTotals());
}

namespace
{
    struct Snap
    {
        std::vector<uint8_t> pass, flooded;
        std::vector<uint32_t> counts;
        bool operator==(const Snap& o) const { return pass == o.pass && flooded == o.flooded && counts == o.counts; }
    };

    Snap RunWorld(Dia::ParallelExecutor::IParallelExecutor& ex)
    {
        Rig r;
        HydrologyTerrain t = MakeBasinWithInflowAndOutflow();
        Protect(t, TestGridDetail::Idx(t, 1, 2));
        EXPECT_TRUE(r.Init(t)) << r.err.AsCStr();
        r.FillBasin0();
        r.F().glacier[r.At(7, 7)] = 1.0f;
        Snap s;
        for (int w = 0; w < 5; ++w)
        {
            r.B().iceFraction[0] = (w == 2 || w == 3) ? 0.6f : 0.0f;
            r.Seed(r.At(1, 5), 1.0f, (w % 2) ? 2.0f : 8.0f);
            r.Step(ex);
            const HydrologyFields& f = r.sim.Fields();
            const WaterTotals& tot = r.sim.LastTotals();
            ExpectBalance(tot);
            s.pass.insert(s.pass.end(), &f.passability[0], &f.passability[0] + f.CellCount());
            s.flooded.insert(s.flooded.end(), &f.flooded[0], &f.flooded[0] + f.CellCount());
            s.counts.insert(s.counts.end(), { tot.floodedCells, tot.deepCells, tot.glacierCells });
        }
        return s;
    }
}

// AC 20 / determinism: passability and counts are bit-identical at 1, 2, 7 and 16 ranges, Serial and Reverse.
TEST(HydrologyPipelinePassability, IdenticalAtAnyRangeCount)
{
    Dia::ParallelExecutor::SerialExecutor serial;
    const Snap reference = RunWorld(serial);
    EXPECT_FALSE(reference.pass.empty());
    for (uint32_t ranges : { 1u, 2u, 7u, 16u })
    {
        HT::FixedRangeExecutor ex(ranges);
        EXPECT_TRUE(RunWorld(ex) == reference) << "ranges " << ranges;
    }
    HT::ReverseRangeExecutor rev;
    EXPECT_TRUE(RunWorld(rev) == reference) << "reverse";
}
