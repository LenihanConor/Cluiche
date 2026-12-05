// A4 WeatherRunner (Draoi::HexWorld::Weather): frozen-climate spin-up, start-week offset, cancel, and the two A5 start values.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/climate-cycles.md (Frozen phase; AC 28, 29, 31, 31a, 31b)
#include <gtest/gtest.h>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <DraoiHexWorldWeather/Testing/ClimateTestCycles.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/WeatherRunner.h>

#include <cmath>
#include <cstring>
#include <vector>

namespace
{
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;
    using Dia::Core::StringCRC;

    WeatherTerrain MakeTerrain()
    {
        WT::HexTerrainOptions o;
        o.latitudeRamp = true;
        o.waterColumns = 2;
        return WT::MakeHexTerrain(12, 8, o);   // 96 cells
    }

    bool SameOffsets(const Dia::Core::Containers::DynamicArray<float>& a, const Dia::Core::Containers::DynamicArray<float>& b)
    {
        return WT::SameFloats(a, b);
    }

    // The ClimateOffsets a day evaluates to, as a direct ClimateCycles::Evaluate call.
    ClimateOffsets EvaluateAt(const ClimateCycles& c, uint64_t day)
    {
        ClimateOffsets o;
        o.Resize(c.GetCellCount());
        c.Evaluate(day, o);
        return o;
    }

    // The default cycles (warm point at day 0) with the given start applied.
    ClimateCycleSet StartedCycles(ClimateStartMode mode, uint64_t seed)
    {
        ClimateCycleSet set = DefaultCycles();
        ClimateStartSpec spec;
        spec.mode = mode;
        if (mode == ClimateStartMode::Fraction)
        {
            spec.ids.Add(StringCRC("oscillation_4y"));
            spec.fractions.Add(0.3f);
            spec.ids.Add(StringCRC("ice_age_40y"));
            spec.fractions.Add(0.6f);
        }
        ApplyClimateStart(set, spec, seed);
        return set;
    }

    // The direct reference: a plain Step loop on a bare simulation, calendar week = offset + i.
    void DirectLoop(WeatherSimulation& sim, const WeatherParameters& params, uint32_t weeks, uint32_t offset,
                    const ClimateCycles* climate, uint64_t freezeDay)
    {
        Dia::ParallelExecutor::SerialExecutor serial;
        const HydrologyInputs hydro;
        const InfluenceSnapshot influences;
        sim.SetClimate(climate);
        for (uint32_t i = 0; i < weeks; ++i)
        {
            const uint32_t w = offset + i;
            sim.Step(params, static_cast<Season>((w / 13) % 4), w % 52, WT::TestRegistry(), nullptr, hydro, influences, serial,
                     freezeDay);
        }
    }

    struct Observer
    {
        WeatherRunner* runner = nullptr;
        std::vector<Dia::Core::Containers::DynamicArray<float>> tempOffsets;   // one per call
        std::vector<uint32_t> weeks;
        int cancelAt = -1;

        static bool Call(void* ctx, uint32_t weeksDone)
        {
            Observer* self = static_cast<Observer*>(ctx);
            self->weeks.push_back(weeksDone);
            Dia::Core::Containers::DynamicArray<float> copy;
            const auto& src = self->runner->Sim().Captured().climate.tempOffset;
            copy.Reserve(src.Size());
            for (uint32_t i = 0; i < src.Size(); ++i) copy.Add(src[i]);
            self->tempOffsets.push_back(copy);
            return static_cast<int>(weeksDone) != self->cancelAt;
        }
    };
}

// ---- Mechanics -----------------------------------------------------------------------------------------------------

TEST(WeatherRunnerBasics, NoClimateSpinUpIsBitIdenticalToDirectStepLoop)
{
    const WeatherTerrain terrain = MakeTerrain();
    const WeatherParameters params = WT::MakeTestParams();
    Dia::ParallelExecutor::SerialExecutor serial;

    WeatherRunner runner(WT::TestRegistry());
    ASSERT_TRUE(runner.Start(terrain, params, nullptr, 104, serial));
    ASSERT_TRUE(runner.IsReady());

    WeatherSimulation direct;
    ASSERT_TRUE(direct.Initialise(terrain, params, WT::TestRegistry()));
    DirectLoop(direct, params, 104, 0, nullptr, 0);

    EXPECT_TRUE(WT::SameFields(runner.Sim().Fields(), direct.Fields()));
    EXPECT_EQ(runner.Sim().GetCommittedWeek(), 104u);
    EXPECT_EQ(direct.GetCommittedWeek(), 104u);
}

TEST(WeatherRunnerBasics, ExternalSimRunnerMatchesOwnedSimRunner)
{
    const WeatherTerrain terrain = MakeTerrain();
    const WeatherParameters params = WT::MakeTestParams();
    Dia::ParallelExecutor::SerialExecutor serial;

    WeatherRunner owned(WT::TestRegistry());
    ASSERT_TRUE(owned.Start(terrain, params, nullptr, 52, serial));

    WeatherSimulation external;
    WeatherRunner onExternal(WT::TestRegistry(), external);
    ASSERT_TRUE(onExternal.Start(terrain, params, nullptr, 52, serial));

    EXPECT_EQ(&onExternal.Sim(), &external);
    EXPECT_EQ(external.GetCommittedWeek(), 52u);
    EXPECT_TRUE(WT::SameFields(external.Fields(), owned.Sim().Fields()));
}

TEST(WeatherRunnerBasics, ClimateSpinUpIsBitIdenticalToDirectLoopWithFrozenDay)
{
    const WeatherTerrain terrain = MakeTerrain();
    const WeatherParameters params = WT::MakeTestParams();
    Dia::ParallelExecutor::SerialExecutor serial;
    ClimateCycles cycles;
    ASSERT_TRUE(cycles.Initialise(StartedCycles(ClimateStartMode::Seeded, 7), terrain, ClimateStartSpec(), 1));

    WeatherRunner runner(WT::TestRegistry());
    ASSERT_TRUE(runner.Start(terrain, params, nullptr, 52, serial, 0, &cycles, 365));

    WeatherSimulation direct;
    ASSERT_TRUE(direct.Initialise(terrain, params, WT::TestRegistry()));
    DirectLoop(direct, params, 52, 0, &cycles, 365);
    EXPECT_TRUE(WT::SameFields(runner.Sim().Fields(), direct.Fields()));

    // The climate is not a no-op: an otherwise identical run without cycles differs.
    WeatherSimulation plain;
    ASSERT_TRUE(plain.Initialise(terrain, params, WT::TestRegistry()));
    DirectLoop(plain, params, 52, 0, nullptr, 0);
    EXPECT_FALSE(WT::SameFields(runner.Sim().Fields(), plain.Fields()));
}

TEST(WeatherRunnerBasics, StartWeekOffsetShiftsSeasonAndWeekOfYear)
{
    const WeatherTerrain terrain = MakeTerrain();
    const WeatherParameters params = WT::MakeTestParams();
    Dia::ParallelExecutor::SerialExecutor serial;

    WeatherRunner shifted(WT::TestRegistry());
    ASSERT_TRUE(shifted.Start(terrain, params, nullptr, 30, serial, 26));
    WeatherSimulation direct;
    ASSERT_TRUE(direct.Initialise(terrain, params, WT::TestRegistry()));
    DirectLoop(direct, params, 30, 26, nullptr, 0);
    EXPECT_TRUE(WT::SameFields(shifted.Sim().Fields(), direct.Fields()));

    WeatherRunner unshifted(WT::TestRegistry());
    ASSERT_TRUE(unshifted.Start(terrain, params, nullptr, 30, serial, 0));
    EXPECT_FALSE(WT::SameFields(shifted.Sim().Fields(), unshifted.Sim().Fields()));

    // The offset also drives the live calendar: the first live week is calendar week 26 + 30.
    const HydrologyInputs hydro;
    const InfluenceSnapshot influences;
    ASSERT_TRUE(shifted.StepWeek(0, params, hydro, influences, serial));
    DirectLoop(direct, params, 1, 56, nullptr, 0);
    EXPECT_TRUE(WT::SameFields(shifted.Sim().Fields(), direct.Fields()));
}

TEST(WeatherRunnerBasics, CancelBetweenWeeksReturnsFalseAndLeavesRunnerUnusable)
{
    const WeatherTerrain terrain = MakeTerrain();
    const WeatherParameters params = WT::MakeTestParams();
    Dia::ParallelExecutor::SerialExecutor serial;
    WeatherRunner runner(WT::TestRegistry());
    Observer obs;
    obs.runner = &runner;
    obs.cancelAt = 3;
    EXPECT_FALSE(runner.Start(terrain, params, nullptr, 52, serial, 0, nullptr, 0, &Observer::Call, &obs));
    EXPECT_FALSE(runner.IsReady());
    EXPECT_EQ(runner.Sim().GetCommittedWeek(), 3u);   // stopped between weeks: no further week ran
    EXPECT_EQ(obs.weeks.size(), 4u);                  // 0, 1, 2, 3
    EXPECT_EQ(runner.StartColdnessArray(), nullptr);
    EXPECT_EQ(runner.StartSnowSurvivesSummerArray(), nullptr);
    const HydrologyInputs hydro;
    const InfluenceSnapshot influences;
    EXPECT_FALSE(runner.StepWeek(0, params, hydro, influences, serial));

    // Cancelled before the first week.
    obs = Observer();
    obs.runner = &runner;
    obs.cancelAt = 0;
    EXPECT_FALSE(runner.Start(terrain, params, nullptr, 52, serial, 0, nullptr, 0, &Observer::Call, &obs));
    EXPECT_EQ(runner.Sim().GetCommittedWeek(), 0u);

    // A later Start recovers.
    EXPECT_TRUE(runner.Start(terrain, params, nullptr, 4, serial));
    EXPECT_TRUE(runner.IsReady());
}

TEST(WeatherRunnerBasics, InvalidInputReturnsFalse)
{
    const WeatherParameters params = WT::MakeTestParams();
    Dia::ParallelExecutor::SerialExecutor serial;
    WeatherRunner runner(WT::TestRegistry());

    WeatherTerrain inconsistent = MakeTerrain();
    inconsistent.elevation.RemoveAll();
    EXPECT_FALSE(runner.Start(inconsistent, params, nullptr, 4, serial));
    EXPECT_FALSE(runner.IsReady());

    EXPECT_FALSE(runner.Start(WeatherTerrain(), params, nullptr, 4, serial));

    WT::HexTerrainOptions dry;
    dry.waterColumns = 0;   // EC-01: no water source
    EXPECT_FALSE(runner.Start(WT::MakeHexTerrain(4, 4, dry), params, nullptr, 4, serial));

    SeasonalBaselineInput shortBaseline;
    shortBaseline.temperature.Reserve(3);
    for (int i = 0; i < 3; ++i) shortBaseline.temperature.Add(0.5f);
    EXPECT_FALSE(runner.Start(MakeTerrain(), params, &shortBaseline, 4, serial));
    EXPECT_FALSE(runner.IsReady());

    const HydrologyInputs hydro;
    const InfluenceSnapshot influences;
    EXPECT_FALSE(runner.StepWeek(0, params, hydro, influences, serial));
}

// ---- AC 28, 29, 31, 31a, 31b ---------------------------------------------------------------------------------------

// AC 28: the offsets latched in each of the 52 spin-up weeks are bit-identical to each other and to Evaluate(freezeDay).
TEST(WeatherRunnerClimate, Ac28SpinUpOffsetsAreIdenticalForAll52WeeksAndEqualEvaluateFreezeDay)
{
    const WeatherTerrain terrain = MakeTerrain();
    const WeatherParameters params = WT::MakeTestParams();
    Dia::ParallelExecutor::SerialExecutor serial;
    ClimateCycles cycles;
    ASSERT_TRUE(cycles.Initialise(StartedCycles(ClimateStartMode::Fraction, 1), terrain, ClimateStartSpec(), 1));
    const uint64_t freezeDay = 100;
    const ClimateOffsets expected = EvaluateAt(cycles, freezeDay);
    ASSERT_TRUE(expected.active);

    WeatherRunner runner(WT::TestRegistry());
    Observer obs;
    obs.runner = &runner;
    ASSERT_TRUE(runner.Start(terrain, params, nullptr, 52, serial, 0, &cycles, freezeDay, &Observer::Call, &obs));
    ASSERT_EQ(obs.tempOffsets.size(), 53u);   // before week 1, then after each of the 52 weeks
    for (uint32_t w = 1; w <= 52; ++w)
        EXPECT_TRUE(SameOffsets(obs.tempOffsets[w], expected.tempOffset)) << "week " << w;
    EXPECT_TRUE(SameOffsets(runner.Sim().Captured().climate.evapMultiplier, expected.evapMultiplier));
    EXPECT_TRUE(SameOffsets(runner.Sim().Captured().climate.windShift, expected.windShift));

    // Not vacuous: the offsets are non-zero and another day's differ.
    bool anyNonZero = false;
    for (uint32_t c = 0; c < expected.tempOffset.Size(); ++c) anyNonZero = anyNonZero || expected.tempOffset[c] != 0.0f;
    EXPECT_TRUE(anyNonZero);
    EXPECT_FALSE(SameOffsets(EvaluateAt(cycles, freezeDay + 364).tempOffset, expected.tempOffset));
}

// AC 29: the offsets of the last spin-up week equal those of the first live week (evaluated at the freeze day), for warm,
// fraction and seeded starts. Compared: Captured().climate.tempOffset / evapMultiplier / windShift after the last
// spin-up week against the same arrays after StepWeek(freezeDay).
TEST(WeatherRunnerClimate, Ac29LastSpinUpWeekOffsetsEqualFirstLiveWeekForWarmFractionAndSeeded)
{
    const WeatherTerrain terrain = MakeTerrain();
    const WeatherParameters params = WT::MakeTestParams();
    Dia::ParallelExecutor::SerialExecutor serial;
    const HydrologyInputs hydro;
    const InfluenceSnapshot influences;

    const ClimateStartMode modes[] = { ClimateStartMode::Warm, ClimateStartMode::Fraction, ClimateStartMode::Seeded };
    const uint64_t freezeDays[] = { 0, 700 };
    for (ClimateStartMode mode : modes)
    {
        for (uint64_t freezeDay : freezeDays)
        {
            ClimateCycles cycles;
            ASSERT_TRUE(cycles.Initialise(StartedCycles(mode, 99), terrain, ClimateStartSpec(), 99));
            WeatherRunner runner(WT::TestRegistry());
            ASSERT_TRUE(runner.Start(terrain, params, nullptr, 52, serial, 0, &cycles, freezeDay));

            const ClimateOffsets& last = runner.Sim().Captured().climate;
            Dia::Core::Containers::DynamicArray<float> lastTemp, lastEvap, lastWind;
            lastTemp.Reserve(last.tempOffset.Size());
            lastEvap.Reserve(last.tempOffset.Size());
            lastWind.Reserve(last.tempOffset.Size());
            for (uint32_t c = 0; c < last.tempOffset.Size(); ++c)
            {
                lastTemp.Add(last.tempOffset[c]);
                lastEvap.Add(last.evapMultiplier[c]);
                lastWind.Add(last.windShift[c]);
            }
            ASSERT_TRUE(runner.StepWeek(freezeDay, params, hydro, influences, serial));
            const ClimateOffsets& live = runner.Sim().Captured().climate;
            EXPECT_TRUE(SameOffsets(live.tempOffset, lastTemp)) << int(mode) << " day " << freezeDay;
            EXPECT_TRUE(SameOffsets(live.evapMultiplier, lastEvap)) << int(mode) << " day " << freezeDay;
            EXPECT_TRUE(SameOffsets(live.windShift, lastWind)) << int(mode) << " day " << freezeDay;
            EXPECT_TRUE(SameOffsets(live.tempOffset, EvaluateAt(cycles, freezeDay).tempOffset));
        }
    }
}

// AC 31: spin-up length is exactly spinupWeeks with cycles on or off; 0 weeks runs no step.
TEST(WeatherRunnerClimate, Ac31SpinUpLengthStaysSpinupWeeksWithCyclesOnOrOff)
{
    const WeatherTerrain terrain = MakeTerrain();
    const WeatherParameters params = WT::MakeTestParams();
    Dia::ParallelExecutor::SerialExecutor serial;
    ClimateCycles cycles;
    ASSERT_TRUE(cycles.Initialise(DefaultCycles(), terrain, ClimateStartSpec(), 1));

    const uint32_t lengths[] = { 0, 1, 7, 52 };
    for (uint32_t weeks : lengths)
    {
        WeatherRunner off(WT::TestRegistry()), on(WT::TestRegistry());
        ASSERT_TRUE(off.Start(terrain, params, nullptr, weeks, serial));
        ASSERT_TRUE(on.Start(terrain, params, nullptr, weeks, serial, 0, &cycles, 0));
        EXPECT_EQ(off.Sim().GetCommittedWeek(), weeks);
        EXPECT_EQ(on.Sim().GetCommittedWeek(), weeks);
    }

    // 0 weeks: the state is exactly the seeded one (no step ran) and the latest Capture never happened.
    WeatherRunner zero(WT::TestRegistry());
    ASSERT_TRUE(zero.Start(terrain, params, nullptr, 0, serial, 0, &cycles, 0));
    WeatherSimulation seeded;
    ASSERT_TRUE(seeded.Initialise(terrain, params, WT::TestRegistry()));
    EXPECT_TRUE(WT::SameFields(zero.Sim().Fields(), seeded.Fields()));
    EXPECT_FALSE(zero.Sim().Captured().climate.active);

    // The progress hook sees exactly spinupWeeks + 1 calls (0..N).
    WeatherRunner counted(WT::TestRegistry());
    Observer obs;
    obs.runner = &counted;
    ASSERT_TRUE(counted.Start(terrain, params, nullptr, 52, serial, 0, &cycles, 0, &Observer::Call, &obs));
    ASSERT_EQ(obs.weeks.size(), 53u);
    EXPECT_EQ(obs.weeks.front(), 0u);
    EXPECT_EQ(obs.weeks.back(), 52u);
}

// AC 31a: StartColdness and StartSnowSurvivesSummer are the runner's only start values for A5; coldness equals
// ClimateCycles::Coldness(cell, freezeDay), is 0 without cycles, and the array accessors match the per-cell ones.
TEST(WeatherRunnerClimate, Ac31aStartColdnessEqualsCyclesColdnessAtFreezeDay)
{
    const WeatherTerrain terrain = MakeTerrain();
    const WeatherParameters params = WT::MakeTestParams();
    Dia::ParallelExecutor::SerialExecutor serial;
    ClimateCycles cycles;
    ASSERT_TRUE(cycles.Initialise(StartedCycles(ClimateStartMode::Fraction, 1), terrain, ClimateStartSpec(), 1));
    const uint64_t freezeDay = 500;

    WeatherRunner runner(WT::TestRegistry());
    ASSERT_TRUE(runner.Start(terrain, params, nullptr, 13, serial, 0, &cycles, freezeDay));
    const uint32_t n = terrain.width * terrain.height;
    ASSERT_EQ(runner.GetStartCellCount(), n);
    ASSERT_NE(runner.StartColdnessArray(), nullptr);
    ASSERT_NE(runner.StartSnowSurvivesSummerArray(), nullptr);
    bool anyNonZero = false;
    for (uint32_t c = 0; c < n; ++c)
    {
        const float expected = cycles.Coldness(c, freezeDay);
        EXPECT_EQ(runner.StartColdness(c), expected) << "cell " << c;
        EXPECT_EQ(runner.StartColdnessArray()[c], expected);
        EXPECT_EQ(runner.StartSnowSurvivesSummerArray()[c], runner.StartSnowSurvivesSummer(c));
        EXPECT_GE(runner.StartColdness(c), 0.0f);
        EXPECT_LE(runner.StartColdness(c), 1.0f);
        anyNonZero = anyNonZero || expected != 0.0f;
    }
    EXPECT_TRUE(anyNonZero);
    EXPECT_EQ(runner.StartColdness(n), 0.0f);            // out of range
    EXPECT_EQ(runner.StartSnowSurvivesSummer(n), 0u);

    WeatherRunner none(WT::TestRegistry());
    ASSERT_TRUE(none.Start(terrain, params, nullptr, 13, serial));
    for (uint32_t c = 0; c < n; ++c) EXPECT_EQ(none.StartColdness(c), 0.0f);

    // Warm default start, freeze day 0: coldness 0 (spec AC 30).
    ClimateCycles warm;
    ASSERT_TRUE(warm.Initialise(DefaultCycles(), terrain, ClimateStartSpec(), 1));
    WeatherRunner warmRunner(WT::TestRegistry());
    ASSERT_TRUE(warmRunner.Start(terrain, params, nullptr, 13, serial, 0, &warm, 0));
    for (uint32_t c = 0; c < n; ++c) EXPECT_EQ(warmRunner.StartColdness(c), 0.0f);
}

// AC 31b: the mask is 0 on a warm temperate start, 1 on a cold high cell below snow.melt_threshold with the ice age
// pinned, 0 just above the threshold, and unchanged across spin-up.
TEST(WeatherRunnerClimate, Ac31bSnowSurvivesSummerMask)
{
    WeatherParameters params = WT::MakeTestParams();
    Dia::ParallelExecutor::SerialExecutor serial;

    // Warm temperate start on the default cycles and default melt threshold: 0 everywhere.
    {
        const WeatherTerrain terrain = MakeTerrain();
        ClimateCycles warm;
        ASSERT_TRUE(warm.Initialise(DefaultCycles(), terrain, ClimateStartSpec(), 1));
        WeatherRunner runner(WT::TestRegistry());
        ASSERT_TRUE(runner.Start(terrain, params, nullptr, 4, serial, 0, &warm, 0));
        for (uint32_t c = 0; c < runner.GetStartCellCount(); ++c) EXPECT_EQ(runner.StartSnowSurvivesSummer(c), 0u) << c;
    }

    // Ice age pinned at its coldest: one sine cycle, period 100, amplitude 0.3, pinned at half a period (wave -1).
    WT::HexTerrainOptions o;
    o.waterColumns = 1;
    WeatherTerrain terrain = WT::MakeHexTerrain(4, 2, o);
    const uint32_t kHigh = 5, kLow = 6;
    terrain.elevation[kHigh] = 1.0f;   // the cold high cell; every other land cell is at 0.3
    ClimateCycleSet set;
    set.cycles.Add(WT::MakeSineCycle("ice", 100, 0.3f));
    ClimateCycles ice;
    ASSERT_TRUE(ice.Initialise(set, terrain, ClimateStartSpec(), 1));
    ASSERT_TRUE(ice.Pin(StringCRC("ice"), 50));

    // Summer baseline of biome 2 plus the pinned offset -0.3, pass-1 formula.
    const float baseline = params.baselineSummer[2] - 0.3f;
    const float tHigh = SeasonalTargetTemperature(baseline, terrain.latitude[kHigh], params.latitudeCoolingFactor,
                                                  terrain.elevation[kHigh], params.lapseRate);
    const float tLow = SeasonalTargetTemperature(baseline, terrain.latitude[kLow], params.latitudeCoolingFactor,
                                                 terrain.elevation[kLow], params.lapseRate);
    ASSERT_LT(tHigh, tLow);
    params.meltThreshold = std::nextafter(tLow, 0.0f);   // the low cell sits just above the threshold

    WeatherRunner runner(WT::TestRegistry());
    ASSERT_TRUE(runner.Start(terrain, params, nullptr, 0, serial, 0, &ice, 0));
    EXPECT_EQ(runner.StartSnowSurvivesSummer(kHigh), 1u);
    EXPECT_EQ(runner.StartSnowSurvivesSummer(kLow), 0u);
    EXPECT_EQ(runner.StartSnowSurvivesSummer(kHigh - 1), 0u);

    // The same cells without the ice age: the cold cell is above the threshold, so the pin is what makes it 1.
    WeatherRunner noClimate(WT::TestRegistry());
    ASSERT_TRUE(noClimate.Start(terrain, params, nullptr, 0, serial));
    EXPECT_EQ(noClimate.StartSnowSurvivesSummer(kHigh), 0u);

    // Unchanged across the 52 spin-up weeks: every progress call reads the same mask, and it equals the 0-week one.
    struct Watch
    {
        WeatherRunner* runner;
        std::vector<uint8_t> before;
        bool changed = false;
        static bool Call(void* ctx, uint32_t)
        {
            Watch* w = static_cast<Watch*>(ctx);
            for (uint32_t c = 0; c < w->before.size(); ++c)
                if (w->runner->StartSnowSurvivesSummer(c) != w->before[c]) w->changed = true;
            return true;
        }
    };
    Watch watch;
    watch.runner = &runner;
    for (uint32_t c = 0; c < runner.GetStartCellCount(); ++c) watch.before.push_back(runner.StartSnowSurvivesSummer(c));
    ASSERT_TRUE(runner.Start(terrain, params, nullptr, 52, serial, 0, &ice, 0, &Watch::Call, &watch));
    EXPECT_FALSE(watch.changed);
    for (uint32_t c = 0; c < watch.before.size(); ++c) EXPECT_EQ(runner.StartSnowSurvivesSummer(c), watch.before[c]);
    EXPECT_EQ(runner.StartSnowSurvivesSummer(kHigh), 1u);
}
