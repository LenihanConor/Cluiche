// TestRenderTargetDepthOnly.cpp - Google Test unit tests for RenderTargetDesc::depthOnly
//
// A depth-only target has no colour attachment (used by the shadow map). Depth must still be
// sampleable. Sampling reuses the sprite shader approach from TestRenderTargetDepth.cpp.

#include <gtest/gtest.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestReadback.h>
#include <DiaBgfx/Testing/BgfxTestShaders.h>

#include <cmath>

using Dia::Bgfx::RenderTarget;
using Dia::Bgfx::RenderTargetDesc;
using Dia::Bgfx::ShaderProgram;
using Dia::Bgfx::Testing::ReadPixelRGBA8;

namespace
{
    constexpr uint16_t kInvalid = bgfx::kInvalidHandle;
    constexpr uint16_t kSize = 16;
    constexpr bgfx::ViewId kSceneView = 30;
    constexpr bgfx::ViewId kSampleView = 31;

    struct SpriteVertex { float x, y, z, u, v; uint32_t abgr; };

    RenderTargetDesc MakeDepthOnlyDesc(uint16_t w = kSize, uint16_t h = kSize)
    {
        RenderTargetDesc d;
        d.width = w;
        d.height = h;
        d.hdrColour = false;
        d.sampleDepth = true;
        d.depthOnly = true;
        return d;
    }

    uint8_t ExpectedByte(float depth) { return static_cast<uint8_t>(std::lround(depth * 255.0f)); }
}

class DiaBgfx_RenderTargetDepthOnlyTest : public ::testing::Test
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

    // Samples tex into the red channel of a fresh RGBA8 target; returns centre pixel red, -1 on failure.
    int SampleToRed(bgfx::TextureHandle tex)
    {
        RenderTarget out;
        RenderTargetDesc d;
        d.width = kSize;
        d.height = kSize;
        if (!out.Create(d))
            return -1;
        bgfx::FrameBufferHandle fb;
        fb.idx = out.FramebufferIdx();
        bgfx::setViewFrameBuffer(kSampleView, fb);
        bgfx::setViewClear(kSampleView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x000000FF, 1.0f, 0);

        bgfx::VertexLayout layout;
        layout.begin()
            .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
            .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
            .end();
        bgfx::TransientVertexBuffer tvb;
        if (bgfx::getAvailTransientVertexBuffer(6, layout) != 6u)
            return -1;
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
        bgfx::setViewRect(kSampleView, 0, 0, kSize, kSize);
        bgfx::setVertexBuffer(0, &tvb);
        bgfx::setTexture(0, mSampler, tex);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
        bgfx::submit(kSampleView, bgfx::ProgramHandle{ mProgram.GetProgramHandle() });
        bgfx::frame();

        uint8_t px[4] = {};
        const bool ok = ReadPixelRGBA8(out.ColourTextureIdx(), kSize, kSize, kSize / 2, kSize / 2, px);
        bgfx::setViewFrameBuffer(kSampleView, BGFX_INVALID_HANDLE);
        bgfx::frame();
        out.Destroy();
        return ok ? px[0] : -1;
    }

    int ClearAndSample(RenderTarget& scene, float clearDepth)
    {
        bgfx::FrameBufferHandle fb;
        fb.idx = scene.FramebufferIdx();
        bgfx::setViewFrameBuffer(kSceneView, fb);
        bgfx::setViewRect(kSceneView, 0, 0, kSize, kSize);
        bgfx::setViewClear(kSceneView, BGFX_CLEAR_DEPTH, 0, clearDepth, 0);
        bgfx::touch(kSceneView);
        bgfx::TextureHandle depth;
        depth.idx = scene.DepthTextureIdx();
        return SampleToRed(depth);
    }

    Dia::Bgfx::Testing::BgfxTestDevice mDevice;
    ShaderProgram mProgram;
    bgfx::UniformHandle mSampler = BGFX_INVALID_HANDLE;
    bool mShadersFound = false;
    bool mLoaded = false;
};

TEST_F(DiaBgfx_RenderTargetDepthOnlyTest, CreateSucceedsWithNoColourTexture)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDepthOnlyDesc()));
    EXPECT_EQ(rt.ColourTextureIdx(), kInvalid);
    EXPECT_NE(rt.DepthTextureIdx(), kInvalid);
    EXPECT_NE(rt.FramebufferIdx(), kInvalid);
    rt.Destroy();
}

TEST_F(DiaBgfx_RenderTargetDepthOnlyTest, ByteSizeCountsDepthOnly)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDepthOnlyDesc(64, 32)));
    EXPECT_EQ(rt.ByteSize(), uint64_t(64) * 32 * 4);
    rt.Destroy();
    EXPECT_EQ(rt.ByteSize(), 0u);
}

TEST_F(DiaBgfx_RenderTargetDepthOnlyTest, DefaultDescStillHasColour)
{
    RenderTargetDesc d;
    d.width = 16;
    d.height = 16;
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(d));
    EXPECT_NE(rt.ColourTextureIdx(), kInvalid);
    EXPECT_EQ(rt.ByteSize(), uint64_t(16) * 16 * 8);
    rt.Destroy();
}

TEST_F(DiaBgfx_RenderTargetDepthOnlyTest, ResizeKeepsDepthOnly)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDepthOnlyDesc(32, 32)));
    ASSERT_TRUE(rt.Resize(64, 16));
    EXPECT_EQ(rt.Width(), 64);
    EXPECT_EQ(rt.Height(), 16);
    EXPECT_EQ(rt.ColourTextureIdx(), kInvalid);
    EXPECT_EQ(rt.ByteSize(), uint64_t(64) * 16 * 4);
    rt.Destroy();
}

TEST_F(DiaBgfx_RenderTargetDepthOnlyTest, ReadColourReturnsZero)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDepthOnlyDesc()));
    uint8_t buf[kSize * kSize * 4] = {};
    EXPECT_EQ(rt.ReadColour(buf, sizeof(buf)), 0u);
    EXPECT_FALSE(rt.ReadColourBlocking(buf, sizeof(buf)));
    rt.Destroy();
}

TEST_F(DiaBgfx_RenderTargetDepthOnlyTest, DefaultSamplerDepthOnlyIsCreatable)
{
    RenderTargetDesc d = MakeDepthOnlyDesc();
    d.depthDefaultSampler = true;
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(d));
    EXPECT_EQ(rt.ColourTextureIdx(), kInvalid);
    EXPECT_NE(rt.DepthTextureIdx(), kInvalid);
    rt.Destroy();
}

TEST_F(DiaBgfx_RenderTargetDepthOnlyTest, DepthIsSampleable)
{
    ASSERT_TRUE(mShadersFound) << Dia::Bgfx::Testing::MissingMessage();
    ASSERT_TRUE(mLoaded);
    RenderTarget scene;
    ASSERT_TRUE(scene.Create(MakeDepthOnlyDesc()));

    const float depths[] = { 0.25f, 0.75f };
    const int a = ClearAndSample(scene, depths[0]);
    const int b = ClearAndSample(scene, depths[1]);
    EXPECT_EQ(static_cast<int>(ExpectedByte(depths[0])), a);
    EXPECT_EQ(static_cast<int>(ExpectedByte(depths[1])), b);
    EXPECT_NE(a, b);

    bgfx::setViewFrameBuffer(kSceneView, BGFX_INVALID_HANDLE);
    bgfx::frame();
    scene.Destroy();
}
