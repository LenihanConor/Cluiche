// Hydrology feature 3 task 6: HydrologyRunner (StepWeek, RunFixed with cancel between weeks) over a caller-owned sim.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md (AC 10 pure half, AC 13a, AC 13b)
// Grid: MakeTwoLakesDryBasinRiver (10x8); lakes at working basins 0 and 1 have capacity 90 at depth scale 20.
#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyRunner.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Hydrology;
    namespace T = Draoi::HexWorld::Testing;

    constexpr uint32_t kCells = 80;

    HydrologyParameters Params()
    {
        HydrologyParameters p = MakeTestParameters(T::ShippedBiomeRegistry());
        p.spinupLakeSeedCold = 0.6f;
        p.spinupGlacierSeedMax = 1.0f;
        return p;
    }

    bool Init(HydrologySimulation& sim, const HydrologyParameters& p)
    {
        Dia::Core::Containers::String256 err;
        HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
        const BiomeIndex land = T::B("Biome.Grassland");
        for (uint32_t c = 0; c < t.biome.Size(); ++c) t.biome[c] = land;
        const bool ok = sim.Initialise(t, p, T::ShippedBiomeRegistry(), err);
        EXPECT_TRUE(ok) << err.AsCStr();
        return ok;
    }

    template <class A>
    bool Same(const A& a, const A& b)
    {
        if (a.Size() != b.Size()) return false;
        return a.Size() == 0 || std::memcmp(&a[0], &b[0], a.Size() * sizeof(a[0])) == 0;
    }

    bool SameFields(const HydrologyFields& a, const HydrologyFields& b)
    {
        return Same(a.surfaceWater, b.surfaceWater) && Same(a.soilMoisture, b.soilMoisture) && Same(a.groundWater, b.groundWater) &&
               Same(a.riverStore, b.riverStore) && Same(a.riverFlow, b.riverFlow) && Same(a.meanFlow, b.meanFlow) &&
               Same(a.ice, b.ice) && Same(a.glacier, b.glacier) && Same(a.openWater, b.openWater) &&
               Same(a.inundatedWeeks, b.inundatedWeeks) && Same(a.exposedWeeks, b.exposedWeeks) && Same(a.snowYears, b.snowYears) &&
               Same(a.lowFlowWeeks, b.lowFlowWeeks) && Same(a.glacierWeeks, b.glacierWeeks) &&
               Same(a.glacierFreeWeeks, b.glacierFreeWeeks) && Same(a.glacierEligible, b.glacierEligible) &&
               Same(a.flooded, b.flooded) && Same(a.passability, b.passability);
    }

    bool SameBasins(const BasinState& a, const BasinState& b)
    {
        return Same(a.volume, b.volume) && Same(a.iceFraction, b.iceFraction) && Same(a.level, b.level);
    }

    FixedWaterInput Driver()
    {
        FixedWaterInput f(kCells);
        EXPECT_TRUE(f.SetConstant(0.7f, 0.6f));
        return f;
    }

    struct CancelAt
    {
        uint32_t cancelWhenWeeksDone;
        uint32_t calls = 0;
        uint32_t last = 0;
        static bool Fn(void* ctx, uint32_t weeksDone)
        {
            CancelAt* self = static_cast<CancelAt*>(ctx);
            ++self->calls;
            self->last = weeksDone;
            return weeksDone >= self->cancelWhenWeeksDone;
        }
    };
}

TEST(HydrologyRunnerSpinUp, RunFixedEqualsHandWrittenStepLoopBitIdentical)
{
    const HydrologyParameters p = Params();
    HydrologySimulation a, b;
    ASSERT_TRUE(Init(a, p));
    ASSERT_TRUE(Init(b, p));
    Dia::ParallelExecutor::SerialExecutor ex;

    const uint32_t weeks = 60;   // crosses a year boundary
    FixedWaterInput fixedA = Driver(), fixedB = Driver();
    for (uint32_t w = 0; w < weeks; ++w)
        a.Step(p, fixedA.ForWeek(w), ex);

    HydrologyRunner runner(b);
    EXPECT_TRUE(runner.RunFixed(fixedB, weeks, p, ex));

    EXPECT_TRUE(SameFields(a.Fields(), b.Fields()));
    EXPECT_TRUE(SameBasins(a.Basins(), b.Basins()));
    EXPECT_EQ(std::memcmp(&a.LastTotals().error, &b.LastTotals().error, sizeof(double)), 0);
}

TEST(HydrologyRunnerSpinUp, StepWeekEqualsStepAndRecordsCommittedWeek)
{
    const HydrologyParameters p = Params();
    HydrologySimulation a, b;
    ASSERT_TRUE(Init(a, p));
    ASSERT_TRUE(Init(b, p));
    Dia::ParallelExecutor::SerialExecutor ex;
    FixedWaterInput fixed = Driver();

    a.Step(p, fixed.ForWeek(7), ex);
    HydrologyRunner runner(b);
    EXPECT_TRUE(runner.StepWeek(7, p, fixed.ForWeek(7), ex));

    EXPECT_TRUE(SameFields(a.Fields(), b.Fields()));
    EXPECT_TRUE(SameBasins(a.Basins(), b.Basins()));
    EXPECT_EQ(b.CommittedWeek(), 7u);
}

TEST(HydrologyRunnerSpinUp, StepWeekAppliesWeekIndexModuloYearToInput)
{
    const HydrologyParameters p = Params();
    HydrologySimulation a, b;
    ASSERT_TRUE(Init(a, p));
    ASSERT_TRUE(Init(b, p));
    Dia::ParallelExecutor::SerialExecutor ex;
    FixedWaterInput fixed = Driver();

    WaterInput in = fixed.ForWeek(0);
    in.week = 3;
    a.Step(p, in, ex);
    HydrologyRunner runner(b);
    in.week = 0;   // the runner overrides it from the week index
    EXPECT_TRUE(runner.StepWeek(52 + 3, p, in, ex));

    EXPECT_TRUE(SameFields(a.Fields(), b.Fields()));
}

TEST(HydrologyRunnerPhaseSeed, ZeroColdnessEqualsNoSeedRun)
{
    const HydrologyParameters p = Params();
    HydrologySimulation seeded, plain;
    ASSERT_TRUE(Init(seeded, p));
    ASSERT_TRUE(Init(plain, p));
    Dia::ParallelExecutor::SerialExecutor ex;
    FixedWaterInput fa = Driver(), fb = Driver();

    const std::vector<float> cold(kCells, 0.0f);
    seeded.ApplyPhaseSeed(cold.data(), nullptr);
    HydrologyRunner ra(seeded), rb(plain);
    EXPECT_TRUE(ra.RunFixed(fa, 30, p, ex));
    EXPECT_TRUE(rb.RunFixed(fb, 30, p, ex));

    EXPECT_TRUE(SameFields(seeded.Fields(), plain.Fields()));
    EXPECT_TRUE(SameBasins(seeded.Basins(), plain.Basins()));
}

TEST(HydrologyRunnerPhaseSeed, FullColdnessSeedsLakesAtCapacityTimesLakeSeedColdAndNoGlacier)
{
    const HydrologyParameters p = Params();
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, p));
    Dia::ParallelExecutor::SerialExecutor ex;
    FixedWaterInput fixed = Driver();

    const std::vector<float> cold(kCells, 1.0f);
    sim.ApplyPhaseSeed(cold.data(), nullptr);
    HydrologyRunner runner(sim);
    EXPECT_TRUE(runner.RunFixed(fixed, 0, p, ex));   // no-op: the seed is untouched

    EXPECT_NEAR(sim.Basins().volume[0], 90.0f * 0.6f, 1e-3f);
    EXPECT_NEAR(sim.Basins().volume[1], 90.0f * 0.6f, 1e-3f);
    for (uint32_t c = 0; c < kCells; ++c)
        EXPECT_FLOAT_EQ(sim.Fields().glacier[c], 0.0f) << "cell " << c;
}

TEST(HydrologyRunnerLength, ZeroWeeksIsANoOpAndNeverCallsCancel)
{
    const HydrologyParameters p = Params();
    HydrologySimulation a, b;
    ASSERT_TRUE(Init(a, p));
    ASSERT_TRUE(Init(b, p));
    Dia::ParallelExecutor::SerialExecutor ex;
    FixedWaterInput fixed = Driver();
    CancelAt cancel{0};

    HydrologyRunner runner(b);
    EXPECT_TRUE(runner.RunFixed(fixed, 0, p, ex, &CancelAt::Fn, &cancel));

    EXPECT_EQ(cancel.calls, 0u);
    EXPECT_TRUE(SameFields(a.Fields(), b.Fields()));
    EXPECT_TRUE(SameBasins(a.Basins(), b.Basins()));
}

TEST(HydrologyRunnerLength, RunsExactlyTheRequestedWeeks)
{
    const HydrologyParameters p = Params();
    HydrologySimulation a, b;
    ASSERT_TRUE(Init(a, p));
    ASSERT_TRUE(Init(b, p));
    Dia::ParallelExecutor::SerialExecutor ex;
    FixedWaterInput fa = Driver(), fb = Driver();

    for (uint32_t w = 0; w < 52; ++w) a.Step(p, fa.ForWeek(w), ex);
    HydrologyRunner runner(b);
    EXPECT_TRUE(runner.RunFixed(fb, 52, p, ex));

    EXPECT_TRUE(SameFields(a.Fields(), b.Fields()));
    EXPECT_EQ(b.CommittedWeek(), 51u);
}

TEST(HydrologyRunnerCancel, CancelIsCheckedOnlyBetweenWeeksAndStopsTheRun)
{
    const HydrologyParameters p = Params();
    HydrologySimulation a, b;
    ASSERT_TRUE(Init(a, p));
    ASSERT_TRUE(Init(b, p));
    Dia::ParallelExecutor::SerialExecutor ex;
    FixedWaterInput fa = Driver(), fb = Driver();

    for (uint32_t w = 0; w < 3; ++w) a.Step(p, fa.ForWeek(w), ex);

    CancelAt cancel{3};
    HydrologyRunner runner(b);
    EXPECT_FALSE(runner.RunFixed(fb, 10, p, ex, &CancelAt::Fn, &cancel));

    EXPECT_EQ(cancel.last, 3u);
    EXPECT_EQ(cancel.calls, 4u);   // before weeks 0, 1, 2 (continue) and 3 (cancel)
    EXPECT_TRUE(SameFields(a.Fields(), b.Fields()));   // exactly 3 whole weeks ran
    EXPECT_FALSE(b.IsStepInFlight());
}

TEST(HydrologyRunnerCancel, NullCancelNeverCancels)
{
    const HydrologyParameters p = Params();
    HydrologySimulation sim;
    ASSERT_TRUE(Init(sim, p));
    Dia::ParallelExecutor::SerialExecutor ex;
    FixedWaterInput fixed = Driver();
    HydrologyRunner runner(sim);
    EXPECT_TRUE(runner.RunFixed(fixed, 5, p, ex, nullptr, nullptr));
    EXPECT_EQ(sim.CommittedWeek(), 4u);
}
