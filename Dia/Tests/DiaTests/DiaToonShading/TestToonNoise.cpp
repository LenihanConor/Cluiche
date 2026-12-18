// TestToonNoise.cpp - CPU reference of toon/noise.sh (AC 2): fixed-point values, range, continuity.
// The shader must match this reference; the later dx11 readback check reuses NoiseFixedPoints.h.

#include <gtest/gtest.h>
#include <DiaToonShading/Testing/NoiseReference.h>
#include <DiaToonShading/Testing/NoiseFixedPoints.h>

#include <cmath>

using namespace Dia::ToonShading::Reference;

TEST(ToonNoise, HashMatchesFixedValues)
{
    for (const NoiseFixedPoint& p : kNoiseFixedPoints)
    {
        EXPECT_NEAR(p.hash, ToonHash(p.x, p.y), 1e-6f) << p.x << "," << p.y;
    }
}

TEST(ToonNoise, ValueNoiseMatchesFixedValues)
{
    for (const NoiseFixedPoint& p : kNoiseFixedPoints)
    {
        EXPECT_NEAR(p.value, ToonValueNoise(p.x, p.y), 1e-4f) << p.x << "," << p.y;
    }
}

TEST(ToonNoise, FbmMatchesFixedValues)
{
    for (const NoiseFixedPoint& p : kNoiseFixedPoints)
    {
        EXPECT_NEAR(p.fbm, ToonFbm(p.x, p.y, kNoiseFixedOctaves, kNoiseFixedLacunarity, kNoiseFixedGain), 1e-4f) << p.x << "," << p.y;
    }
}

TEST(ToonNoise, RidgedMatchesFixedValues)
{
    for (const NoiseFixedPoint& p : kNoiseFixedPoints)
    {
        EXPECT_NEAR(p.ridged, ToonRidged(p.x, p.y, kNoiseFixedOctaves, kNoiseFixedLacunarity, kNoiseFixedGain), 1e-4f) << p.x << "," << p.y;
    }
}

TEST(ToonNoise, HashIsDeterministicAndInRange)
{
    for (int y = -20; y < 20; ++y)
    {
        for (int x = -20; x < 20; ++x)
        {
            const float h = ToonHash(static_cast<float>(x), static_cast<float>(y));
            EXPECT_GE(h, 0.0f);
            EXPECT_LT(h, 1.0f);
            EXPECT_EQ(h, ToonHash(static_cast<float>(x), static_cast<float>(y)));
        }
    }
}

TEST(ToonNoise, HashUsesFloorOfInput)
{
    EXPECT_EQ(ToonHash(3.0f, 4.0f), ToonHash(3.9f, 4.5f));
    EXPECT_EQ(ToonHash(-1.0f, -1.0f), ToonHash(-0.5f, -0.1f));
    EXPECT_NE(ToonHash(3.0f, 4.0f), ToonHash(4.0f, 3.0f));
}

TEST(ToonNoise, ValueNoiseEqualsHashAtLatticePoints)
{
    EXPECT_NEAR(ToonHash(5.0f, -7.0f), ToonValueNoise(5.0f, -7.0f), 1e-6f);
}

TEST(ToonNoise, ValueNoiseInUnitRangeOverSweep)
{
    for (int i = 0; i < 4000; ++i)
    {
        const float v = ToonValueNoise(-30.0f + i * 0.0173f, 11.0f - i * 0.0291f);
        EXPECT_GE(v, 0.0f);
        EXPECT_LE(v, 1.0f);
    }
}

TEST(ToonNoise, ValueNoiseIsContinuous)
{
    const float step = 0.001f;
    for (int i = 0; i < 4000; ++i)
    {
        const float x = -20.0f + i * 0.0097f;
        const float y = 5.0f + i * 0.0053f;
        EXPECT_NEAR(ToonValueNoise(x, y), ToonValueNoise(x + step, y), 0.01f);
        EXPECT_NEAR(ToonValueNoise(x, y), ToonValueNoise(x, y + step), 0.01f);
    }
}

TEST(ToonNoise, FbmWithOneOctaveEqualsValueNoise)
{
    for (const NoiseFixedPoint& p : kNoiseFixedPoints)
    {
        EXPECT_NEAR(ToonValueNoise(p.x, p.y), ToonFbm(p.x, p.y, 1, 2.0f, 0.5f), 1e-6f);
    }
}

TEST(ToonNoise, FbmInUnitRangeAndOctaveCountClamped)
{
    for (int i = 0; i < 2000; ++i)
    {
        const float x = -15.0f + i * 0.0211f, y = 8.0f - i * 0.0137f;
        const float f = ToonFbm(x, y, 8, 2.0f, 0.5f);
        EXPECT_GE(f, 0.0f);
        EXPECT_LE(f, 1.0f);
    }
    // Octave counts above the compile-time maximum behave as the maximum.
    EXPECT_EQ(ToonFbm(1.3f, 2.7f, kToonFbmMaxOctaves, 2.0f, 0.5f), ToonFbm(1.3f, 2.7f, 50, 2.0f, 0.5f));
}

TEST(ToonNoise, FbmWithZeroOctavesIsHalf)
{
    EXPECT_EQ(0.5f, ToonFbm(1.3f, 2.7f, 0, 2.0f, 0.5f));
}

TEST(ToonNoise, FbmIsContinuous)
{
    for (int i = 0; i < 2000; ++i)
    {
        const float x = -9.0f + i * 0.0113f, y = 3.0f + i * 0.0071f;
        // Max slope scales with lacunarity^octaves; a 0.001 step stays well under 0.05.
        EXPECT_NEAR(ToonFbm(x, y, 4, 2.0f, 0.5f), ToonFbm(x + 0.001f, y, 4, 2.0f, 0.5f), 0.05f);
    }
}

TEST(ToonNoise, RidgedStaysInUnitRangeOverDenseSweep)
{
    float lo = 1.0f, hi = 0.0f;
    for (int j = 0; j < 200; ++j)
    {
        for (int i = 0; i < 200; ++i)
        {
            const float r = ToonRidged(-25.0f + i * 0.251f, -25.0f + j * 0.263f, 6, 2.1f, 0.55f);
            EXPECT_GE(r, 0.0f);
            EXPECT_LE(r, 1.0f);
            if (r < lo) lo = r;
            if (r > hi) hi = r;
        }
    }
    EXPECT_GT(hi - lo, 0.3f);
}

TEST(ToonNoise, RidgedWithZeroOctavesIsZero)
{
    EXPECT_EQ(0.0f, ToonRidged(1.3f, 2.7f, 0, 2.0f, 0.5f));
}

TEST(ToonNoise, RidgedIsContinuous)
{
    for (int i = 0; i < 2000; ++i)
    {
        const float x = -9.0f + i * 0.0113f, y = 3.0f + i * 0.0071f;
        EXPECT_NEAR(ToonRidged(x, y, 4, 2.0f, 0.5f), ToonRidged(x + 0.001f, y, 4, 2.0f, 0.5f), 0.1f);
    }
}
