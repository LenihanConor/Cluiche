// TestSpriteMath.cpp - CPU reference of the Instanced Sprites shader maths (AC 5, 6, 7, 10) and
// the instance lane packing. These verify the reference maths, not the shader text itself.

#include <gtest/gtest.h>
#include <DiaBgfx3D/SpriteMath.h>

#include <cmath>
#include <cstring>

using namespace Dia::Bgfx3D;

namespace
{
    SpriteRgba C(float r, float g, float b, float a = 1.0f) { SpriteRgba c; c.r = r; c.g = g; c.b = b; c.a = a; return c; }
    SpriteVec3 V(float x, float y, float z) { SpriteVec3 v; v.x = x; v.y = y; v.z = z; return v; }
    float Dot(const SpriteVec3& a, const SpriteVec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    float Len(const SpriteVec3& a) { return std::sqrt(Dot(a, a)); }
    const float kTol = 2.0f / 255.0f;

    const SpriteRgba kPrimary = C(0.8f, 0.1f, 0.1f), kSecondary = C(0.1f, 0.7f, 0.2f), kAccent = C(0.2f, 0.3f, 0.9f), kInk = C(0.125f, 0.14f, 0.16f);

    void ExpectRgb(const SpriteRgba& a, const SpriteRgba& e)
    {
        EXPECT_NEAR(e.r, a.r, kTol); EXPECT_NEAR(e.g, a.g, kTol); EXPECT_NEAR(e.b, a.b, kTol);
    }
}

TEST(SpriteMath, DecodePaletteMapsPureMaskChannels)
{
    ExpectRgb(DecodePalette(C(1, 0, 0, 0.7f), kPrimary, kSecondary, kAccent, kInk), kPrimary);
    ExpectRgb(DecodePalette(C(0, 1, 0), kPrimary, kSecondary, kAccent, kInk), kSecondary);
    ExpectRgb(DecodePalette(C(0, 0, 1), kPrimary, kSecondary, kAccent, kInk), kAccent);
    ExpectRgb(DecodePalette(C(0, 0, 0), kPrimary, kSecondary, kAccent, kInk), kInk);
}

TEST(SpriteMath, DecodePaletteAlphaPassesThrough)
{
    EXPECT_NEAR(0.7f, DecodePalette(C(1, 0, 0, 0.7f), kPrimary, kSecondary, kAccent, kInk).a, 1e-6f);
    EXPECT_NEAR(0.0f, DecodePalette(C(0, 0, 0, 0.0f), kPrimary, kSecondary, kAccent, kInk).a, 1e-6f);
}

TEST(SpriteMath, DecodePaletteSameMaskTwoPalettesDifferentColourSameAlpha)
{
    const SpriteRgba mask = C(0.6f, 0.3f, 0.1f, 0.5f);
    const SpriteRgba a = DecodePalette(mask, kPrimary, kSecondary, kAccent, kInk);
    const SpriteRgba b = DecodePalette(mask, kAccent, kPrimary, kSecondary, kInk);
    EXPECT_GT(std::fabs(a.r - b.r) + std::fabs(a.g - b.g) + std::fabs(a.b - b.b), 0.1f);
    EXPECT_FLOAT_EQ(a.a, b.a);
}

TEST(SpriteMath, DirectColourFlagIsBit4AndDistinct)
{
    EXPECT_EQ(16u, static_cast<unsigned>(kSpriteFlagDirectColour));
    EXPECT_EQ(0u, kSpriteFlagDirectColour & (kSpriteFlagRigid | kSpriteFlagFlipX | kSpriteFlagUsePaletteTable | kSpriteFlagGroundAligned));
}

TEST(SpriteMath, DirectColourWhiteTintLeavesTexelUnchanged)
{
    const SpriteRgba o = DecodeDirectColour(C(0.3f, 0.6f, 0.9f, 0.5f), UnpackRgba8(0xFFFFFFFFu));
    ExpectRgb(o, C(0.3f, 0.6f, 0.9f));
    EXPECT_NEAR(0.5f, o.a, 1e-6f);
}

TEST(SpriteMath, DirectColourTintMultipliesPerChannel)
{
    const SpriteRgba o = DecodeDirectColour(C(0.8f, 0.6f, 0.4f, 1.0f), C(0.5f, 1.0f, 0.25f, 0.5f));
    ExpectRgb(o, C(0.4f, 0.6f, 0.1f));
    EXPECT_NEAR(0.5f, o.a, 1e-6f);
}

TEST(SpriteMath, DirectColourBlackStaysBlackNoInk)
{
    ExpectRgb(DecodeDirectColour(C(0, 0, 0), UnpackRgba8(0xFFFFFFFFu)), C(0, 0, 0));
    // The masked path would have substituted ink for the same texel.
    EXPECT_GT(DecodePalette(C(0, 0, 0), kPrimary, kSecondary, kAccent, kInk).g, 0.0f);
}

TEST(SpriteMath, DirectColourIgnoresPaletteTableFlag)
{
    const uint32_t table[3] = { 0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u };
    SpriteInstance inst = {};
    inst.flags = kSpriteFlagUsePaletteTable | kSpriteFlagDirectColour;
    inst.primary = 0x80FF8040u; // would be an invalid table index; must be read as a tint, not an index
    const SpritePaletteSlots s = ResolvePaletteSlots(inst, table, 1, 0xFF202020u);
    EXPECT_FALSE(s.wasInvalid);
    ExpectRgb(s.primary, UnpackRgba8(inst.primary));
}

TEST(SpriteMath, NonDirectInstancesStillUsePaletteTable)
{
    const uint32_t table[3] = { 0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u };
    SpriteInstance inst = {};
    inst.flags = kSpriteFlagUsePaletteTable;
    inst.primary = 0;
    const SpritePaletteSlots s = ResolvePaletteSlots(inst, table, 1, 0xFF202020u);
    ExpectRgb(s.primary, UnpackRgba8(table[0]));
    ExpectRgb(s.accent, UnpackRgba8(table[2]));
}

TEST(SpriteMath, CutoutPassesAtOrAboveCutoff)
{
    EXPECT_TRUE(CutoutPasses(0.5f, 0.5f));
    EXPECT_FALSE(CutoutPasses(0.49f, 0.5f));
}

TEST(SpriteMath, BillboardUprightBlendOneIsWorldUpExactly)
{
    const float a = 55.0f * 3.14159265f / 180.0f;
    const SpriteBillboardAxes ax = BillboardAxes(V(1, 0, 0), V(0, std::cos(a), -std::sin(a)), V(0, 1, 0), 1.0f);
    EXPECT_FLOAT_EQ(0.0f, ax.up.x); EXPECT_FLOAT_EQ(1.0f, ax.up.y); EXPECT_FLOAT_EQ(0.0f, ax.up.z);
    EXPECT_FLOAT_EQ(1.0f, ax.right.x);
}

TEST(SpriteMath, BillboardTiltedCameraFootFixedAndTopNearCameraUp)
{
    const float a = 55.0f * 3.14159265f / 180.0f;
    const SpriteVec3 camUp = V(0, std::cos(a), -std::sin(a));
    const SpriteVec3 foot = V(3, 2, -5);
    const SpriteBillboardAxes ax = BillboardAxes(V(1, 0, 0), camUp, V(0, 1, 0), 0.35f);
    EXPECT_NEAR(1.0f, Len(ax.up), 1e-5f);
    const SpriteVec3 f = BillboardCorner(foot, 2.0f, ax, 0.0f, 0.0f, 0.0f);
    EXPECT_FLOAT_EQ(foot.x, f.x); EXPECT_FLOAT_EQ(foot.y, f.y); EXPECT_FLOAT_EQ(foot.z, f.z);
    const SpriteVec3 top = BillboardCorner(foot, 2.0f, ax, 0.0f, 1.0f, 0.0f);
    const SpriteVec3 d = V((top.x - foot.x) / 2.0f, (top.y - foot.y) / 2.0f, (top.z - foot.z) / 2.0f);
    EXPECT_NEAR(1.0f, Len(d), 1e-5f);
    const float angleDeg = std::acos(Dot(d, camUp)) * 180.0f / 3.14159265f;
    EXPECT_LT(angleDeg, 20.0f);
    const SpriteVec3 right = BillboardCorner(foot, 2.0f, ax, 0.5f, 0.0f, 0.0f);
    EXPECT_FLOAT_EQ(foot.x + 1.0f, right.x);
}

TEST(SpriteMath, GroundAlignedFlagIsBit3AndDistinct)
{
    EXPECT_EQ(8u, static_cast<unsigned>(kSpriteFlagGroundAligned));
    EXPECT_EQ(0u, kSpriteFlagGroundAligned & (kSpriteFlagRigid | kSpriteFlagFlipX | kSpriteFlagUsePaletteTable | kSpriteFlagDirectColour));
}

TEST(SpriteMath, GroundAlignedCoversSquareOfSideScaleCentredOnFoot)
{
    const SpriteVec3 foot = V(3.0f, 2.0f, -4.0f), none = V(0.0f, 0.0f, 0.0f);
    const float s = 2.0f;
    float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
    for (int i = 0; i < 4; ++i)
    {
        const SpriteVec3 p = GroundAlignedCorner(foot, s, (i & 1) ? 0.5f : -0.5f, (i & 2) ? 1.0f : 0.0f, 0.0f, none, 0.0f);
        EXPECT_FLOAT_EQ(foot.y, p.y);                    // flat on the ground plane
        minX = std::fmin(minX, p.x); maxX = std::fmax(maxX, p.x);
        minZ = std::fmin(minZ, p.z); maxZ = std::fmax(maxZ, p.z);
    }
    EXPECT_NEAR(s, maxX - minX, 1e-5f);
    EXPECT_NEAR(s, maxZ - minZ, 1e-5f);
    EXPECT_NEAR(foot.x, 0.5f * (minX + maxX), 1e-5f);    // centred, not foot-at-bottom
    EXPECT_NEAR(foot.z, 0.5f * (minZ + maxZ), 1e-5f);
}

TEST(SpriteMath, GroundAlignedRotatesAboutUpByPhaseSeed)
{
    const SpriteVec3 foot = V(0.0f, 0.0f, 0.0f), none = V(0.0f, 0.0f, 0.0f);
    const SpriteVec3 a = GroundAlignedCorner(foot, 2.0f, 0.5f, 0.5f, 0.0f, none, 0.0f);    // local (+1, 0)
    EXPECT_NEAR(1.0f, a.x, 1e-5f); EXPECT_NEAR(0.0f, a.z, 1e-5f);
    const SpriteVec3 q = GroundAlignedCorner(foot, 2.0f, 0.5f, 0.5f, 0.25f, none, 0.0f);   // quarter turn
    EXPECT_NEAR(0.0f, q.x, 1e-5f); EXPECT_NEAR(-1.0f, q.z, 1e-5f);
    const SpriteVec3 h = GroundAlignedCorner(foot, 2.0f, 0.5f, 0.5f, 0.5f, none, 0.0f);    // half turn
    EXPECT_NEAR(-1.0f, h.x, 1e-5f); EXPECT_NEAR(0.0f, h.z, 1e-5f);
    for (float seed : { 0.0f, 0.13f, 0.5f, 0.77f })                                         // rotation keeps the distance
        EXPECT_NEAR(1.0f, Len(GroundAlignedCorner(foot, 2.0f, 0.5f, 0.5f, seed, none, 0.0f)), 1e-5f);
}

TEST(SpriteMath, GroundAlignedNeverSwaysAndPullsTowardCameraByBias)
{
    // The ground-aligned path takes no sway input at all: SwayParams and gust cannot move it.
    const SpriteVec3 foot = V(1.0f, 0.0f, 1.0f), back = V(0.0f, 1.0f, 0.0f);
    const SpriteVec3 a = GroundAlignedCorner(foot, 1.0f, 0.5f, 1.0f, 0.3f, back, 0.0f);
    const SpriteVec3 b = GroundAlignedCorner(foot, 1.0f, 0.5f, 1.0f, 0.3f, back, 0.0f);
    EXPECT_EQ(a.x, b.x); EXPECT_EQ(a.y, b.y); EXPECT_EQ(a.z, b.z);
    const SpriteVec3 pulled = GroundAlignedCorner(foot, 1.0f, 0.5f, 1.0f, 0.3f, back, 0.05f);
    EXPECT_NEAR(a.x, pulled.x, 1e-6f); EXPECT_NEAR(a.z, pulled.z, 1e-6f);
    EXPECT_NEAR(0.05f, pulled.y - a.y, 1e-6f);
}

TEST(SpriteMath, SwayRigidDoesNotMove)
{
    EXPECT_FLOAT_EQ(0.0f, SwayOffset(1.234f, 1.6f, 0.3f, 40.0f, 0.1f, 1.0f, 0.2f, 1.0f, 2.0f, true));
}

TEST(SpriteMath, SwayFlexibleMovesAndFootIsPinned)
{
    EXPECT_NE(0.0f, SwayOffset(0.7f, 1.6f, 0.3f, 40.0f, 0.1f, 0.0f, 0.0f, 1.0f, 2.0f, false));
    EXPECT_FLOAT_EQ(0.0f, SwayOffset(0.7f, 1.6f, 0.3f, 40.0f, 0.1f, 0.0f, 0.0f, 0.0f, 2.0f, false));
}

TEST(SpriteMath, SwayGustChangeOnlyScalesAmplitudeNoPhaseJump)
{
    const float t = 0.9f, seed = 0.37f;
    const float calm = SwayOffset(t, 1.6f, seed, 40.0f, 0.1f, 0.0f, 0.3f, 1.0f, 2.0f, false);
    const float gusty = SwayOffset(t, 1.6f, seed, 40.0f, 0.1f, 1.0f, 0.3f, 1.0f, 2.0f, false);
    ASSERT_NE(0.0f, calm);
    EXPECT_NEAR((0.1f + 0.3f) / 0.1f, gusty / calm, 1e-4f); // ratio is purely the amplitude factor
    // Across a time sweep the ratio stays constant: the phase never jumps when gust changes.
    for (float s = 0.1f; s < 3.0f; s += 0.37f)
    {
        const float c = SwayOffset(s, 1.6f, seed, 40.0f, 0.1f, 0.0f, 0.3f, 1.0f, 2.0f, false);
        const float g = SwayOffset(s, 1.6f, seed, 40.0f, 0.1f, 1.0f, 0.3f, 1.0f, 2.0f, false);
        if (std::fabs(c) > 1e-4f) EXPECT_NEAR(4.0f, g / c, 1e-3f);
    }
}

TEST(SpriteMath, LaneWordHelpersRoundTrip)
{
    const uint32_t w = PackAtlasIndexFlags(0xABCD, 0x0012);
    EXPECT_EQ(0xABCD, UnpackAtlasIndex(w));
    EXPECT_EQ(0x0012, UnpackFlags(w));
    EXPECT_EQ(0x00120000u | 0xABCDu, w);
    const SpriteRgba c = UnpackRgba8(0x80FF4020u); // a=0x80 b=0xFF g=0x40 r=0x20
    EXPECT_NEAR(0x20 / 255.0f, c.r, 1e-6f); EXPECT_NEAR(0x40 / 255.0f, c.g, 1e-6f);
    EXPECT_NEAR(1.0f, c.b, 1e-6f);          EXPECT_NEAR(0x80 / 255.0f, c.a, 1e-6f);
}

TEST(SpriteMath, InstanceLanePackingRoundTripsAndMatchesRawBytes)
{
    SpriteInstance in;
    std::memset(&in, 0, sizeof(in));
    in.x = 1.5f; in.y = -2.0f; in.z = 3.25f; in.scale = 4.0f;
    in.atlasIndex = 0x1234; in.flags = kSpriteFlagFlipX | kSpriteFlagRigid;
    in.phaseSeed = 0.625f; in.primary = 0xFF0000FFu; in.secondary = 0x11223344u; in.accent = 0x55667788u;
    SpriteLane lanes[3];
    PackInstanceLanes(in, lanes);
    // Lane layout as documented in vs_sprite_instanced.sc.
    float f; std::memcpy(&f, &lanes[0].w[3], 4); EXPECT_FLOAT_EQ(4.0f, f);
    EXPECT_EQ(0x1234u | (uint32_t(kSpriteFlagFlipX | kSpriteFlagRigid) << 16), lanes[1].w[0]);
    std::memcpy(&f, &lanes[1].w[1], 4); EXPECT_FLOAT_EQ(0.625f, f);
    EXPECT_EQ(0xFF0000FFu, lanes[1].w[2]);
    EXPECT_EQ(0x11223344u, lanes[1].w[3]);
    EXPECT_EQ(0x55667788u, lanes[2].w[0]);
    // The lanes are a straight copy of the 48-byte record.
    EXPECT_EQ(0, std::memcmp(lanes, &in, sizeof(in)));
    SpriteInstance out;
    std::memset(&out, 0xCD, sizeof(out));
    UnpackInstanceLanes(lanes, out);
    EXPECT_EQ(0, std::memcmp(&in, &out, sizeof(in)));
}
