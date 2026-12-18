// TestDynamicTexture.cpp - Google Test unit tests for BgfxTextureHandle::CreateDynamic / Update
// (DiaBgfx3D Feature A, AC 6 and AC 7).
//
// Readback method: every format is read back through a sampled draw (cooked vs_sprite/fs_sprite,
// full-screen quad) into an RGBA8 RenderTarget of the same size, then blitted to a READ_BACK
// texture. The target is the same size as the texture so each target pixel samples exactly one
// texel centre. RGBA8 is therefore byte-exact; RGBA16F and R32F are compared after
// quantisation to 8 bits (+-1 count).

#include <gtest/gtest.h>
#include <DiaBgfx/Resources/BgfxTextureHandle.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestLogCapture.h>
#include <DiaBgfx/Testing/BgfxTestReadback.h>
#include <DiaBgfx/Testing/BgfxTestShaders.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

using Dia::Bgfx::BgfxTextureHandle;
using Dia::Bgfx::RenderTarget;
using Dia::Bgfx::RenderTargetDesc;
using Dia::Bgfx::ShaderProgram;
using Dia::Bgfx::TextureFormat;

namespace
{
    constexpr unsigned kDim = 8;
    constexpr bgfx::ViewId kSampleView = 31;

    struct SpriteVertex { float x, y, z, u, v; uint32_t abgr; };

    // Minimal float -> IEEE half (round to nearest even not needed for the test values).
    uint16_t FloatToHalf(float f)
    {
        uint32_t b;
        std::memcpy(&b, &f, 4);
        const uint32_t sign = (b >> 16) & 0x8000u;
        int32_t exp = static_cast<int32_t>((b >> 23) & 0xFF) - 127 + 15;
        const uint32_t mant = b & 0x7FFFFFu;
        if (f == 0.0f) return static_cast<uint16_t>(sign);
        if (exp <= 0) return static_cast<uint16_t>(sign);   // test values never get here
        if (exp >= 31) return static_cast<uint16_t>(sign | 0x7C00u);
        return static_cast<uint16_t>(sign | (static_cast<uint32_t>(exp) << 10) | (mant >> 13));
    }

    int Quant(float v) { return static_cast<int>(std::lround(v * 255.0f)); }

    std::vector<uint8_t> SolidRGBA8(unsigned w, unsigned h, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
    {
        std::vector<uint8_t> d(static_cast<size_t>(w) * h * 4);
        for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i)
        {
            d[i * 4 + 0] = r; d[i * 4 + 1] = g; d[i * 4 + 2] = b; d[i * 4 + 3] = a;
        }
        return d;
    }
}

class DiaBgfx_DynamicTextureTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!mDevice.Init())
            GTEST_SKIP() << mDevice.FailureReason();
        mShadersFound = Dia::Bgfx::Testing::IsAvailable();
        if (!mShadersFound)
            return;
        mLoaded = mProgram.LoadFromPath(Dia::Bgfx::Testing::ShaderRoot(), "dx11", "vs_sprite.bin", "fs_sprite.bin");
        mSampler = bgfx::createUniform("s_texColor", bgfx::UniformType::Sampler);
    }

    void TearDown() override
    {
        if (bgfx::isValid(mSampler))
            bgfx::destroy(mSampler);
        mSampler = BGFX_INVALID_HANDLE;
        mProgram = ShaderProgram();
        mDevice.Shutdown();
    }

    bool RequireShaders()
    {
        EXPECT_TRUE(mShadersFound) << Dia::Bgfx::Testing::MissingMessage();
        if (!mShadersFound)
            return false;
        EXPECT_TRUE(mLoaded) << "Failed to load vs_sprite/fs_sprite from '" << Dia::Bgfx::Testing::ShaderRoot() << "/dx11'";
        return mLoaded;
    }

    // Draws tex full-screen into a fresh tw x th RGBA8 target and reads every pixel back.
    bool Sample(const BgfxTextureHandle& tex, unsigned tw, unsigned th, std::vector<uint8_t>& out)
    {
        RenderTarget target;
        RenderTargetDesc d;
        d.width = static_cast<uint16_t>(tw);
        d.height = static_cast<uint16_t>(th);
        if (!target.Create(d))
            return false;

        bgfx::VertexLayout layout;
        layout.begin()
            .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
            .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
            .end();

        bgfx::FrameBufferHandle fb;
        fb.idx = target.FramebufferIdx();
        bgfx::setViewFrameBuffer(kSampleView, fb);
        bgfx::setViewClear(kSampleView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x000000FF, 1.0f, 0);

        bgfx::TransientVertexBuffer tvb;
        if (bgfx::getAvailTransientVertexBuffer(6, layout) != 6u)
            return false;
        bgfx::allocTransientVertexBuffer(&tvb, 6, layout);
        SpriteVertex* v = reinterpret_cast<SpriteVertex*>(tvb.data);
        const uint32_t white = 0xFFFFFFFF;
        v[0] = { -1.f, -1.f, 0.f, 0.f, 1.f, white };
        v[1] = {  1.f, -1.f, 0.f, 1.f, 1.f, white };
        v[2] = {  1.f,  1.f, 0.f, 1.f, 0.f, white };
        v[3] = { -1.f, -1.f, 0.f, 0.f, 1.f, white };
        v[4] = {  1.f,  1.f, 0.f, 1.f, 0.f, white };
        v[5] = { -1.f,  1.f, 0.f, 0.f, 0.f, white };

        const float ident[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
        bgfx::setViewTransform(kSampleView, ident, ident);
        bgfx::setViewRect(kSampleView, 0, 0, static_cast<uint16_t>(tw), static_cast<uint16_t>(th));

        bgfx::TextureHandle th2;
        th2.idx = tex.GetBgfxHandleIdx();
        bgfx::setVertexBuffer(0, &tvb);
        bgfx::setTexture(0, mSampler, th2);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
        bgfx::submit(kSampleView, bgfx::ProgramHandle{ mProgram.GetProgramHandle() });
        bgfx::frame();

        out.assign(static_cast<size_t>(tw) * th * 4, 0);
        const bool ok = Dia::Bgfx::Testing::ReadRegionRGBA8(target.ColourTextureIdx(),
                            static_cast<uint16_t>(tw), static_cast<uint16_t>(th), out.data());
        bgfx::setViewFrameBuffer(kSampleView, BGFX_INVALID_HANDLE);
        bgfx::frame();
        target.Destroy();
        return ok;
    }

    Dia::Bgfx::Testing::BgfxTestDevice mDevice;
    ShaderProgram mProgram;
    bgfx::UniformHandle mSampler = BGFX_INVALID_HANDLE;
    bool mShadersFound = false;
    bool mLoaded = false;
};

TEST_F(DiaBgfx_DynamicTextureTest, RGBA8SubRectangleChangesExactlyThatRectangle)
{
    if (!RequireShaders()) return;
    BgfxTextureHandle tex(Dia::Core::StringCRC("dyn1"));
    ASSERT_TRUE(tex.CreateDynamic(kDim, kDim, TextureFormat::RGBA8, BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP));

    const auto a = SolidRGBA8(kDim, kDim, 10, 20, 30, 255);
    ASSERT_TRUE(tex.Update(0, 0, kDim, kDim, a.data(), a.size()));
    const auto b = SolidRGBA8(3, 2, 200, 150, 100, 255);
    ASSERT_TRUE(tex.Update(2, 3, 3, 2, b.data(), b.size()));

    std::vector<uint8_t> px;
    ASSERT_TRUE(Sample(tex, kDim, kDim, px));
    for (unsigned y = 0; y < kDim; ++y)
    {
        for (unsigned x = 0; x < kDim; ++x)
        {
            const bool inRect = x >= 2 && x < 5 && y >= 3 && y < 5;
            const uint8_t* p = &px[(static_cast<size_t>(y) * kDim + x) * 4];
            const uint8_t* e = inRect ? &b[0] : &a[0];
            EXPECT_EQ(e[0], p[0]) << "R at " << x << "," << y;
            EXPECT_EQ(e[1], p[1]) << "G at " << x << "," << y;
            EXPECT_EQ(e[2], p[2]) << "B at " << x << "," << y;
            EXPECT_EQ(e[3], p[3]) << "A at " << x << "," << y;
        }
    }
}

TEST_F(DiaBgfx_DynamicTextureTest, RGBA16FRoundTripsAKnownPattern)
{
    if (!RequireShaders()) return;
    BgfxTextureHandle tex(Dia::Core::StringCRC("dyn2"));
    ASSERT_TRUE(tex.CreateDynamic(kDim, kDim, TextureFormat::RGBA16F, BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP));

    const float rs[4] = { 0.0f, 0.25f, 0.5f, 1.0f };
    const float gs[4] = { 1.0f, 0.5f, 0.25f, 0.0f };
    std::vector<uint16_t> data(static_cast<size_t>(kDim) * kDim * 4);
    for (size_t i = 0; i < static_cast<size_t>(kDim) * kDim; ++i)
    {
        data[i * 4 + 0] = FloatToHalf(rs[i % 4]);
        data[i * 4 + 1] = FloatToHalf(gs[i % 4]);
        data[i * 4 + 2] = FloatToHalf(0.5f);
        data[i * 4 + 3] = FloatToHalf(1.0f);
    }
    ASSERT_TRUE(tex.Update(0, 0, kDim, kDim, data.data(), data.size() * sizeof(uint16_t)));

    std::vector<uint8_t> px;
    ASSERT_TRUE(Sample(tex, kDim, kDim, px));
    for (size_t i = 0; i < static_cast<size_t>(kDim) * kDim; ++i)
    {
        EXPECT_NEAR(Quant(rs[i % 4]), px[i * 4 + 0], 1) << "R pixel " << i;
        EXPECT_NEAR(Quant(gs[i % 4]), px[i * 4 + 1], 1) << "G pixel " << i;
        EXPECT_NEAR(Quant(0.5f), px[i * 4 + 2], 1) << "B pixel " << i;
        EXPECT_NEAR(255, px[i * 4 + 3], 1) << "A pixel " << i;
    }
}

TEST_F(DiaBgfx_DynamicTextureTest, R32FRoundTripsAKnownPatternAndSubRectangle)
{
    if (!RequireShaders()) return;
    BgfxTextureHandle tex(Dia::Core::StringCRC("dyn3"));
    ASSERT_TRUE(tex.CreateDynamic(kDim, kDim, TextureFormat::R32F, BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP));

    const float vals[4] = { 0.0f, 0.25f, 0.5f, 1.0f };
    std::vector<float> data(static_cast<size_t>(kDim) * kDim);
    for (size_t i = 0; i < data.size(); ++i)
        data[i] = vals[i % 4];
    ASSERT_TRUE(tex.Update(0, 0, kDim, kDim, data.data(), data.size() * sizeof(float)));

    // Overwrite a 2x2 block at (1,1) with 1.0.
    const float ones[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    ASSERT_TRUE(tex.Update(1, 1, 2, 2, ones, sizeof(ones)));

    std::vector<uint8_t> px;
    ASSERT_TRUE(Sample(tex, kDim, kDim, px));
    for (unsigned y = 0; y < kDim; ++y)
    {
        for (unsigned x = 0; x < kDim; ++x)
        {
            const size_t i = static_cast<size_t>(y) * kDim + x;
            const bool inRect = x >= 1 && x < 3 && y >= 1 && y < 3;
            const float expected = inRect ? 1.0f : vals[i % 4];
            EXPECT_NEAR(Quant(expected), px[i * 4 + 0], 1) << "pixel " << x << "," << y;
        }
    }
}

TEST_F(DiaBgfx_DynamicTextureTest, InvalidUpdatesReturnFalseAndWriteNothing)
{
    if (!RequireShaders()) return;
    BgfxTextureHandle tex(Dia::Core::StringCRC("dyn4"));
    ASSERT_TRUE(tex.CreateDynamic(kDim, kDim, TextureFormat::RGBA8, BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP));
    const auto a = SolidRGBA8(kDim, kDim, 10, 20, 30, 255);
    ASSERT_TRUE(tex.Update(0, 0, kDim, kDim, a.data(), a.size()));

    const auto big = SolidRGBA8(kDim, kDim, 255, 0, 0, 255);
    EXPECT_FALSE(tex.Update(6, 0, 4, 2, big.data(), big.size()));          // x + w > width
    EXPECT_FALSE(tex.Update(0, 7, 2, 2, big.data(), big.size()));          // y + h > height
    EXPECT_FALSE(tex.Update(kDim, 0, 1, 1, big.data(), big.size()));       // x at width
    EXPECT_FALSE(tex.Update(0, 0, 0xFFFFFFFFu, 1, big.data(), big.size())); // overflow-width
    EXPECT_FALSE(tex.Update(0, 0, 2, 2, nullptr, 16));                     // null data
    EXPECT_FALSE(tex.Update(0, 0, 2, 2, big.data(), 2 * 2 * 4 - 1));       // one byte short
    EXPECT_FALSE(tex.Update(0, 0, 0, 2, big.data(), big.size()));          // zero width
    EXPECT_FALSE(tex.Update(0, 0, 2, 0, big.data(), big.size()));          // zero height

    std::vector<uint8_t> px;
    ASSERT_TRUE(Sample(tex, kDim, kDim, px));
    for (size_t i = 0; i < static_cast<size_t>(kDim) * kDim; ++i)
    {
        EXPECT_EQ(10, px[i * 4 + 0]) << "pixel " << i;
        EXPECT_EQ(20, px[i * 4 + 1]) << "pixel " << i;
        EXPECT_EQ(30, px[i * 4 + 2]) << "pixel " << i;
    }
}

TEST_F(DiaBgfx_DynamicTextureTest, LifecycleCreateTwiceDoesNotLeakAndEarlyCallsFail)
{
    BgfxTextureHandle never(Dia::Core::StringCRC("dyn5"));
    const uint8_t one[4] = { 1, 2, 3, 4 };
    EXPECT_FALSE(never.Update(0, 0, 1, 1, one, sizeof(one)));   // never created
    EXPECT_FALSE(never.CreateDynamic(0, 4, TextureFormat::RGBA8));
    EXPECT_FALSE(never.CreateDynamic(4, 0, TextureFormat::RGBA8));
    EXPECT_FALSE(never.Update(0, 0, 1, 1, one, sizeof(one)));   // failed create leaves no texture

    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
    const uint16_t before = bgfx::getStats()->numTextures;
    {
        BgfxTextureHandle tex(Dia::Core::StringCRC("dyn6"));
        ASSERT_TRUE(tex.CreateDynamic(16, 16, TextureFormat::RGBA8));
        ASSERT_TRUE(tex.CreateDynamic(32, 8, TextureFormat::R32F));
        EXPECT_EQ(32.0f, tex.GetSize().x);
        EXPECT_EQ(8.0f, tex.GetSize().y);
        // Bounds now follow the new size: 32 wide is valid, the old 16x16 format no longer applies.
        std::vector<float> row(32, 0.5f);
        EXPECT_TRUE(tex.Update(0, 7, 32, 1, row.data(), row.size() * sizeof(float)));
        EXPECT_FALSE(tex.Update(0, 8, 32, 1, row.data(), row.size() * sizeof(float)));
    }
    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
    EXPECT_EQ(before, bgfx::getStats()->numTextures);
}

TEST_F(DiaBgfx_DynamicTextureTest, SamplerFlagsSelectNearestOrLinear)
{
    if (!RequireShaders()) return;
    // 2x1 texture [black, white] sampled into a 4x1 target: target pixel 1 samples u = 0.375,
    // i.e. texel 0 for nearest (black) but 25% towards white for linear.
    const uint8_t texels[8] = { 0, 0, 0, 255,  255, 255, 255, 255 };

    BgfxTextureHandle nearest(Dia::Core::StringCRC("dyn7"));
    ASSERT_TRUE(nearest.CreateDynamic(2, 1, TextureFormat::RGBA8, BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP));
    ASSERT_TRUE(nearest.Update(0, 0, 2, 1, texels, sizeof(texels)));
    BgfxTextureHandle linear(Dia::Core::StringCRC("dyn8"));
    ASSERT_TRUE(linear.CreateDynamic(2, 1, TextureFormat::RGBA8, BGFX_SAMPLER_UVW_CLAMP));
    ASSERT_TRUE(linear.Update(0, 0, 2, 1, texels, sizeof(texels)));

    std::vector<uint8_t> n, l;
    ASSERT_TRUE(Sample(nearest, 4, 1, n));
    ASSERT_TRUE(Sample(linear, 4, 1, l));
    EXPECT_EQ(0, n[1 * 4]);
    EXPECT_EQ(255, n[2 * 4]);
    EXPECT_NEAR(64, l[1 * 4], 3);
    EXPECT_NE(n[1 * 4], l[1 * 4]);
}

// ============================================================================
// Gap-audit edge tests (task 11): bounds on every format, edge rectangles, 1x1, size limits
// ============================================================================

TEST_F(DiaBgfx_DynamicTextureTest, BoundsFailuresOnEveryFormatWarnAndWriteNothing)
{
    if (!RequireShaders()) return;
    struct Case { TextureFormat fmt; unsigned bpp; const char* name; };
    const Case cases[] = {
        { TextureFormat::RGBA8, 4, "RGBA8" },
        { TextureFormat::RGBA16F, 8, "RGBA16F" },
        { TextureFormat::R32F, 4, "R32F" },
    };
    const uint16_t half05 = FloatToHalf(0.5f), half025 = FloatToHalf(0.25f), half1 = FloatToHalf(1.0f);

    for (const Case& c : cases)
    {
        SCOPED_TRACE(c.name);
        BgfxTextureHandle tex(Dia::Core::StringCRC("bounds"));
        ASSERT_TRUE(tex.CreateDynamic(kDim, kDim, c.fmt, BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP));

        // Known base content (red 128, or 10 for RGBA8) and an "intruder" that reads back as red 255.
        const size_t texels = static_cast<size_t>(kDim) * kDim;
        std::vector<uint8_t> base(texels * c.bpp), intruder(texels * c.bpp);
        int expectedRed = 0;
        if (c.fmt == TextureFormat::RGBA8)
        {
            for (size_t i = 0; i < texels; ++i)
            {
                const uint8_t b[4] = { 10, 20, 30, 255 }, x[4] = { 255, 0, 0, 255 };
                std::memcpy(&base[i * 4], b, 4);
                std::memcpy(&intruder[i * 4], x, 4);
            }
            expectedRed = 10;
        }
        else if (c.fmt == TextureFormat::RGBA16F)
        {
            for (size_t i = 0; i < texels; ++i)
            {
                const uint16_t b[4] = { half05, half025, half05, half1 }, x[4] = { half1, 0, 0, half1 };
                std::memcpy(&base[i * 8], b, 8);
                std::memcpy(&intruder[i * 8], x, 8);
            }
            expectedRed = Quant(0.5f);
        }
        else
        {
            for (size_t i = 0; i < texels; ++i)
            {
                const float b = 0.5f, x = 1.0f;
                std::memcpy(&base[i * 4], &b, 4);
                std::memcpy(&intruder[i * 4], &x, 4);
            }
            expectedRed = Quant(0.5f);
        }
        ASSERT_TRUE(tex.Update(0, 0, kDim, kDim, base.data(), base.size()));

        Dia::Bgfx::Testing::BgfxLogCapture log;
        unsigned warnings = 0;
        auto expectRejected = [&](unsigned x, unsigned y, unsigned w, unsigned h, const void* data, size_t bytes, const char* what)
        {
            EXPECT_FALSE(tex.Update(x, y, w, h, data, bytes)) << what;
            ++warnings;
            EXPECT_EQ(warnings, log.Warnings("BgfxTextureHandle::Update")) << what << ": one warning per rejected update";
        };
        expectRejected(6, 0, 4, 2, intruder.data(), intruder.size(), "x + w > width");
        expectRejected(0, 7, 2, 2, intruder.data(), intruder.size(), "y + h > height");
        expectRejected(kDim, 0, 1, 1, intruder.data(), intruder.size(), "x at width");
        expectRejected(0, 0, 0xFFFFFFFFu, 1, intruder.data(), intruder.size(), "width overflow");
        expectRejected(0, 0, 2, 2, nullptr, 2 * 2 * c.bpp, "null data");
        expectRejected(0, 0, 2, 2, intruder.data(), 2 * 2 * c.bpp - 1, "one byte short");
        expectRejected(0, 0, 0, 2, intruder.data(), intruder.size(), "zero width");
        expectRejected(0, 0, 2, 0, intruder.data(), intruder.size(), "zero height");
        if (c.bpp > 4)
            expectRejected(0, 0, 2, 2, intruder.data(), 2 * 2 * 4, "RGBA8-sized buffer for a wider format");

        std::vector<uint8_t> px;
        ASSERT_TRUE(Sample(tex, kDim, kDim, px));
        for (size_t i = 0; i < texels; ++i)
            EXPECT_NEAR(expectedRed, px[i * 4 + 0], 1) << "pixel " << i << " was written by a rejected update";
    }
}

TEST_F(DiaBgfx_DynamicTextureTest, LastRowLastColumnAndCornerRectanglesUpdateExactlyThoseTexels)
{
    if (!RequireShaders()) return;
    BgfxTextureHandle tex(Dia::Core::StringCRC("edge1"));
    ASSERT_TRUE(tex.CreateDynamic(kDim, kDim, TextureFormat::RGBA8, BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP));
    const auto a = SolidRGBA8(kDim, kDim, 10, 20, 30, 255);
    ASSERT_TRUE(tex.Update(0, 0, kDim, kDim, a.data(), a.size()));

    const auto col = SolidRGBA8(1, kDim, 100, 0, 0, 255);   // last column, full height
    const auto row = SolidRGBA8(kDim, 1, 0, 100, 0, 255);   // last row, full width
    const auto corner = SolidRGBA8(1, 1, 0, 0, 100, 255);   // bottom-right texel
    ASSERT_TRUE(tex.Update(kDim - 1, 0, 1, kDim, col.data(), col.size()));
    ASSERT_TRUE(tex.Update(0, kDim - 1, kDim, 1, row.data(), row.size()));
    ASSERT_TRUE(tex.Update(kDim - 1, kDim - 1, 1, 1, corner.data(), corner.size()));

    std::vector<uint8_t> px;
    ASSERT_TRUE(Sample(tex, kDim, kDim, px));
    for (unsigned y = 0; y < kDim; ++y)
    {
        for (unsigned x = 0; x < kDim; ++x)
        {
            const bool lastCol = x == kDim - 1, lastRow = y == kDim - 1;
            const uint8_t* e = (lastCol && lastRow) ? &corner[0] : lastCol ? &col[0] : lastRow ? &row[0] : &a[0];
            const uint8_t* p = &px[(static_cast<size_t>(y) * kDim + x) * 4];
            EXPECT_EQ(e[0], p[0]) << "R at " << x << "," << y;
            EXPECT_EQ(e[1], p[1]) << "G at " << x << "," << y;
            EXPECT_EQ(e[2], p[2]) << "B at " << x << "," << y;
        }
    }
}

TEST_F(DiaBgfx_DynamicTextureTest, R32FLastTexelOneByOneUpdateChangesOnlyThatTexel)
{
    if (!RequireShaders()) return;
    BgfxTextureHandle tex(Dia::Core::StringCRC("edge2"));
    ASSERT_TRUE(tex.CreateDynamic(kDim, kDim, TextureFormat::R32F, BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP));
    const std::vector<float> zeros(static_cast<size_t>(kDim) * kDim, 0.0f);
    ASSERT_TRUE(tex.Update(0, 0, kDim, kDim, zeros.data(), zeros.size() * sizeof(float)));
    const float one = 1.0f;
    ASSERT_TRUE(tex.Update(kDim - 1, kDim - 1, 1, 1, &one, sizeof(one)));

    std::vector<uint8_t> px;
    ASSERT_TRUE(Sample(tex, kDim, kDim, px));
    for (unsigned y = 0; y < kDim; ++y)
        for (unsigned x = 0; x < kDim; ++x)
            EXPECT_EQ((x == kDim - 1 && y == kDim - 1) ? 255 : 0, px[(static_cast<size_t>(y) * kDim + x) * 4]) << x << "," << y;
}

TEST_F(DiaBgfx_DynamicTextureTest, OneByOneTextureAcceptsExactlyOneTexelUpdate)
{
    if (!RequireShaders()) return;
    BgfxTextureHandle tex(Dia::Core::StringCRC("edge3"));
    ASSERT_TRUE(tex.CreateDynamic(1, 1, TextureFormat::RGBA8, BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP));
    EXPECT_EQ(1.0f, tex.GetSize().x);
    EXPECT_EQ(1.0f, tex.GetSize().y);

    const uint8_t texel[4] = { 9, 8, 7, 255 };
    ASSERT_TRUE(tex.Update(0, 0, 1, 1, texel, sizeof(texel)));
    EXPECT_FALSE(tex.Update(1, 0, 1, 1, texel, sizeof(texel)));
    EXPECT_FALSE(tex.Update(0, 1, 1, 1, texel, sizeof(texel)));
    const uint8_t two[8] = {};
    EXPECT_FALSE(tex.Update(0, 0, 2, 1, two, sizeof(two)));

    std::vector<uint8_t> px;
    ASSERT_TRUE(Sample(tex, 1, 1, px));
    EXPECT_EQ(9, px[0]);
    EXPECT_EQ(8, px[1]);
    EXPECT_EQ(7, px[2]);
    EXPECT_EQ(255, px[3]);
}

TEST_F(DiaBgfx_DynamicTextureTest, CreateDynamicUnsupportedSizesFailWithAnErrorAndLeaveNoTexture)
{
    Dia::Bgfx::Testing::BgfxLogCapture log;
    const unsigned deviceMax = bgfx::getCaps()->limits.maxTextureSize;
    BgfxTextureHandle tex(Dia::Core::StringCRC("edge4"));

    EXPECT_FALSE(tex.CreateDynamic(0x10000u, 1, TextureFormat::RGBA8));        // beyond uint16
    EXPECT_FALSE(tex.CreateDynamic(1, 0x10000u, TextureFormat::R32F));
    EXPECT_FALSE(tex.CreateDynamic(deviceMax + 1, 1, TextureFormat::RGBA8));   // beyond the device limit
    EXPECT_FALSE(tex.CreateDynamic(1, deviceMax + 1, TextureFormat::RGBA16F));
    EXPECT_EQ(4u, log.Errors("CreateDynamic"));

    // None of the failed creates produced a texture.
    const uint8_t texel[4] = {};
    EXPECT_FALSE(tex.Update(0, 0, 1, 1, texel, sizeof(texel)));
    EXPECT_EQ(0.0f, tex.GetSize().x);
}

TEST_F(DiaBgfx_DynamicTextureTest, FailedRecreateKeepsTheExistingTexture)
{
    if (!RequireShaders()) return;
    BgfxTextureHandle tex(Dia::Core::StringCRC("edge5"));
    ASSERT_TRUE(tex.CreateDynamic(kDim, kDim, TextureFormat::RGBA8, BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP));
    const auto a = SolidRGBA8(kDim, kDim, 10, 20, 30, 255);
    ASSERT_TRUE(tex.Update(0, 0, kDim, kDim, a.data(), a.size()));

    EXPECT_FALSE(tex.CreateDynamic(0, 4, TextureFormat::RGBA16F));
    EXPECT_EQ(static_cast<float>(kDim), tex.GetSize().x);
    std::vector<uint8_t> px;
    ASSERT_TRUE(Sample(tex, kDim, kDim, px));
    EXPECT_EQ(10, px[0]);
    EXPECT_TRUE(tex.Update(0, 0, 1, 1, a.data(), 4)); // still the 8x8 RGBA8 texture
}
