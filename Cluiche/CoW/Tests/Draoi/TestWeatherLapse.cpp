// A4 weather ca-pipeline: elevation lapse-rate amendment (2026-11-24). ACs (a), (b), (c), (e), (f); (d) lives in
// CoW/Weather/TestWeatherSidecar.cpp. Spec: docs/specs/applications/cow/systems/draoihexworldweather/ca-pipeline.md
#include <gtest/gtest.h>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestExecutors.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/WeatherPipeline.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;

    float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

    // Left half of each row at elevation 0, right half at elevation 1; column 0 is the ocean strip.
    WeatherTerrain TwoElevationTerrain(uint32_t w, uint32_t h)
    {
        WT::HexTerrainOptions o;
        o.latitude = 0.4f;
        o.waterColumns = 1;
        WeatherTerrain t = WT::MakeHexTerrain(w, h, o);
        for (uint32_t i = 0; i < t.elevation.Size(); ++i) t.elevation[i] = (i % w) < w / 2 ? 0.0f : 1.0f;
        return t;
    }

    struct Rig
    {
        WeatherParameters params = WT::MakeTestParams();
        WeatherSimulation sim;
        HydrologyInputs   hydro;
        InfluenceSnapshot influences;
        Dia::ParallelExecutor::SerialExecutor serial;
        PassContext       ctx;

        explicit Rig(const WeatherTerrain& terrain) { EXPECT_TRUE(sim.Initialise(terrain, params, WT::TestRegistry())); }
        void Capture()
        {
            sim.Capture(params, Season::Spring, 0, WT::TestRegistry(), nullptr, hydro, influences);
            ctx.terrain = &sim.Terrain();
            ctx.tables = const_cast<GridTables*>(&sim.Tables());
            ctx.inputs = &sim.Captured();
            ctx.fields = &Working();
            ctx.handoff = const_cast<WeatherHandoff*>(&sim.GetHandoff());
            ctx.totals = const_cast<WeatherGridTotals*>(&sim.GetWorkingTotals());
            ctx.profile = const_cast<WeatherStepProfile*>(&sim.GetLastProfile());
        }
        WeatherFields& Working() { return const_cast<WeatherFields&>(sim.GetWorkingFields()); }
    };
}

// (a) lapse 0 equals the pre-amendment formula for every input.
TEST(WeatherLapseTarget, ZeroLapseEqualsTheOldFormula)
{
    const float baselines[] = { -0.2f, 0.0f, 0.3f, 0.55f, 0.9f, 1.0f, 1.5f };
    const float lats[]      = { 0.0f, 0.25f, 0.6f, 1.0f };
    const float cools[]     = { 0.0f, 0.3f, 0.5f };
    const float elevs[]     = { 0.0f, 0.3f, 0.7f, 1.0f };
    for (float b : baselines) for (float la : lats) for (float c : cools) for (float e : elevs)
    {
        EXPECT_FLOAT_EQ(SeasonalTargetTemperature(b, la, c, e, 0.0f), Clamp01(b * (1.0f - c * la)))
            << b << " " << la << " " << c << " " << e;
    }
}

// (b) elevation 1.0 lowers the target by exactly lapse_rate (before the clamp).
TEST(WeatherLapseTarget, ElevationOneLowersTheTargetByExactlyTheLapseRate)
{
    const float lapses[] = { 0.05f, 0.15f, 0.4f };
    for (float lapse : lapses)
    {
        const float flat = SeasonalTargetTemperature(0.8f, 0.4f, 0.3f, 0.0f, lapse);
        const float peak = SeasonalTargetTemperature(0.8f, 0.4f, 0.3f, 1.0f, lapse);
        EXPECT_NEAR(flat - peak, lapse, 1e-6f);
        EXPECT_NEAR(SeasonalTargetTemperature(0.8f, 0.4f, 0.3f, 0.5f, lapse), flat - 0.5f * lapse, 1e-6f);
    }
}

TEST(WeatherLapseTarget, ClampsAtZeroAndOne)
{
    EXPECT_FLOAT_EQ(SeasonalTargetTemperature(0.05f, 0.0f, 0.3f, 1.0f, 0.4f), 0.0f);
    EXPECT_FLOAT_EQ(SeasonalTargetTemperature(1.4f, 0.0f, 0.3f, 1.0f, 0.15f), 1.0f);
}

// (c) two land cells equal in biome, latitude and water source, at elevation 0 and 1, converge to targets differing by
// exactly lapse_rate (solar pass alone, so transport cannot blur the comparison).
TEST(WeatherLapsePass, SolarPassConvergesToTargetsThatDifferByTheLapseRate)
{
    const uint32_t w = 6, h = 4;
    Rig rig(TwoElevationTerrain(w, h));
    rig.Capture();
    const uint32_t low = 1 * w + 2, high = 1 * w + 5;   // same row, land, elevation 0 and 1
    ASSERT_FLOAT_EQ(rig.sim.Terrain().elevation[low], 0.0f);
    ASSERT_FLOAT_EQ(rig.sim.Terrain().elevation[high], 1.0f);
    rig.Working().temperature[low] = 0.0f;
    rig.Working().temperature[high] = 0.0f;
    for (int i = 0; i < 80; ++i)
    {
        rig.Working().cloudCover[low] = 0.0f;
        rig.Working().cloudCover[high] = 0.0f;
        RunSolarPass(rig.ctx, rig.serial);
    }
    EXPECT_NEAR(rig.Working().temperature[low] - rig.Working().temperature[high], rig.params.lapseRate, 1e-4f);
}

// (e) week-0 seeding uses the lapse term.
TEST(WeatherLapseSeed, WeekZeroSeedingUsesTheLapse)
{
    const uint32_t w = 6, h = 4;
    const WeatherTerrain t = TwoElevationTerrain(w, h);
    WeatherParameters p = WT::MakeTestParams();
    WeatherSimulation sim;
    ASSERT_TRUE(sim.Initialise(t, p, WT::TestRegistry()));
    const uint32_t low = 1 * w + 2, high = 1 * w + 5;
    EXPECT_NEAR(sim.Fields().temperature[low] - sim.Fields().temperature[high], p.lapseRate, 1e-6f);

    p.lapseRate = 0.0f;
    WeatherSimulation flat;
    ASSERT_TRUE(flat.Initialise(t, p, WT::TestRegistry()));
    EXPECT_FLOAT_EQ(flat.Fields().temperature[low], flat.Fields().temperature[high]);
    EXPECT_FLOAT_EQ(flat.Fields().temperature[low], sim.Fields().temperature[low]);   // elevation 0 is unaffected
}

// (f) serial and a 3-range executor stay bit-identical with a nonzero lapse on varied elevation.
TEST(WeatherLapseDeterminism, SerialAndThreeRangeAreBitIdentical)
{
    WT::HexTerrainOptions o;
    o.latitudeRamp = true;
    WeatherTerrain t = WT::MakeHexTerrain(10, 8, o);
    for (uint32_t i = 0; i < t.elevation.Size(); ++i) t.elevation[i] = float(i % 10) / 9.0f;

    WeatherParameters p = WT::MakeTestParams();
    p.lapseRate = 0.3f;
    WeatherSimulation a, b;
    ASSERT_TRUE(a.Initialise(t, p, WT::TestRegistry()));
    ASSERT_TRUE(b.Initialise(t, p, WT::TestRegistry()));
    HydrologyInputs hydro;
    InfluenceSnapshot influences;
    Dia::ParallelExecutor::SerialExecutor serial;
    WT::FixedRangeExecutor three(3);
    for (uint32_t wk = 0; wk < 26; ++wk)
    {
        const Season s = static_cast<Season>((wk / 13) % 4);
        a.Step(p, s, wk, WT::TestRegistry(), nullptr, hydro, influences, serial);
        b.Step(p, s, wk, WT::TestRegistry(), nullptr, hydro, influences, three);
    }
    EXPECT_TRUE(WT::SameFields(a.Fields(), b.Fields()));
}
