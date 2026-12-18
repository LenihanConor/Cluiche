// TestSceneTargetPresent.cpp - Google Test unit tests for the scene-target present blit
//
// Uses the headless BgfxTestDevice and the cooked vs_sprite/fs_sprite shaders (located via
// BgfxTestShaders.h; a missing shader root FAILS the test). The device has no swapchain
// backbuffer, so a RenderTarget stands in for it: the present view's framebuffer is set to
// the stand-in and the whole stand-in is read back.

#include <gtest/gtest.h>
#include <DiaBgfx3D/Canvas3D.h>
#include <DiaBgfx3D/SceneTargetPresent.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestReadback.h>
#include <DiaBgfx/Testing/BgfxTestShaders.h>

#include <algorithm>
#include <set>
#include <vector>

using Dia::Bgfx::RenderTarget;
using Dia::Bgfx::RenderTargetDesc;
using Dia::Bgfx::ShaderProgram;
using Dia::Bgfx::Testing::ReadRegionRGBA8;
using Dia::Bgfx3D::BuildScenePresentViewRemap;
using Dia::Bgfx3D::kScenePresentOrderCount;
using Dia::Bgfx3D::kScenePresentOrderStart;
using Dia::Bgfx3D::kScenePresentViewId;
using Dia::Bgfx3D::SceneTargetPresent;

namespace
{
    constexpr bgfx::ViewId kFillViewA = 30;
    constexpr bgfx::ViewId kFillViewB = 31;
    constexpr bgfx::ViewId kFillViewC = 32;

    RenderTargetDesc MakeDesc(uint16_t w, uint16_t h)
    {
        RenderTargetDesc d;
        d.width = w;
        d.height = h;
        return d;
    }

    void BindView(bgfx::ViewId view, const RenderTarget& rt)
    {
        bgfx::FrameBufferHandle fb;
        fb.idx = rt.FramebufferIdx();
        bgfx::setViewFrameBuffer(view, fb);
    }

    // Clears the sub-rect of `view` (already bound to a target) to rgba.
    void ClearRect(bgfx::ViewId view, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint32_t rgba)
    {
        bgfx::setViewRect(view, x, y, w, h);
        bgfx::setViewClear(view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, rgba, 1.0f, 0);
        bgfx::touch(view);
    }

    struct Rgba { uint8_t r, g, b, a; };

    Rgba PixelAt(const std::vector<uint8_t>& buf, uint16_t width, uint16_t x, uint16_t y)
    {
        const size_t o = (static_cast<size_t>(y) * width + x) * 4;
        return { buf[o], buf[o + 1], buf[o + 2], buf[o + 3] };
    }

    bool Same(const Rgba& a, const Rgba& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }
}

class DiaBgfx3D_SceneTargetPresentTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!mDevice.Init())
            GTEST_SKIP() << mDevice.FailureReason();
        mShadersFound = Dia::Bgfx::Testing::IsAvailable();
        if (!mShadersFound)
            return;
        mLoaded = mProgram.Load(Dia::Bgfx::Testing::ShaderRoot(), "dx11", "sprite", "sprite");
    }

    void TearDown() override
    {
        mPresent.Shutdown();
        mProgram = ShaderProgram(); // destroys the program before the device goes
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

    // Fills src with an asymmetric pattern: colour A everywhere, B top-left, C bottom-right.
    void FillPattern(RenderTarget& src)
    {
        const uint16_t w = src.Width();
        const uint16_t h = src.Height();
        BindView(kFillViewA, src);
        BindView(kFillViewB, src);
        BindView(kFillViewC, src);
        ClearRect(kFillViewA, 0, 0, w, h, 0x2040C0FF);
        ClearRect(kFillViewB, 0, 0, static_cast<uint16_t>(w / 2), static_cast<uint16_t>(h / 4), 0xE02010FF);
        ClearRect(kFillViewC, static_cast<uint16_t>(w - w / 4), static_cast<uint16_t>(h - h / 2),
                  static_cast<uint16_t>(w / 4), static_cast<uint16_t>(h / 2), 0x20D040FF);
        bgfx::frame();
    }

    // Clears dst to magenta (a frame of its own) so an undrawn pixel is detectable.
    void ClearToMagenta(RenderTarget& dst)
    {
        BindView(kScenePresentViewId, dst);
        ClearRect(kScenePresentViewId, 0, 0, dst.Width(), dst.Height(), 0xFF00FFFF);
        bgfx::frame();
    }

    std::vector<uint8_t> Read(const RenderTarget& rt)
    {
        std::vector<uint8_t> buf(static_cast<size_t>(rt.Width()) * rt.Height() * 4, 0);
        EXPECT_TRUE(ReadRegionRGBA8(rt.ColourTextureIdx(), rt.Width(), rt.Height(), buf.data()));
        return buf;
    }

    Dia::Bgfx::Testing::BgfxTestDevice mDevice;
    ShaderProgram mProgram;
    SceneTargetPresent mPresent;
    bool mShadersFound = false;
    bool mLoaded = false;
};

TEST_F(DiaBgfx3D_SceneTargetPresentTest, SameSizeCopyIsExactAndNotFlipped)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mPresent.Init(&mProgram));

    RenderTarget src, dst;
    ASSERT_TRUE(src.Create(MakeDesc(16, 16)));
    ASSERT_TRUE(dst.Create(MakeDesc(16, 16)));
    FillPattern(src);
    ClearToMagenta(dst);

    const std::vector<uint8_t> expected = Read(src);
    // The pattern must be non-trivial, or the flip/stretch check is meaningless.
    std::set<uint32_t> colours;
    for (uint16_t y = 0; y < 16; ++y)
        for (uint16_t x = 0; x < 16; ++x)
        {
            const Rgba p = PixelAt(expected, 16, x, y);
            colours.insert((uint32_t(p.r) << 24) | (uint32_t(p.g) << 16) | (uint32_t(p.b) << 8) | p.a);
        }
    ASSERT_EQ(3u, colours.size());
    EXPECT_FALSE(Same(PixelAt(expected, 16, 0, 0), PixelAt(expected, 16, 0, 15)));
    EXPECT_FALSE(Same(PixelAt(expected, 16, 0, 0), PixelAt(expected, 16, 15, 0)));

    BindView(kScenePresentViewId, dst);
    mPresent.Submit(kScenePresentViewId, src.ColourTextureIdx(), 16, 16);
    bgfx::frame();

    const std::vector<uint8_t> got = Read(dst);
    ASSERT_EQ(expected.size(), got.size());
    EXPECT_EQ(expected, got);

    bgfx::setViewFrameBuffer(kScenePresentViewId, BGFX_INVALID_HANDLE);
    bgfx::frame();
    dst.Destroy();
    src.Destroy();
}

TEST_F(DiaBgfx3D_SceneTargetPresentTest, DifferentDestinationSizeMapsFullSourceOntoFullDestination)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mPresent.Init(&mProgram));

    RenderTarget src, dst;
    ASSERT_TRUE(src.Create(MakeDesc(16, 8)));
    ASSERT_TRUE(dst.Create(MakeDesc(32, 16)));
    FillPattern(src);
    ClearToMagenta(dst);

    const std::vector<uint8_t> s = Read(src);

    BindView(kScenePresentViewId, dst);
    mPresent.Submit(kScenePresentViewId, src.ColourTextureIdx(), 32, 16);
    bgfx::frame();

    const std::vector<uint8_t> d = Read(dst);
    ASSERT_EQ(static_cast<size_t>(32) * 16 * 4, d.size());
    // Corners and centre of the destination equal the matching source pixels (2x point upscale).
    EXPECT_TRUE(Same(PixelAt(s, 16, 0, 0),  PixelAt(d, 32, 0, 0)));
    EXPECT_TRUE(Same(PixelAt(s, 16, 15, 0), PixelAt(d, 32, 31, 0)));
    EXPECT_TRUE(Same(PixelAt(s, 16, 0, 7),  PixelAt(d, 32, 0, 15)));
    EXPECT_TRUE(Same(PixelAt(s, 16, 15, 7), PixelAt(d, 32, 31, 15)));
    EXPECT_TRUE(Same(PixelAt(s, 16, 8, 4),  PixelAt(d, 32, 16, 8)));
    // Every destination pixel is a source colour 2x-replicated: exact, no blur, nothing undrawn.
    for (uint16_t y = 0; y < 16; ++y)
        for (uint16_t x = 0; x < 32; ++x)
            EXPECT_TRUE(Same(PixelAt(s, 16, x / 2, y / 2), PixelAt(d, 32, x, y))) << x << "," << y;

    bgfx::setViewFrameBuffer(kScenePresentViewId, BGFX_INVALID_HANDLE);
    bgfx::frame();
    dst.Destroy();
    src.Destroy();
}

TEST_F(DiaBgfx3D_SceneTargetPresentTest, SubmitIsReentrantWithinAFrameAndTracksTheLatestSource)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mPresent.Init(&mProgram));

    RenderTarget red, blue, dst;
    ASSERT_TRUE(red.Create(MakeDesc(8, 8)));
    ASSERT_TRUE(blue.Create(MakeDesc(8, 8)));
    ASSERT_TRUE(dst.Create(MakeDesc(8, 8)));
    BindView(kFillViewA, red);
    BindView(kFillViewB, blue);
    ClearRect(kFillViewA, 0, 0, 8, 8, 0xFF0000FF);
    ClearRect(kFillViewB, 0, 0, 8, 8, 0x0000FFFF);
    bgfx::frame();
    ClearToMagenta(dst);

    // Two submits into the same view in one frame: the later draw wins.
    BindView(kScenePresentViewId, dst);
    mPresent.Submit(kScenePresentViewId, red.ColourTextureIdx(), 8, 8);
    mPresent.Submit(kScenePresentViewId, blue.ColourTextureIdx(), 8, 8);
    bgfx::frame();

    const std::vector<uint8_t> d = Read(dst);
    EXPECT_TRUE(Same({ 0x00, 0x00, 0xFF, 0xFF }, PixelAt(d, 8, 4, 4)));

    bgfx::setViewFrameBuffer(kScenePresentViewId, BGFX_INVALID_HANDLE);
    bgfx::frame();
    dst.Destroy();
    blue.Destroy();
    red.Destroy();
}

TEST_F(DiaBgfx3D_SceneTargetPresentTest, InitWithNullProgramFailsAndSubmitDrawsNothing)
{
    if (!RequireShaders()) return;
    EXPECT_FALSE(mPresent.Init(nullptr));
    EXPECT_FALSE(mPresent.IsInitialised());

    RenderTarget src, dst;
    ASSERT_TRUE(src.Create(MakeDesc(8, 8)));
    ASSERT_TRUE(dst.Create(MakeDesc(8, 8)));
    BindView(kFillViewA, src);
    ClearRect(kFillViewA, 0, 0, 8, 8, 0x00FF00FF);
    bgfx::frame();
    ClearToMagenta(dst);

    BindView(kScenePresentViewId, dst);
    mPresent.Submit(kScenePresentViewId, src.ColourTextureIdx(), 8, 8);
    bgfx::frame();

    const std::vector<uint8_t> d = Read(dst);
    EXPECT_TRUE(Same({ 0xFF, 0x00, 0xFF, 0xFF }, PixelAt(d, 8, 4, 4)));
    EXPECT_TRUE(Same({ 0xFF, 0x00, 0xFF, 0xFF }, PixelAt(d, 8, 0, 0)));

    bgfx::setViewFrameBuffer(kScenePresentViewId, BGFX_INVALID_HANDLE);
    bgfx::frame();
    dst.Destroy();
    src.Destroy();
}

TEST(DiaBgfx3D_SceneTargetPresentPure, InvalidProgramIsRejected)
{
    ShaderProgram unloaded; // never loaded: not valid
    SceneTargetPresent present;
    EXPECT_FALSE(present.Init(&unloaded));
    EXPECT_FALSE(present.IsInitialised());
    present.Submit(kScenePresentViewId, 0, 8, 8); // must not crash or touch bgfx
    present.Shutdown();
    present.Shutdown(); // idempotent
}

namespace
{
    // The full draw sequence: 0,1,2,3 (natural order) followed by the remapped range, dropping
    // views that are not used this frame (8 without a CellField renderer, 9 without present).
    std::vector<uint16_t> DrawSequence(bool present, bool cellField)
    {
        std::vector<uint16_t> seq = { 0, 1, 2, 3 };
        const auto remap = BuildScenePresentViewRemap(present, cellField);
        for (uint16_t v : remap)
        {
            if (v == 8 && !cellField) continue;
            if (v == 9 && !present) continue;
            seq.push_back(v);
        }
        return seq;
    }
}

TEST(DiaBgfx3D_SceneTargetPresentOrder, DrawOrderWithPresentAndCellField)
{
    const std::vector<uint16_t> expected = { 0, 1, 2, 3, 9, 4, 8, 5, 6, 7 };
    EXPECT_EQ(expected, DrawSequence(true, true));
}

TEST(DiaBgfx3D_SceneTargetPresentOrder, DrawOrderWithPresentNoCellField)
{
    const std::vector<uint16_t> expected = { 0, 1, 2, 3, 9, 4, 5, 6, 7 };
    EXPECT_EQ(expected, DrawSequence(true, false));
}

TEST(DiaBgfx3D_SceneTargetPresentOrder, DrawOrderWithoutPresentMatchesTheExistingOrder)
{
    EXPECT_EQ((std::vector<uint16_t>{ 0, 1, 2, 3, 4, 8, 5, 6, 7 }), DrawSequence(false, true));
    EXPECT_EQ((std::vector<uint16_t>{ 0, 1, 2, 3, 4, 5, 6, 7 }), DrawSequence(false, false));
}

TEST(DiaBgfx3D_SceneTargetPresentOrder, EveryVariantIsAPermutationOfTheRange)
{
    for (int mask = 0; mask < 4; ++mask)
    {
        const auto remap = BuildScenePresentViewRemap((mask & 1) != 0, (mask & 2) != 0);
        ASSERT_EQ(kScenePresentOrderCount, remap.size());
        std::set<uint16_t> seen(remap.begin(), remap.end());
        EXPECT_EQ(kScenePresentOrderCount, seen.size()) << "mask " << mask;
        EXPECT_EQ(kScenePresentOrderStart, *seen.begin()) << "mask " << mask;
        EXPECT_EQ(kScenePresentOrderStart + kScenePresentOrderCount - 1, *seen.rbegin()) << "mask " << mask;
    }
}

TEST(DiaBgfx3D_SceneTargetPresentOrder, PresentViewIdAndRangeCoverTheBaseCellFieldRange)
{
    EXPECT_EQ(9, kScenePresentViewId);
    EXPECT_EQ(4, kScenePresentOrderStart);
    EXPECT_EQ(6u, kScenePresentOrderCount);
    // Without present the CellField arrangement over 4..8 equals what the base Canvas applies.
    const auto remap = BuildScenePresentViewRemap(false, true);
    const unsigned short base[5] = { 4, 8, 5, 6, 7 };
    for (int i = 0; i < 5; ++i)
        EXPECT_EQ(base[i], remap[i]);
}

// Canvas3D construction defers all GPU work, so no device is needed.
TEST(DiaBgfx3D_SceneTargetPresentCanvas, PresentSceneTargetDefaultsOnAndRoundTrips)
{
    Dia::Bgfx3D::Canvas3D canvas;
    EXPECT_TRUE(canvas.GetPresentSceneTarget());
    canvas.SetPresentSceneTarget(false);
    EXPECT_FALSE(canvas.GetPresentSceneTarget());
    canvas.SetPresentSceneTarget(true);
    EXPECT_TRUE(canvas.GetPresentSceneTarget());
}
