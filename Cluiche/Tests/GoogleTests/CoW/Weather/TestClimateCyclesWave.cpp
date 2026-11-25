// A4 Climate Cycles, wave and phase maths (climate-cycles.md AC 7, 8, 9, 10, 11, 16 wave level).
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <DraoiHexWorldWeather/ClimateCycles.h>

namespace
{
    using namespace Draoi::HexWorld::Weather;

    ClimateCycleDef SineDef(uint32_t period, uint32_t phase = 0)
    {
        ClimateCycleDef d;
        d.shape = CycleShape::Sine;
        d.periodDays = period;
        d.phaseDays = phase;
        return d;
    }

    ClimateCycleDef KeyDef(uint32_t period, std::initializer_list<CycleKeyframe> pts)
    {
        ClimateCycleDef d;
        d.shape = CycleShape::Keyframe;
        d.periodDays = period;
        for (const CycleKeyframe& p : pts) { d.keyframes.Add(p); }
        return d;
    }

    ClimateCycleDef IceAge() { return DefaultCycles().cycles[1u]; }
    ClimateCycleDef Oscillation() { return DefaultCycles().cycles[0u]; }
}

// AC 7
TEST(ClimateCyclesWave, SineExtremaAtPhaseZeroAndHalf)
{
    const ClimateCycleDef d = SineDef(1456);
    EXPECT_EQ(WaveAtPhase(d, 0.0), 1.0);
    EXPECT_EQ(WaveAtPhase(d, 0.5), -1.0);
}

TEST(ClimateCyclesWave, SineZeroAtQuarterPoints)
{
    const ClimateCycleDef d = SineDef(1456);
    EXPECT_NEAR(WaveAtPhase(d, 0.25), 0.0, 1e-12);
    EXPECT_NEAR(WaveAtPhase(d, 0.75), 0.0, 1e-12);
}

TEST(ClimateCyclesWave, SineByDayStartsWarmAndHitsColdAtHalfPeriod)
{
    const ClimateCycleDef d = SineDef(1456);
    EXPECT_EQ(WaveAt(d, 0), 1.0);
    EXPECT_EQ(WaveAt(d, 728), -1.0);
    EXPECT_NEAR(WaveAt(d, 364), 0.0, 1e-12);
}

// AC 8
TEST(ClimateCyclesWave, KeyframeExactAtPoints)
{
    const ClimateCycleDef d = KeyDef(1000, { { 0.0f, 0.25f }, { 0.5f, 0.75f }, { 1.0f, -0.5f } });
    EXPECT_EQ(WaveAtPhase(d, 0.0), 0.25);
    EXPECT_EQ(WaveAtPhase(d, 0.5), 0.75);
}

TEST(ClimateCyclesWave, KeyframeMidpointIsAverage)
{
    const ClimateCycleDef d = KeyDef(1000, { { 0.0f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 0.0f } });
    EXPECT_DOUBLE_EQ(WaveAtPhase(d, 0.25), 0.5);
    EXPECT_DOUBLE_EQ(WaveAtPhase(d, 0.75), 0.5);
}

TEST(ClimateCyclesWave, KeyframeAsymmetricSlowRiseFastFall)
{
    const ClimateCycleDef d = KeyDef(1000, { { 0.0f, 0.0f }, { 0.75f, 1.0f }, { 1.0f, 0.0f } });
    EXPECT_DOUBLE_EQ(WaveAtPhase(d, 0.375), 0.5);
    EXPECT_DOUBLE_EQ(WaveAtPhase(d, 0.875), 0.5);
    EXPECT_DOUBLE_EQ(WaveAtPhase(d, 0.125), 1.0 / 6.0);
    EXPECT_DOUBLE_EQ(WaveAtPhase(d, 0.9375), 0.25);
}

TEST(ClimateCyclesWave, KeyframeWrapsAtOne)
{
    const ClimateCycleDef d = KeyDef(1000, { { 0.0f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 0.0f } });
    // day = period lands back on u 0
    EXPECT_EQ(WaveAt(d, 1000), WaveAt(d, 0));
    EXPECT_EQ(WaveAt(d, 1000), 0.0);
    EXPECT_DOUBLE_EQ(WaveAt(d, 1250), 0.5);
}

// AC 9
TEST(ClimateCyclesWave, DefaultIceAgeCurveValues)
{
    const ClimateCycleDef d = IceAge();
    EXPECT_EQ(WaveAtPhase(d, 0.0), 0.0);
    EXPECT_NEAR(WaveAtPhase(d, 0.3), 0.5, 1e-6);
    EXPECT_NEAR(WaveAtPhase(d, 0.6), 1.0, 1e-6);
    EXPECT_NEAR(WaveAtPhase(d, 0.8), 0.5, 1e-6);
    EXPECT_NEAR(WaveAtPhase(d, 1.0 - 1e-12), 0.0, 1e-6);
}

TEST(ClimateCyclesWave, DefaultIceAgeByDayAndGlacialTemperature)
{
    const ClimateCycleDef d = IceAge();
    EXPECT_NEAR(WaveAt(d, 4368), 0.5, 1e-6);     // u 0.3
    EXPECT_NEAR(WaveAt(d, 8736), 1.0, 1e-6);     // u 0.6
    EXPECT_NEAR(WaveAt(d, 11648), 0.5, 1e-6);    // u 0.8
    EXPECT_NEAR(WaveAt(d, 8736) * d.amplitude.temperature, -0.12, 1e-6);
}

// AC 10
TEST(ClimateCyclesWave, PeriodicityBitExactBothDefaults)
{
    const ClimateCycleDef defs[2] = { Oscillation(), IceAge() };
    for (const ClimateCycleDef& d : defs)
    {
        for (uint64_t i = 0; i < 1000; ++i)
        {
            const uint64_t day = i * 977 + 3;   // spread over many periods
            EXPECT_EQ(WaveAt(d, day), WaveAt(d, day + d.periodDays)) << "day " << day;
        }
    }
}

// AC 11
TEST(ClimateCyclesWave, PhaseFollowsDayDividedByPeriod)
{
    const ClimateCycleDef d = SineDef(1000);
    EXPECT_EQ(PhaseAt(d, 0), 0.0);
    EXPECT_EQ(PhaseAt(d, 250), 0.25);
    EXPECT_EQ(PhaseAt(d, 999), 0.999);
    EXPECT_EQ(PhaseAt(d, 1000), 0.0);
    EXPECT_EQ(PhaseAt(d, 2250), 0.25);
}

TEST(ClimateCyclesWave, PhaseDaysShiftsAndWraps)
{
    const ClimateCycleDef d = SineDef(1000, 250);
    EXPECT_EQ(PhaseAt(d, 0), 0.25);
    EXPECT_EQ(PhaseAt(d, 500), 0.75);
    EXPECT_EQ(PhaseAt(d, 750), 0.0);     // wraps
    EXPECT_EQ(PhaseAt(d, 800), 0.05);
    EXPECT_EQ(WaveAt(d, 250), -1.0);     // u 0.5
}

TEST(ClimateCyclesWave, PhaseDaysLargerThanPeriodWraps)
{
    const ClimateCycleDef d = SineDef(1000, 2750);
    EXPECT_EQ(PhaseAt(d, 0), 0.75);
}

// AC 16 wave level
TEST(ClimateCyclesWave, PinnedGivesSameWaveEveryDay)
{
    ClimateCycleDef d = SineDef(1000, 100);
    d.hasPinned = true;
    d.pinnedPhaseDays = 400;      // (400 + 100) / 1000 = 0.5 -> -1
    for (uint64_t day : { 0ull, 1ull, 499ull, 1000ull, 123456ull })
    {
        EXPECT_EQ(PhaseAt(d, day), 0.5);
        EXPECT_EQ(WaveAt(d, day), -1.0);
    }
}

TEST(ClimateCyclesWave, PinnedPhaseWrapsWithPeriod)
{
    ClimateCycleDef d = SineDef(1000, 900);
    d.hasPinned = true;
    d.pinnedPhaseDays = 350;      // 1250 mod 1000 = 250
    EXPECT_EQ(PhaseAt(d, 77), 0.25);
}

TEST(ClimateCyclesWave, ClearingPinnedRestoresDayDriven)
{
    ClimateCycleDef d = SineDef(1000);
    d.hasPinned = true;
    d.pinnedPhaseDays = 500;
    EXPECT_EQ(WaveAt(d, 0), -1.0);
    d.hasPinned = false;
    EXPECT_EQ(WaveAt(d, 0), 1.0);
    EXPECT_EQ(WaveAt(d, 500), -1.0);
}
