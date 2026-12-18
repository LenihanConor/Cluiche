// TestHeightAt.cpp - CPU reference for the heightfield displacement sampling (AC 7):
// bilinear, texel centres at (i + 0.5) / texelsPerUnit, zero outside, clamp inside the
// half-texel border, safe on invalid input.

#include <gtest/gtest.h>
#include <DiaBgfx3D/HeightfieldMesh.h>

#include <cmath>
#include <limits>

using namespace Dia::Bgfx3D;

namespace
{
    // 4 x 3 field, 2 texels per unit => extent 2 x 1.5 world units.
    const float kH[12] = {
        0.0f, 1.0f, 2.0f, 3.0f,
        4.0f, 5.0f, 6.0f, 7.0f,
        8.0f, 9.0f, 10.0f, 11.0f };
    const uint32_t kW = 4;
    const uint32_t kHt = 3;
    const float kTpu = 2.0f;

    float At(float x, float y) { return HeightAt(kH, kW, kHt, kTpu, x, y); }
    float Centre(uint32_t i) { return (static_cast<float>(i) + 0.5f) / kTpu; }
}

TEST(HeightAt, TexelCentresReturnTexelValue)
{
    for (uint32_t j = 0; j < kHt; ++j)
        for (uint32_t i = 0; i < kW; ++i)
        {
            const float expected = kH[j * kW + i];
            EXPECT_NEAR(At(Centre(i), Centre(j)), expected, 1e-3f * (std::fabs(expected) + 1.0f));
        }
}

TEST(HeightAt, MidpointsAreBilinear)
{
    // Between two texels in x.
    EXPECT_NEAR(At((Centre(1) + Centre(2)) * 0.5f, Centre(0)), 1.5f, 1e-5f);
    // Between two texels in y.
    EXPECT_NEAR(At(Centre(1), (Centre(0) + Centre(1)) * 0.5f), 3.0f, 1e-5f);
    // Middle of four texels: average of 1, 2, 5, 6.
    EXPECT_NEAR(At((Centre(1) + Centre(2)) * 0.5f, (Centre(0) + Centre(1)) * 0.5f), 3.5f, 1e-5f);
    // Quarter way in x between 5 and 6.
    EXPECT_NEAR(At(Centre(1) + 0.25f * (Centre(2) - Centre(1)), Centre(1)), 5.25f, 1e-5f);
}

TEST(HeightAt, ZeroOutsideEveryEdge)
{
    const float w = kW / kTpu;    // 2.0
    const float h = kHt / kTpu;   // 1.5
    const float eps = 1e-3f;
    EXPECT_FLOAT_EQ(At(-eps, 0.5f), 0.0f);
    EXPECT_FLOAT_EQ(At(0.5f, -eps), 0.0f);
    EXPECT_FLOAT_EQ(At(w, 0.5f), 0.0f);
    EXPECT_FLOAT_EQ(At(0.5f, h), 0.0f);
    EXPECT_FLOAT_EQ(At(w + eps, 0.5f), 0.0f);
    EXPECT_FLOAT_EQ(At(0.5f, h + eps), 0.0f);
}

TEST(HeightAt, JustInsideEveryEdgeClampsToEdgeTexel)
{
    const float w = kW / kTpu;
    const float h = kHt / kTpu;
    const float eps = 1e-3f;
    // Left edge, row 1: texel (0,1) = 4.
    EXPECT_NEAR(At(eps, Centre(1)), 4.0f, 1e-3f);
    // Right edge, row 1: texel (3,1) = 7.
    EXPECT_NEAR(At(w - eps, Centre(1)), 7.0f, 1e-3f);
    // Top edge, column 1: texel (1,0) = 1.
    EXPECT_NEAR(At(Centre(1), eps), 1.0f, 1e-3f);
    // Bottom edge, column 1: texel (1,2) = 9.
    EXPECT_NEAR(At(Centre(1), h - eps), 9.0f, 1e-3f);
    // Corners.
    EXPECT_NEAR(At(eps, eps), 0.0f, 1e-3f);
    EXPECT_NEAR(At(w - eps, h - eps), 11.0f, 1e-3f);
    // Exactly on the origin is inside.
    EXPECT_NEAR(At(0.0f, 0.0f), 0.0f, 1e-5f);
}

TEST(HeightAt, InvalidInputReturnsZero)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    EXPECT_FLOAT_EQ(HeightAt(nullptr, kW, kHt, kTpu, 0.5f, 0.5f), 0.0f);
    EXPECT_FLOAT_EQ(HeightAt(kH, 0, kHt, kTpu, 0.5f, 0.5f), 0.0f);
    EXPECT_FLOAT_EQ(HeightAt(kH, kW, 0, kTpu, 0.5f, 0.5f), 0.0f);
    EXPECT_FLOAT_EQ(HeightAt(kH, kW, kHt, 0.0f, 0.5f, 0.5f), 0.0f);
    EXPECT_FLOAT_EQ(HeightAt(kH, kW, kHt, -1.0f, 0.5f, 0.5f), 0.0f);
    EXPECT_FLOAT_EQ(HeightAt(kH, kW, kHt, nan, 0.5f, 0.5f), 0.0f);
    EXPECT_FLOAT_EQ(At(nan, 0.5f), 0.0f);
    EXPECT_FLOAT_EQ(At(0.5f, nan), 0.0f);
    EXPECT_FLOAT_EQ(At(inf, 0.5f), 0.0f);
    EXPECT_FLOAT_EQ(At(0.5f, -inf), 0.0f);
}

TEST(HeightAt, SingleTexelFieldIsConstant)
{
    const float one[1] = { 7.0f };
    EXPECT_FLOAT_EQ(HeightAt(one, 1, 1, 1.0f, 0.1f, 0.9f), 7.0f);
    EXPECT_FLOAT_EQ(HeightAt(one, 1, 1, 1.0f, 1.0f, 0.5f), 0.0f);
}
