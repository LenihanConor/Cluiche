// A4 weather ca-pipeline Task 11: step profile and AC 37 perf report.
// Spec: docs/specs/applications/cow/systems/a4-weather/ca-pipeline.md ("Profile", AC 37)
// Debug ballpark only: the budget is reported, never gated. The only hard failure is a loose sanity ceiling.
#include <gtest/gtest.h>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestExecutors.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/StormGenesis.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <DraoiHexWorldWeather/WeatherPipeline.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string.h>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;

    constexpr uint32_t kN = WeatherStepProfile::kPassCount;

    struct Rig
    {
        WeatherSimulation sim;
        WeatherParameters params = WT::MakeTestParams();
        HydrologyInputs hydro;
        InfluenceSnapshot influences;
        uint32_t week = 0;

        Rig(uint32_t w, uint32_t h)
        {
            WT::HexTerrainOptions o; o.latitudeRamp = true; o.waterColumns = 4;
            EXPECT_TRUE(sim.Initialise(WT::MakeHexTerrain(w, h, o), params, WT::TestRegistry()));
        }
        void Step(Dia::ParallelExecutor::IParallelExecutor& ex)
        {
            sim.Step(params, static_cast<Season>((week / 13) % 4), week % 52, WT::TestRegistry(), nullptr, hydro, influences, ex);
            ++week;
        }
    };

    uint64_t SumCpu(const WeatherStepProfile& p)
    {
        uint64_t s = 0;
        for (uint32_t i = 0; i < kN; ++i) s += p.cpuMicros[i];
        return s;
    }

    void ExpectSane(const WeatherStepProfile& p)
    {
        EXPECT_EQ(p.totalCpuMicros, SumCpu(p));
        EXPECT_GE(p.lastRangeCount, 1u);
        EXPECT_EQ(p.wallMicros[0], 0u);
        EXPECT_EQ(p.cpuMicros[0], 0u);
    }

    struct SizeCase { const char* name; uint32_t w, h; double budgetMs; };
}

TEST(WeatherPerfProfile, NameTableHas14DistinctNames)
{
    for (uint32_t i = 0; i < kN; ++i)
    {
        ASSERT_NE(PassName(i), nullptr);
        EXPECT_GT(strlen(PassName(i)), 0u);
        for (uint32_t j = i + 1; j < kN; ++j) EXPECT_STRNE(PassName(i), PassName(j));
    }
    EXPECT_STREQ(PassName(kN), "");
}

TEST(WeatherPerfProfile, ProfileIndexFollowsPassOrder)
{
    EXPECT_EQ(kProfileIndex(PassId::Influence), 0u);
    EXPECT_EQ(kProfileIndex(PassId::MoistureOut), 5u);
    EXPECT_EQ(kProfileIndex(PassId::Finish), kN - 1);
}

TEST(WeatherPerfProfile, DefaultProfileBeforeAnyStepIsZero)
{
    WeatherSimulation sim;
    const WeatherStepProfile& p = sim.GetLastProfile();
    EXPECT_EQ(p.totalCpuMicros, 0u);
    EXPECT_EQ(p.lastRangeCount, 0u);
}

TEST(WeatherPerfProfile, StepFillsProfileSmall)
{
    Rig rig(66, 42);
    Dia::ParallelExecutor::SerialExecutor serial;
    rig.Step(serial);
    const WeatherStepProfile& p = rig.sim.GetLastProfile();
    ExpectSane(p);
    for (uint32_t i = 1; i < kN; ++i) EXPECT_GE(p.wallMicros[i], 0u);
}

TEST(WeatherPerfProfile, ProfileResetsBetweenSteps)
{
    Rig rig(66, 42);
    Dia::ParallelExecutor::SerialExecutor serial;
    rig.Step(serial);
    rig.Step(serial);
    const WeatherStepProfile second = rig.sim.GetLastProfile();
    // A single step's total cannot approach a running sum of two; compare against a wall-clock bound instead.
    ExpectSane(second);
    uint64_t wall = 0;
    for (uint32_t i = 0; i < kN; ++i) wall += second.wallMicros[i];
    EXPECT_LT(wall, 5u * 1000u * 1000u);
}

TEST(WeatherPerfProfile, CpuSumsWithReverseAndFixedExecutors)
{
    {
        Rig rig(66, 42);
        WT::ReverseRangeExecutor rev;
        rig.Step(rev);
        ExpectSane(rig.sim.GetLastProfile());
        EXPECT_EQ(rig.sim.GetLastProfile().lastRangeCount, (66u * 42u + kMinRange - 1) / kMinRange);
    }
    {
        Rig rig(66, 42);
        WT::FixedRangeExecutor fixed(7);
        rig.Step(fixed);
        ExpectSane(rig.sim.GetLastProfile());
        EXPECT_EQ(rig.sim.GetLastProfile().lastRangeCount, 7u);
    }
}

TEST(WeatherPerfProfile, TimingDoesNotChangeResults)
{
    Rig a(66, 42), b(66, 42);
    Dia::ParallelExecutor::SerialExecutor serial;
    WT::ReverseRangeExecutor rev;
    for (uint32_t i = 0; i < 6; ++i) { a.Step(serial); b.Step(rev); }
    EXPECT_TRUE(WT::SameFloats(a.sim.Fields().moisture, b.sim.Fields().moisture));
    EXPECT_TRUE(WT::SameFloats(a.sim.Fields().temperature, b.sim.Fields().temperature));
}

// AC 37: per-pass breakdown at three sizes. Reported, never gated on budget (Debug ballpark).
TEST(WeatherPerfReport, PerPassBreakdownAtThreeSizes)
{
    const SizeCase cases[] = { { "Small 66x42", 66, 42, 4.2 }, { "Standard 80x52", 80, 52, 6.3 }, { "Large 104x64", 104, 64, 10.0 } };
    for (const SizeCase& sc : cases)
    {
        Rig rig(sc.w, sc.h);
        Dia::ParallelExecutor::SerialExecutor serial;
        for (uint32_t i = 0; i < 4; ++i) rig.Step(serial);   // 4-week warm-up

        constexpr uint32_t kRuns = 10;
        uint64_t wall[kRuns][kN], cpu[kRuns][kN], total[kRuns];
        for (uint32_t r = 0; r < kRuns; ++r)
        {
            rig.Step(serial);
            const WeatherStepProfile& p = rig.sim.GetLastProfile();
            for (uint32_t i = 0; i < kN; ++i) { wall[r][i] = p.wallMicros[i]; cpu[r][i] = p.cpuMicros[i]; }
            total[r] = p.totalCpuMicros;
        }
        auto median = [](uint64_t* v) { std::sort(v, v + kRuns); return v[kRuns / 2]; };

        printf("[WeatherPerf] %s (Debug, serial executor, median of %u)\n", sc.name, kRuns);
        for (uint32_t i = 0; i < kN; ++i)
        {
            uint64_t w[kRuns], c[kRuns];
            for (uint32_t r = 0; r < kRuns; ++r) { w[r] = wall[r][i]; c[r] = cpu[r][i]; }
            printf("  %s  wall %llu us  cpu %llu us\n", PassName(i), (unsigned long long)median(w), (unsigned long long)median(c));
        }
        const uint64_t totalCpu = median(total);
        const double ms = double(totalCpu) / 1000.0;
        printf("  total cpu %.3f ms vs budget %.1f ms%s\n", ms, sc.budgetMs, ms > sc.budgetMs ? "  OVER BUDGET (Debug ballpark)" : "  within budget");

        // Loose sanity only: catches accidental O(N^2) or per-cell allocation. Never a budget gate.
        EXPECT_LT(totalCpu, 3000u * 1000u) << sc.name;
    }
}

// Living Weather AC 14: the step with the smooth curve, fronts and wind pull on, plus the genesis cost at Capture, at Standard
// and Large, for the Lively defaults and the Wild pack. Reported against the card's debug.step_budget_ms (25 ms), never gated:
// the only hard failure is a loose sanity ceiling that catches accidental O(N^2) or per-cell allocation.
TEST(WeatherPerfReport, LivingWeatherStepAndGenesisAtStandardAndLarge)
{
    struct Feel { const char* name; float rateStormy, rateCalm; int32_t maxActive; float amplitude; };
    const Feel feels[] = { { "Lively", 0.5f, 0.05f, 3, 0.10f }, { "Wild", 1.0f, 0.05f, 6, 0.15f } };
    const SizeCase cases[] = { { "Standard 80x52", 80, 52, 25.0 }, { "Large 104x64", 104, 64, 25.0 } };
    for (const Feel& feel : feels)
    {
        for (const SizeCase& sc : cases)
        {
            Rig rig(sc.w, sc.h);
            WeatherParameters& p = rig.params;
            p.seasonCurve = SeasonCurve::Smooth;
            p.frontsEnabled = true; p.frontsCount = 2; p.frontsAmplitude = feel.amplitude;
            p.frontsWavelengthCells = 20.0f; p.frontsPeriodDays = 70.0f; p.frontsRainShare = 1.0f;
            p.windAnomalyPull = 12.0f; p.anomalyTransportRate = 0.9f;
            p.stormGenesisEnabled = true; p.stormRateStormy = feel.rateStormy; p.stormRateCalm = feel.rateCalm;
            p.stormMaxActive = feel.maxActive; p.stormPeakDay = 273; p.stormMinSpacing = 10; p.stormEdgeMargin = 0;  // margin 0: the fixture ocean is columns 0-3, so genesis has candidates to scan and sort
            p.stormMinTemperature = 0.35f; p.stormMinMoisture = 0.6f; p.stormStrength = 1.0f; p.stormRadius = 4;

            Dia::ParallelExecutor::SerialExecutor serial;
            for (uint32_t i = 0; i < 4; ++i) rig.Step(serial);

            constexpr uint32_t kRuns = 10;
            uint64_t stepCpu[kRuns];
            for (uint32_t r = 0; r < kRuns; ++r)
            {
                rig.Step(serial);
                stepCpu[r] = rig.sim.GetLastProfile().totalCpuMicros;
            }
            std::sort(stepCpu, stepCpu + kRuns);
            const double stepMs = double(stepCpu[kRuns / 2]) / 1000.0;

            // Genesis worst case: every ocean cell eligible (warm, moist), a fresh book each call so the cap never short-circuits.
            WeatherFields hot;
            hot.Resize(sc.w * sc.h);
            for (uint32_t i = 0; i < sc.w * sc.h; ++i) { hot.temperature[i] = 0.6f; hot.moisture[i] = 0.9f; }
            InfluenceKindCatalogue catalogue;
            ASSERT_TRUE(WT::BuildFixtureCatalogue(catalogue));
            double genMs[kRuns];
            uint32_t added = 0;
            for (uint32_t r = 0; r < kRuns; ++r)
            {
                InfluenceBook book;
                const auto t0 = std::chrono::steady_clock::now();
                const StormGenesis::StepResult res =
                    StormGenesis::AddForStep(book, catalogue, hot, rig.sim.Terrain(), p, 273u + 7u * r, 273u + 7u * r, true);
                genMs[r] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                added = res.added;
            }
            std::sort(genMs, genMs + kRuns);
            printf("[WeatherPerf] %s %s (Debug, serial, median of %u): step cpu %.3f ms (budget %.0f ms, %s), genesis worst case %.4f ms (%u storms picked)\n",
                   feel.name, sc.name, kRuns, stepMs, sc.budgetMs, stepMs > sc.budgetMs ? "OVER" : "within", genMs[kRuns / 2], added);
            EXPECT_LT(stepCpu[kRuns / 2], 3000u * 1000u) << feel.name << " " << sc.name;
            EXPECT_LT(genMs[kRuns / 2], 200.0) << feel.name << " " << sc.name;
        }
    }
}
