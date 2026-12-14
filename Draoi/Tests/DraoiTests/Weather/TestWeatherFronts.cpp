// A4 Living Weather row 7: travelling pressure fronts (pass 2 term, pass 3 wind pull, pass 8 rain share).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/living-weather.md (section 4, AC 9, AC 10)
#include <gtest/gtest.h>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorldWeather/FrontTerm.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestExecutors.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/WeatherPipeline.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

#include <math.h>
#include <cstdio>
#include <vector>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;

    constexpr float    kPiF = 3.14159265358979323846f;
    constexpr float    kColumnSpacing = 0.8660254037844386f;
    constexpr float    kWestwardAngle = kPiF;   // the westerly band's prevailing wind
    constexpr uint32_t kWide = 48;
    constexpr uint32_t kTall = 12;

    // A wavelength of exactly 20 columns (the column pitch is 0.866 of a row) and a 40 day period: a front moves half a
    // column a day, 3.5 columns a week.
    WeatherParameters FrontParams(uint32_t count = 1, float amplitude = 0.4f)
    {
        WeatherParameters p = WT::MakeTestParams();
        p.lapseRate = 0.0f;
        p.frontsEnabled = true;
        p.frontsCount = static_cast<int32_t>(count);
        p.frontsAmplitude = amplitude;
        p.frontsWavelengthCells = 20.0f * kColumnSpacing;
        p.frontsPeriodDays = 40.0f;
        p.frontsRainShare = 1.0f;
        return p;
    }

    WeatherTerrain WesterlyTerrain(uint32_t w, uint32_t h, uint64_t seed)
    {
        WT::HexTerrainOptions o;
        o.latitude = 0.45f;   // inside the westerly band: the prevailing wind blows west
        WeatherTerrain t = WT::MakeHexTerrain(w, h, o);
        t.worldSeed = seed;
        return t;
    }

    struct WeekRun
    {
        WeatherParameters params;
        WeatherSimulation sim;
        HydrologyInputs   hydro;
        InfluenceSnapshot influences;
        Dia::ParallelExecutor::SerialExecutor serial;

        WeekRun(const WeatherParameters& p, uint64_t seed = 7, uint32_t w = kWide, uint32_t h = kTall) : params(p)
        {
            EXPECT_TRUE(sim.Initialise(WesterlyTerrain(w, h, seed), params, WT::TestRegistry()));
        }

        void StepWeek(uint32_t week, Dia::ParallelExecutor::IParallelExecutor& executor)
        {
            sim.Step(params, Season::Spring, week % 52u, WT::TestRegistry(), nullptr, hydro, influences, executor);
        }
        void StepWeek(uint32_t week) { StepWeek(week, serial); }
    };

    // Pass 8 only, over a hand-set front scratch, so the rain share can be compared against the same field without it.
    struct RainRig
    {
        WeatherParameters params;
        WeatherSimulation sim;
        HydrologyInputs   hydro;
        InfluenceSnapshot influences;
        Dia::ParallelExecutor::SerialExecutor serial;
        PassContext       ctx;
        static constexpr uint32_t kW = 16;
        static constexpr uint32_t kH = 8;
        static constexpr uint32_t kTrough = 4 * kW + 8;

        RainRig(bool enabled, float share)
        {
            params = FrontParams(1, 0.4f);
            params.frontsEnabled = enabled;
            params.frontsRainShare = share;
            EXPECT_TRUE(sim.Initialise(WesterlyTerrain(kW, kH, 3), params, WT::TestRegistry()));
            sim.Capture(params, Season::Spring, 0, WT::TestRegistry(), nullptr, hydro, influences);
            ctx.terrain = &sim.Terrain();
            ctx.tables = const_cast<GridTables*>(&sim.Tables());
            ctx.inputs = &sim.Captured();
            ctx.fields = const_cast<WeatherFields*>(&sim.GetWorkingFields());
            ctx.handoff = const_cast<WeatherHandoff*>(&sim.GetHandoff());
            ctx.totals = const_cast<WeatherGridTotals*>(&sim.GetWorkingTotals());
            ctx.profile = const_cast<WeatherStepProfile*>(&sim.GetLastProfile());
            WeatherFields& f = *ctx.fields;
            for (uint32_t c = 0; c < kW * kH; ++c)
            {
                f.moisture[c] = 0.5f;       // below the rain threshold: the natural gate is closed everywhere
                f.temperature[c] = 0.35f;   // rain, not snow
                f.pressureAnomaly[c] = 0.0f;
                f.precipitation[c] = 0.0f;
                ctx.tables->front[c] = (c == kTrough) ? -0.4f : 0.1f;
            }
        }
    };
}

TEST(WeatherFronts, WavesAreOffWhenDisabledOrDegenerate)
{
    WeatherParameters p = FrontParams(2);
    EXPECT_EQ(MakeFrontWaves(p, 1).count, 2u);
    p.frontsEnabled = false;
    EXPECT_EQ(MakeFrontWaves(p, 1).count, 0u);
    p = FrontParams(2);
    p.frontsAmplitude = 0.0f;
    EXPECT_EQ(MakeFrontWaves(p, 1).count, 0u);
    p = FrontParams(2);
    p.frontsCount = 0;
    EXPECT_EQ(MakeFrontWaves(p, 1).count, 0u);
    p = FrontParams(9);
    EXPECT_EQ(MakeFrontWaves(p, 1).count, kMaxFronts);
}

TEST(WeatherFronts, PhasesComeFromTheSeedOnly)
{
    const WeatherParameters p = FrontParams(2);
    const FrontWaves a = MakeFrontWaves(p, 11);
    const FrontWaves b = MakeFrontWaves(p, 11);
    const FrontWaves c = MakeFrontWaves(p, 12);
    EXPECT_EQ(a.phase[0], b.phase[0]);
    EXPECT_EQ(a.phase[1], b.phase[1]);
    EXPECT_NE(a.phase[0], c.phase[0]);
    EXPECT_NE(a.phase[0], a.phase[1]);
}

TEST(WeatherFronts, ValueIsDeterministicAndWithinTheAmplitude)
{
    const FrontWaves w = MakeFrontWaves(FrontParams(2, 0.15f), 9);
    float lo = 1.0f, hi = -1.0f;
    for (uint32_t row = 0; row < kTall; ++row)
        for (uint32_t col = 0; col < kWide; ++col)
            for (uint64_t day = 0; day < 200; day += 13)
            {
                const float v = FrontValue(w, col, row, kWestwardAngle, day);
                EXPECT_EQ(v, FrontValue(w, col, row, kWestwardAngle, day));
                ASSERT_LE(fabsf(v), 0.15f + 1e-5f);
                if (v < lo) lo = v;
                if (v > hi) hi = v;
            }
    EXPECT_LT(lo, -0.05f) << "the front must actually swing through troughs and ridges";
    EXPECT_GT(hi, 0.05f);
}

TEST(WeatherFronts, AFrontTravelsDownwindAtWavelengthOverPeriod)
{
    // 20 columns per wavelength and 40 days per period: a feature at (x, d) is at (x - 5, d + 10), west with the wind.
    const FrontWaves w = MakeFrontWaves(FrontParams(1, 0.4f), 5);
    float swing = 0.0f;
    for (uint32_t row = 0; row < 4; ++row)
        for (uint32_t x = 10; x < 30; ++x)
        {
            EXPECT_NEAR(FrontValue(w, x, row, kWestwardAngle, 0), FrontValue(w, x - 5, row, kWestwardAngle, 10), 1e-4f);
            swing += fabsf(FrontValue(w, x, row, kWestwardAngle, 0) - FrontValue(w, x, row, kWestwardAngle, 10));
        }
    EXPECT_GT(swing, 1.0f) << "the pattern at a fixed cell must change over time, not stand still";
}

TEST(WeatherFronts, DisabledFrontsLeaveTheSimulationBitIdentical)
{
    WeatherParameters base = WT::MakeTestParams();
    base.lapseRate = 0.0f;   // FrontParams zeroes it: the three runs must differ only in the fronts block
    WeekRun plain(base);
    WeatherParameters off = FrontParams(2, 0.3f);
    off.frontsEnabled = false;
    WeekRun disabled(off);
    WeatherParameters flat = FrontParams(2, 0.0f);   // enabled but no amplitude: also off
    WeekRun noAmplitude(flat);
    for (uint32_t w = 0; w < 8; ++w) { plain.StepWeek(w); disabled.StepWeek(w); noAmplitude.StepWeek(w); }
    EXPECT_TRUE(WT::SameFields(plain.sim.Fields(), disabled.sim.Fields()));
    EXPECT_TRUE(WT::SameFields(plain.sim.Fields(), noAmplitude.sim.Fields()));
}

TEST(WeatherFronts, EnabledFrontsChangeThePressureField)
{
    WeatherParameters base = WT::MakeTestParams();
    base.lapseRate = 0.0f;
    WeekRun plain(base);
    WeekRun fronts(FrontParams(2, 0.15f));
    plain.StepWeek(0);
    fronts.StepWeek(0);
    EXPECT_FALSE(WT::SameFloats(plain.sim.Fields().pressure, fronts.sim.Fields().pressure));
}

TEST(WeatherFronts, SerialAndFixedRangeExecutorsAgree)
{
    WeatherParameters p = FrontParams(2, 0.15f);
    p.windAnomalyPull = 20.0f;
    p.frontsRainShare = 0.5f;
    WeekRun a(p);
    WeekRun b(p);
    WT::FixedRangeExecutor fixed(7);
    for (uint32_t w = 0; w < 4; ++w) { a.StepWeek(w); b.StepWeek(w, fixed); }
    EXPECT_TRUE(WT::SameFields(a.sim.Fields(), b.sim.Fields()));
}

TEST(WeatherFronts, TwoRunsOfTheSameWorldAreIdenticalAndSeedsDiffer)
{
    WeatherParameters p = FrontParams(2, 0.15f);
    p.windAnomalyPull = 20.0f;
    WeekRun a(p, 21);
    WeekRun b(p, 21);
    WeekRun other(p, 22);
    for (uint32_t w = 0; w < 6; ++w) { a.StepWeek(w); b.StepWeek(w); other.StepWeek(w); }
    EXPECT_TRUE(WT::SameFields(a.sim.Fields(), b.sim.Fields()));
    EXPECT_FALSE(WT::SameFloats(a.sim.Fields().pressure, other.sim.Fields().pressure));
}

// AC 9: the constant 0.600 land wind speed becomes a field that varies over cells and weeks.
TEST(WeatherFronts, FrontsMakeLandWindSpeedVaryOverCellsAndWeeks)
{
    auto spread = [](const WeatherParameters& p, float& changingShare)
    {
        WeekRun run(p);
        float lo = 1.0f, hi = 0.0f;
        const uint32_t cells = kWide * kTall;
        std::vector<float> previous(cells, 0.0f);
        uint32_t changeWeeks[kWide * kTall] = {};
        for (uint32_t week = 0; week < 52; ++week)
        {
            run.StepWeek(week);
            const WeatherFields& f = run.sim.Fields();
            for (uint32_t c = 0; c < cells; ++c)
            {
                if (c % kWide < 2) continue;   // the ocean strip and its neighbour
                const float s = f.windSpeed[c];
                if (s < lo) lo = s;
                if (s > hi) hi = s;
                if (week > 0 && fabsf(s - previous[c]) > 1e-4f) ++changeWeeks[c];
                previous[c] = s;
            }
        }
        uint32_t land = 0, moving = 0;
        for (uint32_t c = 0; c < cells; ++c)
        {
            if (c % kWide < 2) continue;
            ++land;
            if (changeWeeks[c] >= 40u) ++moving;
        }
        changingShare = static_cast<float>(moving) / static_cast<float>(land);
        return hi - lo;
    };

    WeatherParameters withFronts = FrontParams(2, 0.15f);
    withFronts.frontsWavelengthCells = 20.0f;
    withFronts.frontsPeriodDays = 70.0f;
    withFronts.frontsRainShare = 0.5f;
    withFronts.windAnomalyPull = 20.0f;
    WeatherParameters without = withFronts;
    without.frontsEnabled = false;

    float shareWith = 0.0f, shareWithout = 0.0f;
    const float spreadWith = spread(withFronts, shareWith);
    const float spreadWithout = spread(without, shareWithout);
    std::printf("[fronts] land wind speed spread over a year: with %.3f, without %.3f; cells changing in >=40 weeks: %.2f vs %.2f\n",
                spreadWith, spreadWithout, shareWith, shareWithout);
    EXPECT_GE(spreadWith, 0.2f) << "amplitude 0.15 at pull 20 swings the wind by about 0.4 at a constructive peak";
    EXPECT_LT(spreadWithout, 0.05f) << "the control: without fronts the land wind is the constant prevailing speed";
    EXPECT_GE(shareWith, 0.8f) << "most land cells must see their wind change from week to week";
}

// AC 10, direct share: only a trough rains, and rain_share 0 or disabled fronts leave the pass untouched.
TEST(WeatherFronts, TroughRainFollowsTheShareAndIgnoresRidges)
{
    RainRig off(false, 1.0f);
    RainRig zero(true, 0.0f);
    RainRig share(true, 1.0f);
    RunPrecipitationPass(off.ctx, off.serial);
    RunPrecipitationPass(zero.ctx, zero.serial);
    RunPrecipitationPass(share.ctx, share.serial);

    EXPECT_TRUE(WT::SameFloats(off.ctx.fields->precipitation, zero.ctx.fields->precipitation));
    EXPECT_FLOAT_EQ(off.ctx.fields->precipitation[RainRig::kTrough], 0.0f) << "the gate is closed and there is no storm";
    // depth = -0.15 - (0 + 1.0 * -0.4) = 0.25; amount = moisture 0.5 x precip_rate 0.5 x 0.25 x gain 2.0
    EXPECT_NEAR(share.ctx.fields->precipitation[RainRig::kTrough], 0.125f, 1e-5f);
    for (uint32_t c = 0; c < RainRig::kW * RainRig::kH; ++c)
    {
        if (c == RainRig::kTrough) continue;
        EXPECT_EQ(off.ctx.fields->precipitation[c], share.ctx.fields->precipitation[c]) << "cell " << c << " is a ridge";
    }
}

// AC 10, travel: with no storms, rain falls only in front troughs and the rain band moves downwind week to week.
TEST(WeatherFronts, TheRainBandTravelsDownwind)
{
    WeatherParameters p = FrontParams(1, 0.4f);
    p.windAnomalyPull = 0.0f;   // isolate the rain term from the wind coupling
    WeekRun run(p);
    run.StepWeek(0);   // week 1 settles the initial state

    const float windAngle = PrevailingDirection(0.45f, run.sim.Captured().westerlyBand);
    const FrontWaves waves = MakeFrontWaves(p, 7);
    float previousCentre = 0.0f;
    bool havePrevious = false;
    for (uint32_t week = 1; week <= 6; ++week)
    {
        run.StepWeek(week);
        const WeatherFields& f = run.sim.Fields();
        const uint64_t day = run.sim.Captured().stepDay;
        double sumSin = 0.0, sumCos = 0.0, total = 0.0;
        for (uint32_t c = 0; c < kWide * kTall; ++c)
        {
            const uint32_t col = c % kWide;
            if (col < 2) continue;   // the ocean strip rains regardless of any front
            const float rain = f.precipitation[c];
            if (rain <= 1e-4f) continue;
            EXPECT_LT(FrontValue(waves, col, c / kWide, windAngle, day), p.stormRainThreshold + 1e-3f)
                << "week " << week << " cell " << c << " rained outside a front trough";
            const double phase = 6.283185307179586 * static_cast<double>(col) / 20.0;
            sumSin += rain * sin(phase);
            sumCos += rain * cos(phase);
            total += rain;
        }
        ASSERT_GT(total, 0.0) << "week " << week << ": no trough rain at all";
        const float centre = static_cast<float>(atan2(sumSin, sumCos));
        if (havePrevious)
        {
            float shiftRadians = previousCentre - centre;   // westward is a falling phase
            while (shiftRadians < 0.0f) shiftRadians += 2.0f * kPiF;
            const float shiftColumns = shiftRadians * 20.0f / (2.0f * kPiF);
            EXPECT_GE(shiftColumns, 2.5f) << "week " << week << ": the band should move about 3.5 columns west a week";
            EXPECT_LE(shiftColumns, 4.5f) << "week " << week;
        }
        previousCentre = centre;
        havePrevious = true;
    }
}
