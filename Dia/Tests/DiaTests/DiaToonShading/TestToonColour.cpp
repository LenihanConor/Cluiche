// TestToonColour.cpp - CPU reference of toon/colour.sh (AC 3): blends, sRGB, saturation, lightness.

#include <gtest/gtest.h>
#include <DiaToonShading/Testing/ColourReference.h>

#include <cmath>

using namespace Dia::ToonShading::Reference;

namespace
{
    const float kTol = 1.0f / 255.0f;
    const ToonRgb kSamples[] = {
        { 0.8f, 0.1f, 0.1f }, { 0.1f, 0.7f, 0.2f }, { 0.2f, 0.3f, 0.9f }, { 0.9f, 0.85f, 0.2f },
        { 0.5f, 0.5f, 0.5f }, { 0.05f, 0.4f, 0.35f }, { 1.0f, 0.0f, 0.5f },
    };

    float Lightness(const ToonRgb& c)
    {
        return 0.5f * (std::fmax(c.r, std::fmax(c.g, c.b)) + std::fmin(c.r, std::fmin(c.g, c.b)));
    }
    void ExpectRgb(const ToonRgb& e, const ToonRgb& a, float tol)
    {
        EXPECT_NEAR(e.r, a.r, tol);
        EXPECT_NEAR(e.g, a.g, tol);
        EXPECT_NEAR(e.b, a.b, tol);
    }
}

TEST(ToonColour, ScreenOfHalfGreyIsThreeQuarters)
{
    const ToonRgb c = ToonBlendScreen({ 0.5f, 0.5f, 0.5f }, { 0.5f, 0.5f, 0.5f });
    ExpectRgb({ 0.75f, 0.75f, 0.75f }, c, kTol);
}

TEST(ToonColour, MultiplyOfHalfGreyIsQuarter)
{
    const ToonRgb c = ToonBlendMultiply({ 0.5f, 0.5f, 0.5f }, { 0.5f, 0.5f, 0.5f });
    ExpectRgb({ 0.25f, 0.25f, 0.25f }, c, kTol);
}

TEST(ToonColour, BlendsMatchFormulaPerChannel)
{
    const ToonRgb a = { 0.2f, 0.6f, 0.9f }, b = { 0.7f, 0.3f, 0.1f };
    ExpectRgb({ 1 - 0.8f * 0.3f, 1 - 0.4f * 0.7f, 1 - 0.1f * 0.9f }, ToonBlendScreen(a, b), kTol);
    ExpectRgb({ 0.14f, 0.18f, 0.09f }, ToonBlendMultiply(a, b), kTol);
}

TEST(ToonColour, BlendIdentities)
{
    const ToonRgb a = { 0.2f, 0.6f, 0.9f };
    ExpectRgb(a, ToonBlendScreen(a, { 0, 0, 0 }), kTol);
    ExpectRgb({ 1, 1, 1 }, ToonBlendScreen(a, { 1, 1, 1 }), kTol);
    ExpectRgb(a, ToonBlendMultiply(a, { 1, 1, 1 }), kTol);
    ExpectRgb({ 0, 0, 0 }, ToonBlendMultiply(a, { 0, 0, 0 }), kTol);
}

TEST(ToonColour, SrgbRoundTripWithinTolerance)
{
    for (int i = 0; i <= 1000; ++i)
    {
        const float v = i / 1000.0f;
        EXPECT_NEAR(v, ToonLinearToSrgb(ToonSrgbToLinear(v)), 1e-5f) << v;
    }
}

TEST(ToonColour, SrgbKnownValues)
{
    EXPECT_NEAR(0.0f, ToonSrgbToLinear(0.0f), 1e-7f);
    EXPECT_NEAR(1.0f, ToonSrgbToLinear(1.0f), 1e-6f);
    EXPECT_NEAR(0.2140411f, ToonSrgbToLinear(0.5f), 1e-5f);
    EXPECT_NEAR(0.04045f / 12.92f, ToonSrgbToLinear(0.04045f), 1e-6f);
    EXPECT_NEAR(0.7353569f, ToonLinearToSrgb(0.5f), 1e-5f);
}

TEST(ToonColour, SrgbVectorAppliesPerChannel)
{
    const ToonRgb c = ToonSrgbToLinear(ToonRgb{ 0.1f, 0.5f, 0.9f });
    EXPECT_FLOAT_EQ(ToonSrgbToLinear(0.1f), c.r);
    EXPECT_FLOAT_EQ(ToonSrgbToLinear(0.5f), c.g);
    EXPECT_FLOAT_EQ(ToonSrgbToLinear(0.9f), c.b);
}

TEST(ToonColour, SaturationZeroIsIdentity)
{
    for (const ToonRgb& c : kSamples)
    {
        ExpectRgb(c, ToonSaturate(c, 0.0f), 1e-6f);
    }
}

TEST(ToonColour, SaturationOfGreyStaysGrey)
{
    for (float amount : { -1.0f, -0.3f, 0.4f, 1.0f })
    {
        const ToonRgb c = ToonSaturate({ 0.4f, 0.4f, 0.4f }, amount);
        ExpectRgb({ 0.4f, 0.4f, 0.4f }, c, 1e-6f);
    }
}

TEST(ToonColour, NegativeSaturationFullyDesaturatesToLightness)
{
    for (const ToonRgb& c : kSamples)
    {
        const float l = Lightness(c);
        ExpectRgb({ l, l, l }, ToonSaturate(c, -1.0f), 1e-5f);
    }
}

TEST(ToonColour, SaturationKeepsLightnessAndRaisesChroma)
{
    const ToonRgb c = { 0.5f, 0.35f, 0.3f };
    const ToonRgb up = ToonSaturate(c, 0.2f);
    EXPECT_NEAR(Lightness(c), Lightness(up), 1e-5f);
    const float chromaBefore = std::fmax(c.r, std::fmax(c.g, c.b)) - std::fmin(c.r, std::fmin(c.g, c.b));
    const float chromaAfter = std::fmax(up.r, std::fmax(up.g, up.b)) - std::fmin(up.r, std::fmin(up.g, up.b));
    EXPECT_GT(chromaAfter, chromaBefore);
}

TEST(ToonColour, SaturationOutputStaysInUnitRange)
{
    for (const ToonRgb& c : kSamples)
    {
        for (float amount : { -2.0f, -0.5f, 0.5f, 2.0f })
        {
            const ToonRgb o = ToonSaturate(c, amount);
            for (float v : { o.r, o.g, o.b })
            {
                EXPECT_GE(v, -1e-5f);
                EXPECT_LE(v, 1.0f + 1e-5f);
            }
        }
    }
}

TEST(ToonColour, LightnessZeroIsIdentity)
{
    for (const ToonRgb& c : kSamples)
    {
        ExpectRgb(c, ToonLightness(c, 0.0f), 1e-6f);
    }
}

TEST(ToonColour, LightnessChangeIsMonotonic)
{
    const ToonRgb c = { 0.6f, 0.3f, 0.2f };
    float prev = -1.0f;
    for (int i = -9; i <= 9; ++i)
    {
        const float l = Lightness(ToonLightness(c, i * 0.04f));
        EXPECT_GT(l, prev) << i;
        prev = l;
    }
}

TEST(ToonColour, LightnessChangeShiftsLightnessByAmount)
{
    const ToonRgb c = { 0.6f, 0.3f, 0.2f };
    EXPECT_NEAR(Lightness(c) + 0.1f, Lightness(ToonLightness(c, 0.1f)), 1e-5f);
    EXPECT_NEAR(Lightness(c) - 0.1f, Lightness(ToonLightness(c, -0.1f)), 1e-5f);
}

TEST(ToonColour, LightnessExtremesClampToBlackAndWhite)
{
    ExpectRgb({ 1, 1, 1 }, ToonLightness({ 0.6f, 0.3f, 0.2f }, 1.0f), 1e-6f);
    ExpectRgb({ 0, 0, 0 }, ToonLightness({ 0.6f, 0.3f, 0.2f }, -1.0f), 1e-6f);
}

TEST(ToonColour, LightnessOfGreyShiftsUniformly)
{
    ExpectRgb({ 0.6f, 0.6f, 0.6f }, ToonLightness({ 0.5f, 0.5f, 0.5f }, 0.1f), 1e-6f);
}
