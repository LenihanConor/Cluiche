// TestRenderTargetDepth.cpp - Google Test unit tests for sampling RenderTarget depth (AC 5)
//
// Uses the headless BgfxTestDevice and the cooked vs_sprite/fs_sprite shaders
// (located via BgfxTestShaders.h; a missing shader root FAILS the test). The scene
// target's depth is written (cleared, or by real geometry) on view 30; view 31 then
// draws a full-screen quad that samples that depth texture into a second RGBA8 target.
//
// Tolerance: the readback is RGBA8, so one count is 1/255 = 3.9e-3, which is larger than
// the spec's 1e-3. Any in-tolerance result therefore equals the exact expected 8-bit
// value round(depth * 255); the tests assert exact byte equality. D24 precision
// (~6e-8) is far below one count, so geometry depth is exact too.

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
    constexpr uint16_t kSize = 16;
    constexpr bgfx::ViewId kSceneView = 30;
    constexpr bgfx::ViewId kSampleView = 31;

    struct SpriteVertex { float x, y, z, u, v; uint32_t abgr; };

    RenderTargetDesc MakeDesc()
    {
        RenderTargetDesc d;
        d.width = kSize;
        d.height = kSize;
        return d;
    }

    uint8_t ExpectedByte(float depth) { return static_cast<uint8_t>(std::lround(depth * 255.0f)); }

    void SubmitFullScreenQuad(bgfx::ViewId view, bgfx::ProgramHandle prog, bgfx::UniformHandle sampler,
                              bgfx::TextureHandle tex, float z, uint64_t state)
    {
        bgfx::VertexLayout layout;
        layout.begin()
            .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
            .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
            .end();

        bgfx::TransientVertexBuffer tvb;
        ASSERT_EQ(6u, bgfx::getAvailTransientVertexBuffer(6, layout));
        bgfx::allocTransientVertexBuffer(&tvb, 6, layout);
        SpriteVertex* v = reinterpret_cast<SpriteVertex*>(tvb.data);
        const uint32_t white = 0xFFFFFFFF;
        v[0] = { -1.f, -1.f, 0.f, 0.f, 1.f, white };
        v[1] = {  1.f, -1.f, 0.f, 1.f, 1.f, white };
        v[2] = {  1.f,  1.f, 0.f, 1.f, 0.f, white };
        v[3] = { -1.f, -1.f, 0.f, 0.f, 1.f, white };
        v[4] = {  1.f,  1.f, 0.f, 1.f, 0.f, white };
        v[5] = { -1.f,  1.f, 0.f, 0.f, 0.f, white };

        // Identity view; projection carries z as a translation (sprite VS forces z = 0 before it).
        const float view4[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
        const float proj[16]  = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,z,1 };
        bgfx::setViewTransform(view, view4, proj);
        bgfx::setViewRect(view, 0, 0, kSize, kSize);

        bgfx::setVertexBuffer(0, &tvb);
        bgfx::setTexture(0, sampler, tex);
        bgfx::setState(state);
        bgfx::submit(view, prog);
    }
}

class DiaBgfx_RenderTargetDepthTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!mDevice.Init())
            GTEST_SKIP() << mDevice.FailureReason();
        // A missing cooked-shader set is an environment error that must be loud, not a skip.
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
        mProgram = ShaderProgram(); // destroys the program before the device goes
        mDevice.Shutdown();
    }

    // Returns true if shaders are usable; otherwise records a failure naming the path.
    bool RequireShaders()
    {
        EXPECT_TRUE(mShadersFound) << Dia::Bgfx::Testing::MissingMessage();
        if (!mShadersFound)
            return false;
        EXPECT_TRUE(mLoaded) << "Failed to load vs_sprite/fs_sprite from '" << Dia::Bgfx::Testing::ShaderRoot() << "/dx11'";
        return mLoaded;
    }

    // Samples tex into the red channel of a fresh RGBA8 target and returns the centre pixel red byte.
    // Returns -1 on readback failure.
    int SampleToRed(bgfx::TextureHandle tex)
    {
        RenderTarget out;
        if (!out.Create(MakeDesc()))
            return -1;
        bgfx::FrameBufferHandle fb;
        fb.idx = out.FramebufferIdx();
        bgfx::setViewFrameBuffer(kSampleView, fb);
        bgfx::setViewClear(kSampleView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x000000FF, 1.0f, 0);
        SubmitFullScreenQuad(kSampleView, bgfx::ProgramHandle{ mProgram.GetProgramHandle() }, mSampler, tex, 0.0f,
                             BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
        bgfx::frame();

        uint8_t px[4] = {};
        const bool ok = ReadPixelRGBA8(out.ColourTextureIdx(), kSize, kSize, kSize / 2, kSize / 2, px);
        bgfx::setViewFrameBuffer(kSampleView, BGFX_INVALID_HANDLE);
        bgfx::frame();
        out.Destroy();
        return ok ? px[0] : -1;
    }

    void BindScene(const RenderTarget& scene)
    {
        bgfx::FrameBufferHandle fb;
        fb.idx = scene.FramebufferIdx();
        bgfx::setViewFrameBuffer(kSceneView, fb);
        bgfx::setViewRect(kSceneView, 0, 0, kSize, kSize);
    }

    void UnbindScene()
    {
        bgfx::setViewFrameBuffer(kSceneView, BGFX_INVALID_HANDLE);
        bgfx::frame();
    }

    int ClearAndSample(RenderTarget& scene, float clearDepth)
    {
        BindScene(scene);
        bgfx::setViewClear(kSceneView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x000000FF, clearDepth, 0);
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

TEST_F(DiaBgfx_RenderTargetDepthTest, ClearedDepthIsSampleable)
{
    if (!RequireShaders()) return;
    RenderTarget scene;
    ASSERT_TRUE(scene.Create(MakeDesc()));

    const float depths[] = { 0.0f, 0.25f, 0.75f, 1.0f };
    for (float d : depths)
        EXPECT_EQ(static_cast<int>(ExpectedByte(d)), ClearAndSample(scene, d)) << "depth " << d;

    UnbindScene();
    scene.Destroy();
}

TEST_F(DiaBgfx_RenderTargetDepthTest, SampledDepthTracksTheDepthTextureNotAConstant)
{
    if (!RequireShaders()) return;
    RenderTarget scene;
    ASSERT_TRUE(scene.Create(MakeDesc()));

    const int a = ClearAndSample(scene, 0.25f);
    const int b = ClearAndSample(scene, 0.75f);
    EXPECT_NE(a, b);
    EXPECT_EQ(static_cast<int>(ExpectedByte(0.25f)), a);
    EXPECT_EQ(static_cast<int>(ExpectedByte(0.75f)), b);
    // Wrong-value control: a 0.25 target must not read as 0.75.
    EXPECT_NE(static_cast<int>(ExpectedByte(0.75f)), a);

    UnbindScene();
    scene.Destroy();
}

TEST_F(DiaBgfx_RenderTargetDepthTest, GeometryWrittenDepthIsSampleable)
{
    if (!RequireShaders()) return;
    RenderTarget scene;
    ASSERT_TRUE(scene.Create(MakeDesc()));

    const float depths[] = { 0.25f, 0.75f };
    for (float z : depths)
    {
        BindScene(scene);
        bgfx::setViewClear(kSceneView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x000000FF, 1.0f, 0);
        // Real geometry at NDC z with depth test + write on (nothing sampled for colour).
        SubmitFullScreenQuad(kSceneView, bgfx::ProgramHandle{ mProgram.GetProgramHandle() }, mSampler,
                             BGFX_INVALID_HANDLE, z,
                             BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS);
        bgfx::TextureHandle depth;
        depth.idx = scene.DepthTextureIdx();
        EXPECT_EQ(static_cast<int>(ExpectedByte(z)), SampleToRed(depth)) << "geometry z " << z;
    }

    UnbindScene();
    scene.Destroy();
}
