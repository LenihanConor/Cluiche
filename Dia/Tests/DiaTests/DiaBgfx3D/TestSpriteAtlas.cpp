// TestSpriteAtlas.cpp - pure CPU parts of SpriteAtlas (AC 4 indexing, AC 12 mip generation).
// The GPU upload (LoadFromPng) needs bgfx and is compile-only.

#include <gtest/gtest.h>
#include <DiaBgfx3D/SpriteAtlas.h>

#include <cstdlib>
#include <vector>

using namespace Dia::Bgfx3D;

namespace
{
    SpriteAtlasDesc D(uint16_t c, uint16_t r, uint16_t px) { SpriteAtlasDesc d; d.cols = c; d.rows = r; d.cellPx = px; return d; }
}

TEST(SpriteAtlas, CellColRowMapsIndices)
{
    const SpriteAtlasDesc d = D(4, 2, 16);
    uint32_t c = 99, r = 99;
    CellColRow(0, d, c, r);  EXPECT_EQ(0u, c); EXPECT_EQ(0u, r);
    CellColRow(3, d, c, r);  EXPECT_EQ(3u, c); EXPECT_EQ(0u, r);
    CellColRow(4, d, c, r);  EXPECT_EQ(0u, c); EXPECT_EQ(1u, r);
    CellColRow(6, d, c, r);  EXPECT_EQ(2u, c); EXPECT_EQ(1u, r);
    CellColRow(7, d, c, r);  EXPECT_EQ(3u, c); EXPECT_EQ(1u, r);
}

TEST(SpriteAtlas, IsValidIndexLastValidAndFirstInvalid)
{
    const SpriteAtlasDesc d = D(4, 2, 16);
    EXPECT_TRUE(IsValidIndex(0, d));
    EXPECT_TRUE(IsValidIndex(7, d));
    EXPECT_FALSE(IsValidIndex(8, d));
    EXPECT_FALSE(IsValidIndex(65535, d));
    EXPECT_FALSE(IsValidIndex(0, D(0, 2, 16)));
}

TEST(SpriteAtlas, CellUvRectsTileWithoutGapsOrOverlap)
{
    const SpriteAtlasDesc d = D(4, 2, 16);
    SpriteUvRect rects[8];
    for (uint32_t i = 0; i < 8; ++i) ASSERT_TRUE(CellUvRect(i, d, rects[i]));
    EXPECT_FLOAT_EQ(0.0f, rects[0].u0);
    EXPECT_FLOAT_EQ(0.0f, rects[0].v0);
    EXPECT_FLOAT_EQ(1.0f, rects[7].u1);
    EXPECT_FLOAT_EQ(1.0f, rects[7].v1);
    for (uint32_t r = 0; r < 2; ++r)
        for (uint32_t c = 0; c < 4; ++c)
        {
            const SpriteUvRect& a = rects[r * 4 + c];
            EXPECT_LT(a.u0, a.u1);
            EXPECT_LT(a.v0, a.v1);
            if (c + 1 < 4) EXPECT_EQ(a.u1, rects[r * 4 + c + 1].u0);
            if (r + 1 < 2) EXPECT_EQ(a.v1, rects[(r + 1) * 4 + c].v0);
        }
}

TEST(SpriteAtlas, CellUvRectRejectsInvalidIndex)
{
    SpriteUvRect rc;
    EXPECT_FALSE(CellUvRect(8, D(4, 2, 16), rc));
}

TEST(SpriteAtlas, DescValidation)
{
    EXPECT_TRUE(IsValidAtlasDesc(D(4, 2, 16)));
    EXPECT_FALSE(IsValidAtlasDesc(D(0, 2, 16)));
    EXPECT_FALSE(IsValidAtlasDesc(D(4, 0, 16)));
    EXPECT_FALSE(IsValidAtlasDesc(D(4, 2, 0)));
    EXPECT_TRUE(IsValidAtlasDesc(D(128, 128, 64)));    // 8192 exactly
    EXPECT_FALSE(IsValidAtlasDesc(D(129, 1, 64)));     // 8256 > 8192
    EXPECT_EQ(64u, AtlasWidthPx(D(4, 2, 16)));
    EXPECT_EQ(32u, AtlasHeightPx(D(4, 2, 16)));
    EXPECT_TRUE(AtlasSizeMatches(D(4, 2, 16), 64, 32));
    EXPECT_FALSE(AtlasSizeMatches(D(4, 2, 16), 64, 64));
    EXPECT_FALSE(AtlasSizeMatches(D(4, 2, 16), 32, 32));
    EXPECT_FALSE(AtlasSizeMatches(D(0, 2, 16), 0, 32));
}

TEST(SpriteAtlas, MipCount)
{
    EXPECT_EQ(7u, MipCount(64, 64));
    EXPECT_EQ(7u, MipCount(64, 32));
    EXPECT_EQ(1u, MipCount(1, 1));
    EXPECT_EQ(7u, MipCount(100, 30));   // floor(log2(100)) + 1
    EXPECT_EQ(5u, MipCount(17, 3));
    EXPECT_EQ(0u, MipCount(0, 4));
}

TEST(SpriteAtlas, MipChainByteSizeSumsLevels)
{
    // 4x4 -> 4x4 + 2x2 + 1x1 = 21 pixels
    EXPECT_EQ(21u * 4u, MipChainByteSize(4, 4));
    // 5x3 -> 5x3 + 2x1 + 1x1 = 18 pixels
    EXPECT_EQ(18u * 4u, MipChainByteSize(5, 3));
}

TEST(SpriteAtlas, MipGenerationAveragesLinearly)
{
    const uint8_t src[16] = { 255,0,0,255,  0,255,0,255,  0,0,255,255,  0,0,0,255 };
    std::vector<uint8_t> out(MipChainByteSize(2, 2));
    ASSERT_TRUE(GenerateMipChainRgba8(src, 2, 2, out.data(), out.size()));
    for (int i = 0; i < 16; ++i) EXPECT_EQ(src[i], out[i]);   // level 0 copied
    const uint8_t* l1 = out.data() + 16;
    EXPECT_NEAR(64, l1[0], 1);
    EXPECT_NEAR(64, l1[1], 1);
    EXPECT_NEAR(64, l1[2], 1);
    EXPECT_EQ(255, l1[3]);
}

TEST(SpriteAtlas, SolidColourStaysSolidAtEveryLevel)
{
    const uint32_t w = 13, h = 7;
    std::vector<uint8_t> src(w * h * 4);
    for (size_t i = 0; i < src.size(); i += 4) { src[i] = 200; src[i + 1] = 17; src[i + 2] = 99; src[i + 3] = 255; }
    std::vector<uint8_t> out(MipChainByteSize(w, h));
    ASSERT_TRUE(GenerateMipChainRgba8(src.data(), w, h, out.data(), out.size()));
    for (size_t i = 0; i < out.size(); i += 4)
    {
        EXPECT_EQ(200, out[i]);
        EXPECT_EQ(17, out[i + 1]);
        EXPECT_EQ(99, out[i + 2]);
        EXPECT_EQ(255, out[i + 3]);
    }
}

TEST(SpriteAtlas, ChainLengthEqualsMipCount)
{
    const uint32_t w = 20, h = 9;
    uint64_t pixels = 0;
    const uint32_t n = MipCount(w, h);
    for (uint32_t l = 0; l < n; ++l) pixels += uint64_t(MipDim(w, l)) * MipDim(h, l);
    EXPECT_EQ(pixels * 4u, MipChainByteSize(w, h));
    EXPECT_EQ(1u, MipDim(w, n - 1));
    EXPECT_EQ(1u, MipDim(h, n - 1));
}

TEST(SpriteAtlas, CheckerRedBlackAveragesTo128NotSrgb)
{
    const uint32_t w = 8, h = 8;
    std::vector<uint8_t> src(w * h * 4);
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x)
        {
            uint8_t* p = &src[(y * w + x) * 4];
            p[0] = ((x + y) & 1) ? 255 : 0; p[1] = 0; p[2] = 0; p[3] = 255;
        }
    std::vector<uint8_t> out(MipChainByteSize(w, h));
    ASSERT_TRUE(GenerateMipChainRgba8(src.data(), w, h, out.data(), out.size()));
    const uint8_t* l1 = out.data() + w * h * 4;
    for (uint32_t i = 0; i < 16; ++i)
    {
        EXPECT_NEAR(128, l1[i * 4], 1);
        EXPECT_EQ(0, l1[i * 4 + 1]);
        EXPECT_EQ(255, l1[i * 4 + 3]);
    }
}

TEST(SpriteAtlas, OddSizesClampToEdge)
{
    // 3x1: level 1 is 1x1 = avg of px0,px1 (and clamped duplicates). Pixel 2 is dropped by the
    // floor halving; result must still be a valid average of in-range samples.
    const uint8_t src[12] = { 0,0,0,255,  100,0,0,255,  200,0,0,255 };
    std::vector<uint8_t> out(MipChainByteSize(3, 1));
    ASSERT_TRUE(GenerateMipChainRgba8(src, 3, 1, out.data(), out.size()));
    EXPECT_NEAR(50, out[12], 1);
}

TEST(SpriteAtlas, GenerateRejectsBadArguments)
{
    uint8_t px[4] = { 1,2,3,4 };
    uint8_t buf[64];
    EXPECT_FALSE(GenerateMipChainRgba8(nullptr, 1, 1, buf, sizeof(buf)));
    EXPECT_FALSE(GenerateMipChainRgba8(px, 1, 1, nullptr, sizeof(buf)));
    EXPECT_FALSE(GenerateMipChainRgba8(px, 0, 1, buf, sizeof(buf)));
    EXPECT_FALSE(GenerateMipChainRgba8(px, 2, 2, buf, 4));   // too small
}

TEST(SpriteAtlas, DefaultAtlasIsInvalid)
{
    SpriteAtlas a;
    EXPECT_FALSE(a.IsValid());
    EXPECT_EQ(0u, a.MipLevels());
}

TEST(SpriteAtlas, MipAveragesMaskChannelsToSlotShares)
{
    // 2x2 mask: one pure-primary, one pure-secondary, two pure-accent texels -> shares 1/4, 1/4, 1/2.
    const uint8_t src[16] = { 255, 0, 0, 255,  0, 255, 0, 255,  0, 0, 255, 255,  0, 0, 255, 255 };
    std::vector<uint8_t> out(MipChainByteSize(2, 2));
    ASSERT_TRUE(GenerateMipChainRgba8(src, 2, 2, out.data(), out.size()));
    const uint8_t* l1 = out.data() + 16;
    EXPECT_NEAR(64, l1[0], 1);
    EXPECT_NEAR(64, l1[1], 1);
    EXPECT_NEAR(128, l1[2], 1);
    EXPECT_EQ(255, l1[3]);
}
