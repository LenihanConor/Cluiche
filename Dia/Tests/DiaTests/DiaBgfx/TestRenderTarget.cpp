// TestRenderTarget.cpp - Google Test unit tests for RenderTarget
//
// Uses the headless BgfxTestDevice (hidden window, D3D11). Tests skip only when
// no bgfx device can be created (no GPU).

#include <gtest/gtest.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx/Testing/BgfxTestDevice.h>

using Dia::Bgfx::RenderTarget;
using Dia::Bgfx::RenderTargetDesc;

namespace
{
    constexpr uint16_t kInvalid = bgfx::kInvalidHandle;

    RenderTargetDesc MakeDesc(uint16_t w, uint16_t h, bool hdr = false)
    {
        RenderTargetDesc d;
        d.width = w;
        d.height = h;
        d.hdrColour = hdr;
        return d;
    }
}

class DiaBgfx_RenderTargetTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!mDevice.Init())
            GTEST_SKIP() << mDevice.FailureReason();
    }
    void TearDown() override { mDevice.Shutdown(); }

    Dia::Bgfx::Testing::BgfxTestDevice mDevice;
};

TEST_F(DiaBgfx_RenderTargetTest, CreateValidSizesSucceeds)
{
    for (uint16_t size : { uint16_t(1), uint16_t(256), uint16_t(4096) })
    {
        RenderTarget rt;
        EXPECT_TRUE(rt.Create(MakeDesc(size, size))) << "size " << size;
        rt.Destroy();
    }
}

TEST_F(DiaBgfx_RenderTargetTest, CreateZeroOrOversizeFails)
{
    RenderTarget rt;
    EXPECT_FALSE(rt.Create(MakeDesc(0, 0)));
    EXPECT_FALSE(rt.Create(MakeDesc(0, 64)));
    EXPECT_FALSE(rt.Create(MakeDesc(64, 0)));
    EXPECT_FALSE(rt.Create(MakeDesc(4097, 64)));
    EXPECT_FALSE(rt.Create(MakeDesc(64, 4097)));
    EXPECT_EQ(rt.FramebufferIdx(), kInvalid);
}

TEST_F(DiaBgfx_RenderTargetTest, ReportsWidthAndHeight)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(128, 64)));
    EXPECT_EQ(rt.Width(), 128);
    EXPECT_EQ(rt.Height(), 64);
    rt.Destroy();
}

TEST_F(DiaBgfx_RenderTargetTest, IndicesValidAfterCreateInvalidAfterDestroy)
{
    RenderTarget rt;
    EXPECT_EQ(rt.ColourTextureIdx(), kInvalid);
    ASSERT_TRUE(rt.Create(MakeDesc(32, 32)));
    EXPECT_NE(rt.ColourTextureIdx(), kInvalid);
    EXPECT_NE(rt.DepthTextureIdx(), kInvalid);
    EXPECT_NE(rt.FramebufferIdx(), kInvalid);
    rt.Destroy();
    EXPECT_EQ(rt.ColourTextureIdx(), kInvalid);
    EXPECT_EQ(rt.DepthTextureIdx(), kInvalid);
    EXPECT_EQ(rt.FramebufferIdx(), kInvalid);
    EXPECT_EQ(rt.Width(), 0);
    EXPECT_EQ(rt.Height(), 0);
}

TEST_F(DiaBgfx_RenderTargetTest, DestroyIsIdempotent)
{
    RenderTarget never;
    never.Destroy();
    never.Destroy();

    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(16, 16)));
    rt.Destroy();
    rt.Destroy();
    EXPECT_EQ(rt.FramebufferIdx(), kInvalid);
}

TEST_F(DiaBgfx_RenderTargetTest, CreateTwiceRecreatesWithoutLeak)
{
    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
    const bgfx::Stats* stats = bgfx::getStats();
    const uint16_t texturesBefore = stats->numTextures;
    const uint16_t fbBefore = stats->numFrameBuffers;

    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(32, 32)));
    ASSERT_TRUE(rt.Create(MakeDesc(48, 24)));
    EXPECT_EQ(rt.Width(), 48);
    EXPECT_EQ(rt.Height(), 24);
    rt.Destroy();

    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
    stats = bgfx::getStats();
    EXPECT_EQ(stats->numTextures, texturesBefore);
    EXPECT_EQ(stats->numFrameBuffers, fbBefore);
}

TEST_F(DiaBgfx_RenderTargetTest, ResizeChangesSizeAndKeepsIndicesValid)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(64, 64)));
    ASSERT_TRUE(rt.Resize(128, 32));
    EXPECT_EQ(rt.Width(), 128);
    EXPECT_EQ(rt.Height(), 32);
    EXPECT_NE(rt.ColourTextureIdx(), kInvalid);
    EXPECT_NE(rt.DepthTextureIdx(), kInvalid);
    EXPECT_NE(rt.FramebufferIdx(), kInvalid);
    rt.Destroy();
}

TEST_F(DiaBgfx_RenderTargetTest, ResizeToInvalidSizeFailsAndKeepsOldTarget)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(64, 48)));
    const uint16_t fb = rt.FramebufferIdx();

    EXPECT_FALSE(rt.Resize(0, 10));
    EXPECT_FALSE(rt.Resize(10, 0));
    EXPECT_FALSE(rt.Resize(4097, 10));
    EXPECT_EQ(rt.Width(), 64);
    EXPECT_EQ(rt.Height(), 48);
    EXPECT_EQ(rt.FramebufferIdx(), fb);
    EXPECT_NE(rt.ColourTextureIdx(), kInvalid);
    rt.Destroy();
}

TEST_F(DiaBgfx_RenderTargetTest, ResizeOnNeverCreatedFails)
{
    RenderTarget rt;
    EXPECT_FALSE(rt.Resize(64, 64));
    EXPECT_EQ(rt.FramebufferIdx(), kInvalid);
}

TEST_F(DiaBgfx_RenderTargetTest, HdrColourMatchesCaps)
{
    const uint32_t flags = bgfx::getCaps()->formats[bgfx::TextureFormat::RGBA16F];
    const bool supported = (flags & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER) != 0
                        && (flags & BGFX_CAPS_FORMAT_TEXTURE_2D) != 0;
    RenderTarget rt;
    EXPECT_EQ(rt.Create(MakeDesc(32, 32, true)), supported);
    rt.Destroy();
}

TEST_F(DiaBgfx_RenderTargetTest, HundredResizesLeakNothing)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(64, 64)));

    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
    const bgfx::Stats* stats = bgfx::getStats();
    const uint16_t texturesBefore = stats->numTextures;
    const uint16_t fbBefore = stats->numFrameBuffers;

    for (int i = 0; i < 100; ++i)
    {
        ASSERT_TRUE(rt.Resize((i % 2) ? 64 : 96, (i % 2) ? 64 : 48));
        if (i % 10 == 0)
            Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames(1);
    }
    ASSERT_TRUE(rt.Resize(64, 64));

    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
    stats = bgfx::getStats();
    EXPECT_EQ(stats->numTextures, texturesBefore);
    EXPECT_EQ(stats->numFrameBuffers, fbBefore);
    rt.Destroy();
}
