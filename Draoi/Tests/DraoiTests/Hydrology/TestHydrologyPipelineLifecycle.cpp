// Hydrology pipeline: lifecycle and state management tests.
#include <gtest/gtest.h>

#include <algorithm>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorldHydrology/HydrologyPipeline.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyDerive.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestAccess.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestExecutors.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

#include <DiaCore/Core/Assert.h>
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
        // An absent temperature reads as 0, below freeze.threshold; these tests are not about freezing (P1 has its own suite).
        // P3 is wired: these tests are not about soil, so soil takes nothing from the surface and nothing percolates.
        Rig()
        {
            params.freezeRate = 0.0f;
            std::fill(std::begin(params.infilRate), std::end(params.infilRate), 0.0f);
            params.soilPercolationRate = 0.0f;
            params.routingSurfaceRetention = 1.0e6f;   // P5 has its own suite (HydrologyPipelineRunoff): nothing runs off
            params.routingBaseflowRate = 0.0f;
            params.floodRechargeShare = 0.0f;   // P8 has its own suite (HydrologyPipelineFlood): meanFlow 0 would flood every river week
        }
        Dia::Core::Containers::String256 err;
        bool Init(const HydrologyTerrain& t) { return sim.Initialise(t, params, T::ShippedBiomeRegistry(), err); }
    };

    // The F1 rule: lowest bed elevation in the footprint, ties by lowest cell index.
    uint32_t ExpectedPit(const HydrologyTerrain& t, const BasinRecord& r)
    {
        uint32_t pit = t.basinCells[r.firstCell];
        for (uint32_t k = 1; k < r.cellCount; ++k)
        {
            const uint32_t c = t.basinCells[r.firstCell + k];
            if (t.bedElevation[c] < t.bedElevation[pit] || (t.bedElevation[c] == t.bedElevation[pit] && c < pit)) pit = c;
        }
        return pit;
    }

    // Working-basin position owning `cell`, or kNoBasin.
    uint32_t WorkingBasinOf(const HydrologySimulation& sim, uint32_t cell)
    {
        const HydrologyTerrain& t = sim.Terrain();
        for (uint32_t w = 0; w < sim.WorkingBasins().Size(); ++w)
        {
            const BasinRecord& b = t.basins[sim.WorkingBasins()[w]];
            for (uint32_t k = 0; k < b.cellCount; ++k)
                if (t.basinCells[b.firstCell + k] == cell) return w;
        }
        return kNoBasin;
    }

    void ExpectPitsMatchRule(const HydrologyTerrain& t)
    {
        Rig r;
        ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
        const auto& pits = r.sim.BasinPitCells();
        const auto& working = r.sim.WorkingBasins();
        ASSERT_EQ(pits.Size(), working.Size());
        ASSERT_GT(pits.Size(), 0u);
        for (uint32_t w = 0; w < working.Size(); ++w)
            EXPECT_EQ(pits[w], ExpectedPit(t, t.basins[working[w]])) << "working basin " << w;
    }
}

TEST(HydrologyPipelineLifecycle, ExecutorsVisitEveryIndexOnce)
{
    // Test FixedRangeExecutor with various n values and counts
    for (uint32_t n : {1u, 2u, 7u, 16u})
    {
        for (uint32_t count : {1u, 2u, 7u, 16u, 100u, 256u, 1000u})
        {
            HT::FixedRangeExecutor executor(n);
            std::vector<int> hits(count, 0);
            executor.ParallelFor(count, 0, [&hits](uint32_t b, uint32_t e) {
                for (uint32_t i = b; i < e; ++i)
                {
                    hits[i]++;
                }
            });
            for (int h : hits)
            {
                EXPECT_EQ(h, 1) << "FixedRangeExecutor(n=" << n << ") with count=" << count
                                 << " did not visit every index exactly once";
            }
        }
    }

    // Test ReverseRangeExecutor with count > 256 (above the minimum range)
    {
        const uint32_t count = 1000u;
        HT::ReverseRangeExecutor executor(0);
        std::vector<int> hits(count, 0);
        executor.ParallelFor(count, 256, [&hits](uint32_t b, uint32_t e) {
            for (uint32_t i = b; i < e; ++i)
            {
                hits[i]++;
            }
        });
        for (int h : hits)
        {
            EXPECT_EQ(h, 1) << "ReverseRangeExecutor with count=1000 did not visit every index exactly once";
        }
    }
}

// AC (water-pipeline task 4): stored pit equals the F1 rule on the two-lakes grid (beds tie at rows 2 and 3).
TEST(HydrologyPipelineLifecycle, PitCellsMatchRuleOnTwoLakesGrid)
{
    ExpectPitsMatchRule(MakeTwoLakesDryBasinRiver());
}

// AC (water-pipeline task 4): tie grid, tied lowest beds listed in descending cell order; lowest index wins.
TEST(HydrologyPipelineLifecycle, PitCellTieBreaksToLowestCellIndex)
{
    const HydrologyTerrain t = MakeTiedPitBasin();
    ExpectPitsMatchRule(t);
    Rig r;
    ASSERT_TRUE(r.Init(t));
    EXPECT_EQ(r.sim.BasinPitCells()[0], 2u * t.width + 3u);
}

TEST(HydrologyPipelineLifecycle, LakeBiomeEqualsRegistryLakeRole)
{
    Rig r;
    ASSERT_TRUE(r.Init(MakeTwoLakesDryBasinRiver()));
    EXPECT_EQ(r.sim.LakeBiome(), T::ShippedBiomeRegistry().Role(BiomeRole::Lake));
    EXPECT_NE(r.sim.LakeBiome(), kNoBiome);
}

TEST(HydrologyPipelineLifecycle, InundatedMatchesIsInundatedAtSeveralLevels)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig r;
    ASSERT_TRUE(r.Init(t));
    const uint32_t n = t.width * t.height;
    ASSERT_EQ(r.sim.Inundated().Size(), n);
    const float levels[] = { 0.0f, 7.5f, 7.6f, 8.2f, 9.0f };
    for (float level : levels)
    {
        BasinState& b = HT::MutableBasins(r.sim);
        for (uint32_t w = 0; w < b.level.Size(); ++w) b.level[w] = level;
        HT::SimulationAccess::BuildInundated(r.sim);
        uint32_t wet = 0;
        for (uint32_t c = 0; c < n; ++c)
        {
            const uint32_t w = WorkingBasinOf(r.sim, c);
            const uint8_t expect = IsInundated(r.sim.Terrain(), r.sim.Basins(), c, w) ? 1 : 0;
            EXPECT_EQ(r.sim.Inundated()[c], expect) << "level " << level << " cell " << c;
            if (w == kNoBasin) EXPECT_EQ(r.sim.Inundated()[c], 0) << "cell without basin must be 0";
            wet += expect;
        }
        if (level == 0.0f) EXPECT_EQ(wet, 0u);
        if (level == 9.0f) EXPECT_GT(wet, 0u);
    }
}

TEST(HydrologyPipelineLifecycle, MutableFieldsEditsAreVisibleThroughFields)
{
    Rig r;
    ASSERT_TRUE(r.Init(MakeTwoLakesDryBasinRiver()));
    HT::MutableFields(r.sim).riverFlow[5] = 3.25f;
    EXPECT_FLOAT_EQ(r.sim.Fields().riverFlow[5], 3.25f);
    EXPECT_EQ(&HT::MutableFields(r.sim), &r.sim.Fields());
    HT::MutableBasins(r.sim).volume[0] = 1.5f;
    EXPECT_FLOAT_EQ(r.sim.Basins().volume[0], 1.5f);
}

// ---- Step lifecycle, parameter tables, live / init-only split (water-pipeline task 5) ----

namespace
{
    int gStepAssertCount = 0;
    void CountingAssertHandler(const char*, const char*, int, const char*, ...) { ++gStepAssertCount; }

    // Byte-equality of every committed per-cell array and the per-basin arrays.
    template <class A>
    bool SameArray(const A& a, const A& b)
    {
        return a.Size() == b.Size() && (a.Size() == 0 || std::memcmp(&a[0], &b[0], sizeof(a[0]) * a.Size()) == 0);
    }
    // `withCounters` false skips inundatedWeeks / exposedWeeks (P7, task 15) and meanFlow / lowFlowWeeks / glacierWeeks /
    // glacierFreeWeeks (P8, task 18), which advance every Step.
    bool SameState(const HydrologySimulation& x, const HydrologySimulation& y, bool withCounters = true)
    {
        const HydrologyFields& a = x.Fields();
        const HydrologyFields& b = y.Fields();
        return SameArray(a.surfaceWater, b.surfaceWater) && SameArray(a.soilMoisture, b.soilMoisture) &&
               SameArray(a.groundWater, b.groundWater) && SameArray(a.riverStore, b.riverStore) &&
               SameArray(a.riverFlow, b.riverFlow) && (!withCounters || SameArray(a.meanFlow, b.meanFlow)) && SameArray(a.ice, b.ice) &&
               SameArray(a.glacier, b.glacier) && SameArray(a.openWater, b.openWater) &&
               (!withCounters || (SameArray(a.inundatedWeeks, b.inundatedWeeks) && SameArray(a.exposedWeeks, b.exposedWeeks))) &&
               SameArray(a.snowYears, b.snowYears) &&
               (!withCounters || (SameArray(a.lowFlowWeeks, b.lowFlowWeeks) && SameArray(a.glacierWeeks, b.glacierWeeks) &&
                                  SameArray(a.glacierFreeWeeks, b.glacierFreeWeeks))) &&
               SameArray(a.glacierEligible, b.glacierEligible) && SameArray(a.flooded, b.flooded) &&
               SameArray(a.passability, b.passability) && SameArray(x.Basins().volume, y.Basins().volume) &&
               SameArray(x.Basins().iceFraction, y.Basins().iceFraction) && SameArray(x.Basins().level, y.Basins().level);
    }
    // Copy of `src` (Initialise from the same terrain, then every committed array overwritten).
    void StepOnce(Rig& r, const HydrologyParameters& p)
    {
        Dia::ParallelExecutor::SerialExecutor ex;
        r.sim.Step(p, WaterInput(), ex);
    }
    // The two-lakes grid with every cell given the registry's fallback (land) biome; the blank grid is all Ocean (index 0),
    // which holds no stores.
    HydrologyTerrain MakeLandTerrain()
    {
        HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
        const BiomeIndex land = T::ShippedBiomeRegistry().Role(BiomeRole::Fallback);
        for (uint32_t c = 0; c < t.biome.Size(); ++c) t.biome[c] = land;
        return t;
    }
    BiomeIndex EffectiveBiome(const HydrologySimulation& sim, uint32_t cell)
    {
        BiomeIndex b = sim.Terrain().biome[cell];
        const BiomeRegistry& reg = T::ShippedBiomeRegistry();
        return (b == kNoBiome || b >= reg.Count()) ? reg.Role(BiomeRole::Fallback) : b;
    }
}

TEST(HydrologyPipelineLifecycle, StepBeforeInitialiseDoesNothing)
{
    HydrologySimulation sim;
    const HydrologyParameters p = MakeTestParameters(T::ShippedBiomeRegistry());
    Dia::ParallelExecutor::SerialExecutor ex;
#ifdef DEBUG
    auto* prev = Dia::Core::g_pAssertFunc;
    Dia::Core::g_pAssertFunc = CountingAssertHandler;
    gStepAssertCount = 0;
#endif
    sim.Step(p, WaterInput(), ex);
#ifdef DEBUG
    Dia::Core::g_pAssertFunc = prev;
    EXPECT_GT(gStepAssertCount, 0) << "Step before Initialise must assert in Debug";
#endif
    EXPECT_FALSE(sim.IsInitialised());
    EXPECT_EQ(sim.Fields().CellCount(), 0u);
    EXPECT_EQ(sim.LastTotals().storage, 0.0);
    EXPECT_EQ(sim.LastTotals().in, 0.0);
}

TEST(HydrologyPipelineLifecycle, TotalsAreZeroAfterInitialise)
{
    Rig r;
    ASSERT_TRUE(r.Init(MakeLandTerrain()));
    const WaterTotals& t = r.sim.LastTotals();
    EXPECT_EQ(t.storage, 0.0);
    EXPECT_EQ(t.error, 0.0);
    EXPECT_EQ(t.soilStore, 0.0);
    EXPECT_EQ(t.floodedCells, 0u);
}

TEST(HydrologyPipelineLifecycle, EmptyPassesLeaveCommittedStateUnchanged)
{
    Rig r, ref;
    ASSERT_TRUE(r.Init(MakeLandTerrain()));
    ASSERT_TRUE(ref.Init(MakeLandTerrain()));
    ASSERT_TRUE(SameState(r.sim, ref.sim));
    const float* soilBefore = &r.sim.Fields().soilMoisture[0];
    for (int i = 0; i < 4; ++i) StepOnce(r, r.params);
    EXPECT_TRUE(SameState(r.sim, ref.sim, false));   // P7 counts inundatedWeeks each Step; nothing else moves
    EXPECT_NEAR(r.sim.LastTotals().error, 0.0, 1e-12);
    EXPECT_GT(r.sim.LastTotals().storage, 0.0) << "initial seeds hold water, so the stored sum is real";
    // Working set swaps in and out; an even step count returns the original buffers, so nothing was reallocated.
    EXPECT_EQ(&r.sim.Fields().soilMoisture[0], soilBefore);
}

TEST(HydrologyPipelineLifecycle, RebaselineStorageExcludesAnEditFromNextError)
{
    Rig r;
    ASSERT_TRUE(r.Init(MakeLandTerrain()));
    const uint32_t cell = 6 * r.sim.Terrain().width + 0;   // land cell away from every basin and the river
    ASSERT_NE(r.sim.Terrain().biome[cell], r.sim.OceanBiome());
    StepOnce(r, r.params);
    EXPECT_NEAR(r.sim.LastTotals().error, 0.0, 1e-12);

    // Edit without rebaseline: the added water shows up as an unexplained storage change.
    HT::MutableFields(r.sim).soilMoisture[cell] += 5.0f;
    StepOnce(r, r.params);
    EXPECT_NEAR(r.sim.LastTotals().error, -5.0, 1e-4);
    StepOnce(r, r.params);
    EXPECT_NEAR(r.sim.LastTotals().error, 0.0, 1e-12) << "only the first step after the edit sees it";

    // Edit with rebaseline: excluded.
    HT::MutableFields(r.sim).soilMoisture[cell] += 5.0f;
    r.sim.RebaselineStorage();
    StepOnce(r, r.params);
    EXPECT_NEAR(r.sim.LastTotals().error, 0.0, 1e-12);
}

TEST(HydrologyPipelineLifecycle, LiveKeyChangesTakeEffectAtNextStepAndMatchAFreshSimulation)
{
    const HydrologyTerrain t = MakeLandTerrain();
    Rig r;
    ASSERT_TRUE(r.Init(t));
    const BiomeIndex b = EffectiveBiome(r.sim, 0);
    const float oldCap0 = r.sim.EffectiveSoilCapacity()[0];

    HydrologyParameters live = r.params;
    live.routingReleaseMin += 0.05f;
    live.floodMeanWeeks += 3.0f;
    live.soilCapacity[b] += 1.0f;
    // Not applied until Step.
    EXPECT_FLOAT_EQ(r.sim.EffectiveSoilCapacity()[0], oldCap0);
    StepOnce(r, live);

    Rig fresh;
    fresh.params = live;
    ASSERT_TRUE(fresh.Init(t));
    EXPECT_NE(r.sim.EffectiveSoilCapacity()[0], oldCap0);
    ASSERT_EQ(r.sim.EffectiveSoilCapacity().Size(), fresh.sim.EffectiveSoilCapacity().Size());
    for (uint32_t c = 0; c < r.sim.EffectiveSoilCapacity().Size(); ++c)
        EXPECT_EQ(r.sim.EffectiveSoilCapacity()[c], fresh.sim.EffectiveSoilCapacity()[c]) << "cell " << c;
    EXPECT_EQ(HT::SimulationAccess::FloodAlpha(r.sim), HT::SimulationAccess::FloodAlpha(fresh.sim));
    EXPECT_NEAR(HT::SimulationAccess::FloodAlpha(r.sim), 1.0f - std::pow(0.5f, 1.0f / live.floodMeanWeeks), 1e-7f);
    EXPECT_EQ(std::memcmp(&HT::SimulationAccess::TablesParams(r.sim), &HT::SimulationAccess::TablesParams(fresh.sim),
                          sizeof(HydrologyParameters)), 0);
    EXPECT_FLOAT_EQ(HT::SimulationAccess::TablesParams(r.sim).routingReleaseMin, live.routingReleaseMin);
    EXPECT_EQ(HT::SimulationAccess::ReleaseRate(r.sim).Size(), HT::SimulationAccess::ReleaseRate(fresh.sim).Size());
}

TEST(HydrologyPipelineLifecycle, UnchangedLiveKeysDoNotRebuildTables)
{
    Rig r;
    ASSERT_TRUE(r.Init(MakeLandTerrain()));
    StepOnce(r, r.params);
    const HydrologyParameters before = HT::SimulationAccess::TablesParams(r.sim);
    StepOnce(r, r.params);
    EXPECT_EQ(std::memcmp(&before, &HT::SimulationAccess::TablesParams(r.sim), sizeof(HydrologyParameters)), 0);
}

TEST(HydrologyPipelineLifecycle, InitOnlyKeysAreIgnoredUntilNextInitialise)
{
    const HydrologyTerrain t = MakeLandTerrain();
    Rig r, ref;
    ASSERT_TRUE(r.Init(t));
    ASSERT_TRUE(ref.Init(t));
    HydrologyParameters changed = r.params;
    changed.basinDepthScale *= 2.0f;
    changed.basinMinCells += 1;
    changed.basinMinCapacity += 1.0f;
    changed.initSoilFraction = r.params.initSoilFraction * 0.5f + 0.01f;
    changed.initGroundFraction = r.params.initGroundFraction * 0.5f + 0.01f;
    changed.initRiverBaseline = r.params.initRiverBaseline + 0.5f;
    changed.spinupLakeSeedCold += 0.01f;
    changed.spinupGlacierSeedMax += 1.0f;

    StepOnce(r, changed);
    const auto& tp = HT::SimulationAccess::TablesParams(r.sim);
    EXPECT_EQ(tp.basinDepthScale, r.params.basinDepthScale);
    EXPECT_EQ(tp.basinMinCells, r.params.basinMinCells);
    EXPECT_EQ(tp.initSoilFraction, r.params.initSoilFraction);
    EXPECT_EQ(tp.initRiverBaseline, r.params.initRiverBaseline);
    EXPECT_EQ(std::memcmp(&tp, &r.params, sizeof(HydrologyParameters)), 0);
    ASSERT_EQ(r.sim.EffectiveSoilCapacity().Size(), ref.sim.EffectiveSoilCapacity().Size());
    for (uint32_t c = 0; c < r.sim.EffectiveSoilCapacity().Size(); ++c)
        EXPECT_EQ(r.sim.EffectiveSoilCapacity()[c], ref.sim.EffectiveSoilCapacity()[c]);
    EXPECT_TRUE(SameState(r.sim, ref.sim, false));   // counters excluded: P7 advances them (the Steps differ in count)

    // The next Initialise picks them up.
    Rig next;
    next.params = changed;
    ASSERT_TRUE(next.Init(t));
    EXPECT_FALSE(SameArray(next.sim.Fields().soilMoisture, ref.sim.Fields().soilMoisture));
}

TEST(HydrologyPipelineLifecycle, InitialiseCapacitiesComeFromTheTableRebuild)
{
    const HydrologyTerrain t = MakeLandTerrain();
    Rig r;
    ASSERT_TRUE(r.Init(t));
    for (uint32_t c = 0; c < r.sim.EffectiveSoilCapacity().Size(); ++c)
        EXPECT_EQ(r.sim.EffectiveSoilCapacity()[c], r.params.soilCapacity[EffectiveBiome(r.sim, c)] * t.soilDepthMult[c]);
}

// ---------------------------------------------------------------------------------------------------------------------
// Exhaustive pass (water-pipeline task 27): edge cases through Step. Every test asserts the weekly balance
// (|error| <= 1e-4 * max(in, out, 1)) and finite, non-negative fields after every week.
// ---------------------------------------------------------------------------------------------------------------------
namespace
{
    HydrologyTerrain EdgeLand(HydrologyTerrain t)
    {
        const BiomeIndex land = T::ShippedBiomeRegistry().Role(BiomeRole::Fallback);
        for (uint32_t i = 0; i < t.biome.Size(); ++i) t.biome[i] = land;
        return t;
    }

    void EdgeOcean(HydrologyTerrain& t, uint32_t cell) { t.biome[cell] = T::ShippedBiomeRegistry().Role(BiomeRole::Ocean); }

    // Per-cell input arrays the test edits freely between weeks. Absent temperature would read 0, so it defaults to 0.5.
    struct EdgeInput
    {
        std::vector<float> rain, temp, snow, glacier, extra, gwi, draw;
        explicit EdgeInput(uint32_t n, float t = 0.5f) : rain(n, 0.0f), temp(n, t), snow(n, 0.0f), glacier(n, 0.0f),
                                                         extra(n, 0.0f), gwi(n, 0.0f), draw(n, 0.0f) {}
        WaterInput Make(uint32_t week)
        {
            WaterInput in;
            in.waterToGround = rain.data();
            in.temperature = temp.data();
            in.snowPack = snow.data();
            in.glacierInput = glacier.data();
            in.extraWater = extra.data();
            in.groundWaterInfluence = gwi.data();
            in.sinks.draw = draw.data();
            in.week = static_cast<uint8_t>(week % 52u);
            return in;
        }
    };

    void EdgeExpectSane(const HydrologySimulation& sim, uint32_t week)
    {
        const WaterTotals& t = sim.LastTotals();
        const double out = t.seaOut + t.etOut + t.drawOut + t.basinEvapOut;
        EXPECT_LE(std::abs(t.error), 1e-4 * std::max({ t.in, out, 1.0 }))
            << "week " << week << " in=" << t.in << " out=" << out << " error=" << t.error;
        const HydrologyFields& f = sim.Fields();
        for (uint32_t c = 0; c < f.CellCount(); ++c)
        {
            const float v[9] = { f.surfaceWater[c], f.soilMoisture[c], f.groundWater[c], f.riverStore[c], f.riverFlow[c],
                                 f.meanFlow[c], f.ice[c], f.glacier[c], f.openWater[c] };
            for (int i = 0; i < 9; ++i)
            {
                EXPECT_TRUE(std::isfinite(v[i])) << "week " << week << " cell " << c << " field " << i;
                EXPECT_GE(v[i], 0.0f) << "week " << week << " cell " << c << " field " << i;
            }
        }
        const BasinState& b = sim.Basins();
        for (uint32_t w = 0; w < b.volume.Size(); ++w)
        {
            EXPECT_TRUE(std::isfinite(b.volume[w])) << "week " << week << " basin " << w;
            EXPECT_GE(b.volume[w], 0.0f) << "week " << week << " basin " << w;
            EXPECT_GE(b.iceFraction[w], 0.0f);
            EXPECT_LE(b.iceFraction[w], 1.0f);
        }
    }

    // Steps `weeks` weeks; `edit(input, week)` runs before each step.
    template <class Fn>
    void EdgeRun(HydrologySimulation& sim, const HydrologyParameters& p, EdgeInput& in, uint32_t weeks, Fn edit)
    {
        Dia::ParallelExecutor::SerialExecutor ex;
        for (uint32_t w = 0; w < weeks; ++w)
        {
            edit(in, w);
            sim.Step(p, in.Make(w), ex);
            EdgeExpectSane(sim, w);
        }
    }

    // Shipped defaults, all passes live.
    struct EdgeRig
    {
        HydrologySimulation sim;
        HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());
        Dia::Core::Containers::String256 err;
        bool Init(const HydrologyTerrain& t) { return sim.Initialise(t, params, T::ShippedBiomeRegistry(), err); }
        HydrologyFields& F() { return HT::MutableFields(sim); }
    };

    void EdgeRain(EdgeInput& in, uint32_t w)
    {
        for (uint32_t c = 0; c < in.rain.size(); ++c)
            in.rain[c] = ((c + w) % 3u == 0u) ? 0.6f : 0.05f;
    }

    bool EdgeSameFields(const HydrologyFields& a, const HydrologyFields& b)
    {
        const size_t bytes = size_t(a.CellCount()) * sizeof(float);
        return a.CellCount() == b.CellCount() &&
               std::memcmp(&a.surfaceWater[0], &b.surfaceWater[0], bytes) == 0 &&
               std::memcmp(&a.soilMoisture[0], &b.soilMoisture[0], bytes) == 0 &&
               std::memcmp(&a.groundWater[0], &b.groundWater[0], bytes) == 0 &&
               std::memcmp(&a.riverStore[0], &b.riverStore[0], bytes) == 0 &&
               std::memcmp(&a.riverFlow[0], &b.riverFlow[0], bytes) == 0 &&
               std::memcmp(&a.meanFlow[0], &b.meanFlow[0], bytes) == 0 &&
               std::memcmp(&a.ice[0], &b.ice[0], bytes) == 0 &&
               std::memcmp(&a.glacier[0], &b.glacier[0], bytes) == 0;
    }

    HydrologyTerrain EdgeChainGrid()
    {
        HydrologyTerrain t = EdgeLand(MakeLongChain(40, 0.5f));
        EdgeOcean(t, TestGridDetail::Idx(t, 0, 39));
        return t;
    }
}

TEST(HydrologyPipelineEdges, OneCellTerrainBalancesAndHoldsItsWater)
{
    EdgeRig r;
    const HydrologyTerrain t = EdgeLand(TestGridDetail::BlankSized(1, 1));
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EdgeInput in(1);
    EdgeRun(r.sim, r.params, in, 30, [](EdgeInput& i, uint32_t w) { i.rain[0] = (w < 10) ? 0.7f : 0.0f; });
}

TEST(HydrologyPipelineEdges, CellCountsAroundTheChunkSizeBalance)
{
    for (uint32_t n : { 2u, 80u, 255u, 256u, 257u, 513u })
    {
        EdgeRig r;
        const HydrologyTerrain t = EdgeLand(TestGridDetail::BlankSized(n, 1));
        ASSERT_TRUE(r.Init(t)) << "n " << n << ": " << r.err.AsCStr();
        EdgeInput in(n);
        EdgeRun(r.sim, r.params, in, 8, EdgeRain);
        EXPECT_GT(r.sim.LastTotals().in, 0.0) << "n " << n;
    }
}

TEST(HydrologyPipelineEdges, NoRiversWithBasinsBalances)
{
    EdgeRig r;
    HydrologyTerrain t = EdgeLand(MakeTwoLakesDryBasinRiver());
    for (uint32_t c = 0; c < t.isRiver.Size(); ++c) t.isRiver[c] = 0;
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EdgeInput in(t.biome.Size());
    EdgeRun(r.sim, r.params, in, 60, EdgeRain);
}

TEST(HydrologyPipelineEdges, NoBasinsAndNoRiversBalances)
{
    EdgeRig r;
    const HydrologyTerrain t = EdgeLand(TestGridDetail::Blank());
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EXPECT_EQ(r.sim.WorkingBasins().Size(), 0u);
    EdgeInput in(t.biome.Size());
    EdgeRun(r.sim, r.params, in, 52, EdgeRain);
}

TEST(HydrologyPipelineEdges, NoBasinsRiverChainBalances)
{
    EdgeRig r;
    const HydrologyTerrain t = EdgeChainGrid();
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EXPECT_EQ(r.sim.WorkingBasins().Size(), 0u);
    EdgeInput in(t.biome.Size());
    EdgeRun(r.sim, r.params, in, 52, EdgeRain);
}

TEST(HydrologyPipelineEdges, RiverCellThatIsABasinPitBalances)
{
    EdgeRig r;
    HydrologyTerrain t = EdgeLand(MakeTwoLakesDryBasinRiver());
    // The dry basin (column 8, rows 1..4): beds 8, 7.5, 7.5, 8.5; the pit is the lowest bed, ties by lowest index = (8, 2).
    const uint32_t pit = TestGridDetail::Idx(t, 8, 2);
    t.isRiver[pit] = 1;
    t.flowDirection[pit] = 4;   // a river cell may not leave its footprint: the pit steps S, still inside it
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    bool isPit = false;
    for (uint32_t w = 0; w < r.sim.BasinPitCells().Size(); ++w) isPit = isPit || r.sim.BasinPitCells()[w] == pit;
    EXPECT_TRUE(isPit);
    EdgeInput in(t.biome.Size());
    EdgeRun(r.sim, r.params, in, 60, EdgeRain);
}

TEST(HydrologyPipelineEdges, SpillCellInsideAnotherBasinsFootprintDeliversIntoIt)
{
    EdgeRig r;
    HydrologyTerrain t = EdgeLand(TestGridDetail::Blank());
    const float bedsA[2] = { 8.0f, 7.5f };
    const float bedsB[2] = { 8.0f, 7.5f };
    TestGridDetail::AddColumnBasin(t, 1, 1, 2, bedsA, 9.0f, true);   // spill cell (1, 3)
    TestGridDetail::AddColumnBasin(t, 1, 3, 2, bedsB, 9.0f, true);   // footprint (1, 3..4): contains A's spill cell
    ASSERT_EQ(t.basins[0].spillCell, TestGridDetail::Idx(t, 1, 3));
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    ASSERT_EQ(r.sim.WorkingBasins().Size(), 2u);
    EdgeInput in(t.biome.Size());
    EdgeRun(r.sim, r.params, in, 80, [](EdgeInput& i, uint32_t w) {
        for (uint32_t c = 0; c < i.rain.size(); ++c) i.rain[c] = (w < 40) ? 3.0f : 0.0f;
    });
    EXPECT_GT(r.sim.Basins().volume[1], 0.0f);
}

TEST(HydrologyPipelineEdges, OneCellBasinsKeptAtMinOneBalance)
{
    EdgeRig r;
    r.params.basinMinCells = 1;
    r.params.basinMinCapacity = 0.0f;
    HydrologyTerrain t = EdgeLand(TestGridDetail::Blank());
    const float bed = 8.0f;
    TestGridDetail::AddColumnBasin(t, 2, 1, 1, &bed, 9.0f, true);
    TestGridDetail::AddColumnBasin(t, 6, 1, 1, &bed, 9.0f, false);
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    ASSERT_EQ(r.sim.WorkingBasins().Size(), 2u);
    EdgeInput in(t.biome.Size());
    EdgeRun(r.sim, r.params, in, 60, [](EdgeInput& i, uint32_t w) {
        for (uint32_t c = 0; c < i.rain.size(); ++c) i.rain[c] = (w % 5u < 2u) ? 1.0f : 0.0f;
    });
}

// D7 pin (plan Open item 10): a footprint with a cell that cannot reach the pit is accepted; that cell keeps World
// Generation's direction and water is conserved.
TEST(HydrologyPipelineEdges, DisconnectedFootprintKeepsWorldGenerationDirectionAndConservesWater)
{
    EdgeRig r;
    r.params.basinMinCells = 1;
    r.params.basinMinCapacity = 0.0f;
    HydrologyTerrain t = EdgeLand(TestGridDetail::Blank());
    using TestGridDetail::Idx;
    const uint32_t a = Idx(t, 1, 1), b = Idx(t, 1, 2), far = Idx(t, 6, 5);
    BasinRecord rec{};
    rec.firstCell = 0;
    rec.cellCount = 3;
    rec.spillHeight = 9.0f;
    rec.spillCell = Idx(t, 1, 3);
    rec.isLake = 0;
    t.basinCells.Add(a);
    t.basinCells.Add(b);
    t.basinCells.Add(far);
    t.bedElevation[a] = t.elevation[a] = 7.5f;
    t.bedElevation[b] = t.elevation[b] = 8.0f;
    t.bedElevation[far] = t.elevation[far] = 8.2f;
    t.elevation[rec.spillCell] = t.bedElevation[rec.spillCell] = 9.0f;
    t.flowDirection[far] = 4;   // World Generation says south; (6, 6) is a sink outside the footprint
    t.basins.Add(rec);
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    ASSERT_EQ(r.sim.WorkingBasins().Size(), 1u);
    EXPECT_EQ(r.sim.FlowDirection()[far], 4) << "an unreached footprint cell keeps World Generation's direction";
    EdgeInput in(t.biome.Size());
    EdgeRun(r.sim, r.params, in, 60, [](EdgeInput& i, uint32_t w) {
        for (uint32_t c = 0; c < i.rain.size(); ++c) i.rain[c] = (w < 30) ? 0.8f : 0.0f;
    });
}

TEST(HydrologyPipelineEdges, ZeroWaterToGroundForAYearBalances)
{
    for (float temp : { 0.0f, 0.5f, 1.0f })
    {
        EdgeRig r;
        const HydrologyTerrain t = EdgeChainGrid();
        ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
        EdgeInput in(t.biome.Size(), temp);
        EdgeRun(r.sim, r.params, in, 52, [](EdgeInput&, uint32_t) {});
        EXPECT_EQ(r.sim.LastTotals().in, 0.0) << "temperature " << temp;
    }
}

TEST(HydrologyPipelineEdges, TemperatureAtEveryThresholdBalances)
{
    EdgeRig probe;
    const HydrologyParameters& p = probe.params;
    for (float temp : { 0.0f, 1.0f, p.freezeThreshold, p.freezeThawTemp, p.glacierMeltThreshold })
    {
        EdgeRig r;
        const HydrologyTerrain t = EdgeChainGrid();
        ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
        HydrologyFields& f = r.F();
        for (uint32_t c = 0; c < f.CellCount(); ++c)
        {
            f.surfaceWater[c] = 0.3f;
            f.soilMoisture[c] = 0.2f;
            f.ice[c] = 0.25f;
            f.glacier[c] = 0.4f;
        }
        r.sim.RebaselineStorage();
        EdgeInput in(t.biome.Size(), temp);
        EdgeRun(r.sim, r.params, in, 20, [](EdgeInput& i, uint32_t w) {
            for (uint32_t c = 0; c < i.rain.size(); ++c) { i.rain[c] = (w % 4u == 0u) ? 0.5f : 0.0f; i.snow[c] = 0.3f; }
        });
    }
}

TEST(HydrologyPipelineEdges, EqualReleaseFloorAndCeilGiveOneUniformRate)
{
    EdgeRig r;
    r.params.routingReleaseFloor = 0.5f;
    r.params.routingReleaseCeil = 0.5f;
    const HydrologyTerrain t = EdgeChainGrid();
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    const auto& k = HT::SimulationAccess::ReleaseRate(r.sim);
    for (uint32_t i = 0; i < 40; ++i)
        EXPECT_EQ(k[TestGridDetail::Idx(t, 0, i)], 0.5f) << "chain cell " << i;
    EdgeInput in(t.biome.Size());
    EdgeRun(r.sim, r.params, in, 60, [](EdgeInput& i, uint32_t w) { i.rain[0] = (w == 0) ? 20.0f : 0.0f; });
}

TEST(HydrologyPipelineEdges, ZeroSoilDepthMultiplierHoldsNoSoilWater)
{
    EdgeRig r;
    HydrologyTerrain t = EdgeChainGrid();
    for (uint32_t c = 0; c < t.soilDepthMult.Size(); ++c) t.soilDepthMult[c] = 0.0f;
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EdgeInput in(t.biome.Size());
    EdgeRun(r.sim, r.params, in, 40, EdgeRain);
    for (uint32_t c = 0; c < t.biome.Size(); ++c) EXPECT_EQ(r.sim.Fields().soilMoisture[c], 0.0f) << "cell " << c;
}

TEST(HydrologyPipelineEdges, StepTwiceWithNoInputChangeMatchesAnIndependentRun)
{
    const HydrologyTerrain t = EdgeChainGrid();
    EdgeRig a, b;
    ASSERT_TRUE(a.Init(t)) << a.err.AsCStr();
    ASSERT_TRUE(b.Init(t)) << b.err.AsCStr();
    EdgeInput ia(t.biome.Size()), ib(t.biome.Size());
    EdgeRain(ia, 0);
    EdgeRain(ib, 0);
    Dia::ParallelExecutor::SerialExecutor ex;
    const WaterInput wa = ia.Make(0);   // the very same struct is passed twice
    a.sim.Step(a.params, wa, ex);
    EdgeExpectSane(a.sim, 0);
    a.sim.Step(a.params, wa, ex);
    EdgeExpectSane(a.sim, 1);
    b.sim.Step(b.params, ib.Make(0), ex);
    b.sim.Step(b.params, ib.Make(0), ex);
    EXPECT_TRUE(EdgeSameFields(a.sim.Fields(), b.sim.Fields()));
    EXPECT_EQ(a.sim.LastTotals().storage, b.sim.LastTotals().storage);
}

TEST(HydrologyPipelineEdges, RebaselineStorageRightAfterInitialiseThenAYearBalances)
{
    EdgeRig r;
    const HydrologyTerrain t = EdgeChainGrid();
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    r.sim.RebaselineStorage();
    r.sim.RebaselineStorage();
    EdgeInput in(t.biome.Size());
    EdgeRun(r.sim, r.params, in, 52, EdgeRain);
}

TEST(HydrologyPipelineEdges, HugeExtraWaterBalancesAndStaysFinite)
{
    EdgeRig r;
    const HydrologyTerrain t = EdgeChainGrid();
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EdgeInput in(t.biome.Size());
    EdgeRun(r.sim, r.params, in, 30, [](EdgeInput& i, uint32_t w) {
        EdgeRain(i, w);
        i.extra[5] = 1.0e8f;
        i.extra[20] = (w % 2u == 0u) ? 1.0e8f : 0.0f;
    });
    EXPECT_GT(r.sim.LastTotals().in, 1.0e8);
}

TEST(HydrologyPipelineEdges, NegativeExtraWaterAndInfluenceBeyondStoredClampAtZeroAndBalance)
{
    EdgeRig r;
    const HydrologyTerrain t = EdgeChainGrid();
    ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
    EdgeInput in(t.biome.Size());
    EdgeRun(r.sim, r.params, in, 20, [](EdgeInput& i, uint32_t w) {
        EdgeRain(i, w);
        for (uint32_t c = 0; c < i.extra.size(); ++c)
        {
            i.extra[c] = (w >= 5u) ? -1.0e6f : 0.0f;
            i.gwi[c] = (w >= 5u) ? -1.0e6f : 0.0f;
        }
    });
    EXPECT_GT(r.sim.LastTotals().drawUnmet, 0.0);
}
