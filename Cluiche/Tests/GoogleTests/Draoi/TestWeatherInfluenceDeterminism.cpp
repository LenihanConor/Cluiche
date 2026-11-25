// A4 Weather Influence Task 9: pass 0 evaluation and the delta hooks in the pipeline (ACs 12, 14b, 15, 16/17, 18, 19, 20, 24, 38).
// Spec: docs/specs/applications/cow/systems/a4-weather/weather-influence.md
#include <gtest/gtest.h>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <DraoiHexWorldWeather/WeatherPipeline.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

#include <string.h>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;

    constexpr uint32_t kW = 7;
    constexpr uint32_t kH = 7;
    constexpr uint32_t kCentre = 24;   // (3,3), a land cell (the ocean strip is column 0)

    WeatherParameters NoLapseParams() { WeatherParameters p = WT::MakeTestParams(); p.lapseRate = 0.0f; return p; }

    float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

    struct Rig
    {
        WeatherParameters params = NoLapseParams();
        WeatherSimulation sim;
        HydrologyInputs   hydro;
        InfluenceSnapshot snapshot;
        InfluenceBook     book;
        InfluenceKindCatalogue catalogue;
        Dia::ParallelExecutor::SerialExecutor serial;
        PassContext       ctx;

        Rig()
        {
            EXPECT_TRUE(WT::BuildFixtureCatalogue(catalogue));
            EXPECT_TRUE(sim.Initialise(WT::MakeHexTerrain(kW, kH), params, WT::TestRegistry()));
        }

        InfluenceId Add(const InfluenceDesc& d)
        {
            const InfluenceResult r = book.Add(d, 0, RulesFrom(params), catalogue, kW * kH, true);
            EXPECT_TRUE(r.Ok());
            return r.id;
        }
        void Latch() { book.LatchInto(snapshot); }

        void Capture(uint32_t week = 0)
        {
            sim.Capture(params, Season::Spring, week, WT::TestRegistry(), nullptr, hydro, snapshot);
            ctx.terrain = &sim.Terrain();
            ctx.tables = const_cast<GridTables*>(&sim.Tables());
            ctx.inputs = &sim.Captured();
            ctx.fields = &Working();
            ctx.handoff = const_cast<WeatherHandoff*>(&sim.GetHandoff());
            ctx.totals = const_cast<WeatherGridTotals*>(&sim.GetWorkingTotals());
            ctx.profile = const_cast<WeatherStepProfile*>(&sim.GetLastProfile());
        }
        void Until(PassId last) { Capture(); RunPipelineUntil(ctx, serial, last); }
        void Step(uint32_t week = 0)
        {
            sim.Step(params, Season::Spring, week, WT::TestRegistry(), nullptr, hydro, snapshot, serial);
        }
        WeatherFields& Working() { return const_cast<WeatherFields&>(sim.GetWorkingFields()); }
    };

    InfluenceDesc Storm(uint32_t centre = kCentre, float strength = 0.5f, uint16_t lifetime = 4)
    {
        return WT::MakeCircleDesc("storm", centre, 2, strength, lifetime, InfluenceFalloff::Smooth);
    }
    InfluenceDesc Circle(const char* kind, uint32_t centre, uint16_t radius, float strength, uint16_t lifetime = 4)
    {
        return WT::MakeCircleDesc(kind, centre, radius, strength, lifetime, InfluenceFalloff::Smooth);
    }
}

// ---- Pass 0 and the pressure anomaly (AC 12 pipeline half, 14b) -----------------------------------------------------

TEST(WeatherInfluencePipeline, StormSeedsAnomalyAtCentreAndFadesWithDistance)
{
    Rig rig;
    rig.Add(Storm());
    rig.Latch();
    rig.Until(PassId::Influence);
    const WeatherFields& f = rig.Working();
    EXPECT_NEAR(f.pressureAnomaly[kCentre], -0.3f * 0.5f, 1e-6f);
    EXPECT_LT(f.pressureAnomaly[kCentre], f.pressureAnomaly[17]);   // a neighbour is weaker than the centre
    EXPECT_LT(f.pressureAnomaly[17], 0.0f);
    EXPECT_EQ(f.pressureAnomaly[0], 0.0f);                          // outside the radius
}

TEST(WeatherInfluencePipeline, AnomalyIsClampedToPressureAnomalyMax)
{
    Rig rig;
    rig.Add(Storm(kCentre, 1.0f));
    rig.Latch();
    rig.Capture();
    rig.Working().pressureAnomaly[kCentre] = -0.4f;
    RunPipelineUntil(rig.ctx, rig.serial, PassId::Influence);
    EXPECT_FLOAT_EQ(rig.Working().pressureAnomaly[kCentre], -0.5f);   // -0.4 - 0.3 clamped
    rig.Working().pressureAnomaly[kCentre] = 0.6f;
    RunPipelineUntil(rig.ctx, rig.serial, PassId::Influence);
    EXPECT_FLOAT_EQ(rig.Working().pressureAnomaly[kCentre], 0.3f);    // 0.6 - 0.3, inside the range
}

TEST(WeatherInfluencePipeline, AnomalyStaysZeroOnAWorldThatNeverHadAStorm)
{
    Rig rig;
    for (uint32_t w = 0; w < 6; ++w) rig.Step(w);
    rig.Capture();
    for (uint32_t c = 0; c < kW * kH; ++c) EXPECT_EQ(rig.Working().pressureAnomaly[c], 0.0f);
}

TEST(WeatherInfluencePipeline, SeededLowIsInPassTwoPressureAndPassThreeWind)
{
    Rig control;
    control.Until(PassId::Wind);
    Rig rig;
    rig.Add(Storm());
    rig.Latch();
    rig.Until(PassId::Wind);
    const WeatherFields& f = rig.Working();
    const float anomaly = f.pressureAnomaly[kCentre];
    ASSERT_LT(anomaly, 0.0f);
    EXPECT_NEAR(f.pressure[kCentre], Clamp01(0.5f - (f.temperature[kCentre] - 0.5f) * rig.params.pressureSensitivity + anomaly), 1e-6f);
    EXPECT_LT(f.pressure[kCentre], control.Working().pressure[kCentre]);
    // A neighbour of the low is pulled toward it: its wind differs from the control run.
    const uint32_t nb = 25;
    const bool same = memcmp(&f.windDirection[nb], &control.Working().windDirection[nb], sizeof(float)) == 0
                   && memcmp(&f.windSpeed[nb], &control.Working().windSpeed[nb], sizeof(float)) == 0;
    EXPECT_FALSE(same);
}

// ---- Skip on empty (AC 24) and no allocation (AC 38) ------------------------------------------------------------------

TEST(WeatherInfluencePipeline, EmptySnapshotSkipsPassZeroAndMatchesAnotherEmptyRun)
{
    Rig a, b;
    for (uint32_t w = 0; w < 5; ++w) { a.Step(w); b.Step(w); }
    EXPECT_EQ(a.sim.GetLastProfile().wallMicros[kProfileIndex(PassId::Influence)], 0u);
    EXPECT_EQ(a.sim.GetLastProfile().cpuMicros[kProfileIndex(PassId::Influence)], 0u);
    a.Capture(); b.Capture();
    EXPECT_TRUE(WT::SameFields(a.Working(), b.Working()));
    EXPECT_EQ(a.sim.GetGridTotals().meanMoisture, b.sim.GetGridTotals().meanMoisture);
    EXPECT_EQ(a.sim.GetGridTotals().totalSnowPack, b.sim.GetGridTotals().totalSnowPack);
    EXPECT_EQ(a.sim.GetGridTotals().rainingCellCount, b.sim.GetGridTotals().rainingCellCount);
}

TEST(WeatherInfluencePipeline, RunAllocatesNothingInPassZero)
{
    Rig rig;
    rig.Add(Storm());
    rig.Add(WT::MakeSetDesc("wetter", {24, 25, 31}, 0.5f, 4));
    rig.Latch();
    rig.Capture();
    const InfluenceSnapshot& s = rig.sim.Captured().influences;
    ASSERT_EQ(s.Count(), 2u);
    auto Snap = [&](const void* out[10])
    {
        const GridTables& t = rig.sim.Tables();
        out[0] = &t.dTemperature[0u]; out[1] = &t.dMoisture[0u]; out[2] = &t.moistureOut[0u]; out[3] = &t.heatOut[0u];
        out[4] = &t.anomalyOut[0u]; out[5] = &rig.Working().pressureAnomaly[0u]; out[6] = &rig.Working().moisture[0u];
        out[7] = &rig.sim.GetHandoff().influenceWater[0u]; out[8] = &s.Entry(0); out[9] = s.Cells(s.Entry(1));
    };
    const void* before[10];
    const void* after[10];
    Snap(before);
    rig.sim.Run(rig.serial);
    Snap(after);
    for (uint32_t i = 0; i < 10; ++i) EXPECT_EQ(before[i], after[i]) << i;
    EXPECT_EQ(rig.sim.Tables().dTemperature.Size(), kW * kH);
}

// ---- Delta hooks (AC 16/17 pipeline half, 18) ------------------------------------------------------------------------

TEST(WeatherInfluencePipeline, WarmerTemperatureDeltaSurvivesSolarRelaxation)
{
    Rig control;
    control.Until(PassId::Solar);
    Rig rig;
    rig.Add(Circle("warmer", kCentre, 1, 1.0f));
    rig.Latch();
    rig.Until(PassId::Solar);
    EXPECT_NEAR(rig.Working().temperature[kCentre] - control.Working().temperature[kCentre], 0.1f, 1e-6f);
    EXPECT_EQ(rig.Working().temperature[0], control.Working().temperature[0]);   // untouched cell
}

TEST(WeatherInfluencePipeline, WetterMoistureDeltaIsInPlaceBeforeTransport)
{
    Rig control;
    control.Until(PassId::Evaporation);
    Rig rig;
    rig.Add(Circle("wetter", kCentre, 1, 1.0f));
    rig.Latch();
    rig.Until(PassId::Evaporation);
    EXPECT_NEAR(rig.Working().moisture[kCentre] - control.Working().moisture[kCentre], 0.15f, 1e-6f);
    EXPECT_NEAR(rig.sim.GetHandoff().influenceWater[kCentre], 1.0f, 1e-6f);
    control.Until(PassId::MoistureOut);
    rig.Until(PassId::MoistureOut);
    EXPECT_NE(rig.sim.Tables().moistureOut[kCentre], control.sim.Tables().moistureOut[kCentre]);
}

TEST(WeatherInfluencePipeline, HoldWinsOverInfluenceOnTheSameCell)
{
    Rig rig;
    rig.Add(Circle("wetter", kCentre, 1, 1.0f));
    rig.Add(Storm());
    rig.Latch();
    WeatherForcing m; m.kind = ForcingKind::MoistureHold; m.cell = kCentre; m.value = 0.7f; m.weeksRemaining = 2;
    WeatherForcing p; p.kind = ForcingKind::PressureHold; p.cell = kCentre; p.value = 0.8f; p.weeksRemaining = 2;
    ASSERT_TRUE(rig.sim.AddForcing(m));
    ASSERT_TRUE(rig.sim.AddForcing(p));
    rig.Until(PassId::Evaporation);
    EXPECT_EQ(rig.Working().moisture[kCentre], 0.7f);
    EXPECT_EQ(rig.Working().pressure[kCentre], 0.8f);
}

TEST(WeatherInfluencePipeline, CoolerOnZeroCellStaysZeroAndWetterOnSaturatedCellStaysOne)
{
    Rig rig;
    rig.Add(Circle("cooler", kCentre, 0, 1.0f));
    rig.Add(Circle("wetter", 25, 0, 1.0f));
    rig.Latch();
    rig.Capture();
    const_cast<CapturedInputs&>(rig.sim.Captured()).seasonBaseline[kCentre] = 0.0f;
    rig.Working().temperature[kCentre] = 0.0f;
    rig.Working().cloudCover[kCentre] = 0.0f;
    rig.Working().moisture[25] = 1.0f;
    RunPipelineUntil(rig.ctx, rig.serial, PassId::Evaporation);
    EXPECT_EQ(rig.Working().temperature[kCentre], 0.0f);
    EXPECT_EQ(rig.Working().moisture[25], 1.0f);
}

// ---- Lifetime (AC 20) ------------------------------------------------------------------------------------------------

TEST(WeatherInfluencePipeline, InfluenceActsInExactlyLifetimeWeeksAppliedSteps)
{
    Rig rig;
    rig.Add(Circle("wetter", kCentre, 0, 1.0f, 3));
    rig.Add(Circle("wetter", 0, 0, 1.0f, 8));   // keeps the snapshot non-empty so pass 0 keeps running
    uint32_t acted = 0;
    uint32_t idleAfter = 0;
    for (uint32_t w = 0; w < 7; ++w)
    {
        rig.Latch();
        rig.Step(w);
        const bool active = rig.sim.GetHandoff().influenceWater[kCentre] > 0.0f;
        if (active) { ++acted; EXPECT_LT(w, 3u); }
        else if (w >= 3) ++idleAfter;
        rig.book.Age(w);
    }
    EXPECT_EQ(acted, 3u);
    EXPECT_EQ(idleAfter, 4u);
}

// ---- A5 hand-off (Task 15; ACs 44a pure half, 46) -------------------------------------------------------------------

TEST(WeatherInfluenceHandoff, FillGroundWaterScalesAndPreservesSign)
{
    WeatherHandoff h;
    h.Resize(3);
    h.influenceWater[0] = 0.5f; h.influenceWater[1] = -1.0f; h.influenceWater[2] = 0.0f;
    Dia::Core::Containers::DynamicArray<float> out;
    ASSERT_TRUE(FillGroundWaterInfluence(h, 0.05f, true, out));
    ASSERT_EQ(out.Size(), 3u);
    EXPECT_FLOAT_EQ(out[0], 0.025f);
    EXPECT_FLOAT_EQ(out[1], -0.05f);
    EXPECT_EQ(out[2], 0.0f);
}

TEST(WeatherInfluenceHandoff, FillGroundWaterReturnsFalseAndLeavesOutUntouchedWhenInactive)
{
    WeatherHandoff h;
    h.Resize(2);
    h.influenceWater[0] = 0.5f;
    Dia::Core::Containers::DynamicArray<float> out;
    out.Reserve(1);
    out.Add(7.0f);
    EXPECT_FALSE(FillGroundWaterInfluence(h, 0.05f, false, out));
    ASSERT_EQ(out.Size(), 1u);
    EXPECT_EQ(out[0], 7.0f);
}

TEST(WeatherInfluenceHandoff, InfluenceWaterIsZeroAgainAfterTheSnapshotEmpties)
{
    Rig rig;
    rig.Add(Circle("wetter", kCentre, 1, 1.0f, 1));
    rig.Latch();
    rig.Step(0);
    EXPECT_GT(rig.sim.GetHandoff().influenceWater[kCentre], 0.0f);
    rig.book.Age(0);
    rig.Latch();
    ASSERT_TRUE(rig.snapshot.IsEmpty());
    rig.Step(1);
    for (uint32_t c = 0; c < kW * kH; ++c) EXPECT_EQ(rig.sim.GetHandoff().influenceWater[c], 0.0f) << c;
}

// AC 46: influenceWater is computed whether or not A5 is attached, and does not depend on the hydrology input.
TEST(WeatherInfluenceHandoff, InfluenceWaterIndependentOfHydrologyPresent)
{
    Rig a, b;
    a.Add(Circle("wetter", kCentre, 1, 1.0f)); a.Latch();
    b.Add(Circle("wetter", kCentre, 1, 1.0f)); b.Latch();
    b.hydro.Resize(kW * kH);
    b.hydro.present = true;
    for (uint32_t w = 0; w < 3; ++w) { a.Step(w); b.Step(w); }
    EXPECT_GT(a.sim.GetHandoff().influenceWater[kCentre], 0.0f);
    for (uint32_t c = 0; c < kW * kH; ++c)
        EXPECT_EQ(a.sim.GetHandoff().influenceWater[c], b.sim.GetHandoff().influenceWater[c]) << c;
}
