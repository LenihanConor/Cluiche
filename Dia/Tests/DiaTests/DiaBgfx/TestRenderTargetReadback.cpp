// TestRenderTargetReadback.cpp - Google Test unit tests for RenderTarget readback (Goal 4, AC 8/12/13)
//
// Uses the headless BgfxTestDevice. Draws are clear-only views (setViewClear + touch)
// on views 30/31, which are routed to the target framebuffer.
//
// AC 8 split: the headless process has no swapchain, so "capture the final backbuffer with the
// target in use" is covered by the E2E stage (plan task 13). Here the scene target is read
// directly while it is set as a Canvas3D scene target and a view is routed to it.

#include <gtest/gtest.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx/Capture/FrameCaptureWriter.h>
#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx3D/Canvas3D.h>
#include <DiaBgfx3D/SceneTargetRouting.h>
#include "../../../../External/bimg/3rdparty/stb/stb_image.h" // decl only; implemented in DiaBgfx/StbImageImpl.cpp

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

using Dia::Bgfx::RenderTarget;
using Dia::Bgfx::RenderTargetDesc;
using Dia::Bgfx::FrameCaptureWriter;

namespace
{
    constexpr uint16_t kW = 16;
    constexpr uint16_t kH = 8;
    constexpr bgfx::ViewId kViewA = 30;
    constexpr bgfx::ViewId kViewB = 31;

    RenderTargetDesc MakeDesc(uint16_t w, uint16_t h, bool hdr = false)
    {
        RenderTargetDesc d;
        d.width = w;
        d.height = h;
        d.hdrColour = hdr;
        return d;
    }

    // Clears a rect of the target's framebuffer to rgba (0xRRGGBBAA) on the given view.
    void ClearRect(const RenderTarget& rt, bgfx::ViewId view, uint16_t x, uint16_t y,
                   uint16_t w, uint16_t h, uint32_t rgba)
    {
        bgfx::FrameBufferHandle fb;
        fb.idx = rt.FramebufferIdx();
        bgfx::setViewFrameBuffer(view, fb);
        bgfx::setViewRect(view, x, y, w, h);
        bgfx::setViewClear(view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, rgba, 1.0f, 0);
        bgfx::touch(view);
    }

    void Release(bgfx::ViewId view)
    {
        bgfx::setViewFrameBuffer(view, BGFX_INVALID_HANDLE);
    }

    bool PixelEq(const std::vector<uint8_t>& buf, uint16_t w, uint16_t x, uint16_t y,
                 uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
    {
        const size_t o = (static_cast<size_t>(y) * w + x) * 4;
        return buf[o] == r && buf[o + 1] == g && buf[o + 2] == b && buf[o + 3] == a;
    }

    float HalfToFloat(uint16_t h)
    {
        const uint32_t sign = (h >> 15) & 1u;
        const uint32_t exp = (h >> 10) & 0x1Fu;
        const uint32_t man = h & 0x3FFu;
        float v;
        if (exp == 0)       v = std::ldexp(static_cast<float>(man), -24);
        else if (exp == 31) v = man ? NAN : INFINITY;
        else                v = std::ldexp(static_cast<float>(man | 0x400u), static_cast<int>(exp) - 25);
        return sign ? -v : v;
    }
}

class DiaBgfx_RenderTargetReadbackTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!mDevice.Init())
            GTEST_SKIP() << mDevice.FailureReason();
    }
    void TearDown() override { mDevice.Shutdown(); }

    // Unrouting + pumping before destroy so views do not reference a dead framebuffer.
    void Finish(RenderTarget& rt)
    {
        Release(kViewA);
        Release(kViewB);
        bgfx::frame();
        rt.Destroy();
        Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames(4);
    }

    Dia::Bgfx::Testing::BgfxTestDevice mDevice;
};

TEST_F(DiaBgfx_RenderTargetReadbackTest, BlockingReadMatchesClearColourAllPixels)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(kW, kH)));
    ClearRect(rt, kViewA, 0, 0, kW, kH, 0x336699FF);

    std::vector<uint8_t> buf(kW * kH * 4, 0xAB);
    ASSERT_TRUE(rt.ReadColourBlocking(buf.data(), buf.size()));
    for (uint16_t y = 0; y < kH; ++y)
        for (uint16_t x = 0; x < kW; ++x)
            ASSERT_TRUE(PixelEq(buf, kW, x, y, 0x33, 0x66, 0x99)) << x << "," << y;
    Finish(rt);
}

TEST_F(DiaBgfx_RenderTargetReadbackTest, OrientationNotFlipped)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(kW, kH)));
    ClearRect(rt, kViewA, 0, 0, kW, kH, 0xFF0000FF);          // red everywhere
    ClearRect(rt, kViewB, 0, 0, kW / 2, kH / 2, 0x00FF00FF);  // green top-left quadrant

    std::vector<uint8_t> buf(kW * kH * 4, 0);
    ASSERT_TRUE(rt.ReadColourBlocking(buf.data(), buf.size()));
    for (uint16_t y = 0; y < kH; ++y)
        for (uint16_t x = 0; x < kW; ++x)
        {
            const bool topLeft = x < kW / 2 && y < kH / 2;
            if (topLeft)
                ASSERT_TRUE(PixelEq(buf, kW, x, y, 0, 255, 0)) << "green expected at " << x << "," << y;
            else
                ASSERT_TRUE(PixelEq(buf, kW, x, y, 255, 0, 0)) << "red expected at " << x << "," << y;
        }
    Finish(rt);
}

TEST_F(DiaBgfx_RenderTargetReadbackTest, AsyncTicketReadyAfterFramesAndBufferFilled)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(kW, kH)));
    ClearRect(rt, kViewA, 0, 0, kW, kH, 0x112233FF);

    std::vector<uint8_t> buf(kW * kH * 4, 0);
    const uint32_t ticket = rt.ReadColour(buf.data(), buf.size());
    ASSERT_NE(ticket, 0u);
    EXPECT_FALSE(rt.IsReadReady(ticket));
    EXPECT_FALSE(rt.IsReadReady(0));

    for (int i = 0; i < 8 && !rt.IsReadReady(ticket); ++i)
        rt.OnFrameSubmitted(bgfx::frame());
    ASSERT_TRUE(rt.IsReadReady(ticket));
    EXPECT_FALSE(rt.IsReadReady(ticket + 100));
    EXPECT_TRUE(PixelEq(buf, kW, 0, 0, 0x11, 0x22, 0x33));
    EXPECT_TRUE(PixelEq(buf, kW, kW - 1, kH - 1, 0x11, 0x22, 0x33));

    // A new read is allowed once the previous one is ready.
    EXPECT_NE(rt.ReadColour(buf.data(), buf.size()), 0u);
    for (int i = 0; i < 8; ++i)
        rt.OnFrameSubmitted(bgfx::frame());
    Finish(rt);
}

TEST_F(DiaBgfx_RenderTargetReadbackTest, FailurePathsReturnZeroAndWriteNothing)
{
    std::vector<uint8_t> buf(kW * kH * 4, 0xAB);

    RenderTarget none;
    EXPECT_EQ(none.ReadColour(buf.data(), buf.size()), 0u);
    EXPECT_FALSE(none.ReadColourBlocking(buf.data(), buf.size()));

    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(kW, kH)));
    ClearRect(rt, kViewA, 0, 0, kW, kH, 0x336699FF);

    EXPECT_EQ(rt.ReadColour(nullptr, buf.size()), 0u);
    EXPECT_EQ(rt.ReadColour(buf.data(), buf.size() - 1), 0u);
    EXPECT_FALSE(rt.ReadColourBlocking(buf.data(), buf.size() - 1));

    // Second read while one is in flight.
    const uint32_t ticket = rt.ReadColour(buf.data(), buf.size());
    ASSERT_NE(ticket, 0u);
    EXPECT_EQ(rt.ReadColour(buf.data(), buf.size()), 0u);
    for (int i = 0; i < 8 && !rt.IsReadReady(ticket); ++i)
        rt.OnFrameSubmitted(bgfx::frame());
    ASSERT_TRUE(rt.IsReadReady(ticket));

    // Rejected reads wrote nothing: verify with a sentinel buffer that was never passed to a valid read.
    std::vector<uint8_t> shortBuf(kW * kH * 4 - 1, 0xAB);
    EXPECT_FALSE(rt.ReadColourBlocking(shortBuf.data(), shortBuf.size()));
    for (uint8_t b : shortBuf) ASSERT_EQ(b, 0xAB);
    Finish(rt);
}

TEST_F(DiaBgfx_RenderTargetReadbackTest, Rgba16fReadsHalfFloats)
{
    RenderTarget rt;
    const uint32_t need = BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER | BGFX_CAPS_FORMAT_TEXTURE_2D;
    const bool supported = (bgfx::getCaps()->formats[bgfx::TextureFormat::RGBA16F] & need) == need;
    if (!supported)
    {
        EXPECT_FALSE(rt.Create(MakeDesc(kW, kH, true)));
        return;
    }
    ASSERT_TRUE(rt.Create(MakeDesc(kW, kH, true)));
    ClearRect(rt, kViewA, 0, 0, kW, kH, 0xFF8000FF); // 1.0, ~0.502, 0.0, 1.0

    std::vector<uint8_t> small(kW * kH * 4, 0xAB);
    EXPECT_EQ(rt.ReadColour(small.data(), small.size()), 0u); // 4 B/px is too small for RGBA16F

    std::vector<uint16_t> buf(kW * kH * 4, 0);
    ASSERT_TRUE(rt.ReadColourBlocking(reinterpret_cast<uint8_t*>(buf.data()), buf.size() * sizeof(uint16_t)));
    const float expected[4] = { 1.0f, 128.0f / 255.0f, 0.0f, 1.0f };
    for (size_t p = 0; p < static_cast<size_t>(kW) * kH; ++p)
        for (int c = 0; c < 4; ++c)
            ASSERT_NEAR(HalfToFloat(buf[p * 4 + c]), expected[c], 1e-3f) << "px " << p << " ch " << c;
    Finish(rt);
}

TEST_F(DiaBgfx_RenderTargetReadbackTest, PngRoundTrip)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(kW, kH)));
    ClearRect(rt, kViewA, 0, 0, kW, kH, 0xFF0000FF);
    ClearRect(rt, kViewB, 0, 0, kW / 2, kH / 2, 0x00FF00FF);

    std::vector<uint8_t> buf(kW * kH * 4, 0);
    ASSERT_TRUE(rt.ReadColourBlocking(buf.data(), buf.size()));

    const char* path = "RenderTargetReadbackTest.png";
    ASSERT_TRUE(FrameCaptureWriter::WriteRgba8Png(path, buf.data(), kW, kH));
    EXPECT_FALSE(FrameCaptureWriter::WriteRgba8Png(nullptr, buf.data(), kW, kH));
    EXPECT_FALSE(FrameCaptureWriter::WriteRgba8Png(path, nullptr, kW, kH));
    EXPECT_FALSE(FrameCaptureWriter::WriteRgba8Png(path, buf.data(), 0, kH));

    int w = 0, h = 0, comp = 0;
    std::vector<unsigned char> file;
    if (FILE* f = std::fopen(path, "rb"))
    {
        unsigned char tmp[1024];
        size_t n;
        while ((n = std::fread(tmp, 1, sizeof(tmp), f)) > 0)
            file.insert(file.end(), tmp, tmp + n);
        std::fclose(f);
    }
    ASSERT_FALSE(file.empty());
    unsigned char* px = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &w, &h, &comp, 4);
    ASSERT_NE(px, nullptr);
    EXPECT_EQ(w, kW);
    EXPECT_EQ(h, kH);
    EXPECT_EQ(std::memcmp(px, buf.data(), buf.size()), 0);
    stbi_image_free(px);
    std::remove(path);
    Finish(rt);
}

TEST_F(DiaBgfx_RenderTargetReadbackTest, ResizeThenReadReturnsNewSize)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(kW, kH)));
    ClearRect(rt, kViewA, 0, 0, kW, kH, 0xFF0000FF);
    std::vector<uint8_t> a(kW * kH * 4, 0);
    ASSERT_TRUE(rt.ReadColourBlocking(a.data(), a.size()));

    ASSERT_TRUE(rt.Resize(8, 4));
    ClearRect(rt, kViewA, 0, 0, 8, 4, 0x0000FFFF);
    std::vector<uint8_t> b(8 * 4 * 4, 0);
    ASSERT_TRUE(rt.ReadColourBlocking(b.data(), b.size()));
    for (uint16_t y = 0; y < 4; ++y)
        for (uint16_t x = 0; x < 8; ++x)
            ASSERT_TRUE(PixelEq(b, 8, x, y, 0, 0, 255)) << x << "," << y;
    Finish(rt);
}

TEST_F(DiaBgfx_RenderTargetReadbackTest, ReadResizeCyclesDoNotLeakTextures)
{
    RenderTarget rt;
    ASSERT_TRUE(rt.Create(MakeDesc(kW, kH)));
    std::vector<uint8_t> buf(64 * 64 * 4);

    auto cycle = [&](int i)
    {
        const uint16_t w = static_cast<uint16_t>(8 + (i % 4) * 8);
        const uint16_t h = static_cast<uint16_t>(8 + (i % 3) * 8);
        ASSERT_TRUE(rt.Resize(w, h));
        ClearRect(rt, kViewA, 0, 0, w, h, 0x336699FF);
        ASSERT_TRUE(rt.ReadColourBlocking(buf.data(), static_cast<size_t>(w) * h * 4));
    };

    cycle(0);
    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames(4);
    const uint32_t before = bgfx::getStats()->numTextures;
    for (int i = 1; i <= 20; ++i)
    {
        cycle(i);
        if (HasFatalFailure()) return;
    }
    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames(4);
    EXPECT_EQ(bgfx::getStats()->numTextures, before);
    Finish(rt);
}

// AC 8 (headless half): the scene target set on a Canvas3D, with a view routed to it by
// SceneTargetRouting::Apply, is read directly.
TEST_F(DiaBgfx_RenderTargetReadbackTest, SceneTargetOnCanvas3DReadsDirectly)
{
    Dia::Bgfx3D::Canvas3D canvas;
    RenderTarget scene;
    ASSERT_TRUE(scene.Create(MakeDesc(kW, kH)));
    canvas.SetSceneTarget(&scene);
    ASSERT_EQ(canvas.GetSceneTarget(), &scene);

    Dia::Bgfx3D::SceneTargetRouting::Apply(canvas.GetSceneTarget(), false, 8);
    bgfx::setViewRect(2, 0, 0, kW, kH);
    bgfx::setViewClear(2, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0xFF0000FF, 1.0f, 0);
    bgfx::touch(2);

    std::vector<uint8_t> buf(kW * kH * 4, 0);
    ASSERT_TRUE(canvas.GetSceneTarget()->ReadColourBlocking(buf.data(), buf.size()));
    EXPECT_TRUE(PixelEq(buf, kW, 0, 0, 255, 0, 0));
    EXPECT_TRUE(PixelEq(buf, kW, kW - 1, kH - 1, 255, 0, 0));

    Dia::Bgfx3D::SceneTargetRouting::Apply(nullptr, false, 8);
    canvas.SetSceneTarget(nullptr);
    bgfx::frame();
    scene.Destroy();
    Dia::Bgfx::Testing::BgfxTestDevice::PumpFrames(4);
}
