// TestSpriteInstance.cpp - SpriteInstance layout (AC 1) and the CPU-side rejection rules of
// SpriteInstanceRenderer::SetStaticInstances (AC 2). The accepted GPU upload path needs bgfx
// and is not exercised here (compile-only).

#include <gtest/gtest.h>
#include <DiaBgfx3D/SpriteInstanceRenderer.h>

#include <cstddef>

using namespace Dia::Bgfx3D;

TEST(SpriteInstance, SizeIs48AndMultipleOf16)
{
    EXPECT_EQ(48u, sizeof(SpriteInstance));
    EXPECT_EQ(0u, sizeof(SpriteInstance) % 16u);
}

TEST(SpriteInstance, FieldOffsetsMatchSpec)
{
    EXPECT_EQ(0u, offsetof(SpriteInstance, x));
    EXPECT_EQ(4u, offsetof(SpriteInstance, y));
    EXPECT_EQ(8u, offsetof(SpriteInstance, z));
    EXPECT_EQ(12u, offsetof(SpriteInstance, scale));
    EXPECT_EQ(16u, offsetof(SpriteInstance, atlasIndex));
    EXPECT_EQ(18u, offsetof(SpriteInstance, flags));
    EXPECT_EQ(20u, offsetof(SpriteInstance, phaseSeed));
    EXPECT_EQ(24u, offsetof(SpriteInstance, primary));
    EXPECT_EQ(28u, offsetof(SpriteInstance, secondary));
    EXPECT_EQ(32u, offsetof(SpriteInstance, accent));
    EXPECT_EQ(36u, offsetof(SpriteInstance, reserved));
}

TEST(SpriteInstance, FlagsAreDistinctSingleBits)
{
    const uint16_t flags[] = { kSpriteFlagRigid, kSpriteFlagFlipX, kSpriteFlagUsePaletteTable,
                               kSpriteFlagGroundAligned, kSpriteFlagDirectColour };
    uint16_t seen = 0;
    for (uint16_t f : flags)
    {
        EXPECT_NE(0, f);
        EXPECT_EQ(0, f & (f - 1)) << "not a single bit: " << f;
        EXPECT_EQ(0, seen & f) << "overlap: " << f;
        seen |= f;
    }
    EXPECT_EQ(1, kSpriteFlagRigid);
    EXPECT_EQ(2, kSpriteFlagFlipX);
    EXPECT_EQ(4, kSpriteFlagUsePaletteTable);
    EXPECT_EQ(8, kSpriteFlagGroundAligned);
    EXPECT_EQ(16, kSpriteFlagDirectColour);
}

TEST(SpriteInstanceRenderer, NullWithCountIsRejected)
{
    SpriteInstanceRenderer r;
    ASSERT_TRUE(r.Init());
    EXPECT_FALSE(r.SetStaticInstances(SpriteLayer::Cutout, nullptr, 3));
    EXPECT_EQ(0u, r.StaticCount(SpriteLayer::Cutout));
}

TEST(SpriteInstanceRenderer, CountOverMaxIsRejectedAndKeepsPrevious)
{
    SpriteInstanceRenderer r;
    ASSERT_TRUE(r.Init());
    SpriteInstance one = {};
    EXPECT_FALSE(r.SetStaticInstances(SpriteLayer::Translucent, &one, kMaxInstances + 1));
    EXPECT_EQ(0u, r.StaticCount(SpriteLayer::Translucent));
}

TEST(SpriteInstanceRenderer, RejectionOfOneLayerDoesNotAffectTheOther)
{
    SpriteInstanceRenderer r;
    ASSERT_TRUE(r.Init());
    SpriteInstance one = {};
    EXPECT_FALSE(r.SetStaticInstances(SpriteLayer::Cutout, &one, kMaxInstances + 1));
    EXPECT_FALSE(r.SetStaticInstances(SpriteLayer::Cutout, nullptr, 1));
    EXPECT_EQ(0u, r.StaticCount(SpriteLayer::Cutout));
    EXPECT_EQ(0u, r.StaticCount(SpriteLayer::Translucent));
}

TEST(SpriteInstanceRenderer, RejectedBeforeInitReturnsFalse)
{
    SpriteInstanceRenderer r;
    SpriteInstance one = {};
    EXPECT_FALSE(r.SetStaticInstances(SpriteLayer::Cutout, &one, 1));
    EXPECT_EQ(0u, r.StaticCount(SpriteLayer::Cutout));
}
