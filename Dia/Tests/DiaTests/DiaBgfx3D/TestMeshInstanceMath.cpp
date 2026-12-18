// TestMeshInstanceMath.cpp - CPU reference of vs_mesh_instanced.sc (Feature G, AC 3 and AC 4 maths).
// Convention: model = T * Ry(yaw) * S(scale); Ry right-handed about +Y, so yaw pi/2 maps local +X to world -Z.

#include <gtest/gtest.h>
#include <DiaBgfx3D/MeshInstanceMath.h>

#include <cmath>

using namespace Dia::Bgfx3D;

namespace
{
    constexpr float kPi = 3.14159265358979f;

    MeshInstance Make(float x, float y, float z, float scale, float yaw, uint32_t tint = 0xFFFFFFFFu)
    {
        MeshInstance i = MeshInstance{};
        i.x = x; i.y = y; i.z = z; i.scale = scale; i.yaw = yaw; i.tint = tint;
        return i;
    }
}

TEST(MeshInstanceMath, YawZeroIsTranslatePlusScale)
{
    float out[3];
    InstanceTransformPoint(Make(10.0f, 20.0f, 30.0f, 2.0f, 0.0f), 1.0f, 2.0f, 3.0f, out);
    EXPECT_NEAR(out[0], 12.0f, 1e-5f);
    EXPECT_NEAR(out[1], 24.0f, 1e-5f);
    EXPECT_NEAR(out[2], 36.0f, 1e-5f);
}

TEST(MeshInstanceMath, YawHalfPiMapsPlusXToMinusZ)
{
    float out[3];
    InstanceTransformPoint(Make(0.0f, 0.0f, 0.0f, 1.0f, kPi * 0.5f), 1.0f, 0.0f, 0.0f, out);
    EXPECT_NEAR(out[0], 0.0f, 1e-5f);
    EXPECT_NEAR(out[1], 0.0f, 1e-5f);
    EXPECT_NEAR(out[2], -1.0f, 1e-5f);
}

TEST(MeshInstanceMath, YawHalfPiMapsPlusZToPlusX)
{
    float out[3];
    InstanceTransformPoint(Make(0.0f, 0.0f, 0.0f, 1.0f, kPi * 0.5f), 0.0f, 0.0f, 1.0f, out);
    EXPECT_NEAR(out[0], 1.0f, 1e-5f);
    EXPECT_NEAR(out[2], 0.0f, 1e-5f);
}

TEST(MeshInstanceMath, YawLeavesYUnchanged)
{
    float out[3];
    InstanceTransformPoint(Make(0.0f, 0.0f, 0.0f, 1.0f, 1.234f), 0.0f, 5.0f, 0.0f, out);
    EXPECT_NEAR(out[0], 0.0f, 1e-5f);
    EXPECT_NEAR(out[1], 5.0f, 1e-5f);
    EXPECT_NEAR(out[2], 0.0f, 1e-5f);
}

TEST(MeshInstanceMath, ScaleAppliesBeforeYawAndTranslation)
{
    // local (1,0,0) * 3 = (3,0,0); yaw pi/2 -> (0,0,-3); translate (100,0,0) -> (100,0,-3).
    float out[3];
    InstanceTransformPoint(Make(100.0f, 0.0f, 0.0f, 3.0f, kPi * 0.5f), 1.0f, 0.0f, 0.0f, out);
    EXPECT_NEAR(out[0], 100.0f, 1e-4f);
    EXPECT_NEAR(out[1], 0.0f, 1e-4f);
    EXPECT_NEAR(out[2], -3.0f, 1e-4f);
}

TEST(MeshInstanceMath, NormalRotatesByYaw)
{
    float out[3];
    InstanceTransformNormal(Make(5.0f, 5.0f, 5.0f, 1.0f, kPi * 0.5f), 1.0f, 0.0f, 0.0f, out);
    EXPECT_NEAR(out[0], 0.0f, 1e-5f);
    EXPECT_NEAR(out[1], 0.0f, 1e-5f);
    EXPECT_NEAR(out[2], -1.0f, 1e-5f);
}

TEST(MeshInstanceMath, NormalStaysUnitLengthUnderScale)
{
    float out[3];
    InstanceTransformNormal(Make(0.0f, 0.0f, 0.0f, 7.5f, 0.6f), 0.0f, 1.0f, 0.0f, out);
    EXPECT_NEAR(out[0], 0.0f, 1e-5f);
    EXPECT_NEAR(out[1], 1.0f, 1e-5f);
    EXPECT_NEAR(out[2], 0.0f, 1e-5f);

    InstanceTransformNormal(Make(0.0f, 0.0f, 0.0f, 7.5f, 0.6f), 1.0f, 1.0f, 1.0f, out);
    const float len = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    EXPECT_NEAR(len, 1.0f, 1e-5f);
    EXPECT_NEAR(out[1], 1.0f / std::sqrt(3.0f), 1e-5f);
}

TEST(MeshInstanceMath, TintWhiteIsIdentity)
{
    const float v[4] = { 0.25f, 0.5f, 0.75f, 1.0f };
    float out[4];
    MultiplyTint(v, 0xFFFFFFFFu, out);
    EXPECT_NEAR(out[0], 0.25f, 1e-6f);
    EXPECT_NEAR(out[1], 0.5f, 1e-6f);
    EXPECT_NEAR(out[2], 0.75f, 1e-6f);
    EXPECT_NEAR(out[3], 1.0f, 1e-6f);
}

TEST(MeshInstanceMath, UnpackTintChannelOrderIsRgba)
{
    float out[4];
    UnpackTint(0x80402010u, out); // a=0x80 b=0x40 g=0x20 r=0x10
    EXPECT_NEAR(out[0], 16.0f / 255.0f, 1e-6f);
    EXPECT_NEAR(out[1], 32.0f / 255.0f, 1e-6f);
    EXPECT_NEAR(out[2], 64.0f / 255.0f, 1e-6f);
    EXPECT_NEAR(out[3], 128.0f / 255.0f, 1e-6f);
}

TEST(MeshInstanceMath, TintMultipliesPerChannel)
{
    const float v[4] = { 1.0f, 0.5f, 1.0f, 1.0f };
    float out[4];
    MultiplyTint(v, 0xFF808080u, out); // r=g=b=0x80 -> 0.502, a=1
    EXPECT_NEAR(out[0], 0.50196f, 1e-4f);
    EXPECT_NEAR(out[1], 0.25098f, 1e-4f);
    EXPECT_NEAR(out[2], 0.50196f, 1e-4f);
    EXPECT_NEAR(out[3], 1.0f, 1e-6f);
}

TEST(MeshInstanceMath, TintAlphaIsIncluded)
{
    const float v[4] = { 1.0f, 1.0f, 1.0f, 0.5f };
    float out[4];
    MultiplyTint(v, 0x80FFFFFFu, out); // alpha 0x80
    EXPECT_NEAR(out[0], 1.0f, 1e-6f);
    EXPECT_NEAR(out[3], 0.5f * 128.0f / 255.0f, 1e-5f);
}

TEST(MeshInstanceMath, TintZeroGivesZeros)
{
    const float v[4] = { 0.9f, 0.8f, 0.7f, 1.0f };
    float out[4];
    MultiplyTint(v, 0u, out);
    EXPECT_EQ(out[0], 0.0f);
    EXPECT_EQ(out[1], 0.0f);
    EXPECT_EQ(out[2], 0.0f);
    EXPECT_EQ(out[3], 0.0f);
}
