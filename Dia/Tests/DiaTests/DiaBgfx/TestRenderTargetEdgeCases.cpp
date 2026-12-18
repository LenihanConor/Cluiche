// TestRenderTargetEdgeCases.cpp - gap-audit edge tests for RenderTarget and the pure capability
// decisions behind AC 9 (DiaBgfx3D Feature A, task 11).
//
// Two groups:
//  * DiaBgfx_RenderTargetCapsTest: no device. The capability decisions are pure functions of
//    bgfx format-caps words, so unsupported-device branches are exercised with synthetic caps.
//  * DiaBgfx_RenderTargetEdgeCaseTest: headless BgfxTestDevice (skips only when no device).

#include <gtest/gtest.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestLogCapture.h>
#include <DiaBgfx3D/SceneTargetPresent.h>

#include <cstdint>
#include <cstring>
#include <vector>

using Dia::Bgfx::CheckRenderTargetCaps;
using Dia::Bgfx::DescribeRenderTargetCaps;
using Dia::Bgfx::FitsDeviceTextureSize;
using Dia::Bgfx::RenderTarget;
using Dia::Bgfx::RenderTargetCapsResult;
using Dia::Bgfx::RenderTargetDesc;
using Dia::Bgfx::SupportsDynamicTextureFormat;
using Dia::Bgfx::SupportsTextureReadback;
using Dia::Bgfx::Testing::BgfxLogCapture;

namespace
{
    constexpr uint32_t kFb = BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER;
    constexpr uint32_t k2D = BGFX_CAPS_FORMAT_TEXTURE_2D;
    constexpr uint32_t kBoth = kFb | k2D;
    constexpr uint32_t kMax = 16384;
    constexpr uint16_t kInvalid = bgfx::kInvalidHandle;
    constexpr bgfx::ViewId kView = 30;

    RenderTargetDesc MakeDesc(uint16_t w, uint16_t h, bool hdr = false)
    {
        RenderTargetDesc d;
        d.width = w;
        d.height = h;
        d.hdrColour = hdr;
        return d;
    }

    void ClearTarget(const RenderTarget& rt, uint32_t rgba)
    {
        bgfx::FrameBufferHandle fb;
        fb.idx = rt.FramebufferIdx();
        bgfx::setViewFrameBuffer(kView, fb);
        bgfx::setViewRect(kView, 0, 0, rt.Width(), rt.Height());
        bgfx::setViewClear(kView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, rgba, 1.0f, 0);
        bgfx::touch(kView);
    }
}

// ============================================================================
// Pure capability decisions (AC 9): synthetic caps, no device
// ============================================================================

TEST(DiaBgfx_RenderTargetCapsTest, FullySupportedDeviceIsOk)
{
    EXPECT_EQ(CheckRenderTargetCaps(1920, 1080, kMax, false, false, kBoth, kBoth), RenderTargetCapsResult::Ok);
    EXPECT_EQ(CheckRenderTargetCaps(1920, 1080, kMax, true, false, kBoth, kBoth), RenderTargetCapsResult::Ok);
}

TEST(DiaBgfx_RenderTargetCapsTest, ColourFormatNeedsBothFramebufferAndSampleFlags)
{
    EXPECT_EQ(CheckRenderTargetCaps(64, 64, kMax, true, false, 0, kBoth), RenderTargetCapsResult::ColourFormatUnsupported);
    EXPECT_EQ(CheckRenderTargetCaps(64, 64, kMax, true, false, kFb, kBoth), RenderTargetCapsResult::ColourFormatUnsupported);
    EXPECT_EQ(CheckRenderTargetCaps(64, 64, kMax, true, false, k2D, kBoth), RenderTargetCapsResult::ColourFormatUnsupported);
    EXPECT_EQ(CheckRenderTargetCaps(64, 64, kMax, false, false, k2D, kBoth), RenderTargetCapsResult::ColourFormatUnsupported);
    // Extra unrelated flag bits do not matter.
    EXPECT_EQ(CheckRenderTargetCaps(64, 64, kMax, true, false, kBoth | 0x80u, kBoth), RenderTargetCapsResult::Ok);
}

TEST(DiaBgfx_RenderTargetCapsTest, DepthSamplingNeedsBothFlags)
{
    EXPECT_EQ(CheckRenderTargetCaps(64, 64, kMax, false, false, kBoth, 0), RenderTargetCapsResult::DepthSamplingUnsupported);
    EXPECT_EQ(CheckRenderTargetCaps(64, 64, kMax, false, false, kBoth, kFb), RenderTargetCapsResult::DepthSamplingUnsupported);
    EXPECT_EQ(CheckRenderTargetCaps(64, 64, kMax, false, false, kBoth, k2D), RenderTargetCapsResult::DepthSamplingUnsupported);
}

TEST(DiaBgfx_RenderTargetCapsTest, DepthOnlyIgnoresColourCapsButNotDepthCaps)
{
    EXPECT_EQ(CheckRenderTargetCaps(64, 64, kMax, true, true, 0, kBoth), RenderTargetCapsResult::Ok);
    EXPECT_EQ(CheckRenderTargetCaps(64, 64, kMax, true, true, 0, 0), RenderTargetCapsResult::DepthSamplingUnsupported);
}

TEST(DiaBgfx_RenderTargetCapsTest, SizeBeyondDeviceLimitIsRejectedAtTheBoundary)
{
    EXPECT_EQ(CheckRenderTargetCaps(4096, 4096, 4096, false, false, kBoth, kBoth), RenderTargetCapsResult::Ok);
    EXPECT_EQ(CheckRenderTargetCaps(4096, 1, 2048, false, false, kBoth, kBoth), RenderTargetCapsResult::SizeExceedsDevice);
    EXPECT_EQ(CheckRenderTargetCaps(1, 4096, 2048, false, false, kBoth, kBoth), RenderTargetCapsResult::SizeExceedsDevice);
    EXPECT_EQ(CheckRenderTargetCaps(2049, 2048, 2048, false, false, kBoth, kBoth), RenderTargetCapsResult::SizeExceedsDevice);
    EXPECT_EQ(CheckRenderTargetCaps(2048, 2048, 2048, false, false, kBoth, kBoth), RenderTargetCapsResult::Ok);
}

TEST(DiaBgfx_RenderTargetCapsTest, SizeIsReportedBeforeFormatProblems)
{
    EXPECT_EQ(CheckRenderTargetCaps(4096, 4096, 2048, true, false, 0, 0), RenderTargetCapsResult::SizeExceedsDevice);
    EXPECT_EQ(CheckRenderTargetCaps(64, 64, kMax, true, false, 0, 0), RenderTargetCapsResult::ColourFormatUnsupported);
}

TEST(DiaBgfx_RenderTargetCapsTest, EachFailureHasADistinctSpecificMessage)
{
    const char* size = DescribeRenderTargetCaps(RenderTargetCapsResult::SizeExceedsDevice, false);
    const char* rgba8 = DescribeRenderTargetCaps(RenderTargetCapsResult::ColourFormatUnsupported, false);
    const char* rgba16f = DescribeRenderTargetCaps(RenderTargetCapsResult::ColourFormatUnsupported, true);
    const char* depth = DescribeRenderTargetCaps(RenderTargetCapsResult::DepthSamplingUnsupported, false);
    ASSERT_NE(size, nullptr);
    ASSERT_NE(rgba8, nullptr);
    ASSERT_NE(rgba16f, nullptr);
    ASSERT_NE(depth, nullptr);
    EXPECT_NE(std::strstr(rgba16f, "RGBA16F"), nullptr);
    EXPECT_EQ(std::strstr(rgba8, "RGBA16F"), nullptr);
    EXPECT_NE(std::strstr(rgba8, "RGBA8"), nullptr);
    EXPECT_NE(std::strstr(depth, "depth"), nullptr);
    EXPECT_NE(std::strstr(size, "size"), nullptr);
    EXPECT_STRNE(size, rgba8);
    EXPECT_STRNE(rgba8, rgba16f);
    EXPECT_STRNE(rgba16f, depth);
    EXPECT_STRNE(depth, size);
}

TEST(DiaBgfx_RenderTargetCapsTest, DynamicTextureFormatNeedsSampleableFlag)
{
    EXPECT_TRUE(SupportsDynamicTextureFormat(k2D));
    EXPECT_TRUE(SupportsDynamicTextureFormat(kBoth));
    EXPECT_FALSE(SupportsDynamicTextureFormat(0));
    EXPECT_FALSE(SupportsDynamicTextureFormat(kFb));
}

TEST(DiaBgfx_RenderTargetCapsTest, DeviceTextureSizeLimit)
{
    EXPECT_TRUE(FitsDeviceTextureSize(1, 1, kMax));
    EXPECT_TRUE(FitsDeviceTextureSize(kMax, kMax, kMax));
    EXPECT_FALSE(FitsDeviceTextureSize(kMax + 1, 1, kMax));
    EXPECT_FALSE(FitsDeviceTextureSize(1, kMax + 1, kMax));
    EXPECT_FALSE(FitsDeviceTextureSize(0, 1, kMax));
    EXPECT_FALSE(FitsDeviceTextureSize(1, 0, kMax));
    EXPECT_FALSE(FitsDeviceTextureSize(65535, 65535, kMax));
}

TEST(DiaBgfx_RenderTargetCapsTest, ReadbackNeedsReadBackAndBlitSupport)
{
    EXPECT_TRUE(SupportsTextureReadback(BGFX_CAPS_TEXTURE_READ_BACK | BGFX_CAPS_TEXTURE_BLIT));
    EXPECT_FALSE(SupportsTextureReadback(BGFX_CAPS_TEXTURE_READ_BACK));
    EXPECT_FALSE(SupportsTextureReadback(BGFX_CAPS_TEXTURE_BLIT));
    EXPECT_FALSE(SupportsTextureReadback(0));
}

TEST(DiaBgfx_RenderTargetCapsTest, PresentOnlyWhenTargetEnabledAndInitialised)
{
    using Dia::Bgfx3D::ShouldPresentSceneTarget;
    EXPECT_TRUE(ShouldPresentSceneTarget(true, true, true));
    EXPECT_FALSE(ShouldPresentSceneTarget(true, true, false));
    EXPECT_FALSE(ShouldPresentSceneTarget(true, false, true));
    // AC 1: with no scene target nothing is ever submitted, whatever the other flags say.
    EXPECT_FALSE(ShouldPresentSceneTarget(false, true, true));
    EXPECT_FALSE(ShouldPresentSceneTarget(false, true, false));
    EXPECT_FALSE(ShouldPresentSceneTarget(false, false, true));
    EXPECT_FALSE(ShouldPresentSceneTarget(false, false, false));
}

// ============================================================================
// Device edge cases
// ============================================================================

class DiaBgfx_RenderTargetEdgeCaseTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!mDevice.Init())
            GTEST_SKIP() << mDevice.FailureReason();
    }
    void TearDown() override { mDevice.Shutdown(); }

    // Un-routes the clear view and pumps frames so deferred destruction runs.
    void Finish(RenderTarget& rt)
    {
        bgfx::setViewFrameBuffer(kView, BGFX_INVALID_HANDLE);
        bgfx::frame();
        rt.Destroy();
        Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames(4);
    }

    static uint16_t Textures() { return bgfx::getStats()->numTextures; }
    static uint16_t FrameBuffers() { return bgfx::getStats()->numFrameBuffers; }

    Dia::Bgfx::Testing::BgfxTestDevice mDevice;
};

TEST_F(DiaBgfx_RenderTargetEdgeCaseTest, MaximumSizeSucceedsOrFailsCleanlyMatchingDeviceCaps)
{
    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
    const uint16_t texBefore = Textures();
    const uint16_t fbBefore = FrameBuffers();
    const bool deviceFits = bgfx::getCaps()->limits.maxTextureSize >= 4096;

    RenderTarget rt;
    const bool created = rt.Create(MakeDesc(4096, 4096));
    EXPECT_EQ(created, deviceFits);
    if (created)
    {
        EXPECT_EQ(rt.Width(), 4096);
        EXPECT_EQ(rt.Height(), 4096);
        EXPECT_EQ(rt.ByteSize(), 4096ull * 4096ull * 8ull); // RGBA8 colour + D24S8 depth
    }
    else
    {
        EXPECT_EQ(rt.FramebufferIdx(), kInvalid);
        EXPECT_EQ(rt.ByteSize(), 0u);
    }
    rt.Destroy();
    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
    EXPECT_EQ(Textures(), texBefore);
    EXPECT_EQ(FrameBuffers(), fbBefore);
}

TEST_F(DiaBgfx_RenderTargetEdgeCaseTest, MaximumSizeHdrMatchesDeviceCapsAndSizesBytesAtEightPerPixel)
{
    const uint32_t flags = bgfx::getCaps()->formats[bgfx::TextureFormat::RGBA16F];
    const bool hdrSupported = (flags & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER) != 0 && (flags & BGFX_CAPS_FORMAT_TEXTURE_2D) != 0;
    const bool expected = hdrSupported && bgfx::getCaps()->limits.maxTextureSize >= 4096;

    RenderTarget rt;
    const bool created = rt.Create(MakeDesc(4096, 4096, true));
    EXPECT_EQ(created, expected);
    if (created)
        EXPECT_EQ(rt.ByteSize(), 4096ull * 4096ull * 12ull); // RGBA16F 8 + D24S8 4
    else
        EXPECT_EQ(rt.FramebufferIdx(), kInvalid);
    rt.Destroy();
    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
}

TEST_F(DiaBgfx_RenderTargetEdgeCaseTest, ExtremeAspectRatiosCreateAndReportTheirSize)
{
    ASSERT_GE(bgfx::getCaps()->limits.maxTextureSize, 4096u);
    RenderTarget wide;
    ASSERT_TRUE(wide.Create(MakeDesc(4096, 1)));
    EXPECT_EQ(wide.Width(), 4096);
    EXPECT_EQ(wide.Height(), 1);
    EXPECT_EQ(wide.ByteSize(), 4096ull * 8ull);
    wide.Destroy();

    RenderTarget tall;
    ASSERT_TRUE(tall.Create(MakeDesc(1, 4096)));
    EXPECT_EQ(tall.Width(), 1);
    EXPECT_EQ(tall.Height(), 4096);
    tall.Destroy();
    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
}

TEST_F(DiaBgfx_RenderTargetEdgeCaseTest, OneByOneTargetClearsAndReadsBackExactly)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(1, 1)));
    EXPECT_EQ(rt.ByteSize(), 8u);
    ClearTarget(rt, 0x12345678);

    uint8_t px[4] = { 0, 0, 0, 0 };
    ASSERT_TRUE(rt.ReadColourBlocking(px, sizeof(px)));
    EXPECT_EQ(px[0], 0x12);
    EXPECT_EQ(px[1], 0x34);
    EXPECT_EQ(px[2], 0x56);
    EXPECT_EQ(px[3], 0x78);

    // A 1x1 target also resizes and reads at the new size.
    ASSERT_TRUE(rt.Resize(2, 1));
    ClearTarget(rt, 0xAABBCCDD);
    uint8_t two[8] = {};
    ASSERT_TRUE(rt.ReadColourBlocking(two, sizeof(two)));
    EXPECT_EQ(two[0], 0xAA);
    EXPECT_EQ(two[4], 0xAA);
    EXPECT_EQ(two[7], 0xDD);
    Finish(rt);
}

TEST_F(DiaBgfx_RenderTargetEdgeCaseTest, ResizeToTheSameSizeSucceedsWithoutLeakAndStaysUsable)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(16, 8)));
    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
    const uint16_t texBefore = Textures();
    const uint16_t fbBefore = FrameBuffers();

    for (int i = 0; i < 5; ++i)
        ASSERT_TRUE(rt.Resize(16, 8));
    EXPECT_EQ(rt.Width(), 16);
    EXPECT_EQ(rt.Height(), 8);
    EXPECT_NE(rt.FramebufferIdx(), kInvalid);

    ClearTarget(rt, 0x336699FF);
    std::vector<uint8_t> buf(16 * 8 * 4, 0);
    ASSERT_TRUE(rt.ReadColourBlocking(buf.data(), buf.size()));
    EXPECT_EQ(buf[0], 0x33);
    EXPECT_EQ(buf[buf.size() - 2], 0x99);

    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
    EXPECT_EQ(FrameBuffers(), fbBefore);
    // Textures: colour + depth + the lazily created readback texture.
    EXPECT_EQ(Textures(), texBefore + 1);
    Finish(rt);
}

TEST_F(DiaBgfx_RenderTargetEdgeCaseTest, CreateAfterDestroyGivesAFreshWorkingTarget)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(8, 8)));
    rt.Destroy();
    ASSERT_TRUE(rt.Create(MakeDesc(4, 2)));
    EXPECT_EQ(rt.Width(), 4);
    EXPECT_EQ(rt.Height(), 2);
    EXPECT_NE(rt.ColourTextureIdx(), kInvalid);

    ClearTarget(rt, 0xFF8000FF);
    std::vector<uint8_t> buf(4 * 2 * 4, 0);
    ASSERT_TRUE(rt.ReadColourBlocking(buf.data(), buf.size()));
    EXPECT_EQ(buf[0], 0xFF);
    EXPECT_EQ(buf[1], 0x80);
    EXPECT_EQ(buf[2], 0x00);
    Finish(rt);
}

TEST_F(DiaBgfx_RenderTargetEdgeCaseTest, FailedCreateOnALiveTargetLeavesCleanDestroyedStateWithoutLeak)
{
    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
    const uint16_t texBefore = Textures();
    const uint16_t fbBefore = FrameBuffers();

    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(32, 32)));
    EXPECT_FALSE(rt.Create(MakeDesc(0, 32))); // documented: Create recreates, so the old target is gone
    EXPECT_EQ(rt.FramebufferIdx(), kInvalid);
    EXPECT_EQ(rt.ColourTextureIdx(), kInvalid);
    EXPECT_EQ(rt.Width(), 0);
    EXPECT_EQ(rt.ByteSize(), 0u);

    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
    EXPECT_EQ(Textures(), texBefore);
    EXPECT_EQ(FrameBuffers(), fbBefore);
}

TEST_F(DiaBgfx_RenderTargetEdgeCaseTest, ResizeKeepsTheHdrColourFormat)
{
    const uint32_t flags = bgfx::getCaps()->formats[bgfx::TextureFormat::RGBA16F];
    const bool hdrSupported = (flags & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER) != 0 && (flags & BGFX_CAPS_FORMAT_TEXTURE_2D) != 0;

    RenderTarget rt;
    if (!hdrSupported)
    {
        EXPECT_FALSE(rt.Create(MakeDesc(16, 16, true)));
        return;
    }
    ASSERT_TRUE(rt.Create(MakeDesc(16, 16, true)));
    ASSERT_TRUE(rt.Resize(32, 8));
    EXPECT_EQ(rt.ByteSize(), 32ull * 8ull * 12ull);
    Finish(rt);
}

// ============================================================================
// Failure logging (AC 9 / AC 11 / AC 13): assert the log, not just the return value
// ============================================================================

TEST_F(DiaBgfx_RenderTargetEdgeCaseTest, CreateFailuresLogAnErrorOnChannelBgfx)
{
    BgfxLogCapture log;
    RenderTarget rt;
    EXPECT_FALSE(rt.Create(MakeDesc(0, 0)));
    EXPECT_EQ(log.Errors("invalid size"), 1u);
    EXPECT_FALSE(rt.Create(MakeDesc(5000, 5000)));
    EXPECT_EQ(log.Errors("invalid size"), 2u);
    EXPECT_FALSE(rt.Resize(0, 4));
    EXPECT_EQ(log.Errors("Resize"), 1u);
}

TEST_F(DiaBgfx_RenderTargetEdgeCaseTest, ReadColourFailuresLogAnError)
{
    BgfxLogCapture log;
    std::vector<uint8_t> buf(16 * 8 * 4, 0);

    RenderTarget none;
    EXPECT_EQ(none.ReadColour(buf.data(), buf.size()), 0u);
    EXPECT_EQ(log.Errors("not created"), 1u);

    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(16, 8)));
    EXPECT_EQ(rt.ReadColour(nullptr, buf.size()), 0u);
    EXPECT_EQ(log.Errors("null buffer"), 1u);
    EXPECT_EQ(rt.ReadColour(buf.data(), buf.size() - 1), 0u);
    EXPECT_EQ(log.Errors("buffer too small"), 1u);

    const uint32_t ticket = rt.ReadColour(buf.data(), buf.size());
    ASSERT_NE(ticket, 0u);
    EXPECT_EQ(rt.ReadColour(buf.data(), buf.size()), 0u);
    EXPECT_EQ(log.Warnings("already in flight"), 1u);
    for (int i = 0; i < 8 && !rt.IsReadReady(ticket); ++i)
        rt.OnFrameSubmitted(bgfx::frame());
    Finish(rt);

    EXPECT_EQ(rt.ReadColour(buf.data(), buf.size()), 0u); // after Destroy
    EXPECT_EQ(log.Errors("not created"), 2u);
}

TEST_F(DiaBgfx_RenderTargetEdgeCaseTest, SuccessfulCreateAndResizeLogOnChannelBgfx)
{
    BgfxLogCapture log;
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(16, 16)));
    EXPECT_EQ(log.Count(Dia::Observation::Log::LogLevel::kInfo, "RenderTarget created 16x16"), 1u);
    ASSERT_TRUE(rt.Resize(8, 4));
    EXPECT_EQ(log.Count(Dia::Observation::Log::LogLevel::kInfo, "resized to 8x4"), 1u);
    rt.Destroy();
}

// ============================================================================
// Lifetime: Destroy / Resize while a read is in flight must be safe and invalidate the ticket
// ============================================================================

TEST_F(DiaBgfx_RenderTargetEdgeCaseTest, DestroyWhileReadInFlightInvalidatesTheTicketAndLeaksNothing)
{
    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
    const uint16_t texBefore = Textures();

    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(16, 8)));
    ClearTarget(rt, 0x336699FF);
    std::vector<uint8_t> buf(16 * 8 * 4, 0);
    const uint32_t ticket = rt.ReadColour(buf.data(), buf.size());
    ASSERT_NE(ticket, 0u);
    ASSERT_FALSE(rt.IsReadReady(ticket));

    bgfx::setViewFrameBuffer(kView, BGFX_INVALID_HANDLE);
    rt.Destroy();
    for (int i = 0; i < 8; ++i)
        rt.OnFrameSubmitted(bgfx::frame());

    // The frames passed, but the target that owned the read is gone: the stale ticket must not
    // report ready (the caller would otherwise trust a buffer nothing promised to fill).
    EXPECT_FALSE(rt.IsReadReady(ticket));
    EXPECT_EQ(rt.ReadColour(buf.data(), buf.size()), 0u); // destroyed target: still rejected
    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames();
    EXPECT_EQ(Textures(), texBefore);
}

TEST_F(DiaBgfx_RenderTargetEdgeCaseTest, ResizeWhileReadInFlightInvalidatesTheTicketAndAllowsANewRead)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(16, 8)));
    ClearTarget(rt, 0x336699FF);
    std::vector<uint8_t> oldBuf(16 * 8 * 4, 0);
    const uint32_t stale = rt.ReadColour(oldBuf.data(), oldBuf.size());
    ASSERT_NE(stale, 0u);

    ASSERT_TRUE(rt.Resize(4, 4));
    for (int i = 0; i < 8; ++i)
        rt.OnFrameSubmitted(bgfx::frame());
    EXPECT_FALSE(rt.IsReadReady(stale));

    // The resized target is immediately usable: blocking read at the new size works.
    ClearTarget(rt, 0x010203FF);
    std::vector<uint8_t> buf(4 * 4 * 4, 0);
    ASSERT_TRUE(rt.ReadColourBlocking(buf.data(), buf.size()));
    EXPECT_EQ(buf[0], 0x01);
    EXPECT_EQ(buf[1], 0x02);
    EXPECT_EQ(buf[2], 0x03);
    Finish(rt);
}

TEST_F(DiaBgfx_RenderTargetEdgeCaseTest, ReadyTicketStaysReadyAcrossALaterDestroy)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(8, 8)));
    ClearTarget(rt, 0x336699FF);
    std::vector<uint8_t> buf(8 * 8 * 4, 0);
    const uint32_t ticket = rt.ReadColour(buf.data(), buf.size());
    ASSERT_NE(ticket, 0u);
    for (int i = 0; i < 8 && !rt.IsReadReady(ticket); ++i)
        rt.OnFrameSubmitted(bgfx::frame());
    ASSERT_TRUE(rt.IsReadReady(ticket));
    EXPECT_EQ(buf[0], 0x33);

    Finish(rt); // completed reads are not retroactively invalidated
    EXPECT_TRUE(rt.IsReadReady(ticket));
}
