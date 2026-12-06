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
