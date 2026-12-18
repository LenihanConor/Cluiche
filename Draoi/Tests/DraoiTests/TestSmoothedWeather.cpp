// A4 Smoothing (Feature 9) row 2: WeekFraction, BlendAngle, BlendPrecipType, SmoothedWeather Sample and SampleRange.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-smoothing.md (ACs 1, 4-20)
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/SmoothedWeather.h>
#include <DraoiHexWorldWeather/Testing/SmoothingTestStates.h>

#include <limits>
#include <math.h>
#include <random>
#include <string.h>
#include <type_traits>

namespace
{
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;

    constexpr float kPiF = 3.14159265358979323846f;
    constexpr float kTwoPiF = 2.0f * kPiF;
    constexpr float kSnowThreshold = 0.3f;

    bool SameBits(float a, float b) { return memcmp(&a, &b, sizeof(float)) == 0; }

    bool SameSample(const SmoothedSample& a, const SmoothedSample& b)
    {
        return SameBits(a.temperature, b.temperature) && SameBits(a.cloudCover, b.cloudCover) &&
               SameBits(a.precipitationIntensity, b.precipitationIntensity) &&
               SameBits(a.windDirection, b.windDirection) && SameBits(a.windSpeed, b.windSpeed) &&
               SameBits(a.snowPack, b.snowPack) && SameBits(a.waterToGround, b.waterToGround) &&
               a.precipitationType == b.precipitationType;
    }

    // Distance on the circle between two angles.
    float CircDist(float a, float b)
    {
        float d = fabsf(a - b);
        return d > kPiF ? kTwoPiF - d : d;
    }

    // Dyadic values so lerp results are exact.
    WT::SmoothCell PrevCell() { WT::SmoothCell c; c.temperature = 0.25f; c.cloudCover = 0.5f; c.precipitation = 0.25f;
                                c.windDirection = 1.0f; c.windSpeed = 0.5f; c.snowPack = 0.5f; c.waterToGround = 0.0f; return c; }
    WT::SmoothCell CurrCell() { WT::SmoothCell c; c.temperature = 0.75f; c.cloudCover = 1.0f; c.precipitation = 0.75f;
                                c.windDirection = 2.0f; c.windSpeed = 1.0f; c.snowPack = 0.0f; c.waterToGround = 1.0f; return c; }

    struct Pair
    {
        WeatherFields prev, curr;
        SmoothedWeather sw;
        Pair(const WT::SmoothCell& p, const WT::SmoothCell& c, uint32_t n = 1)
            : prev(WT::MakeSmoothFields(n, p)), curr(WT::MakeSmoothFields(n, c))
        {
            sw.BindFields(prev, curr, kSnowThreshold, 10);
        }
    };
}

// ---- WeekFraction (AC 1) -------------------------------------------------------------------------------------------

TEST(SmoothedWeatherWeekFraction, ZeroAtTheCommitDay)
{
    EXPECT_EQ(0.0f, WeekFraction(10, 0.0f, 10));
}

TEST(SmoothedWeatherWeekFraction, ThreePointFiveSeventhsAtDayPlusThreeHalf)
{
    EXPECT_EQ(0.5f, WeekFraction(13, 0.5f, 10));   // 3.5 / 7 = 0.5
    EXPECT_FLOAT_EQ(1.0f / 7.0f, WeekFraction(11, 0.0f, 10));
}

TEST(SmoothedWeatherWeekFraction, ClampsToOneAtDaySevenAndBeyond)
{
    EXPECT_EQ(1.0f, WeekFraction(17, 0.0f, 10));
    EXPECT_EQ(1.0f, WeekFraction(18, 0.5f, 10));
    EXPECT_EQ(1.0f, WeekFraction(100000, 0.9f, 10));
}

TEST(SmoothedWeatherWeekFraction, ClampsToZeroBeforeTheCommitWithoutUnsignedWrap)
{
    EXPECT_EQ(0.0f, WeekFraction(9, 0.0f, 10));     // a day before the commit
    EXPECT_EQ(0.0f, WeekFraction(0, 0.0f, 5));      // day 0, later commit: unsigned subtraction would wrap huge
    EXPECT_EQ(0.0f, WeekFraction(0, 0.99f, 1000));
}

TEST(SmoothedWeatherWeekFraction, MemberUsesTheBoundCommitDay)
{
    Pair p(PrevCell(), CurrCell());
    EXPECT_EQ(10u, p.sw.GetCommitDay());
    EXPECT_EQ(0.5f, p.sw.WeekFraction(13, 0.5f));
    EXPECT_EQ(0.0f, p.sw.WeekFraction(3, 0.0f));
}

// ---- BlendAngle (AC 10, 11, 13 helper half) ------------------------------------------------------------------------

TEST(SmoothedWeatherBlendAngle, ThreeFiftyToTenGoesThroughZeroNotOneEighty)
{
    const float deg = kPiF / 180.0f;
    const float r = BlendAngle(350.0f * deg, 10.0f * deg, 0.5f);
    EXPECT_LT(CircDist(r, 0.0f), 1e-6f) << "result " << r;
}

TEST(SmoothedWeatherBlendAngle, TenToThreeFiftyGoesTheShortWayBack)
{
    const float deg = kPiF / 180.0f;
    const float r = BlendAngle(10.0f * deg, 350.0f * deg, 0.25f);   // 10 deg - 5 deg = 5 deg
    EXPECT_NEAR(5.0f * deg, r, 1e-6f);
}

TEST(SmoothedWeatherBlendAngle, ExactReversalGoesCounterClockwiseWithIdenticalBitsEveryCall)
{
    const float ts[] = { 0.1f, 0.25f, 0.5f, 0.75f, 0.9f };
    for (float t : ts)
    {
        const float a = BlendAngle(0.0f, kPiF, t);
        EXPECT_NEAR(t * kPiF, a, 1e-6f) << "ccw from 0 at t=" << t;
        const float b = BlendAngle(kPiF, 0.0f, t);   // delta = -pi: tie goes positive too
        const float expectB = kPiF + t * kPiF;
        EXPECT_NEAR(expectB, b, 1e-5f) << "ccw from pi at t=" << t;
        for (int i = 0; i < 5; ++i)
        {
            EXPECT_TRUE(SameBits(a, BlendAngle(0.0f, kPiF, t)));
            EXPECT_TRUE(SameBits(b, BlendAngle(kPiF, 0.0f, t)));
        }
    }
}

TEST(SmoothedWeatherBlendAngle, TieWindowExactlyPiIsCounterClockwiseAndOneUlpOverIsClockwise)
{
    // delta exactly pi: ccw, so t = 0.5 lands at pi/2.
    EXPECT_NEAR(kPiF * 0.5f, BlendAngle(0.0f, kPiF, 0.5f), 1e-6f);
    // delta one ULP over pi: the short way is clockwise (delta wraps to about -pi), so t = 0.5 lands at 3pi/2.
    const float over = nextafterf(kPiF, 10.0f);
    EXPECT_NEAR(1.5f * kPiF, BlendAngle(0.0f, over, 0.5f), 1e-5f);
    // delta one ULP under pi: ccw.
    const float under = nextafterf(kPiF, 0.0f);
    EXPECT_NEAR(under * 0.5f, BlendAngle(0.0f, under, 0.5f), 1e-6f);
}

TEST(SmoothedWeatherBlendAngle, EndpointsAreExact)
{
    const float angles[] = { 0.0f, 0.1f, 1.0f, kPiF, 4.0f, 6.2f };
    for (float a : angles)
    {
        for (float b : angles)
        {
            EXPECT_TRUE(SameBits(a, BlendAngle(a, b, 0.0f)));
            EXPECT_TRUE(SameBits(b, BlendAngle(a, b, 1.0f)));
        }
    }
}

TEST(SmoothedWeatherBlendAngle, ResultStaysInZeroToTwoPiIncludingAcrossTheWrap)
{
    const float angles[] = { 0.0f, 1e-7f, 0.5f, 1.5f, kPiF, 4.0f, 6.0f, 6.28318f, nextafterf(kTwoPiF, 0.0f) };
    for (float a : angles)
    {
        for (float b : angles)
        {
            for (int i = 0; i <= 20; ++i)
            {
                const float t = static_cast<float>(i) / 20.0f;
                const float r = BlendAngle(a, b, t);
                EXPECT_GE(r, 0.0f) << a << " " << b << " " << t;
                EXPECT_LT(r, kTwoPiF) << a << " " << b << " " << t;
            }
        }
    }
}

// ---- BlendPrecipType (AC 15, 16, 17 helper half, 18) ---------------------------------------------------------------

TEST(SmoothedWeatherBlendPrecip, NeitherEndPrecipitatingGivesNone)
{
    const float ts[] = { 0.0f, 0.3f, 0.5f, 1.0f };
    for (float t : ts)
    {
        EXPECT_EQ(PrecipitationType::None, BlendPrecipType(PrecipitationType::Rain, 0.0f, PrecipitationType::Snow, 0.0f, t));
        EXPECT_EQ(PrecipitationType::None, BlendPrecipType(PrecipitationType::Rain, kPrecipEpsilon, PrecipitationType::Snow, kPrecipEpsilon, t));
    }
}

TEST(SmoothedWeatherBlendPrecip, OneEndPrecipitatingGivesThatEndsTypeAtEveryT)
{
    for (int i = 0; i <= 10; ++i)
    {
        const float t = static_cast<float>(i) / 10.0f;
        EXPECT_EQ(PrecipitationType::Snow, BlendPrecipType(PrecipitationType::Snow, 0.5f, PrecipitationType::Rain, 0.0f, t));
        EXPECT_EQ(PrecipitationType::Rain, BlendPrecipType(PrecipitationType::Snow, 0.0f, PrecipitationType::Rain, 0.5f, t));
    }
}

TEST(SmoothedWeatherBlendPrecip, BothPrecipitatingDifferentTypesFlipAtHalf)
{
    EXPECT_EQ(PrecipitationType::Rain, BlendPrecipType(PrecipitationType::Rain, 0.5f, PrecipitationType::Snow, 0.5f, 0.0f));
    EXPECT_EQ(PrecipitationType::Rain, BlendPrecipType(PrecipitationType::Rain, 0.5f, PrecipitationType::Snow, 0.5f, 0.4999f));
    EXPECT_EQ(PrecipitationType::Snow, BlendPrecipType(PrecipitationType::Rain, 0.5f, PrecipitationType::Snow, 0.5f, 0.5f));
    EXPECT_EQ(PrecipitationType::Snow, BlendPrecipType(PrecipitationType::Rain, 0.5f, PrecipitationType::Snow, 0.5f, 1.0f));
}

TEST(SmoothedWeatherBlendPrecip, IntensityAtOrBelowEpsilonCountsAsNoneButJustAboveCounts)
{
    EXPECT_EQ(PrecipitationType::Snow,
              BlendPrecipType(PrecipitationType::Rain, kPrecipEpsilon, PrecipitationType::Snow, 0.5f, 0.0f));
    EXPECT_EQ(PrecipitationType::Rain,
              BlendPrecipType(PrecipitationType::Rain, nextafterf(kPrecipEpsilon, 1.0f), PrecipitationType::Snow, kPrecipEpsilon, 1.0f));
}

TEST(SmoothedWeatherBlendPrecip, OutputIsAlwaysOneOfTheThreeValuesOverAnExhaustiveTable)
{
    const PrecipitationType types[] = { PrecipitationType::None, PrecipitationType::Rain, PrecipitationType::Snow,
                                        static_cast<PrecipitationType>(7) };
    const float intensities[] = { 0.0f, kPrecipEpsilon, nextafterf(kPrecipEpsilon, 1.0f), 0.5f, 1.0f };
    const float ts[] = { 0.0f, 0.25f, 0.4999f, 0.5f, 0.75f, 1.0f };
    uint32_t cases = 0;
    for (PrecipitationType pt : types)
        for (PrecipitationType ct : types)
            for (float pi : intensities)
                for (float ci : intensities)
                    for (float t : ts)
                    {
                        const PrecipitationType r = BlendPrecipType(pt, pi, ct, ci, t);
                        EXPECT_TRUE(r == PrecipitationType::None || r == PrecipitationType::Rain || r == PrecipitationType::Snow);
                        if (pi <= kPrecipEpsilon && ci <= kPrecipEpsilon) { EXPECT_EQ(PrecipitationType::None, r); }
                        ++cases;
                    }
    EXPECT_EQ(4u * 4u * 5u * 5u * 6u, cases);
}

// ---- SmoothedWeather::BindFields and Sample (AC 4 sample half, 5-9, 12-14, 17, 19) ---------------------------------

TEST(SmoothedWeatherSample, UnboundBeforeBindAndOnCellCountMismatch)
{
    SmoothedWeather sw;
    EXPECT_FALSE(sw.IsBound());
    WeatherFields a = WT::MakeSmoothFields(3), b = WT::MakeSmoothFields(4);
    sw.BindFields(a, b, kSnowThreshold, 5);
    EXPECT_FALSE(sw.IsBound());
    sw.BindFields(a, a, kSnowThreshold, 5);
    EXPECT_TRUE(sw.IsBound());
    EXPECT_EQ(5u, sw.GetCommitDay());
}

TEST(SmoothedWeatherSample, PreviousEqualsCommittedGivesTheCommittedValueAtAnyT)
{
    WeatherFields f = WT::MakeSmoothFields(2, CurrCell());
    SmoothedWeather sw;
    sw.BindFields(f, f, kSnowThreshold, 0);
    for (int i = 0; i <= 10; ++i)
    {
        const SmoothedSample s = sw.Sample(1, static_cast<float>(i) / 10.0f);
        EXPECT_TRUE(SameBits(0.75f, s.temperature));
        EXPECT_TRUE(SameBits(1.0f, s.cloudCover));
        EXPECT_TRUE(SameBits(0.75f, s.precipitationIntensity));
        EXPECT_TRUE(SameBits(2.0f, s.windDirection));
        EXPECT_TRUE(SameBits(1.0f, s.windSpeed));
        EXPECT_TRUE(SameBits(0.0f, s.snowPack));
        EXPECT_TRUE(SameBits(1.0f, s.waterToGround));
    }
}

TEST(SmoothedWeatherSample, TZeroIsPreviousAndTOneIsCommittedBitForBitForAllSevenFields)
{
    // Awkward, non-dyadic values, so an a*(1-t)+b*t form would fail at the ends.
    WT::SmoothCell p, c;
    p.temperature = 0.123456f; p.cloudCover = 0.333333f; p.precipitation = 0.7f; p.windDirection = 0.3f; p.windSpeed = 0.41f;
    p.snowPack = 0.9f; p.waterToGround = 0.017f;
    c.temperature = 0.987654f; c.cloudCover = 0.1f; c.precipitation = 0.2f; c.windDirection = 5.9f; c.windSpeed = 0.77f;
    c.snowPack = 0.05f; c.waterToGround = 0.61f;
    Pair pair(p, c);
    const SmoothedSample s0 = pair.sw.Sample(0, 0.0f), s1 = pair.sw.Sample(0, 1.0f);
    EXPECT_TRUE(SameBits(p.temperature, s0.temperature));
    EXPECT_TRUE(SameBits(p.cloudCover, s0.cloudCover));
    EXPECT_TRUE(SameBits(p.precipitation, s0.precipitationIntensity));
    EXPECT_TRUE(SameBits(p.windDirection, s0.windDirection));
    EXPECT_TRUE(SameBits(p.windSpeed, s0.windSpeed));
    EXPECT_TRUE(SameBits(p.snowPack, s0.snowPack));
    EXPECT_TRUE(SameBits(p.waterToGround, s0.waterToGround));
    EXPECT_TRUE(SameBits(c.temperature, s1.temperature));
    EXPECT_TRUE(SameBits(c.cloudCover, s1.cloudCover));
    EXPECT_TRUE(SameBits(c.precipitation, s1.precipitationIntensity));
    EXPECT_TRUE(SameBits(c.windDirection, s1.windDirection));
    EXPECT_TRUE(SameBits(c.windSpeed, s1.windSpeed));
    EXPECT_TRUE(SameBits(c.snowPack, s1.snowPack));
    EXPECT_TRUE(SameBits(c.waterToGround, s1.waterToGround));
}

TEST(SmoothedWeatherSample, QuarterTIsExactlyTheLerpOfEachScalar)
{
    Pair pair(PrevCell(), CurrCell());
    const SmoothedSample s = pair.sw.Sample(0, 0.25f);
    EXPECT_EQ(0.375f, s.temperature);              // 0.25 + 0.25 * 0.5
    EXPECT_EQ(0.625f, s.cloudCover);               // 0.5 + 0.25 * 0.5
    EXPECT_EQ(0.375f, s.precipitationIntensity);   // 0.25 + 0.25 * 0.5
    EXPECT_EQ(0.375f, s.snowPack);                 // 0.5 + 0.25 * -0.5
    EXPECT_EQ(0.25f, s.waterToGround);             // 0 + 0.25 * 1
    EXPECT_EQ(0.625f, s.windSpeed);                // 0.5 + 0.25 * 0.5
    EXPECT_EQ(1.25f, s.windDirection);             // 1.0 + 0.25 * 1.0 (short arc, no wrap)
    EXPECT_EQ(PrecipitationType::Snow, s.precipitationType);   // previous end (temp 0.25 < 0.3) is snow, t < 0.5
}

TEST(SmoothedWeatherSample, RandomisedInRangePairsNeverLeaveTheFieldRangesNorTheirEnds)
{
    std::mt19937 rng(12345u);   // fixed seed, test only
    std::uniform_real_distribution<float> unit(0.0f, 1.0f), angle(0.0f, kTwoPiF * 0.999999f);
    const uint32_t n = 500;
    WeatherFields p = WT::MakeSmoothFields(n), c = WT::MakeSmoothFields(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        WT::SmoothCell a, b;
        a.temperature = unit(rng); a.cloudCover = unit(rng); a.precipitation = unit(rng); a.windDirection = angle(rng);
        a.windSpeed = unit(rng); a.snowPack = unit(rng); a.waterToGround = unit(rng);
        b.temperature = unit(rng); b.cloudCover = unit(rng); b.precipitation = unit(rng); b.windDirection = angle(rng);
        b.windSpeed = unit(rng); b.snowPack = unit(rng); b.waterToGround = unit(rng);
        WT::SetSmoothCell(p, i, a); WT::SetSmoothCell(c, i, b);
    }
    SmoothedWeather sw;
    sw.BindFields(p, c, kSnowThreshold, 0);
    const float ts[] = { 0.0f, 0.1f, 0.25f, 0.5f, 0.77f, 1.0f };
    auto inRange = [](float v, float a, float b) { return v >= fminf(a, b) && v <= fmaxf(a, b); };
    for (uint32_t i = 0; i < n; ++i)
    {
        for (float t : ts)
        {
            const SmoothedSample s = sw.Sample(i, t);
            EXPECT_TRUE(inRange(s.temperature, p.temperature[i], c.temperature[i]));
            EXPECT_TRUE(inRange(s.cloudCover, p.cloudCover[i], c.cloudCover[i]));
            EXPECT_TRUE(inRange(s.precipitationIntensity, p.precipitation[i], c.precipitation[i]));
            EXPECT_TRUE(inRange(s.windSpeed, p.windSpeed[i], c.windSpeed[i]));
            EXPECT_TRUE(inRange(s.snowPack, p.snowPack[i], c.snowPack[i]));
            EXPECT_TRUE(inRange(s.waterToGround, p.waterToGround[i], c.waterToGround[i]));
            EXPECT_GE(s.windDirection, 0.0f);
            EXPECT_LT(s.windDirection, kTwoPiF);
            EXPECT_GE(s.temperature, 0.0f);
            EXPECT_LE(s.cloudCover, 1.0f);
        }
    }
}

TEST(SmoothedWeatherSample, NoJumpAtTheCommitSampleAtOneEqualsNextPairAtZero)
{
    // Pair 1: A to B. Pair 2: B to C, built from B.
    WT::SmoothCell a = PrevCell(), b = CurrCell(), c;
    c.temperature = 0.1f; c.cloudCover = 0.2f; c.precipitation = 0.0f; c.windDirection = 4.0f; c.windSpeed = 0.3f;
    c.snowPack = 0.6f; c.waterToGround = 0.4f;
    Pair first(a, b), second(b, c);
    EXPECT_TRUE(SameSample(first.sw.Sample(0, 1.0f), second.sw.Sample(0, 0.0f)));
}

TEST(SmoothedWeatherSample, RisingAcrossThreeCommitsNeverExceedsTheLargerEnd)
{
    WT::SmoothCell a, b, c;
    a.temperature = 0.2f; b.temperature = 0.5f; c.temperature = 0.8f;
    a.cloudCover = 0.1f;  b.cloudCover = 0.4f;  c.cloudCover = 0.9f;
    Pair ab(a, b), bc(b, c);
    for (int i = 0; i <= 100; ++i)
    {
        const float t = static_cast<float>(i) / 100.0f;
        const SmoothedSample s1 = ab.sw.Sample(0, t), s2 = bc.sw.Sample(0, t);
        EXPECT_LE(s1.temperature, 0.5f); EXPECT_GE(s1.temperature, 0.2f);
        EXPECT_LE(s2.temperature, 0.8f); EXPECT_GE(s2.temperature, 0.5f);
        EXPECT_LE(s1.cloudCover, 0.4f);  EXPECT_LE(s2.cloudCover, 0.9f);
    }
}

TEST(SmoothedWeatherSample, CalmEndUsesTheOtherEndsDirectionForEveryT)
{
    WT::SmoothCell calm, moving;
    calm.windSpeed = 0.01f; calm.windDirection = 5.0f;     // below kCalmSpeed (0.02)
    moving.windSpeed = 0.5f; moving.windDirection = 1.0f;
    Pair prevCalm(calm, moving), currCalm(moving, calm);
    for (int i = 0; i <= 10; ++i)
    {
        const float t = static_cast<float>(i) / 10.0f;
        EXPECT_EQ(1.0f, prevCalm.sw.Sample(0, t).windDirection) << "t=" << t;   // the moving (committed) end
        EXPECT_EQ(1.0f, currCalm.sw.Sample(0, t).windDirection) << "t=" << t;   // the moving (previous) end
    }
}

TEST(SmoothedWeatherSample, BothEndsCalmUsesTheCommittedEndsDirection)
{
    WT::SmoothCell p, c;
    p.windSpeed = 0.0f; p.windDirection = 5.0f;
    c.windSpeed = 0.01f; c.windDirection = 2.0f;
    Pair pair(p, c);
    for (int i = 0; i <= 4; ++i)
    {
        EXPECT_EQ(2.0f, pair.sw.Sample(0, static_cast<float>(i) / 4.0f).windDirection);
    }
}

TEST(SmoothedWeatherSample, SpeedExactlyAtCalmThresholdIsNotCalm)
{
    WT::SmoothCell p, c;
    p.windSpeed = kCalmSpeed; p.windDirection = 1.0f;
    c.windSpeed = 0.5f; c.windDirection = 2.0f;
    Pair pair(p, c);
    EXPECT_EQ(1.25f, pair.sw.Sample(0, 0.25f).windDirection);   // blended, not snapped
}

TEST(SmoothedWeatherSample, SampleDirectionAlwaysInZeroToTwoPiAcrossTheWrap)
{
    WT::SmoothCell p, c;
    p.windSpeed = 0.5f; c.windSpeed = 0.5f;
    p.windDirection = 6.0f; c.windDirection = 0.5f;
    Pair pair(p, c);
    for (int i = 0; i <= 20; ++i)
    {
        const float d = pair.sw.Sample(0, static_cast<float>(i) / 20.0f).windDirection;
        EXPECT_GE(d, 0.0f);
        EXPECT_LT(d, kTwoPiF);
    }
    // 6.0 to 0.5 is the short way through 2pi: delta = +0.78319, so t = 0.5 is 6.0 + 0.3916 wrapped.
    EXPECT_NEAR(6.0f + 0.5f * (0.5f - 6.0f + kTwoPiF) - kTwoPiF, pair.sw.Sample(0, 0.5f).windDirection, 1e-5f);
}

TEST(SmoothedWeatherSample, SpeedIsTheLerpWhateverTheDirections)
{
    WT::SmoothCell p, c;
    p.windSpeed = 0.25f; p.windDirection = 0.0f;
    c.windSpeed = 0.75f; c.windDirection = kPiF;   // exact reversal
    Pair pair(p, c);
    EXPECT_EQ(0.5f, pair.sw.Sample(0, 0.5f).windSpeed);
    c.windDirection = 0.0f;
    Pair same(p, c);
    EXPECT_EQ(0.5f, same.sw.Sample(0, 0.5f).windSpeed);
}

TEST(SmoothedWeatherSample, SmoothedIntensityAtOrBelowEpsilonGivesNone)
{
    WT::SmoothCell p, c;
    p.precipitation = kPrecipEpsilon; p.temperature = 0.9f;   // at epsilon: counts as none
    c.precipitation = 0.0f; c.temperature = 0.9f;
    Pair a(p, c);
    for (int i = 0; i <= 4; ++i)
    {
        EXPECT_EQ(PrecipitationType::None, a.sw.Sample(0, static_cast<float>(i) / 4.0f).precipitationType);
    }
    WT::SmoothCell rain, dry;
    rain.precipitation = 0.8f; rain.temperature = 0.9f;
    Pair b(rain, dry);
    EXPECT_EQ(PrecipitationType::Rain, b.sw.Sample(0, 0.5f).precipitationType);   // smoothed intensity 0.4
    EXPECT_EQ(PrecipitationType::None, b.sw.Sample(0, 1.0f).precipitationType);   // smoothed intensity 0
}

TEST(SmoothedWeatherSample, TypeIsDerivedFromTemperatureAgainstTheSnowThreshold)
{
    WT::SmoothCell snow, rain;
    snow.precipitation = 0.5f; snow.temperature = 0.1f;   // below 0.3: snow
    rain.precipitation = 0.5f; rain.temperature = 0.6f;   // rain
    Pair pair(snow, rain);
    EXPECT_EQ(PrecipitationType::Snow, pair.sw.Sample(0, 0.0f).precipitationType);
    EXPECT_EQ(PrecipitationType::Snow, pair.sw.Sample(0, 0.4999f).precipitationType);
    EXPECT_EQ(PrecipitationType::Rain, pair.sw.Sample(0, 0.5f).precipitationType);
    EXPECT_EQ(PrecipitationType::Rain, pair.sw.Sample(0, 1.0f).precipitationType);
}

TEST(SmoothedWeatherSample, SnowCoverFollowsTheSmoothedSnowPackAgainstPointOne)
{
    WT::SmoothCell p, c;
    p.snowPack = 0.0f; c.snowPack = 0.2f;
    Pair rising(p, c);
    EXPECT_FALSE(rising.sw.Sample(0, 0.25f).SnowCover());   // 0.05
    EXPECT_FALSE(rising.sw.Sample(0, 0.5f).SnowCover());    // exactly 0.1 is not above
    EXPECT_TRUE(rising.sw.Sample(0, 0.75f).SnowCover());    // 0.15
    WT::SmoothCell covered, bare;
    covered.snowPack = 0.5f; bare.snowPack = 0.0f;
    Pair melting(covered, bare);
    EXPECT_TRUE(melting.sw.Sample(0, 0.0f).SnowCover());
    EXPECT_TRUE(melting.sw.Sample(0, 0.5f).SnowCover());    // 0.25 smoothed
    EXPECT_FALSE(melting.sw.Sample(0, 1.0f).SnowCover());
}

TEST(SmoothedWeatherSample, MoisturePressureAndAnomalyAreNeverRead)
{
    // MakeSmoothFields poisons those three arrays with NaN; a second pair holds finite values there.
    Pair poisoned(PrevCell(), CurrCell());
    Pair finite(PrevCell(), CurrCell());
    for (uint32_t i = 0; i < 1; ++i)
    {
        finite.prev.moisture[i] = 0.5f; finite.prev.pressure[i] = 0.4f; finite.prev.pressureAnomaly[i] = -0.3f;
        finite.curr.moisture[i] = 0.9f; finite.curr.pressure[i] = 0.1f; finite.curr.pressureAnomaly[i] = 0.2f;
    }
    const float ts[] = { 0.0f, 0.25f, 0.5f, 1.0f };
    for (float t : ts)
    {
        EXPECT_TRUE(SameSample(poisoned.sw.Sample(0, t), finite.sw.Sample(0, t)));
    }
}

TEST(SmoothedWeatherSample, TOutsideZeroToOneIsClamped)
{
    Pair pair(PrevCell(), CurrCell());
    EXPECT_TRUE(SameSample(pair.sw.Sample(0, 0.0f), pair.sw.Sample(0, -3.0f)));
    EXPECT_TRUE(SameSample(pair.sw.Sample(0, 1.0f), pair.sw.Sample(0, 5.0f)));
}

// ---- SampleRange and the cost and isolation structure (AC 20) ------------------------------------------------------

static_assert(std::is_same<decltype(&SmoothedWeather::Sample), SmoothedSample (SmoothedWeather::*)(uint32_t, float) const>::value,
              "Sample is const");
static_assert(std::is_same<decltype(&SmoothedWeather::SampleRange),
                           void (SmoothedWeather::*)(uint32_t, uint32_t, float, SmoothedSample*) const>::value,
              "SampleRange is const");
// Two pointers, the commit day and the snow threshold: no container, no lock, no owned field data.
static_assert(sizeof(SmoothedWeather) <= 2 * sizeof(void*) + sizeof(uint64_t) + sizeof(uint64_t),
              "SmoothedWeather holds only two views, a day and a threshold");
static_assert(std::is_trivially_destructible<SmoothedWeather>::value, "no owned container");
static_assert(std::is_trivially_copyable<SmoothedWeather>::value, "no lock or container member");

TEST(SmoothedWeatherRange, EqualsALoopOfSampleBitForBit)
{
    const uint32_t n = 40;
    WeatherFields p = WT::MakeSmoothFields(n), c = WT::MakeSmoothFields(n);
    std::mt19937 rng(777u);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    for (uint32_t i = 0; i < n; ++i)
    {
        WT::SmoothCell a, b;
        a.temperature = unit(rng); a.cloudCover = unit(rng); a.precipitation = unit(rng) * 0.5f; a.windDirection = unit(rng) * 6.0f;
        a.windSpeed = unit(rng); a.snowPack = unit(rng); a.waterToGround = unit(rng);
        b.temperature = unit(rng); b.cloudCover = unit(rng); b.precipitation = unit(rng) * 0.5f; b.windDirection = unit(rng) * 6.0f;
        b.windSpeed = unit(rng); b.snowPack = unit(rng); b.waterToGround = unit(rng);
        WT::SetSmoothCell(p, i, a); WT::SetSmoothCell(c, i, b);
    }
    SmoothedWeather sw;
    sw.BindFields(p, c, kSnowThreshold, 0);
    SmoothedSample out[n];
    sw.SampleRange(0, n, 0.37f, out);
    for (uint32_t i = 0; i < n; ++i)
    {
        EXPECT_TRUE(SameSample(sw.Sample(i, 0.37f), out[i])) << "cell " << i;
    }
}

TEST(SmoothedWeatherRange, WritesOnlyTheRequestedWindowGuardBytesIntact)
{
    const uint32_t n = 10;
    Pair pair(PrevCell(), CurrCell(), n);
    const uint32_t first = 3, count = 4, pad = 2;
    SmoothedSample buffer[pad + count + pad];
    memset(buffer, 0xCD, sizeof(buffer));
    unsigned char before[sizeof(buffer)];
    memcpy(before, buffer, sizeof(buffer));
    pair.sw.SampleRange(first, count, 0.5f, buffer + pad);
    // Guard entries on both sides are untouched.
    EXPECT_EQ(0, memcmp(before, buffer, pad * sizeof(SmoothedSample)));
    EXPECT_EQ(0, memcmp(before + (pad + count) * sizeof(SmoothedSample), buffer + pad + count, pad * sizeof(SmoothedSample)));
    for (uint32_t i = 0; i < count; ++i)
    {
        EXPECT_TRUE(SameSample(pair.sw.Sample(first + i, 0.5f), buffer[pad + i]));
    }
}

TEST(SmoothedWeatherRange, CountZeroWritesNothingAndTheLastCellIsReadable)
{
    const uint32_t n = 6;
    Pair pair(PrevCell(), CurrCell(), n);
    SmoothedSample buffer[2];
    memset(buffer, 0xCD, sizeof(buffer));
    unsigned char before[sizeof(buffer)];
    memcpy(before, buffer, sizeof(buffer));
    pair.sw.SampleRange(2, 0, 0.5f, buffer);
    EXPECT_EQ(0, memcmp(before, buffer, sizeof(buffer)));
    pair.sw.SampleRange(n - 1, 1, 0.5f, buffer);
    EXPECT_TRUE(SameSample(pair.sw.Sample(n - 1, 0.5f), buffer[0]));
}

// ---- Feature 9 row 17: exhaustive pass, edge cases -----------------------------------------------------------------

TEST(SmoothedWeatherEdges, HalfTIsTheExactMidpointOfEveryScalar)
{
    Pair pair(PrevCell(), CurrCell());
    const SmoothedSample s = pair.sw.Sample(0, 0.5f);
    EXPECT_EQ(0.5f, s.temperature);              // (0.25 + 0.75) / 2
    EXPECT_EQ(0.75f, s.cloudCover);              // (0.5 + 1.0) / 2
    EXPECT_EQ(0.5f, s.precipitationIntensity);   // (0.25 + 0.75) / 2
    EXPECT_EQ(0.75f, s.windSpeed);               // (0.5 + 1.0) / 2
    EXPECT_EQ(0.25f, s.snowPack);                // (0.5 + 0.0) / 2
    EXPECT_EQ(0.5f, s.waterToGround);            // (0.0 + 1.0) / 2
    EXPECT_EQ(1.5f, s.windDirection);            // 1.0 to 2.0, short arc
}

TEST(SmoothedWeatherEdges, TOutOfRangeIsClampedForInfinityAndNegativeZeroToo)
{
    Pair pair(PrevCell(), CurrCell());
    const float inf = std::numeric_limits<float>::infinity();
    EXPECT_TRUE(SameSample(pair.sw.Sample(0, 1.0f), pair.sw.Sample(0, inf)));
    EXPECT_TRUE(SameSample(pair.sw.Sample(0, 0.0f), pair.sw.Sample(0, -inf)));
    EXPECT_TRUE(SameSample(pair.sw.Sample(0, 0.0f), pair.sw.Sample(0, -0.0f)));
    EXPECT_TRUE(SameSample(pair.sw.Sample(0, 1.0f), pair.sw.Sample(0, 1.0000001f)));
}

TEST(SmoothedWeatherEdges, OneCellWorldRangeOfOneAndTheOnlyCellIsTheLastCell)
{
    Pair pair(PrevCell(), CurrCell(), 1);
    SmoothedSample out[1];
    pair.sw.SampleRange(0, 1, 0.25f, out);
    EXPECT_TRUE(SameSample(pair.sw.Sample(0, 0.25f), out[0]));
    EXPECT_EQ(0.375f, out[0].temperature);   // 0.25 + 0.25 * 0.5
}

TEST(SmoothedWeatherEdges, EveryCellCalmOnBothEndsUsesTheCommittedDirectionAndLerpsSpeed)
{
    const uint32_t n = 6;
    WeatherFields p = WT::MakeSmoothFields(n), c = WT::MakeSmoothFields(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        WT::SmoothCell a, b;
        a.windSpeed = 0.0f;   a.windDirection = 1.0f;
        b.windSpeed = 0.015f; b.windDirection = 0.5f * static_cast<float>(i);   // below kCalmSpeed 0.02
        WT::SetSmoothCell(p, i, a); WT::SetSmoothCell(c, i, b);
    }
    SmoothedWeather sw;
    sw.BindFields(p, c, kSnowThreshold, 0);
    SmoothedSample out[n];
    sw.SampleRange(0, n, 0.5f, out);
    for (uint32_t i = 0; i < n; ++i)
    {
        EXPECT_EQ(0.5f * static_cast<float>(i), out[i].windDirection) << "cell " << i;
        EXPECT_FLOAT_EQ(0.0075f, out[i].windSpeed) << "cell " << i;
    }
}

TEST(SmoothedWeatherEdges, ReversalAtExactlyPiOnBothEndsGoesCounterClockwiseAtSampleLevel)
{
    WT::SmoothCell north, south;
    north.windDirection = 0.0f; south.windDirection = kPiF;
    Pair forward(north, south), back(south, north);
    EXPECT_NEAR(0.5f * kPiF, forward.sw.Sample(0, 0.5f).windDirection, 1e-6f);   // 0 to pi: through pi/2
    EXPECT_NEAR(1.5f * kPiF, back.sw.Sample(0, 0.5f).windDirection, 1e-5f);      // pi to 0: on through 3pi/2
    EXPECT_EQ(kPiF, forward.sw.Sample(0, 1.0f).windDirection);
    EXPECT_EQ(kPiF, back.sw.Sample(0, 0.0f).windDirection);
}

TEST(SmoothedWeatherEdges, EpsilonEndIsNoneAtTZeroThenTheOtherEndsTypeTakesOver)
{
    WT::SmoothCell faint, heavy;
    faint.precipitation = kPrecipEpsilon; faint.temperature = 0.1f;   // would be snow, but counts as none
    heavy.precipitation = 0.5f;           heavy.temperature = 0.6f;   // rain
    Pair pair(faint, heavy);
    EXPECT_EQ(PrecipitationType::None, pair.sw.Sample(0, 0.0f).precipitationType);
    EXPECT_EQ(PrecipitationType::Rain, pair.sw.Sample(0, 0.25f).precipitationType);   // smoothed 0.125 and only one end on
    EXPECT_EQ(PrecipitationType::Rain, pair.sw.Sample(0, 1.0f).precipitationType);
}
