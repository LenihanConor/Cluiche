// A4 Climate Cycles, wave and phase maths (climate-cycles.md AC 7, 8, 9, 10, 11, 16 wave level).
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <DraoiHexWorldWeather/ClimateCycles.h>

#include <cmath>
#include <cstdint>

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

// ---- Edge cases (exhaustive pass, plan row 23) ----

TEST(ClimateCyclesWave, ShortestAndLongestPeriodsGiveTheRightWaveAndPhase)
{
    const ClimateCycleDef week = SineDef(7);
    EXPECT_EQ(PhaseAt(week, 0), 0.0);
    EXPECT_EQ(WaveAt(week, 0), 1.0);
    EXPECT_EQ(PhaseAt(week, 3), 3.0 / 7.0);
    EXPECT_NEAR(WaveAt(week, 3), std::cos(2.0 * 3.14159265358979323846 * (3.0 / 7.0)), 1e-12);
    EXPECT_EQ(PhaseAt(week, 7), 0.0);
    EXPECT_EQ(PhaseAt(week, 6), 6.0 / 7.0);

    const ClimateCycleDef longest = SineDef(36400);
    EXPECT_EQ(PhaseAt(longest, 0), 0.0);
    EXPECT_EQ(WaveAt(longest, 0), 1.0);
    EXPECT_EQ(PhaseAt(longest, 18200), 0.5);
    EXPECT_EQ(WaveAt(longest, 18200), -1.0);
    EXPECT_NEAR(WaveAt(longest, 9100), 0.0, 1e-12);
    EXPECT_EQ(PhaseAt(longest, 36399), 36399.0 / 36400.0);
    EXPECT_EQ(PhaseAt(longest, 36400), 0.0);
}

TEST(ClimateCyclesWave, PeriodicityIsBitExactAtThePeriodBounds)
{
    for (uint32_t period : { 7u, 36400u })
    {
        const ClimateCycleDef d = SineDef(period, period / 3);
        for (uint64_t i = 0; i < 500; ++i)
        {
            const uint64_t day = i * 1009 + 5;
            EXPECT_EQ(WaveAt(d, day), WaveAt(d, day + period)) << "period " << period << " day " << day;
            EXPECT_EQ(PhaseAt(d, day), PhaseAt(d, day + 3ull * period)) << "period " << period << " day " << day;
        }
    }
}

TEST(ClimateCyclesWave, PhaseDaysOfPeriodMinusOneIsOneDayBeforeTheWarmPointAndWrapsOnDayOne)
{
    for (uint32_t period : { 7u, 1456u })
    {
        const ClimateCycleDef d = SineDef(period, period - 1);
        EXPECT_EQ(PhaseAt(d, 0), static_cast<double>(period - 1) / static_cast<double>(period)) << period;
        EXPECT_EQ(PhaseAt(d, 1), 0.0) << period;
        EXPECT_EQ(WaveAt(d, 1), 1.0) << period;
        EXPECT_EQ(PhaseAt(d, 2), 1.0 / static_cast<double>(period)) << period;
    }
}

TEST(ClimateCyclesWave, PinnedPhaseAtOrPastThePeriodIsReducedModuloThePeriodWithoutAnError)
{
    ClimateCycleDef d = SineDef(1000);
    d.hasPinned = true;
    d.pinnedPhaseDays = 1000;            // exactly one period: u 0
    EXPECT_EQ(PhaseAt(d, 123), 0.0);
    EXPECT_EQ(WaveAt(d, 123), 1.0);
    d.pinnedPhaseDays = 1250;            // 250
    EXPECT_EQ(PhaseAt(d, 123), 0.25);
    d.pinnedPhaseDays = 999;             // one below: no reduction
    EXPECT_EQ(PhaseAt(d, 123), 0.999);
}

TEST(ClimateCyclesWave, PinnedPhaseAtUint32MaxIsReducedInSixtyFourBitArithmeticAndAddsPhaseDaysWithoutWrapping)
{
    ClimateCycleDef d = SineDef(7);
    d.hasPinned = true;
    d.pinnedPhaseDays = 0xFFFFFFFFu;     // 4294967295 mod 7 == 3
    EXPECT_EQ(PhaseAt(d, 0), 3.0 / 7.0);
    d.phaseDays = 6;                     // 4294967301 mod 7 == 2 (the 32-bit sum would have wrapped to 5 mod 7)
    EXPECT_EQ(PhaseAt(d, 0), 2.0 / 7.0);
}

TEST(ClimateCyclesWave, DaysNearTwoPow32AndTwoPow63AreExactModuloThePeriod)
{
    const ClimateCycleDef d = SineDef(7);
    EXPECT_EQ(PhaseAt(d, 0xFFFFFFFFull), 3.0 / 7.0);               // 2^32 - 1 mod 7 == 3
    EXPECT_EQ(PhaseAt(d, 0x100000000ull), 4.0 / 7.0);              // 2^32 mod 7 == 4: no 32-bit truncation
    EXPECT_EQ(PhaseAt(d, 0x8000000000000000ull), 1.0 / 7.0);       // 2^63 mod 7 == 1
    ClimateCycleDef shifted = SineDef(7, 6);
    EXPECT_EQ(PhaseAt(shifted, 0x8000000000000000ull), 0.0);       // (2^63 + 6) mod 7 == 0, still below 2^64
}

// PhaseAt adds `day + phaseDays` in uint64: the sum wraps modulo 2^64 BEFORE the period reduction. Documented behaviour,
// unreachable in play (2^64 days), recorded here so a change is deliberate.
TEST(ClimateCyclesWave, DayPlusPhaseDaysAtUint64MaxWrapsModuloTwoPow64BeforeTheReduction)
{
    const ClimateCycleDef plain = SineDef(7);
    EXPECT_EQ(PhaseAt(plain, UINT64_MAX), 1.0 / 7.0);              // (2^64 - 1) mod 7 == 1

    const ClimateCycleDef shifted = SineDef(7, 2);
    EXPECT_EQ(PhaseAt(shifted, UINT64_MAX), 1.0 / 7.0)             // sum wraps to 1; 1 mod 7 == 1
        << "the wrapped sum is reduced";
    EXPECT_NE(PhaseAt(shifted, UINT64_MAX), 3.0 / 7.0)             // the unwrapped (2^64 + 1) mod 7 would be 3
        << "the sum is not computed in wider arithmetic";
    EXPECT_EQ(PhaseAt(shifted, UINT64_MAX - 1), 0.0);              // sum is exactly 2^64, which wraps to 0
}

TEST(ClimateCyclesWave, KeyframesOneFloatUlpApartInterpolateWithoutNaNOrJump)
{
    const float u1 = 0.5f;
    const float u2 = std::nextafter(u1, 1.0f);
    ASSERT_GT(u2, u1);
    const ClimateCycleDef d = KeyDef(1000, { { 0.0f, 0.5f }, { u1, 1.0f }, { u2, -1.0f }, { 1.0f, 0.5f } });

    EXPECT_EQ(WaveAtPhase(d, static_cast<double>(u1)), 1.0);                       // exactly on the first of the pair
    EXPECT_EQ(WaveAtPhase(d, static_cast<double>(u2)), -1.0);                      // exactly on the second
    const double mid = 0.5 * (static_cast<double>(u1) + static_cast<double>(u2));
    EXPECT_EQ(WaveAtPhase(d, mid), 0.0);                                           // the segment is straight: midpoint average
    const double below = std::nextafter(static_cast<double>(u1), 0.0);
    const double v = WaveAtPhase(d, below);
    EXPECT_TRUE(std::isfinite(v));
    EXPECT_GT(v, 0.99);                                                            // still on the rising segment
    EXPECT_LE(v, 1.0);
}
