// Hydrology pipeline: P11 clamp, totals and the per-week water balance (water-pipeline task 21, ACs 22 and 24).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/water-pipeline.md (pass 11, "Water balance")
#include <gtest/gtest.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaObservation/Log/ISink.h>
#include <DiaObservation/Log/LogEntry.h>
#include <DiaObservation/Log/Logger.h>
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
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Hydrology;
    namespace HT = Draoi::HexWorld::Hydrology::Testing;
    namespace T = Draoi::HexWorld::Testing;

    HydrologyTerrain AllLand(HydrologyTerrain t)
    {
        const BiomeIndex land = T::ShippedBiomeRegistry().Role(BiomeRole::Fallback);
        for (uint32_t i = 0; i < t.biome.Size(); ++i) t.biome[i] = land;
        return t;
    }

    void SetOcean(HydrologyTerrain& t, uint32_t cell)
    {
        t.biome[cell] = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean);
    }

    uint32_t At(const HydrologyTerrain& t, uint32_t x, uint32_t y) { return TestGridDetail::Idx(t, x, y); }

    void ExpectBalance(const WaterTotals& t, const char* what = "", uint32_t week = 0)
    {
        const double out = t.seaOut + t.etOut + t.drawOut + t.basinEvapOut;
        const double scale = std::max({ t.in, out, 1.0 });
        EXPECT_LE(std::abs(t.error), 1e-4 * scale)
            << what << " week " << week << " in=" << t.in << " out=" << out << " error=" << t.error;
    }

    // Scripted weekly input over every cell (ocean cells included, so the land-only rules are exercised).
    struct Script
    {
        std::vector<float> rain, temp, glacier, extra, gwi, draw;
        bool extreme = false;
        explicit Script(uint32_t n) : rain(n), temp(n), glacier(n), extra(n), gwi(n), draw(n) {}

        WaterInput Week(uint32_t w)
        {
            const uint32_t n = static_cast<uint32_t>(rain.size());
            const float base = w < 10 ? 0.02f : (w < 16 ? 0.2f : std::min(1.0f, 0.35f + 0.55f * (0.5f + 0.5f * std::sin(static_cast<float>(w)))));
            for (uint32_t c = 0; c < n; ++c)
            {
                rain[c] = static_cast<float>((c * 37u + w * 13u) % 17u) / 17.0f * (extreme ? 1.0e4f : 0.8f);
                temp[c] = std::min(1.0f, std::max(0.0f, base + 0.05f * (static_cast<float>(c % 3u) - 1.0f)));
                glacier[c] = (c % 11u == 0u && w % 5u == 0u) ? 0.05f : 0.0f;
                const float big = extreme ? 1.0e6f : 1.0f;
                extra[c] = 0.0f;
                if (c % 7u == 0u && w % 4u == 0u) extra[c] = 0.5f * big;
                if (c % 13u == 0u && w % 3u == 0u) extra[c] = -0.3f * big;
                gwi[c] = 0.0f;
                if (c % 5u == 0u && w % 2u == 0u) gwi[c] = 0.05f * big;
                if (c % 9u == 0u && w % 2u == 1u) gwi[c] = -0.2f * big;
                draw[c] = (c % 6u == 0u) ? (extreme ? 1.0e5f : 0.1f) : 0.0f;
            }
            WaterInput in;
            in.waterToGround = rain.data();
            in.temperature = temp.data();
            in.glacierInput = glacier.data();
            in.extraWater = extra.data();
            in.groundWaterInfluence = gwi.data();
            in.sinks.draw = draw.data();
            in.week = static_cast<uint8_t>(w % 52u);
            return in;
        }
    };

    struct Rig
    {
        HydrologySimulation sim;
        HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());
        Dia::Core::Containers::String256 err;
        bool Init(const HydrologyTerrain& t) { return sim.Initialise(t, params, T::ShippedBiomeRegistry(), err); }
        HydrologyFields& F() { return HT::MutableFields(sim); }
        // Isolates P11: every other pass moves no water except what the test scripts.
        void Quiet()
        {
            params.freezeRate = 0.0f;
            std::fill(std::begin(params.infilRate), std::end(params.infilRate), 0.0f);
            params.evapEtRate = params.evapSurfaceRate = 0.0f;
            params.routingSurfaceRetention = 1.0e6f;
            params.routingBaseflowRate = 0.0f;
        }
        void StepZero()
        {
            std::vector<float> zero(F().CellCount(), 0.0f);
            WaterInput in;
            in.waterToGround = zero.data();
            in.temperature = zero.data();
            Dia::ParallelExecutor::SerialExecutor ex;
            sim.Step(params, in, ex);
        }
    };

    void ExpectNonNegativeFinite(const HydrologySimulation& sim, uint32_t week)
    {
        const HydrologyFields& f = sim.Fields();
        for (uint32_t c = 0; c < f.CellCount(); ++c)
        {
            const float v[8] = { f.surfaceWater[c], f.soilMoisture[c], f.groundWater[c], f.riverStore[c], f.riverFlow[c],
                                 f.meanFlow[c], f.ice[c], f.glacier[c] };
            for (int i = 0; i < 8; ++i)
            {
                EXPECT_TRUE(std::isfinite(v[i])) << "week " << week << " cell " << c << " field " << i;
                EXPECT_GE(v[i], 0.0f) << "week " << week << " cell " << c << " field " << i;
            }
        }
        const BasinState& b = sim.Basins();
        for (uint32_t w = 0; w < b.volume.Size(); ++w)
        {
            EXPECT_GE(b.volume[w], 0.0f) << "week " << week << " basin " << w;
            EXPECT_TRUE(std::isfinite(b.volume[w]));
            EXPECT_GE(b.iceFraction[w], 0.0f);
            EXPECT_LE(b.iceFraction[w], 1.0f);
        }
    }

    // The three hand-built grids with Ocean mouths.
    HydrologyTerrain MakeChainGrid()
    {
        HydrologyTerrain t = AllLand(MakeLongChain(40, 0.5f));
        SetOcean(t, At(t, 0, 39));
        return t;
    }
    HydrologyTerrain MakeBasinChainGrid()
    {
        HydrologyTerrain t = AllLand(MakeBasinChain3());
        SetOcean(t, At(t, 1, 7));
        return t;
    }
    HydrologyTerrain MakeFloodplainGrid()
    {
        HydrologyTerrain t = AllLand(MakeFloodplain());
        SetOcean(t, At(t, 9, 7));
        SetOcean(t, At(t, 0, 0));
        return t;
    }

    void RunBalanceWeeks(const HydrologyTerrain& t, const char* what, uint32_t weeks)
    {
        Rig r;
        ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
        Script script(t.biome.Size());
        Dia::ParallelExecutor::SerialExecutor ex;
        for (uint32_t w = 0; w < weeks; ++w)
        {
            r.sim.Step(r.params, script.Week(w), ex);
            ExpectBalance(r.sim.LastTotals(), what, w);
            ExpectNonNegativeFinite(r.sim, w);
        }
    }
}

// AC 22: |error| <= 1e-4 * max(in, out, 1) every week, shipped defaults (all passes live), scripted rain / freezing weeks /
// glacier input / positive and negative groundWaterInfluence / signed extraWater / draws.
TEST(HydrologyPipelineConservation, BalanceHoldsEveryWeekOnChain)
{
    RunBalanceWeeks(MakeChainGrid(), "chain", 52);
}

TEST(HydrologyPipelineConservation, BalanceHoldsEveryWeekOnBasinChain)
{
    RunBalanceWeeks(MakeBasinChainGrid(), "basin-chain", 52);
}

TEST(HydrologyPipelineConservation, BalanceHoldsEveryWeekOnFloodplain)
{
    RunBalanceWeeks(MakeFloodplainGrid(), "floodplain", 52);
}

// AC 24: no field is ever negative or non-finite after extreme and negative inputs, and the balance still closes.
TEST(HydrologyPipelineConservation, NoNegativeFieldsAfterExtremeInputs)
{
    for (int grid = 0; grid < 2; ++grid)
    {
        const HydrologyTerrain t = grid == 0 ? MakeChainGrid() : MakeBasinChainGrid();
        Rig r;
        ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
        Script script(t.biome.Size());
        script.extreme = true;
        Dia::ParallelExecutor::SerialExecutor ex;
        for (uint32_t w = 0; w < 24; ++w)
        {
            r.sim.Step(r.params, script.Week(w), ex);
            ExpectNonNegativeFinite(r.sim, w);
            const WaterTotals& tot = r.sim.LastTotals();
            EXPECT_TRUE(std::isfinite(tot.storage)) << "week " << w;
            ExpectBalance(tot, grid == 0 ? "extreme chain" : "extreme basin-chain", w);
        }
    }
}

// Clamping never changes the balance: a negative soil store is pushed on to the next store (ground water), so the total
// is unchanged and nothing is added or removed to "fix" it (GDD EC-12).
TEST(HydrologyPipelineConservation, NegativeSoilPushedToNextStore)
{
    Rig r;
    r.Quiet();
    const HydrologyTerrain t = AllLand(MakeFloodplain());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const uint32_t c = At(t, 1, 1);
    HydrologyFields& f = r.F();
    for (uint32_t i = 0; i < f.CellCount(); ++i) f.soilMoisture[i] = f.groundWater[i] = 0.0f;
    f.soilMoisture[c] = -0.2f;
    f.groundWater[c] = 0.5f;
    r.sim.RebaselineStorage();
    r.StepZero();
    const HydrologyFields& after = r.sim.Fields();
    EXPECT_FLOAT_EQ(after.soilMoisture[c], 0.0f);
    EXPECT_NEAR(after.groundWater[c], 0.3f, 1e-6f);
    const WaterTotals& tot = r.sim.LastTotals();
    EXPECT_NEAR(tot.storage, 0.3, 1e-6);
    EXPECT_LE(std::abs(tot.error), 1e-6);
    ExpectNonNegativeFinite(r.sim, 0);
}

// A negative store with no positive store after it in the chain is covered from the earlier stores, never dropped.
TEST(HydrologyPipelineConservation, NegativeLastStoreCoveredByEarlierStores)
{
    Rig r;
    r.Quiet();
    const HydrologyTerrain t = AllLand(MakeFloodplain());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const uint32_t c = At(t, 1, 1);
    HydrologyFields& f = r.F();
    for (uint32_t i = 0; i < f.CellCount(); ++i) f.soilMoisture[i] = f.groundWater[i] = 0.0f;
    f.glacier[c] = -0.5f;
    f.surfaceWater[c] = 2.0f;
    f.soilMoisture[c] = 0.1f;
    r.sim.RebaselineStorage();
    r.StepZero();
    const HydrologyFields& after = r.sim.Fields();
    EXPECT_FLOAT_EQ(after.glacier[c], 0.0f);
    EXPECT_NEAR(after.soilMoisture[c] + after.surfaceWater[c], 1.6, 1e-6);
    const WaterTotals& tot = r.sim.LastTotals();
    EXPECT_NEAR(tot.storage, 1.6, 1e-6);
    EXPECT_LE(std::abs(tot.error), 1e-6);
    ExpectNonNegativeFinite(r.sim, 0);
}

TEST(HydrologyPipelineConservation, NegativeFlowFieldsClampToZero)
{
    Rig r;
    r.Quiet();
    const HydrologyTerrain t = AllLand(MakeFloodplain());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const uint32_t c = At(t, 1, 1);
    r.F().meanFlow[c] = -3.0f;
    r.F().surfaceWater[c] = std::nanf("");
    r.sim.RebaselineStorage();
    r.StepZero();
    EXPECT_GE(r.sim.Fields().meanFlow[c], 0.0f);
    EXPECT_TRUE(std::isfinite(r.sim.Fields().surfaceWater[c]));
    EXPECT_GE(r.sim.Fields().surfaceWater[c], 0.0f);
    EXPECT_TRUE(std::isfinite(r.sim.LastTotals().storage));
}

TEST(HydrologyPipelineConservation, IceFractionClampedToUnitRange)
{
    Rig r;
    r.Quiet();
    const HydrologyTerrain t = AllLand(MakeBasinChain3());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    BasinState& b = HT::MutableBasins(r.sim);
    ASSERT_GE(b.iceFraction.Size(), 2u);
    b.iceFraction[0] = 3.0f;
    b.iceFraction[1] = -0.7f;
    r.sim.RebaselineStorage();
    r.StepZero();
    EXPECT_LE(r.sim.Basins().iceFraction[0], 1.0f);
    EXPECT_GE(r.sim.Basins().iceFraction[0], 0.0f);
    EXPECT_GE(r.sim.Basins().iceFraction[1], 0.0f);
    EXPECT_LE(r.sim.Basins().iceFraction[1], 1.0f);
}

TEST(HydrologyPipelineConservation, NegativeBasinVolumeNeverNegativeAndBalanced)
{
    Rig r;
    r.Quiet();
    const HydrologyTerrain t = AllLand(MakeBasinChain3());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    BasinState& b = HT::MutableBasins(r.sim);
    ASSERT_GE(b.volume.Size(), 3u);
    b.volume[0] = 0.5f;
    b.volume[1] = -0.2f;
    b.volume[2] = 0.5f;
    r.sim.RebaselineStorage();
    r.StepZero();
    ExpectNonNegativeFinite(r.sim, 0);
    EXPECT_LE(std::abs(r.sim.LastTotals().error), 1e-4 * std::max(1.0, r.sim.LastTotals().in));
}

// Totals equal an independent cell-order double reduction, and the per-store split sums to storage exactly.
TEST(HydrologyPipelineConservation, TotalsMatchIndependentReductionAndSplitSumsToStorage)
{
    const HydrologyTerrain t = MakeChainGrid();
    Rig r;
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    Script script(t.biome.Size());
    Dia::ParallelExecutor::SerialExecutor ex;
    const BiomeIndex ocean = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean);
    for (uint32_t w = 0; w < 30; ++w)
    {
        r.sim.Step(r.params, script.Week(w), ex);
        const WaterTotals& tot = r.sim.LastTotals();
        const HydrologyFields& f = r.sim.Fields();
        double soil = 0, ground = 0, surface = 0, river = 0, ice = 0, glacier = 0, basin = 0;
        for (uint32_t c = 0; c < f.CellCount(); ++c)
        {
            if (t.biome[c] == ocean) continue;
            soil += f.soilMoisture[c];
            ground += f.groundWater[c];
            surface += f.surfaceWater[c];
            river += f.riverStore[c];
            ice += f.ice[c];
            glacier += f.glacier[c];
        }
        for (uint32_t b = 0; b < r.sim.Basins().volume.Size(); ++b) basin += r.sim.Basins().volume[b];
        auto near = [&](double ref, double got, const char* name) {
            EXPECT_NEAR(ref, got, 1e-9 * std::max(1.0, std::abs(ref))) << name << " week " << w;
        };
        near(soil, tot.soilStore, "soil");
        near(ground, tot.groundStore, "ground");
        near(surface, tot.surfaceStore, "surface");
        near(river, tot.riverStore, "river");
        near(ice, tot.iceStore, "ice");
        near(glacier, tot.glacierStore, "glacier");
        near(basin, tot.basinStore, "basin");
        const double split = tot.soilStore + tot.groundStore + tot.surfaceStore + tot.riverStore + tot.basinStore +
                             tot.iceStore + tot.glacierStore;
        EXPECT_TRUE(split == tot.storage) << "week " << w << " split " << split << " storage " << tot.storage;
    }
}

// `in` counts land cells only (Ocean rain and Ocean groundWaterInfluence are excluded) and includes positive influence.
TEST(HydrologyPipelineConservation, InCountsLandOnlyAndPositiveGroundInfluence)
{
    Rig r;
    r.Quiet();
    HydrologyTerrain t = AllLand(MakeFloodplain());
    const uint32_t sea = At(t, 9, 7), land = At(t, 1, 1);
    SetOcean(t, sea);
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const uint32_t n = t.biome.Size();
    std::vector<float> rain(n, 0.0f), temp(n, 0.0f), gwi(n, 0.0f), draw(n, 0.0f);
    rain[sea] = 5.0f;
    gwi[sea] = 4.0f;
    gwi[land] = 0.25f;
    draw[At(t, 2, 1)] = 3.0f;       // nothing to draw there: reported as unmet, not part of out
    WaterInput in;
    in.waterToGround = rain.data();
    in.temperature = temp.data();
    in.groundWaterInfluence = gwi.data();
    in.sinks.draw = draw.data();
    Dia::ParallelExecutor::SerialExecutor ex;
    r.F().soilMoisture[At(t, 2, 1)] = r.F().groundWater[At(t, 2, 1)] = 0.0f;
    r.sim.RebaselineStorage();
    r.sim.Step(r.params, in, ex);
    const WaterTotals& tot = r.sim.LastTotals();
    EXPECT_NEAR(tot.in, 0.25, 1e-9);
    EXPECT_NEAR(tot.drawUnmet, 3.0, 1e-9);
    EXPECT_NEAR(tot.drawOut, 0.0, 1e-9);
    EXPECT_LE(std::abs(tot.error), 1e-6);
}

// Totals (and the balance) are bit-identical at 1, 2, 7, 16 ranges, with the serial executor, and in reverse order.
TEST(HydrologyPipelineConservation, TotalsBitIdenticalAtAnyRangeCount)
{
    HydrologyTerrain t = AllLand(MakeLongChain(400, 0.05f));    // 800 cells: four local chunks
    SetOcean(t, At(t, 0, 399));
    auto run = [&](Dia::ParallelExecutor::IParallelExecutor& ex) {
        Rig r;
        EXPECT_TRUE(r.Init(t)) << r.err.AsCStr();
        Script script(t.biome.Size());
        std::vector<WaterTotals> out;
        for (uint32_t w = 0; w < 52; ++w)
        {
            r.sim.Step(r.params, script.Week(w), ex);
            out.push_back(r.sim.LastTotals());
            ExpectBalance(r.sim.LastTotals(), "bit-identical", w);
        }
        return out;
    };
    Dia::ParallelExecutor::SerialExecutor serial;
    const std::vector<WaterTotals> ref = run(serial);
    auto expectSame = [&](const std::vector<WaterTotals>& got, const char* name) {
        ASSERT_EQ(got.size(), ref.size());
        for (size_t i = 0; i < ref.size(); ++i)
            EXPECT_EQ(0, std::memcmp(&ref[i], &got[i], sizeof(WaterTotals))) << name << " week " << i;
    };
    for (uint32_t n : { 1u, 2u, 7u, 16u })
    {
        HT::FixedRangeExecutor ex(n);
        expectSame(run(ex), "fixed");
    }
    HT::ReverseRangeExecutor rev;
    expectSame(run(rev), "reverse");
}

// ---------------------------------------------------------------------------------------------------------------------
// Seeded start through Step (water-pipeline task 21a; ACs 30 and 31). Hand grids with hand-set World Generation flow
// accumulation, init.river_baseline > 0, all passes live, default flood parameters, warm temperatures and freezing disabled.
// ---------------------------------------------------------------------------------------------------------------------
namespace
{
    struct SeededGrid
    {
        HydrologyTerrain t;
        std::vector<uint32_t> rivers;       // non-Ocean river cells
        double seedTotal = 0.0;             // baseline * sum(accumulation) over them, by hand
    };

    // Chain of 40 (Ocean mouth at the end): river cell i carries accumulation i + 1.
    SeededGrid SeededChain(float baseline)
    {
        SeededGrid g;
        g.t = MakeChainGrid();
        for (uint32_t i = 0; i < 39; ++i)
        {
            const uint32_t c = At(g.t, 0, i);
            g.t.flowAccumulation[c] = static_cast<float>(i + 1);
            g.rivers.push_back(c);
            g.seedTotal += static_cast<double>(baseline) * (i + 1);
        }
        return g;
    }

    // Confluence: feeders 1 and 2, target 3, outlet 6.
    SeededGrid SeededConfluence(float baseline)
    {
        SeededGrid g;
        g.t = AllLand(MakeConfluence());
        const Dia::Geometry2D::HexTopology topo(g.t.width, g.t.height);
        const uint32_t target = At(g.t, 4, 4);
        const uint32_t down = topo.NeighbourAt(target, 4);
        const uint32_t fN = topo.NeighbourAt(target, 1), fNW = topo.NeighbourAt(target, 2);
        g.t.flowAccumulation[fN] = 1.0f;
        g.t.flowAccumulation[fNW] = 2.0f;
        g.t.flowAccumulation[target] = 3.0f;
        g.t.flowAccumulation[down] = 6.0f;
        g.rivers = { fN, fNW, target, down };
        g.seedTotal = static_cast<double>(baseline) * 12.0;
        return g;
    }

    struct SeededRun
    {
        Rig r;
        SeededGrid g;
        std::vector<float> rain, temp;
        double rainOnLand = 0.0;
        SeededRun(SeededGrid grid, float baseline, float rainPerCell) : g(std::move(grid))
        {
            r.params.freezeRate = 0.0f;
            r.params.initRiverBaseline = baseline;
            const uint32_t n = g.t.biome.Size();
            rain.assign(n, rainPerCell);
            temp.assign(n, 0.5f);
            const BiomeIndex ocean = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean);
            for (uint32_t c = 0; c < n; ++c)
                if (g.t.biome[c] != ocean) rainOnLand += rainPerCell;
        }
        bool Init() { return r.Init(g.t); }
        void Step()
        {
            WaterInput in;
            in.waterToGround = rain.data();
            in.temperature = temp.data();
            Dia::ParallelExecutor::SerialExecutor ex;
            r.sim.Step(r.params, in, ex);
        }
        uint32_t FloodedRivers() const
        {
            uint32_t n = 0;
            for (uint32_t c : g.rivers) n += r.sim.Fields().flooded[c] != 0;
            return n;
        }
        double SeededStore() const
        {
            double s = 0.0;
            for (uint32_t c : g.rivers) s += r.sim.Fields().riverStore[c];
            return s;
        }
    };

    // Hand reasoning for the flood tests. A river cell with accumulation A starts with riverStore = 0.5 A and meanFlow = the
    // equilibrium flow those stores produce, k x (store + upstream flow), walked in cascade order with no new water (spec
    // amendment 2026-12-15; seeding meanFlow = 0.5 A stacked upstream seeds and flooded 36 of 39 chain cells in week one).
    // The first weeks' flow is that equilibrium plus a small rain addition, so it stays below bankfull = 1.8 x mean and at
    // most 10% of river cells flag a flood, whereas the zero baseline has mean 0 and bankfull 1.8 x min_flow.
    constexpr float kModestRain = 0.1f;
}

TEST(HydrologyPipelineSeededStart, ChainFirstWetWeekDoesNotFloodEveryRiverCell)
{
    SeededRun run(SeededChain(0.5f), 0.5f, kModestRain);
    ASSERT_TRUE(run.Init()) << run.r.err.AsCStr();
    ASSERT_GT(run.g.seedTotal, 100.0);
    run.Step();
    EXPECT_LT(run.FloodedRivers(), run.g.rivers.size());
    // The headwater cell has no inflow: flow <= k * (0.5 + 0.1) <= 0.6 < 1.8 x 0.5, so it cannot flood in week one.
    EXPECT_EQ(run.r.sim.Fields().flooded[run.g.rivers[0]], 0u);
    for (uint32_t w = 2; w <= 4; ++w)
    {
        run.Step();
        // Later weeks: the seeded stores pass downstream as a wave (inflow + store can exceed 1.8 x the seeded mean mid-chain), so
        // some cells may flood, but never every river cell.
        EXPECT_LT(run.FloodedRivers(), run.g.rivers.size()) << "week " << w;
    }
}

// AC 30: meanFlow seeds from the equilibrium flow of the seeded stores, so upstream seeds do not stack into a flood wave.
TEST(HydrologyPipelineSeededStart, ChainFirstWetWeeksFloodAtMostTenPercentOfRiverCells)
{
    SeededRun run(SeededChain(0.5f), 0.5f, kModestRain);
    ASSERT_TRUE(run.Init()) << run.r.err.AsCStr();
    const uint32_t allowed = static_cast<uint32_t>(run.g.rivers.size() / 10);
    for (uint32_t w = 1; w <= 4; ++w)
    {
        run.Step();
        EXPECT_LE(run.FloodedRivers(), allowed) << "week " << w << " flooded " << run.FloodedRivers() << " of " << run.g.rivers.size();
    }
}

TEST(HydrologyPipelineSeededStart, ConfluenceFirstWetWeekDoesNotFloodEveryRiverCell)
{
    SeededRun run(SeededConfluence(0.5f), 0.5f, kModestRain);
    ASSERT_TRUE(run.Init()) << run.r.err.AsCStr();
    for (uint32_t w = 1; w <= 4; ++w)
    {
        run.Step();
        EXPECT_LT(run.FloodedRivers(), run.g.rivers.size()) << "week " << w;
        EXPECT_EQ(run.FloodedRivers(), 0u) << "week " << w;
    }
}

// Contrast: an empty-river start has mean 0, so bankfull is only 1.8 x flood.min_flow and the first wet week's flow
// exceeds it on the river cells that receive water.
TEST(HydrologyPipelineSeededStart, ZeroBaselineContrastFloodsOnFirstWetWeek)
{
    SeededRun run(SeededChain(0.0f), 0.0f, kModestRain);
    ASSERT_TRUE(run.Init()) << run.r.err.AsCStr();
    EXPECT_EQ(run.SeededStore(), 0.0);
    run.Step();
    EXPECT_GT(run.FloodedRivers(), 0u);
}

// AC 31: balance from week one, seed not counted in `in`.
TEST(HydrologyPipelineSeededStart, BalanceHoldsFromWeekOneAndSeedIsNotInput)
{
    for (int grid = 0; grid < 2; ++grid)
    {
        SeededRun run(grid == 0 ? SeededChain(0.5f) : SeededConfluence(0.5f), 0.5f, kModestRain);
        ASSERT_TRUE(run.Init()) << run.r.err.AsCStr();
        const double seed = run.g.seedTotal;
        ASSERT_GT(seed, 5.0);
        EXPECT_NEAR(run.SeededStore(), seed, 1e-3);     // storage at Initialise includes the seed
        for (uint32_t w = 1; w <= 26; ++w)
        {
            run.Step();
            const WaterTotals& t = run.r.sim.LastTotals();
            ExpectBalance(t, grid == 0 ? "seeded chain" : "seeded confluence", w);
            // `in` is exactly the rain on land cells: the seed is initial storage, not an input.
            EXPECT_NEAR(t.in, run.rainOnLand, 1e-6 * std::max(1.0, run.rainOnLand)) << "week " << w;
        }
    }
}

// The first step's error excludes the seed: it is tiny next to the seed, so an un-baselined seed would fail the check.
TEST(HydrologyPipelineSeededStart, FirstStepErrorExcludesSeed)
{
    SeededRun run(SeededChain(0.5f), 0.5f, kModestRain);
    ASSERT_TRUE(run.Init()) << run.r.err.AsCStr();
    ASSERT_GT(run.g.seedTotal, 100.0);
    run.Step();
    const WaterTotals& t = run.r.sim.LastTotals();
    EXPECT_LE(std::abs(t.error), 1e-4 * std::max({ t.in, 1.0 }));
    EXPECT_LT(std::abs(t.error), 0.001 * run.g.seedTotal);
    EXPECT_GT(t.storage, run.g.seedTotal * 0.5);        // the seed is still in storage after the step
}

TEST(HydrologyPipelineSeededStart, RebaselineRightAfterInitialiseLeavesFirstErrorWithinTolerance)
{
    SeededRun run(SeededChain(0.5f), 0.5f, kModestRain);
    ASSERT_TRUE(run.Init()) << run.r.err.AsCStr();
    run.r.sim.RebaselineStorage();
    for (uint32_t w = 1; w <= 3; ++w)
    {
        run.Step();
        ExpectBalance(run.r.sim.LastTotals(), "rebaselined", w);
    }
    EXPECT_LT(std::abs(run.r.sim.LastTotals().error), 1e-4 * std::max(1.0, run.r.sim.LastTotals().in));
}

TEST(HydrologyPipelineSeededStart, ZeroBaselineBalanceHoldsFromWeekOne)
{
    SeededRun run(SeededChain(0.0f), 0.0f, kModestRain);
    ASSERT_TRUE(run.Init()) << run.r.err.AsCStr();
    for (uint32_t w = 1; w <= 26; ++w)
    {
        run.Step();
        ExpectBalance(run.r.sim.LastTotals(), "zero baseline", w);
        EXPECT_NEAR(run.r.sim.LastTotals().in, run.rainOnLand, 1e-6 * std::max(1.0, run.rainOnLand));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Long conservation runs (water-pipeline task 22; ACs 22 and 23). SLOW_ suite: skipped by the normal filters.
// ---------------------------------------------------------------------------------------------------------------------
namespace
{
    constexpr double kTwoPi = 6.283185307179586;

    // Multi-year scripted weather: a yearly cycle, a 4-year and a 40-year cycle in rain and temperature, a drought year every
    // 9th year, freezing winters (temperature below freeze.threshold 0.25), colder highland (cells whose row < highRows),
    // snow pack and glacier input in the cold, signed extraWater / groundWaterInfluence, and draws. Arrays live in the object.
    struct LongScript
    {
        std::vector<float> rain, temp, snow, glacier, extra, gwi, draw;
        uint32_t width, highRows;
        LongScript(uint32_t n, uint32_t w, uint32_t highRowCount)
            : rain(n), temp(n), snow(n), glacier(n), extra(n), gwi(n), draw(n), width(w), highRows(highRowCount) {}

        WaterInput Week(uint32_t w)
        {
            const uint32_t n = static_cast<uint32_t>(rain.size());
            const double year = static_cast<double>(w) / 52.0;
            const double yearPhase = kTwoPi * static_cast<double>(w % 52u) / 52.0;
            const double c4 = std::sin(kTwoPi * year / 4.0), c40 = std::sin(kTwoPi * year / 40.0);
            const bool drought = (w / 52u) % 9u == 5u;
            const double wet = std::max(0.0, (0.6 + 0.4 * std::sin(yearPhase)) * (1.0 + 0.5 * c4) * (1.0 + 0.4 * c40)) * (drought ? 0.03 : 1.0);
            const double season = 0.5 - 0.35 * std::cos(yearPhase) + 0.08 * c4 + 0.08 * c40;
            for (uint32_t c = 0; c < n; ++c)
            {
                const bool high = (c / width) < highRows;
                const double tc = std::min(1.0, std::max(0.0, season - (high ? 0.25 : 0.0) + 0.05 * (static_cast<double>(c % 3u) - 1.0)));
                temp[c] = static_cast<float>(tc);
                rain[c] = static_cast<float>(static_cast<double>((c * 37u + w * 13u) % 17u) / 17.0 * 0.6 * wet);
                snow[c] = tc < 0.25 ? 0.2f * static_cast<float>((c * 11u + w) % 5u) / 4.0f : 0.0f;
                glacier[c] = (high && tc < 0.2 && (c + w) % 4u == 0u) ? 0.05f : 0.0f;
                extra[c] = 0.0f;
                if (c % 7u == 0u && w % 4u == 0u) extra[c] = 0.3f;
                if (c % 13u == 0u && w % 3u == 0u) extra[c] = -0.2f;
                gwi[c] = 0.0f;
                if (c % 5u == 0u && w % 2u == 0u) gwi[c] = 0.03f;
                if (c % 9u == 0u && w % 2u == 1u) gwi[c] = -0.1f;
                draw[c] = (c % 6u == 0u) ? 0.08f : 0.0f;
            }
            WaterInput in;
            in.waterToGround = rain.data();
            in.temperature = temp.data();
            in.snowPack = snow.data();
            in.glacierInput = glacier.data();
            in.extraWater = extra.data();
            in.groundWaterInfluence = gwi.data();
            in.sinks.draw = draw.data();
            in.week = static_cast<uint8_t>(w % 52u);
            return in;
        }
    };

    // Confluence (outlet Ocean) + a lake with an Ocean-bound spill river on x = 8 + a dry basin on x = 1.
    HydrologyTerrain MakeConfluenceAndLakesGrid()
    {
        using namespace TestGridDetail;
        HydrologyTerrain t = MakeConfluence();
        const float lakeBeds[4] = { 8.0f, 7.5f, 7.5f, 8.5f };
        AddColumnBasin(t, 8, 1, 4, lakeBeds, 9.0f, true);
        AddColumnBasin(t, 1, 1, 4, lakeBeds, 9.0f, false);
        for (uint32_t y : { 5u, 6u })
        {
            t.isRiver[Idx(t, 8, y)] = 1;
            t.flowDirection[Idx(t, 8, y)] = 4;
        }
        t.isRiver[Idx(t, 1, 5)] = 1;
        t.flowDirection[Idx(t, 1, 5)] = 4;
        t.elevation[Idx(t, 8, 7)] = t.bedElevation[Idx(t, 8, 7)] = 8.0f;
        t = AllLand(t);
        SetOcean(t, At(t, 8, 7));
        const Dia::Geometry2D::HexTopology topo(t.width, t.height);
        SetOcean(t, topo.NeighbourAt(At(t, 4, 4), 4));
        return t;
    }

    HydrologyTerrain MakeSmallWorldGrid()
    {
        HydrologyTerrain t = MakeSmallWorld();
        const BiomeRegistry& reg = T::ShippedBiomeRegistry();
        std::vector<BiomeIndex> land;
        for (uint32_t b = 0; b < reg.Count(); ++b)
            if (b != reg.Role(BiomeRole::Ocean) && b != reg.Role(BiomeRole::Lake)) land.push_back(static_cast<BiomeIndex>(b));
        for (uint32_t c = 0; c < t.biome.Size(); ++c) t.biome[c] = land[(c * 7u + c / t.width) % land.size()];
        for (uint32_t x = 0; x < t.width; ++x) SetOcean(t, At(t, x, t.height - 1));
        return t;
    }

    // Per-week check (every week) plus the 100-year style cumulative drift check when `cumulative` is set.
    // throughput = sum over weeks of max(in, out), out = seaOut + etOut + drawOut + basinEvapOut; the cumulative bound is
    // |sum(error)| <= 1e-3 * throughput.
    void RunLong(const HydrologyTerrain& t, const char* what, uint32_t weeks, uint32_t highRows, bool cumulative)
    {
        Rig r;
        ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
        LongScript script(t.biome.Size(), t.width, highRows);
        Dia::ParallelExecutor::SerialExecutor ex;
        double errSum = 0.0, throughput = 0.0, worstRel = 0.0;
        uint32_t breaches = 0;
        for (uint32_t w = 0; w < weeks; ++w)
        {
            r.sim.Step(r.params, script.Week(w), ex);
            const WaterTotals& tot = r.sim.LastTotals();
            const double out = tot.seaOut + tot.etOut + tot.drawOut + tot.basinEvapOut;
            const double scale = std::max({ tot.in, out, 1.0 });
            worstRel = std::max(worstRel, std::abs(tot.error) / scale);
            errSum += tot.error;
            throughput += std::max(tot.in, out);
            if (std::abs(tot.error) > 1e-4 * scale)
            {
                ADD_FAILURE() << what << " week " << w << " in=" << tot.in << " out=" << out << " error=" << tot.error;
                if (++breaches >= 5) break;
            }
        }
        if (cumulative)
            EXPECT_LE(std::abs(errSum), 1e-3 * throughput) << what << " sum(error)=" << errSum << " throughput=" << throughput;
        ::testing::Test::RecordProperty("worstRelError", std::to_string(worstRel));
        ::testing::Test::RecordProperty("throughput", std::to_string(throughput));
        std::printf("[task22] %s weeks=%u worstRel=%g throughput=%g errSum=%g\n", what, weeks, worstRel, throughput, errSum);
        // Ending state: finite, non-negative, and the stored total matches an independent recomputation.
        ExpectNonNegativeFinite(r.sim, weeks);
        WaterTotals again;
        SumStores(t, T::ShippedBiomeRegistry().Role(BiomeRole::Ocean), r.sim.Fields(), r.sim.Basins(), again);
        EXPECT_TRUE(std::isfinite(again.storage));
        EXPECT_NEAR(again.storage, r.sim.LastTotals().storage, 1e-9 * std::max(1.0, std::abs(again.storage))) << what;
    }
}

TEST(SLOW_HydrologyPipelineConservation, Balance520WeeksOnChain)
{
    RunLong(MakeChainGrid(), "chain", 520, 0, false);
}

TEST(SLOW_HydrologyPipelineConservation, Balance520WeeksOnBasinChain)
{
    RunLong(MakeBasinChainGrid(), "basin-chain", 520, 0, false);
}

TEST(SLOW_HydrologyPipelineConservation, Balance520WeeksOnFloodplain)
{
    RunLong(MakeFloodplainGrid(), "floodplain", 520, 0, false);
}

TEST(SLOW_HydrologyPipelineConservation, Balance520WeeksOnConfluenceAndLakes)
{
    RunLong(MakeConfluenceAndLakesGrid(), "confluence+lakes", 520, 0, false);
}

// AC 23: Small-size hand-built grid, 100 simulated years (5200 weeks), 4-year and 40-year cycles.
TEST(SLOW_HydrologyPipelineConservation, Drift100YearsOnSmallWorld)
{
    RunLong(MakeSmallWorldGrid(), "small world", 5200, 6, true);
}


// P11 reports a clamp: one warning per Step (not per cell) with the clamped count and the first cell and field.
namespace
{
    class ClampLogSink : public Dia::Observation::Log::ISink
    {
    public:
        void OnLogEntry(const Dia::Observation::Log::LogEntry& e) override
        {
            if (e.level == Dia::Observation::Log::LogLevel::kWarning && std::strstr(e.message, "P11 clamped") != nullptr)
            {
                ++count;
                last = e.message;
            }
        }
        const char* GetName() const override { return "HydrologyClampLogSink"; }
        unsigned count = 0;
        std::string last;
    };

    class HydrologyClampLogTest : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            auto& l = Dia::Observation::Log::Logger::Instance();
            l.RegisterThreadBuffer();
            l.RegisterSink(&sink);
        }
        void TearDown() override
        {
            auto& l = Dia::Observation::Log::Logger::Instance();
            l.FlushSync();
            l.UnregisterSink(&sink);
            l.UnregisterThreadBuffer();
        }
        ClampLogSink sink;
    };
}

TEST_F(HydrologyClampLogTest, SeveralClampedCellsLogOneWarningPerStep)
{
    Rig r;
    r.Quiet();
    const HydrologyTerrain t = AllLand(MakeFloodplain());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    HydrologyFields& f = r.F();
    const uint32_t a = At(t, 1, 1), b = At(t, 2, 1), c = At(t, 3, 1);
    f.surfaceWater[a] = std::nanf("");
    f.surfaceWater[b] = std::nanf("");
    f.surfaceWater[c] = std::nanf("");
    r.sim.RebaselineStorage();
    r.StepZero();
    Dia::Observation::Log::Logger::Instance().FlushSync();
    EXPECT_EQ(sink.count, 1u) << sink.last;
    EXPECT_NE(sink.last.find("clamped 3 cells"), std::string::npos) << sink.last;
    EXPECT_NE(sink.last.find("first cell " + std::to_string(std::min({ a, b, c }))), std::string::npos) << sink.last;
    EXPECT_NE(sink.last.find("surfaceWater"), std::string::npos) << sink.last;
}

TEST_F(HydrologyClampLogTest, NothingClampedLogsNothing)
{
    Rig r;
    r.Quiet();
    const HydrologyTerrain t = AllLand(MakeFloodplain());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    r.StepZero();
    Dia::Observation::Log::Logger::Instance().FlushSync();
    EXPECT_EQ(sink.count, 0u) << sink.last;
}
