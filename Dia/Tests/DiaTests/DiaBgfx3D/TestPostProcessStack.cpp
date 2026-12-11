// TestPostProcessStack.cpp - Feature D task 1: composite skeleton, view order, identity, viewport rect.
//
// Uses the headless BgfxTestDevice and the cooked vs/fs_post_composite shaders (located via
// BgfxTestShaders.h; a missing shader root FAILS the test). A RenderTarget stands in for the
// backbuffer: the composite view's framebuffer is set to it and it is read back.

#include <gtest/gtest.h>
#include <DiaBgfx3D/PostProcessStack.h>
#include <DiaBgfx3D/RenderPipeline.h>
#include <DiaBgfx3D/SceneTargetPresent.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestReadback.h>
#include <DiaBgfx/Testing/BgfxTestShaders.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

using Dia::Bgfx::RenderTarget;
using Dia::Bgfx::RenderTargetDesc;
using Dia::Bgfx::ShaderProgram;
using Dia::Bgfx::Testing::ReadRegionRGBA8;
using Dia::Bgfx3D::CompositeParams;
using Dia::Bgfx3D::PostProcessStack;
using Dia::Bgfx3D::ViewportRect;
using Dia::Bgfx3D::kPostCompositeViewId;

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

    bool Near(const Rgba& a, const Rgba& b, int tol)
    {
        return std::abs(int(a.r) - int(b.r)) <= tol && std::abs(int(a.g) - int(b.g)) <= tol
            && std::abs(int(a.b) - int(b.b)) <= tol && std::abs(int(a.a) - int(b.a)) <= tol;
    }
}

class DiaBgfx3D_PostProcessStackTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!mDevice.Init())
            GTEST_SKIP() << mDevice.FailureReason();
        mShadersFound = Dia::Bgfx::Testing::IsAvailable();
        if (!mShadersFound)
            return;
        mLoaded = mProgram.LoadFromPath(Dia::Bgfx::Testing::ShaderRoot(), "dx11",
                                        "3d/vs_post_composite.bin", "3d/fs_post_stack.bin");
    }

    void TearDown() override
    {
        mStack.Shutdown();
        mProgram = ShaderProgram();
        mDevice.Shutdown();
    }

    bool RequireShaders()
    {
        EXPECT_TRUE(mShadersFound) << Dia::Bgfx::Testing::MissingMessage();
        if (!mShadersFound)
            return false;
        EXPECT_TRUE(mLoaded) << "Failed to load vs/fs_post_composite from '" << Dia::Bgfx::Testing::ShaderRoot() << "/dx11/3d'";
        return mLoaded;
    }

    // Asymmetric pattern: colour A everywhere, B top-left, C bottom-right.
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

    void FillSolid(RenderTarget& rt, uint32_t rgba)
    {
        BindView(kFillViewA, rt);
        ClearRect(kFillViewA, 0, 0, rt.Width(), rt.Height(), rgba);
        bgfx::frame();
    }

    void ClearToMagenta(RenderTarget& dst)
    {
        BindView(kPostCompositeViewId, dst);
        ClearRect(kPostCompositeViewId, 0, 0, dst.Width(), dst.Height(), 0xFF00FFFF);
        bgfx::frame();
    }

    std::vector<uint8_t> Read(const RenderTarget& rt)
    {
        std::vector<uint8_t> buf(static_cast<size_t>(rt.Width()) * rt.Height() * 4, 0);
        EXPECT_TRUE(ReadRegionRGBA8(rt.ColourTextureIdx(), rt.Width(), rt.Height(), buf.data()));
        return buf;
    }

    void ReleaseView()
    {
        bgfx::setViewFrameBuffer(kPostCompositeViewId, BGFX_INVALID_HANDLE);
        bgfx::frame();
    }

    Dia::Bgfx::Testing::BgfxTestDevice mDevice;
    ShaderProgram mProgram;
    PostProcessStack mStack;
    Dia::Graphics3D::Camera3D mCamera;
    bool mShadersFound = false;
    bool mLoaded = false;
};

TEST(DiaBgfx3D_PostProcessStackPure, DefaultsHaveEveryEffectOff)
{
    const CompositeParams p;
    EXPECT_EQ(0.0f, p.tilt.strength);
    EXPECT_EQ(0.0f, p.haze.strength);
    EXPECT_FALSE(p.sky.enabled);
    EXPECT_FALSE(p.silhouette.enabled);
    EXPECT_EQ(0.0f, p.vignette);
    EXPECT_FLOAT_EQ(0.85f, p.haze.maxBlend);
    EXPECT_FLOAT_EQ(7.0f, p.tilt.maxBlurPx);
    EXPECT_FLOAT_EQ(0.99999f, p.sky.depthThreshold);
    EXPECT_FLOAT_EQ(12.0f, p.silhouette.wobbleHz);
}

TEST(DiaBgfx3D_PostProcessStackPure, InvalidProgramIsRejectedAndDrawIsSafe)
{
    ShaderProgram unloaded;
    PostProcessStack stack;
    EXPECT_FALSE(stack.Init(&unloaded));
    EXPECT_FALSE(stack.Init(nullptr));
    EXPECT_FALSE(stack.IsInitialised());
    RenderTarget none; // never created
    Dia::Graphics3D::Camera3D cam;
    stack.Draw(cam, none, ViewportRect{ 0, 0, 8, 8 }, 0.0f); // must not crash or touch bgfx
    stack.Shutdown();
    stack.Shutdown(); // idempotent
}

TEST(DiaBgfx3D_PostProcessStackPure, AddPassStoresUpToTheLimitAndRejectsNull)
{
    struct NullPass : Dia::Bgfx3D::IPostPass { void Draw(const Dia::Bgfx3D::PostInputs&) override {} };
    PostProcessStack stack;
    NullPass pass;
    EXPECT_FALSE(stack.AddPass(nullptr));
    for (size_t i = 0; i < Dia::Bgfx3D::kPostProcessMaxPasses; ++i)
        EXPECT_TRUE(stack.AddPass(&pass));
    EXPECT_FALSE(stack.AddPass(&pass));
    EXPECT_EQ(Dia::Bgfx3D::kPostProcessMaxPasses, stack.PassCount());
}

// AC 11 (CPU): the composite view sits after the scene views 0-3 and before views 4-7.
TEST(DiaBgfx3D_PostProcessStackPure, CompositeViewDrawsAfterSceneViewsAndBeforeUiViews)
{
    for (int cellField = 0; cellField < 2; ++cellField)
    {
        const auto remap = Dia::Bgfx3D::BuildScenePresentViewRemap(true, cellField != 0);
        size_t compositePos = remap.size();
        for (size_t i = 0; i < remap.size(); ++i)
            if (remap[i] == kPostCompositeViewId)
                compositePos = i;
        ASSERT_LT(compositePos, remap.size());
        EXPECT_EQ(0u, compositePos); // first of 4..9, so after views 0-3 and before 4-7
        for (uint16_t ui = 4; ui <= 7; ++ui)
        {
            size_t pos = remap.size();
            for (size_t i = 0; i < remap.size(); ++i)
                if (remap[i] == ui)
                    pos = i;
            EXPECT_GT(pos, compositePos) << "view " << ui;
        }
    }
    EXPECT_GT(kPostCompositeViewId, 3);
}

// Task 8: the uniform block layout the shaders read (post/params.sh).
TEST(DiaBgfx3D_PostProcessStackPure, PackCompositeUniformsMatchesTheShaderLayout)
{
    CompositeParams p;
    p.tilt = { 0.5f, 0.3f, 0.2f, 9.0f };
    p.haze.strength = 0.7f; p.haze.startDistance = 5.0f; p.haze.scaleDistance = 20.0f; p.haze.maxBlend = 0.6f;
    p.haze.colour = 0x80402010; // R = bits 0-7
    p.sky.enabled = true; p.sky.cloudAmount = 0.4f; p.sky.cloudScale = 2.0f; p.sky.cloudDriftSpeed = -0.5f;
    p.sky.cloudEdgeInk = 0.25f; p.sky.depthThreshold = 0.9f; p.sky.cloudEdgeWidth = 0.07f;
    p.sky.horizon = 0xFF0000FF; p.sky.zenith = 0xFF00FF00; p.sky.cloud = 0x00FF0000;
    p.silhouette.enabled = true; p.silhouette.threshold = 0.1f; p.silhouette.softness = 0.2f;
    p.silhouette.wobblePx = 1.5f; p.silhouette.wobbleHz = 6.0f; p.silhouette.inkColour = 0xFFFFFFFF;
    p.vignette = 0.3f;
    float u[Dia::Bgfx3D::kCompositeUniformCount][4];
    Dia::Bgfx3D::PackCompositeUniforms(p, 2.0f, 200, 100, u);
    EXPECT_FLOAT_EQ(0.5f, u[0][0]); EXPECT_FLOAT_EQ(9.0f, u[0][3]);
    EXPECT_FLOAT_EQ(0.7f, u[1][0]); EXPECT_FLOAT_EQ(20.0f, u[1][2]); EXPECT_FLOAT_EQ(0.6f, u[1][3]);
    EXPECT_FLOAT_EQ(0x10 / 255.0f, u[2][0]); EXPECT_FLOAT_EQ(0x80 / 255.0f, u[2][3]);
    EXPECT_FLOAT_EQ(1.0f, u[3][0]); EXPECT_FLOAT_EQ(-0.5f, u[3][3]);
    EXPECT_FLOAT_EQ(0.25f, u[4][0]); EXPECT_FLOAT_EQ(0.9f, u[4][1]); EXPECT_FLOAT_EQ(0.07f, u[4][2]);
    EXPECT_FLOAT_EQ(1.0f, u[5][0]); EXPECT_FLOAT_EQ(0.0f, u[5][1]);
    EXPECT_FLOAT_EQ(1.0f, u[6][1]); EXPECT_FLOAT_EQ(0.0f, u[6][0]);
    EXPECT_FLOAT_EQ(1.0f, u[7][2]); EXPECT_FLOAT_EQ(0.0f, u[7][3]);
    EXPECT_FLOAT_EQ(1.0f, u[8][0]); EXPECT_FLOAT_EQ(1.5f, u[8][3]);
    EXPECT_FLOAT_EQ(6.0f, u[9][0]);
    EXPECT_FLOAT_EQ(1.0f, u[10][3]);
    EXPECT_FLOAT_EQ(0.3f, u[11][0]); EXPECT_FLOAT_EQ(2.0f, u[11][1]);
    EXPECT_FLOAT_EQ(1.0f / 200.0f, u[11][2]); EXPECT_FLOAT_EQ(1.0f / 100.0f, u[11][3]);
    const CompositeParams off;
    Dia::Bgfx3D::PackCompositeUniforms(off, 0.0f, 0, 0, u);
    EXPECT_FLOAT_EQ(0.0f, u[3][0]); // sky disabled packs 0
    EXPECT_FLOAT_EQ(0.0f, u[11][2]); // zero size does not divide by zero
}

// AC 1: identity with every effect off.
TEST_F(DiaBgfx3D_PostProcessStackTest, IdentityWithEveryEffectOff)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));
    mStack.SetComposite(CompositeParams{});

    RenderTarget scene, dst;
    ASSERT_TRUE(scene.Create(MakeDesc(16, 16)));
    ASSERT_TRUE(dst.Create(MakeDesc(16, 16)));
    FillPattern(scene);
    ClearToMagenta(dst);
    const std::vector<uint8_t> expected = Read(scene);

    BindView(kPostCompositeViewId, dst);
    mStack.Draw(mCamera, scene, ViewportRect{ 0, 0, 16, 16 }, 0.0f);
    bgfx::frame();

    const std::vector<uint8_t> got = Read(dst);
    ASSERT_EQ(expected.size(), got.size());
    for (uint16_t y = 0; y < 16; ++y)
        for (uint16_t x = 0; x < 16; ++x)
            EXPECT_TRUE(Near(PixelAt(expected, 16, x, y), PixelAt(got, 16, x, y), 1)) << x << "," << y;
    // Not flipped: the pattern is asymmetric.
    EXPECT_FALSE(Same(PixelAt(got, 16, 0, 0), PixelAt(got, 16, 0, 15)));

    ReleaseView();
    dst.Destroy();
    scene.Destroy();
}

// Task 8: a pass built from the post/*.sh includes alone (fs_post_includes_test.sc has its own copy of the
// chain) renders the same as the default composite (fs_post_stack.sc) for the same params.
TEST_F(DiaBgfx3D_PostProcessStackTest, IncludeOnlyPassEqualsTheCompositeForTheSameParams)
{
    if (!RequireShaders()) return;
    Dia::Bgfx::ShaderProgram includeOnly;
    ASSERT_TRUE(includeOnly.LoadFromPath(Dia::Bgfx::Testing::ShaderRoot(), "dx11",
                                         "3d/vs_post_composite.bin", "3d/fs_post_includes_test.bin"))
        << "Failed to load fs_post_includes_test from '" << Dia::Bgfx::Testing::ShaderRoot() << "/dx11/3d'";
    PostProcessStack other;
    ASSERT_TRUE(mStack.Init(&mProgram));
    ASSERT_TRUE(other.Init(&includeOnly));

    CompositeParams params;
    params.tilt.strength = 0.0f; // every effect still identity until tasks 2-5; a non-default block is uploaded
    params.haze.colour = 0xFF8090A0;
    params.sky.horizon = 0xFF112233;
    params.sky.cloudAmount = 0.25f;
    params.silhouette.threshold = 0.5f;
    params.vignette = 0.0f;
    mStack.SetComposite(params);
    other.SetComposite(params);

    RenderTarget scene, dstA, dstB;
    ASSERT_TRUE(scene.Create(MakeDesc(16, 16)));
    ASSERT_TRUE(dstA.Create(MakeDesc(16, 16)));
    ASSERT_TRUE(dstB.Create(MakeDesc(16, 16)));
    FillPattern(scene);
    ClearToMagenta(dstA);
    ClearToMagenta(dstB);

    BindView(kPostCompositeViewId, dstA);
    mStack.Draw(mCamera, scene, ViewportRect{ 0, 0, 16, 16 }, 1.5f);
    bgfx::frame();
    const std::vector<uint8_t> a = Read(dstA);

    BindView(kPostCompositeViewId, dstB);
    other.Draw(mCamera, scene, ViewportRect{ 0, 0, 16, 16 }, 1.5f);
    bgfx::frame();
    const std::vector<uint8_t> b = Read(dstB);

    ASSERT_EQ(a.size(), b.size());
    EXPECT_FALSE(Same(Rgba{ 0xFF, 0x00, 0xFF, 0xFF }, PixelAt(a, 16, 3, 3))) << "composite drew nothing";
    for (uint16_t y = 0; y < 16; ++y)
        for (uint16_t x = 0; x < 16; ++x)
            EXPECT_TRUE(Near(PixelAt(a, 16, x, y), PixelAt(b, 16, x, y), 1)) << x << "," << y;

    ReleaseView();
    other.Shutdown();
    dstB.Destroy();
    dstA.Destroy();
    scene.Destroy();
}

// AC 10: two composites in adjacent half-width rects do not bleed.
TEST_F(DiaBgfx3D_PostProcessStackTest, AdjacentHalfWidthRectsDoNotBleed)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));

    RenderTarget sceneA, sceneB, dst;
    ASSERT_TRUE(sceneA.Create(MakeDesc(16, 8)));
    ASSERT_TRUE(sceneB.Create(MakeDesc(16, 8)));
    ASSERT_TRUE(dst.Create(MakeDesc(16, 8)));
    FillSolid(sceneA, 0xFF0000FF);
    FillSolid(sceneB, 0x0000FFFF);
    ClearToMagenta(dst);

    BindView(kPostCompositeViewId, dst);
    mStack.Draw(mCamera, sceneA, ViewportRect{ 0, 0, 8, 8 }, 0.0f);
    mStack.Draw(mCamera, sceneB, ViewportRect{ 8, 0, 8, 8 }, 0.0f);
    bgfx::frame();

    const std::vector<uint8_t> d = Read(dst);
    for (uint16_t y = 0; y < 8; ++y)
        for (uint16_t x = 0; x < 16; ++x)
        {
            const Rgba expect = (x < 8) ? Rgba{ 0xFF, 0x00, 0x00, 0xFF } : Rgba{ 0x00, 0x00, 0xFF, 0xFF };
            EXPECT_TRUE(Near(expect, PixelAt(d, 16, x, y), 1)) << x << "," << y;
        }

    ReleaseView();
    dst.Destroy();
    sceneB.Destroy();
    sceneA.Destroy();
}

// AC 10: a single rect writes only inside itself and samples the matching sub-rect of the scene.
TEST_F(DiaBgfx3D_PostProcessStackTest, RectWritesOnlyInsideItselfFromTheMatchingSceneRegion)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));

    RenderTarget scene, dst;
    ASSERT_TRUE(scene.Create(MakeDesc(16, 16)));
    ASSERT_TRUE(dst.Create(MakeDesc(16, 16)));
    FillPattern(scene);
    ClearToMagenta(dst);
    const std::vector<uint8_t> s = Read(scene);

    BindView(kPostCompositeViewId, dst);
    mStack.Draw(mCamera, scene, ViewportRect{ 4, 4, 8, 8 }, 0.0f);
    bgfx::frame();

    const std::vector<uint8_t> d = Read(dst);
    for (uint16_t y = 0; y < 16; ++y)
        for (uint16_t x = 0; x < 16; ++x)
        {
            const bool inside = x >= 4 && x < 12 && y >= 4 && y < 12;
            const Rgba expect = inside ? PixelAt(s, 16, x, y) : Rgba{ 0xFF, 0x00, 0xFF, 0xFF };
            EXPECT_TRUE(Near(expect, PixelAt(d, 16, x, y), 1)) << x << "," << y;
        }

    ReleaseView();
    dst.Destroy();
    scene.Destroy();
}

// AC 11 (GPU): with the production view order, views 4-7 draw over the composite unmodified.
TEST_F(DiaBgfx3D_PostProcessStackTest, EntityViewDrawsOverTheCompositeAndCompositeIsUnmodifiedElsewhere)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));

    RenderTarget scene, dst;
    ASSERT_TRUE(scene.Create(MakeDesc(16, 16)));
    ASSERT_TRUE(dst.Create(MakeDesc(16, 16)));
    FillSolid(scene, 0x00FF00FF);
    ClearToMagenta(dst);

    const auto remap = Dia::Bgfx3D::BuildScenePresentViewRemap(true, false);
    bgfx::setViewOrder(Dia::Bgfx3D::kScenePresentOrderStart, static_cast<uint16_t>(Dia::Bgfx3D::kScenePresentOrderCount), remap.data());

    constexpr bgfx::ViewId kEntityView = 4;
    BindView(kPostCompositeViewId, dst);
    BindView(kEntityView, dst);
    mStack.Draw(mCamera, scene, ViewportRect{ 0, 0, 16, 16 }, 0.0f);
    ClearRect(kEntityView, 0, 0, 4, 4, 0xFF0000FF); // red "UI" corner, drawn after the composite
    bgfx::frame();

    const std::vector<uint8_t> d = Read(dst);
    EXPECT_TRUE(Near({ 0xFF, 0x00, 0x00, 0xFF }, PixelAt(d, 16, 1, 1), 1));
    EXPECT_TRUE(Near({ 0x00, 0xFF, 0x00, 0xFF }, PixelAt(d, 16, 10, 10), 1));

    // Restore the default order so later tests are unaffected.
    const uint16_t identity[6] = { 4, 5, 6, 7, 8, 9 };
    bgfx::setViewOrder(4, 6, identity);
    bgfx::setViewFrameBuffer(kEntityView, BGFX_INVALID_HANDLE);
    ReleaseView();
    dst.Destroy();
    scene.Destroy();
}

// ---------------------------------------------------------------------------------------------------------
// Feature D task 2: tilt-shift (AC 2).
// ---------------------------------------------------------------------------------------------------------
namespace
{
    constexpr uint16_t kTiltW = 16;
    constexpr uint16_t kTiltH = 64;
}

class DiaBgfx3D_TiltShiftTest : public DiaBgfx3D_PostProcessStackTest
{
protected:
    static CompositeParams TiltParams()
    {
        CompositeParams p;
        p.tilt.strength = 1.0f;
        p.tilt.focusY = 0.5f;
        p.tilt.bandHalfWidth = 0.1f;
        p.tilt.maxBlurPx = 7.0f;
        return p;
    }

    // Black scene with a one-pixel-high white line across row `row` (row < 0: no line).
    void FillLine(RenderTarget& rt, int row)
    {
        BindView(kFillViewA, rt);
        BindView(kFillViewB, rt);
        ClearRect(kFillViewA, 0, 0, rt.Width(), rt.Height(), 0x000000FF);
        if (row >= 0)
            ClearRect(kFillViewB, 0, static_cast<uint16_t>(row), rt.Width(), 1, 0xFFFFFFFF);
        bgfx::frame();
    }

    std::vector<uint8_t> Run(RenderTarget& scene, RenderTarget& dst, const ViewportRect& rect)
    {
        ClearToMagenta(dst);
        BindView(kPostCompositeViewId, dst);
        mStack.Draw(mCamera, scene, rect, 0.0f);
        bgfx::frame();
        return Read(dst);
    }

    // Peak red of the output row that held the line, blurred over the full rect.
    int PeakAfterBlur(RenderTarget& scene, RenderTarget& dst, int lineRow)
    {
        FillLine(scene, lineRow);
        const std::vector<uint8_t> d = Run(scene, dst, ViewportRect{ 0, 0, kTiltW, kTiltH });
        return PixelAt(d, kTiltW, 8, static_cast<uint16_t>(lineRow)).r;
    }
};

TEST_F(DiaBgfx3D_TiltShiftTest, BandPixelsAreUnchangedAndFarPixelsBlur)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));
    mStack.SetComposite(TiltParams());
    RenderTarget scene, dst;
    ASSERT_TRUE(scene.Create(MakeDesc(kTiltW, kTiltH)));
    ASSERT_TRUE(dst.Create(MakeDesc(kTiltW, kTiltH)));

    // Line inside the band (focusY 0.5, half-width 0.1 -> rows ~26..38): it and its neighbours stay exact.
    FillLine(scene, 32);
    const std::vector<uint8_t> s = Read(scene);
    const std::vector<uint8_t> d = Run(scene, dst, ViewportRect{ 0, 0, kTiltW, kTiltH });
    for (uint16_t y = 26; y <= 37; ++y)
        for (uint16_t x = 0; x < kTiltW; ++x)
            EXPECT_TRUE(Near(PixelAt(s, kTiltW, x, y), PixelAt(d, kTiltW, x, y), 1)) << x << "," << y;

    // A line far from the band no longer reaches full intensity and spreads to its neighbours.
    FillLine(scene, 6);
    const std::vector<uint8_t> f = Run(scene, dst, ViewportRect{ 0, 0, kTiltW, kTiltH });
    EXPECT_LT(PixelAt(f, kTiltW, 8, 6).r, 200);
    EXPECT_GT(PixelAt(f, kTiltW, 8, 8).r, 0);

    ReleaseView();
    dst.Destroy();
    scene.Destroy();
}

TEST_F(DiaBgfx3D_TiltShiftTest, LineFadesWithDistanceFromTheBandAndIsBoundedByMaxBlur)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));
    mStack.SetComposite(TiltParams());
    RenderTarget scene, dst;
    ASSERT_TRUE(scene.Create(MakeDesc(kTiltW, kTiltH)));
    ASSERT_TRUE(dst.Create(MakeDesc(kTiltW, kTiltH)));

    // Above the band, then mirrored below it: blur (and so fade) grows with distance.
    const int above[4] = { 22, 16, 10, 4 };
    const int below[4] = { 41, 47, 53, 59 };
    int prevA = 256, prevB = 256;
    for (int i = 0; i < 4; ++i)
    {
        const int a = PeakAfterBlur(scene, dst, above[i]);
        const int b = PeakAfterBlur(scene, dst, below[i]);
        EXPECT_LE(a, prevA) << "above row " << above[i];
        EXPECT_LE(b, prevB) << "below row " << below[i];
        prevA = a;
        prevB = b;
    }
    EXPECT_LT(prevA, 120);
    EXPECT_LT(prevB, 120);
    EXPECT_GT(prevA, 0);

    // Bounded by maxBlurPx: a line at row 0 (maximum blur) leaves rows beyond 7 px untouched.
    FillLine(scene, 0);
    const std::vector<uint8_t> d = Run(scene, dst, ViewportRect{ 0, 0, kTiltW, kTiltH });
    for (uint16_t y = 9; y < 20; ++y)
        EXPECT_LE(PixelAt(d, kTiltW, 8, y).r, 1) << "row " << y;

    ReleaseView();
    dst.Destroy();
    scene.Destroy();
}

TEST_F(DiaBgfx3D_TiltShiftTest, BlurNeverSamplesOutsideTheViewportRect)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));
    mStack.SetComposite(TiltParams());
    constexpr uint16_t W = 32;
    RenderTarget scene, dst;
    ASSERT_TRUE(scene.Create(MakeDesc(W, kTiltH)));
    ASSERT_TRUE(dst.Create(MakeDesc(W, kTiltH)));

    // White everywhere except a black rect {16, 8, 16, 48}: any tap outside the rect would lift the black.
    BindView(kFillViewA, scene);
    BindView(kFillViewB, scene);
    ClearRect(kFillViewA, 0, 0, W, kTiltH, 0xFFFFFFFF);
    ClearRect(kFillViewB, 16, 8, 16, 48, 0x000000FF);
    bgfx::frame();

    const std::vector<uint8_t> d = Run(scene, dst, ViewportRect{ 16, 8, 16, 48 });
    for (uint16_t y = 8; y < 56; ++y)
        for (uint16_t x = 16; x < W; ++x)
            EXPECT_LE(PixelAt(d, W, x, y).r, 1) << x << "," << y;

    ReleaseView();
    dst.Destroy();
    scene.Destroy();
}

// ---------------------------------------------------------------------------------------------------------
// Feature D task 3: haze and sky (AC 3, AC 4).
// ---------------------------------------------------------------------------------------------------------
namespace
{
    constexpr uint16_t kHzW = 16;
    constexpr uint16_t kHzH = 32;
    constexpr float kHzNear = 1.0f;
    constexpr float kHzFar = 100.0f;

    // Stored perspective depth (D3D range) for a view-space distance z; inverse of LinearizeDepth.
    float DepthForDistance(float z)
    {
        return 1.0f - (kHzNear * kHzFar / z - kHzNear) / (kHzFar - kHzNear);
    }
}

class DiaBgfx3D_HazeSkyTest : public DiaBgfx3D_PostProcessStackTest
{
protected:
    void UsePerspective() { mCamera.SetPerspective(Dia::Maths::Angle::FromDegrees(60.0f), 0.5f, kHzNear, kHzFar); }

    // Clears the colour and depth of a rect (the scene stand-in for geometry at a known depth).
    void FillRectDepth(RenderTarget& rt, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint32_t rgba, float depth)
    {
        BindView(kFillViewA, rt);
        bgfx::setViewRect(kFillViewA, x, y, w, h);
        bgfx::setViewClear(kFillViewA, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, rgba, depth, 0);
        bgfx::touch(kFillViewA);
        bgfx::frame();
    }

    std::vector<uint8_t> Run(RenderTarget& scene, RenderTarget& dst, const ViewportRect& rect)
    {
        ClearToMagenta(dst);
        BindView(kPostCompositeViewId, dst);
        mStack.Draw(mCamera, scene, rect, 0.0f);
        bgfx::frame();
        return Read(dst);
    }
};

TEST_F(DiaBgfx3D_HazeSkyTest, HazeBlendIsMonotonicZeroBeforeStartAndCappedAndSkipsSky)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));
    UsePerspective();
    CompositeParams p;
    p.haze.strength = 1.0f;
    p.haze.startDistance = 10.0f;
    p.haze.scaleDistance = 10.0f;
    p.haze.colour = 0xFFFFFFFF;
    mStack.SetComposite(p);
    RenderTarget scene, dst;
    ASSERT_TRUE(scene.Create(MakeDesc(kHzW, kHzH)));
    ASSERT_TRUE(dst.Create(MakeDesc(kHzW, kHzH)));

    // Column 0 is sky (depth 1); columns 1..7 are black geometry at increasing distance.
    FillRectDepth(scene, 0, 0, kHzW, kHzH, 0x000000FF, 1.0f);
    const float z[7] = { 2.0f, 10.0f, 12.0f, 15.0f, 20.0f, 40.0f, 80.0f };
    for (int i = 0; i < 7; ++i)
        FillRectDepth(scene, static_cast<uint16_t>((i + 1) * 2), 0, 2, kHzH, 0x000000FF, DepthForDistance(z[i]));

    const std::vector<uint8_t> d = Run(scene, dst, ViewportRect{ 0, 0, kHzW, kHzH });
    EXPECT_LE(PixelAt(d, kHzW, 0, 8).r, 1) << "sky pixels must not be hazed";
    int prev = 0;
    int reds[7];
    for (int i = 0; i < 7; ++i)
    {
        reds[i] = PixelAt(d, kHzW, static_cast<uint16_t>((i + 1) * 2), 8).r;
        EXPECT_GE(reds[i], prev) << "distance " << z[i];
        prev = reds[i];
    }
    EXPECT_LE(reds[0], 1);               // z 2 is before startDistance
    EXPECT_LE(reds[1], 1);               // z 10 == startDistance
    EXPECT_GT(reds[2], 20);              // z 12 has started to haze
    EXPECT_GT(reds[4], reds[2] + 20);    // and keeps growing
    EXPECT_LE(reds[6], 218);             // capped at maxBlend 0.85 (216.75)
    EXPECT_GE(reds[6], 214);
    EXPECT_LE(reds[5], 218);

    ReleaseView();
    dst.Destroy();
    scene.Destroy();
}

TEST_F(DiaBgfx3D_HazeSkyTest, SkyChangesOnlySkyPixelsAndGradientIsMonotonicWithHeight)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));
    UsePerspective();
    CompositeParams p;
    p.sky.enabled = true;
    p.sky.horizon = 0xFF000000; // black
    p.sky.zenith = 0xFFFFFFFF;  // white
    p.sky.cloudAmount = 0.0f;
    mStack.SetComposite(p);
    RenderTarget scene, dst;
    ASSERT_TRUE(scene.Create(MakeDesc(kHzW, kHzH)));
    ASSERT_TRUE(dst.Create(MakeDesc(kHzW, kHzH)));

    FillRectDepth(scene, 0, 0, kHzW, kHzH, 0x2040C0FF, 1.0f);
    FillRectDepth(scene, 0, 0, kHzW / 2, kHzH, 0x336699FF, DepthForDistance(5.0f)); // geometry on the left half
    const std::vector<uint8_t> s = Read(scene);
    const std::vector<uint8_t> d = Run(scene, dst, ViewportRect{ 0, 0, kHzW, kHzH });

    for (uint16_t y = 0; y < kHzH; ++y)
        for (uint16_t x = 0; x < kHzW / 2; ++x)
            EXPECT_TRUE(Near(PixelAt(s, kHzW, x, y), PixelAt(d, kHzW, x, y), 1)) << "geometry " << x << "," << y;

    int prev = 256;
    for (uint16_t y = 0; y < kHzH; ++y) // top row first: zenith at the top, so red falls as y grows
    {
        const int r = PixelAt(d, kHzW, 12, y).r;
        EXPECT_LE(r, prev) << "row " << y;
        prev = r;
    }
    EXPECT_GT(PixelAt(d, kHzW, 12, 0).r, 200);
    EXPECT_LT(PixelAt(d, kHzW, 12, kHzH - 1).r, 40);

    ReleaseView();
    dst.Destroy();
    scene.Destroy();
}

TEST_F(DiaBgfx3D_HazeSkyTest, CloudsOnlyTouchSkyPixels)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));
    UsePerspective();
    CompositeParams p;
    p.sky.enabled = true;
    p.sky.horizon = 0xFF402010;
    p.sky.zenith = 0xFFC08040;
    p.sky.cloud = 0xFFFFFFFF;
    p.sky.cloudAmount = 0.5f;
    mStack.SetComposite(p);
    RenderTarget scene, dst;
    ASSERT_TRUE(scene.Create(MakeDesc(kHzW, kHzH)));
    ASSERT_TRUE(dst.Create(MakeDesc(kHzW, kHzH)));

    FillRectDepth(scene, 0, 0, kHzW, kHzH, 0x2040C0FF, 1.0f);
    FillRectDepth(scene, 0, 0, kHzW / 2, kHzH, 0x336699FF, DepthForDistance(5.0f));
    const std::vector<uint8_t> s = Read(scene);
    const std::vector<uint8_t> d = Run(scene, dst, ViewportRect{ 0, 0, kHzW, kHzH });
    for (uint16_t y = 0; y < kHzH; ++y)
        for (uint16_t x = 0; x < kHzW / 2; ++x)
            EXPECT_TRUE(Near(PixelAt(s, kHzW, x, y), PixelAt(d, kHzW, x, y), 1)) << "geometry " << x << "," << y;
    EXPECT_FALSE(Near(PixelAt(s, kHzW, 12, 8), PixelAt(d, kHzW, 12, 8), 8)) << "sky pixel was not painted";

    ReleaseView();
    dst.Destroy();
    scene.Destroy();
}

// Gap A: the cloud band edge width is a live parameter (no shader literal): a wider edge inks more sky pixels.
TEST_F(DiaBgfx3D_HazeSkyTest, CloudEdgeWidthChangesTheInkBandWidth)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));
    UsePerspective();
    RenderTarget scene, dst;
    ASSERT_TRUE(scene.Create(MakeDesc(kHzW, kHzH)));
    ASSERT_TRUE(dst.Create(MakeDesc(kHzW, kHzH)));
    FillRectDepth(scene, 0, 0, kHzW, kHzH, 0x2040C0FF, 1.0f);

    // Sky and cloud are white, so only the ink line (black) darkens a pixel.
    auto inkMass = [&](float width)
    {
        CompositeParams p;
        p.sky.enabled = true;
        p.sky.horizon = 0xFFFFFFFF; p.sky.zenith = 0xFFFFFFFF; p.sky.cloud = 0xFFFFFFFF;
        p.sky.cloudAmount = 0.5f;
        p.sky.cloudEdgeInk = 1.0f;
        p.sky.cloudEdgeWidth = width;
        p.silhouette.inkColour = 0xFF000000;
        mStack.SetComposite(p);
        const std::vector<uint8_t> d = Run(scene, dst, ViewportRect{ 0, 0, kHzW, kHzH });
        int mass = 0;
        for (uint16_t y = 0; y < kHzH; ++y)
            for (uint16_t x = 0; x < kHzW; ++x)
                mass += 255 - PixelAt(d, kHzW, x, y).r;
        return mass;
    };
    const int narrow = inkMass(0.001f);
    const int normal = inkMass(0.03f);
    const int wide = inkMass(0.25f);
    EXPECT_LT(narrow, normal);
    EXPECT_LT(normal, wide);
    EXPECT_GT(wide, narrow * 4 + 200);

    ReleaseView();
    dst.Destroy();
    scene.Destroy();
}

TEST_F(DiaBgfx3D_HazeSkyTest, SkyIsSkippedForOrthographicCamerasAndWhenDisabled)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));
    RenderTarget scene, dst;
    ASSERT_TRUE(scene.Create(MakeDesc(kHzW, kHzH)));
    ASSERT_TRUE(dst.Create(MakeDesc(kHzW, kHzH)));
    FillRectDepth(scene, 0, 0, kHzW, kHzH, 0x2040C0FF, 1.0f);
    const std::vector<uint8_t> s = Read(scene);

    CompositeParams p;
    p.sky.enabled = true;
    p.sky.horizon = 0xFF000000;
    p.sky.zenith = 0xFFFFFFFF;
    p.sky.cloudAmount = 0.0f;
    mStack.SetComposite(p);

    mCamera.SetOrthographic(-10, 10, -10, 10, kHzNear, kHzFar);
    ASSERT_TRUE(Dia::Bgfx3D::CameraIsOrthographic(mCamera));
    std::vector<uint8_t> d = Run(scene, dst, ViewportRect{ 0, 0, kHzW, kHzH });
    for (uint16_t y = 0; y < kHzH; ++y)
        for (uint16_t x = 0; x < kHzW; ++x)
            EXPECT_TRUE(Near(PixelAt(s, kHzW, x, y), PixelAt(d, kHzW, x, y), 1)) << "ortho " << x << "," << y;

    UsePerspective();
    p.sky.enabled = false;
    mStack.SetComposite(p);
    d = Run(scene, dst, ViewportRect{ 0, 0, kHzW, kHzH });
    for (uint16_t y = 0; y < kHzH; ++y)
        for (uint16_t x = 0; x < kHzW; ++x)
            EXPECT_TRUE(Near(PixelAt(s, kHzW, x, y), PixelAt(d, kHzW, x, y), 1)) << "disabled " << x << "," << y;

    ReleaseView();
    dst.Destroy();
    scene.Destroy();
}

// ---------------------------------------------------------------------------------------------------------
// Feature D task 4: silhouettes (1/z second difference) and wobble (AC 5, 6, 7, 8).
// The scene depth is synthetic: rects cleared to known depths, one view per rect, all in one frame.
// ---------------------------------------------------------------------------------------------------------
namespace
{
    constexpr uint16_t kSilW = 16;
    constexpr uint16_t kSilH = 24;
    constexpr bgfx::ViewId kSilViewBase = 80;
    constexpr uint32_t kSilBase = 0x808080FF; // grey scene colour everywhere; ink is black
    constexpr int kSilBaseRed = 0x80;
    constexpr float kSilTanHalfFov = 0.4663f; // tan(25 deg): vertical field of view of the synthetic camera

    struct DepthRect { uint16_t x, y, w, h; float depth; };

    // View-space z of the ground plane at row y. The plane is seen at `degrees` from horizontal; in view space
    // 1/z = (sin(a) - cos(a) * y') / planeDist (+ curve * y'^2 for a gently curved heightfield), y' being the
    // normalised image y (up positive). Real projection maths: 1/z is affine in screen space for any plane.
    float PlaneZ(int row, float degrees, float planeDist, float curve)
    {
        const float a = degrees * 3.14159265f / 180.0f;
        const float yn = ((kSilH * 0.5f) - (row + 0.5f)) / (kSilH * 0.5f) * kSilTanHalfFov;
        const float invZ = (std::sin(a) - std::cos(a) * yn) / planeDist + curve * yn * yn;
        return 1.0f / invZ;
    }
}

class DiaBgfx3D_SilhouetteTest : public DiaBgfx3D_HazeSkyTest
{
protected:
    void AddRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, float z)
    {
        mRects.push_back({ x, y, w, h, z >= 1.0e8f ? 1.0f : DepthForDistance(z) });
    }

    void AddPlane(float degrees, float planeDist, float curve)
    {
        for (uint16_t y = 0; y < kSilH; ++y)
            AddRect(0, y, kSilW, 1, PlaneZ(y, degrees, planeDist, curve));
    }

    // Draws every queued rect (later rects overwrite earlier ones) into the scene target, then clears the queue.
    void SubmitScene(RenderTarget& scene)
    {
        mViews = 0;
        for (const DepthRect& r : mRects)
        {
            const bgfx::ViewId view = static_cast<bgfx::ViewId>(kSilViewBase + mViews++);
            BindView(view, scene);
            bgfx::setViewRect(view, r.x, r.y, r.w, r.h);
            bgfx::setViewClear(view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, kSilBase, r.depth, 0);
            bgfx::touch(view);
        }
        bgfx::frame();
        mRects.clear();
    }

    void ReleaseSceneViews()
    {
        for (uint32_t i = 0; i < mViews; ++i)
            bgfx::setViewFrameBuffer(static_cast<bgfx::ViewId>(kSilViewBase + i), BGFX_INVALID_HANDLE);
        mViews = 0;
        ReleaseView();
    }

    static CompositeParams SilParams()
    {
        CompositeParams p;
        p.silhouette.enabled = true;
        p.silhouette.inkColour = 0xFF000000; // black
        p.silhouette.wobblePx = 0.0f;
        return p;
    }

    std::vector<uint8_t> RunAt(RenderTarget& scene, RenderTarget& dst, float time)
    {
        ClearToMagenta(dst);
        BindView(kPostCompositeViewId, dst);
        mStack.Draw(mCamera, scene, ViewportRect{ 0, 0, kSilW, kSilH }, time);
        bgfx::frame();
        return Read(dst);
    }

    static bool Inked(const std::vector<uint8_t>& d, uint16_t x, uint16_t y)
    {
        return !Near(PixelAt(d, kSilW, x, y), Rgba{ kSilBaseRed, kSilBaseRed, kSilBaseRed, 0xFF }, 1);
    }

    static int InkedCount(const std::vector<uint8_t>& d)
    {
        int n = 0;
        for (uint16_t y = 0; y < kSilH; ++y)
            for (uint16_t x = 0; x < kSilW; ++x)
                n += Inked(d, x, y) ? 1 : 0;
        return n;
    }

    static bool FullInk(const std::vector<uint8_t>& d, uint16_t x, uint16_t y) { return PixelAt(d, kSilW, x, y).r <= 6; }

    // Mean over rows of the ink-weighted x centroid.
    static float InkCentroidX(const std::vector<uint8_t>& d)
    {
        double sum = 0, mass = 0;
        for (uint16_t y = 2; y < kSilH - 2; ++y)
            for (uint16_t x = 0; x < kSilW; ++x)
            {
                const double ink = (kSilBaseRed - PixelAt(d, kSilW, x, y).r) / double(kSilBaseRed);
                sum += ink * (x + 0.5);
                mass += ink;
            }
        return mass > 0 ? static_cast<float>(sum / mass) : -1.0f;
    }

    struct Fixture
    {
        RenderTarget scene, dst;
    };

    bool Create(Fixture& f)
    {
        UsePerspective();
        return mStack.Init(&mProgram) && f.scene.Create(MakeDesc(kSilW, kSilH)) && f.dst.Create(MakeDesc(kSilW, kSilH));
    }

    void Destroy(Fixture& f)
    {
        ReleaseSceneViews();
        f.dst.Destroy();
        f.scene.Destroy();
    }

    std::vector<DepthRect> mRects;
    uint32_t mViews = 0;
};

// AC 5: flat planes at any angle (and a gently curved heightfield) give no ink at all; a naive depth difference
// WOULD fire on the same geometry, so the test is meaningful.
TEST_F(DiaBgfx3D_SilhouetteTest, FlatPlanesAtAnyAngleProduceNoInk)
{
    if (!RequireShaders()) return;
    Fixture f;
    ASSERT_TRUE(Create(f));
    mStack.SetComposite(SilParams());

    struct Case { float degrees; float curve; bool naiveMustFire; };
    const Case cases[] = { { 30, 0, true }, { 55, 0, true }, { 80, 0, false }, { 85, 0, false }, { 70, 0.05f, false } };
    for (const Case& c : cases)
    {
        float naive = 0.0f; // largest first difference of z between neighbouring rows, relative to z
        for (int y = 0; y + 1 < kSilH; ++y)
        {
            const float z0 = PlaneZ(y, c.degrees, 2.0f, c.curve);
            const float z1 = PlaneZ(y + 1, c.degrees, 2.0f, c.curve);
            ASSERT_GT(z0, 0.0f);
            naive = std::max(naive, std::abs(z1 - z0) / std::min(z0, z1));
        }
        if (c.naiveMustFire)
            EXPECT_GT(naive, CompositeParams{}.silhouette.threshold) << "test geometry would not trip a naive detector at " << c.degrees;

        AddPlane(c.degrees, 2.0f, c.curve);
        SubmitScene(f.scene);
        const std::vector<uint8_t> d = RunAt(f.scene, f.dst, 0.0f);
        EXPECT_EQ(0, InkedCount(d)) << "false silhouette on a plane at " << c.degrees << " degrees (curve " << c.curve << ")";
    }
    Destroy(f);
}

// AC 6: a cube in front of a plane and a ridge in front of far terrain are outlined on the near object only.
TEST_F(DiaBgfx3D_SilhouetteTest, NearObjectOutlineIsContinuousAndOnTheNearSideOnly)
{
    if (!RequireShaders()) return;
    Fixture f;
    ASSERT_TRUE(Create(f));
    mStack.SetComposite(SilParams());

    // Cube: x 5..10, y 8..15 at z 1.2 in front of a 55 degree plane.
    AddPlane(55.0f, 2.0f, 0.0f);
    AddRect(5, 8, 6, 8, 1.2f);
    SubmitScene(f.scene);
    std::vector<uint8_t> d = RunAt(f.scene, f.dst, 0.0f);
    for (uint16_t y = 0; y < kSilH; ++y)
        for (uint16_t x = 0; x < kSilW; ++x)
        {
            const bool inCube = x >= 5 && x <= 10 && y >= 8 && y <= 15;
            const bool ring = inCube && (x == 5 || x == 10 || y == 8 || y == 15);
            if (ring)
                EXPECT_TRUE(FullInk(d, x, y)) << "cube outline gap at " << x << "," << y;
            else
                EXPECT_FALSE(Inked(d, x, y)) << "ink off the outline at " << x << "," << y;
        }

    // Ridge: rows 10..13, full width, z 3 in front of far terrain (30 degrees, plane distance 6).
    AddPlane(30.0f, 6.0f, 0.0f);
    AddRect(0, 10, kSilW, 4, 3.0f);
    SubmitScene(f.scene);
    d = RunAt(f.scene, f.dst, 0.0f);
    for (uint16_t y = 0; y < kSilH; ++y)
        for (uint16_t x = 0; x < kSilW; ++x)
        {
            if (y == 10 || y == 13)
                EXPECT_TRUE(FullInk(d, x, y)) << "ridge outline gap at " << x << "," << y;
            else
                EXPECT_FALSE(Inked(d, x, y)) << "ink off the ridge outline at " << x << "," << y;
        }
    Destroy(f);
}

// Gap B: orthographic cameras store depth linear in z, so a tilted plane has linear depth in screen space and
// must give no ink, while a near box is outlined on its own side only. z runs 1.2..19 over the rows, steep enough
// that the perspective 1/z formula applied to this depth would ink the near rows.
TEST_F(DiaBgfx3D_SilhouetteTest, OrthographicPlaneGivesNoInkAndNearBoxIsOutlinedOnTheNearSideOnly)
{
    if (!RequireShaders()) return;
    Fixture f;
    ASSERT_TRUE(Create(f));
    mCamera.SetOrthographic(-10, 10, -10, 10, kHzNear, kHzFar);
    ASSERT_TRUE(Dia::Bgfx3D::CameraIsOrthographic(mCamera));
    mStack.SetComposite(SilParams());

    auto addTiltedPlane = [&]()
    {
        for (uint16_t y = 0; y < kSilH; ++y)
            mRects.push_back({ 0, y, kSilW, 1, 0.002f + 0.008f * y });
    };

    addTiltedPlane();
    SubmitScene(f.scene);
    std::vector<uint8_t> d = RunAt(f.scene, f.dst, 0.0f);
    EXPECT_EQ(0, InkedCount(d)) << "false silhouette on an orthographic tilted plane";

    addTiltedPlane();
    mRects.push_back({ 5, 8, 6, 8, 0.0f }); // box x 5..10, y 8..15, nearer than the plane everywhere
    SubmitScene(f.scene);
    d = RunAt(f.scene, f.dst, 0.0f);
    for (uint16_t y = 0; y < kSilH; ++y)
        for (uint16_t x = 0; x < kSilW; ++x)
        {
            const bool inBox = x >= 5 && x <= 10 && y >= 8 && y <= 15;
            const bool ring = inBox && (x == 5 || x == 10 || y == 8 || y == 15);
            if (ring)
                EXPECT_TRUE(FullInk(d, x, y)) << "ortho box outline gap at " << x << "," << y;
            else
                EXPECT_FALSE(Inked(d, x, y)) << "ortho ink off the outline at " << x << "," << y;
        }
    Destroy(f);
}

// AC 7: a hill in front of sky is outlined on the hill; the sky side is not inked.
TEST_F(DiaBgfx3D_SilhouetteTest, HillInFrontOfSkyIsOutlinedAndTheSkyIsNot)
{
    if (!RequireShaders()) return;
    Fixture f;
    ASSERT_TRUE(Create(f));
    mStack.SetComposite(SilParams());

    AddRect(0, 0, kSilW, kSilH, 1.0e9f); // sky
    AddRect(4, 8, 8, 12, 5.0f);          // hill x 4..11, y 8..19
    SubmitScene(f.scene);
    const std::vector<uint8_t> d = RunAt(f.scene, f.dst, 0.0f);
    for (uint16_t y = 0; y < kSilH; ++y)
        for (uint16_t x = 0; x < kSilW; ++x)
        {
            const bool inHill = x >= 4 && x <= 11 && y >= 8 && y <= 19;
            const bool ring = inHill && (x == 4 || x == 11 || y == 8 || y == 19);
            if (ring)
                EXPECT_TRUE(FullInk(d, x, y)) << "hill outline gap at " << x << "," << y;
            else
                EXPECT_FALSE(Inked(d, x, y)) << "ink off the hill outline at " << x << "," << y;
        }
    Destroy(f);
}

// AC 8: wobble is bounded by wobblePx, off at wobblePx 0 or wobbleHz 0, stepped, and deterministic from time.
TEST_F(DiaBgfx3D_SilhouetteTest, WobbleIsBoundedSteppedAndDeterministic)
{
    if (!RequireShaders()) return;
    Fixture f;
    ASSERT_TRUE(Create(f));

    // Vertical edge at x = 8: far terrain on the left, a near wall on the right (ink on x = 8).
    AddRect(0, 0, kSilW, kSilH, 10.0f);
    AddRect(8, 0, 8, kSilH, 2.0f);
    SubmitScene(f.scene);

    CompositeParams p = SilParams();
    p.silhouette.wobblePx = 0.0f;
    p.silhouette.wobbleHz = 10.0f;
    mStack.SetComposite(p);
    const std::vector<uint8_t> still = RunAt(f.scene, f.dst, 0.0f);
    const float base = InkCentroidX(still);
    ASSERT_GT(base, 0.0f) << "no ink on the edge";
    for (int k = 0; k < 6; ++k)
        EXPECT_EQ(still, RunAt(f.scene, f.dst, 0.05f + 0.1f * k)) << "wobblePx 0 must not move the ink (frame " << k << ")";

    p.silhouette.wobblePx = 2.0f;
    p.silhouette.wobbleHz = 0.0f;
    mStack.SetComposite(p);
    for (int k = 0; k < 6; ++k)
        EXPECT_EQ(still, RunAt(f.scene, f.dst, 0.05f + 0.1f * k)) << "wobbleHz 0 must not move the ink (frame " << k << ")";

    p.silhouette.wobbleHz = 10.0f;
    mStack.SetComposite(p);
    float maxShift = 0.0f;
    for (int k = 0; k < 12; ++k)
    {
        const std::vector<uint8_t> a = RunAt(f.scene, f.dst, 0.01f + 0.1f * k);
        const std::vector<uint8_t> b = RunAt(f.scene, f.dst, 0.09f + 0.1f * k);
        EXPECT_EQ(a, b) << "times within one 1/wobbleHz step must give identical output (frame " << k << ")";
        EXPECT_EQ(a, RunAt(f.scene, f.dst, 0.01f + 0.1f * k)) << "same time, same result (frame " << k << ")";
        const float shift = std::abs(InkCentroidX(a) - base);
        EXPECT_LE(shift, p.silhouette.wobblePx + 0.5f) << "frame " << k;
        maxShift = std::max(maxShift, shift);
    }
    EXPECT_GT(maxShift, 0.3f) << "wobble never moved the ink";
    Destroy(f);
}

// ---------------------------------------------------------------------------------------------------------
// Feature D task 5: vignette (AC 9), IPostPass and ordering (AC 12).
// ---------------------------------------------------------------------------------------------------------
class DiaBgfx3D_VignetteTest : public DiaBgfx3D_PostProcessStackTest
{
protected:
    std::vector<uint8_t> Run(RenderTarget& scene, RenderTarget& dst, const ViewportRect& rect, float vignette)
    {
        CompositeParams p;
        p.vignette = vignette;
        mStack.SetComposite(p);
        ClearToMagenta(dst);
        BindView(kPostCompositeViewId, dst);
        mStack.Draw(mCamera, scene, rect, 0.0f);
        bgfx::frame();
        return Read(dst);
    }
};

// AC 9: strength > 0 darkens the corners relative to the centre, monotonically along the diagonal; 0 changes nothing.
TEST_F(DiaBgfx3D_VignetteTest, CornersAreDarkerThanCentreMonotonicallyAndZeroStrengthIsIdentity)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));
    RenderTarget scene, dst;
    ASSERT_TRUE(scene.Create(MakeDesc(16, 16)));
    ASSERT_TRUE(dst.Create(MakeDesc(16, 16)));
    FillSolid(scene, 0x808080FF);
    const std::vector<uint8_t> s = Read(scene);

    const std::vector<uint8_t> off = Run(scene, dst, ViewportRect{ 0, 0, 16, 16 }, 0.0f);
    for (uint16_t y = 0; y < 16; ++y)
        for (uint16_t x = 0; x < 16; ++x)
            EXPECT_TRUE(Near(PixelAt(s, 16, x, y), PixelAt(off, 16, x, y), 1)) << "off " << x << "," << y;

    const std::vector<uint8_t> on = Run(scene, dst, ViewportRect{ 0, 0, 16, 16 }, 1.0f);
    EXPECT_LT(PixelAt(on, 16, 0, 0).r, PixelAt(on, 16, 8, 8).r - 30);
    EXPECT_LT(PixelAt(on, 16, 15, 15).r, PixelAt(on, 16, 8, 8).r - 30);
    EXPECT_GE(PixelAt(on, 16, 8, 8).r, 124); // centre essentially unchanged
    int prev = 256;
    for (int i = 8; i >= 0; --i) // centre out to the top-left corner: never brighter
    {
        const int r = PixelAt(on, 16, static_cast<uint16_t>(i), static_cast<uint16_t>(i)).r;
        EXPECT_LE(r, prev) << "diagonal " << i;
        prev = r;
    }
    // Stronger vignette darkens the corner further.
    const std::vector<uint8_t> half = Run(scene, dst, ViewportRect{ 0, 0, 16, 16 }, 0.5f);
    EXPECT_GT(PixelAt(half, 16, 0, 0).r, PixelAt(on, 16, 0, 0).r);
    EXPECT_LT(PixelAt(half, 16, 0, 0).r, PixelAt(half, 16, 8, 8).r);

    ReleaseView();
    dst.Destroy();
    scene.Destroy();
}

// uv is relative to the viewport rect: the rect's own edge is dark, its centre is not.
TEST_F(DiaBgfx3D_VignetteTest, VignetteIsRelativeToTheViewportRect)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));
    RenderTarget scene, dst;
    ASSERT_TRUE(scene.Create(MakeDesc(16, 16)));
    ASSERT_TRUE(dst.Create(MakeDesc(16, 16)));
    FillSolid(scene, 0x808080FF);
    const std::vector<uint8_t> d = Run(scene, dst, ViewportRect{ 8, 0, 8, 16 }, 1.0f);
    EXPECT_GE(PixelAt(d, 16, 12, 8).r, 124);                          // rect centre
    EXPECT_LT(PixelAt(d, 16, 8, 8).r, PixelAt(d, 16, 12, 8).r - 15);  // rect left edge (screen centre!)
    EXPECT_LT(PixelAt(d, 16, 8, 0).r, PixelAt(d, 16, 8, 8).r);        // rect corner darker still
    ReleaseView();
    dst.Destroy();
    scene.Destroy();
}

namespace
{
    struct RecordingPass : Dia::Bgfx3D::IPostPass
    {
        int* sequence = nullptr;
        int calls = 0;
        int callOrder = -1;
        Dia::Bgfx3D::PostInputs last;
        void Draw(const Dia::Bgfx3D::PostInputs& in) override { ++calls; callOrder = (*sequence)++; last = in; }
    };

    void ApplyFullViewOrder()
    {
        Dia::Bgfx3D::RenderPipeline pipeline;
        const Dia::Bgfx3D::ViewOrder o = pipeline.BuildViewOrder(true, false);
        bgfx::setViewOrder(Dia::Bgfx3D::kViewOrderStart, static_cast<uint16_t>(Dia::Bgfx3D::kViewOrderCount), o.ids);
    }

    void RestoreIdentityViewOrder()
    {
        uint16_t ident[Dia::Bgfx3D::kViewOrderCount];
        for (size_t i = 0; i < Dia::Bgfx3D::kViewOrderCount; ++i)
            ident[i] = static_cast<uint16_t>(i);
        bgfx::setViewOrder(Dia::Bgfx3D::kViewOrderStart, static_cast<uint16_t>(Dia::Bgfx3D::kViewOrderCount), ident);
    }
}

TEST(DiaBgfx3D_PostProcessStackPure, RemovePassUnregistersAndKeepsOrder)
{
    struct NullPass : Dia::Bgfx3D::IPostPass { void Draw(const Dia::Bgfx3D::PostInputs&) override {} };
    PostProcessStack stack;
    NullPass a, b, c;
    EXPECT_FALSE(stack.RemovePass(&a));
    EXPECT_FALSE(stack.RemovePass(nullptr));
    ASSERT_TRUE(stack.AddPass(&a));
    ASSERT_TRUE(stack.AddPass(&b));
    ASSERT_TRUE(stack.AddPass(&c));
    EXPECT_TRUE(stack.RemovePass(&b));
    EXPECT_EQ(2u, stack.PassCount());
    EXPECT_FALSE(stack.RemovePass(&b));
    EXPECT_TRUE(stack.RemovePass(&a));
    EXPECT_TRUE(stack.RemovePass(&c));
    EXPECT_EQ(0u, stack.PassCount());
    EXPECT_TRUE(stack.AddPass(&a)); // slot is reusable
}

// AC 12: a pass sees the composite's output and the scene's depth, runs after the composite in registration
// order, and is not called once removed. The final target still holds the composite.
TEST_F(DiaBgfx3D_VignetteTest, PassReceivesCompositeOutputAndSceneDepthInOrderAndCanBeRemoved)
{
    if (!RequireShaders()) return;
    ASSERT_TRUE(mStack.Init(&mProgram));
    RenderTarget scene, dst;
    ASSERT_TRUE(scene.Create(MakeDesc(16, 16)));
    ASSERT_TRUE(dst.Create(MakeDesc(16, 16)));
    FillPattern(scene);
    const std::vector<uint8_t> sceneBytes = Read(scene);
    const ViewportRect rect{ 0, 0, 16, 16 };

    // Composite alone (no passes): the reference output.
    const std::vector<uint8_t> reference = Run(scene, dst, rect, 0.6f);
    EXPECT_FALSE(Near(PixelAt(reference, 16, 0, 0), PixelAt(sceneBytes, 16, 0, 0), 8)) << "vignette must change the output for the test to mean anything";

    ApplyFullViewOrder();
    int sequence = 0;
    RecordingPass first, second;
    first.sequence = second.sequence = &sequence;
    ASSERT_TRUE(mStack.AddPass(&first));
    ASSERT_TRUE(mStack.AddPass(&second));

    const std::vector<uint8_t> withPasses = Run(scene, dst, rect, 0.6f);
    EXPECT_EQ(1, first.calls);
    EXPECT_EQ(1, second.calls);
    EXPECT_EQ(0, first.callOrder);
    EXPECT_EQ(1, second.callOrder);
    EXPECT_EQ(scene.DepthTextureIdx(), first.last.depthTextureIdx);
    EXPECT_NE(UINT16_MAX, first.last.depthTextureIdx);
    EXPECT_EQ(first.last.colourTextureIdx, second.last.colourTextureIdx);
    EXPECT_NE(UINT16_MAX, first.last.colourTextureIdx);
    EXPECT_NE(scene.ColourTextureIdx(), first.last.colourTextureIdx) << "a pass must see the composite output, not the raw scene";
    EXPECT_EQ(&mCamera, first.last.camera);
    EXPECT_EQ(kPostCompositeViewId, first.last.viewId);
    EXPECT_EQ(16, first.last.rect.w);

    // The final target is unchanged by registering a pass, and the intermediate holds the same composite.
    for (uint16_t y = 0; y < 16; ++y)
        for (uint16_t x = 0; x < 16; ++x)
            EXPECT_TRUE(Near(PixelAt(reference, 16, x, y), PixelAt(withPasses, 16, x, y), 1)) << "final " << x << "," << y;
    std::vector<uint8_t> inter(16 * 16 * 4, 0);
    ASSERT_TRUE(ReadRegionRGBA8(first.last.colourTextureIdx, 16, 16, inter.data()));
    for (uint16_t y = 0; y < 16; ++y)
        for (uint16_t x = 0; x < 16; ++x)
            EXPECT_TRUE(Near(PixelAt(reference, 16, x, y), PixelAt(inter, 16, x, y), 1)) << "pass input " << x << "," << y;

    // Removed passes are not called; the remaining one still is.
    ASSERT_TRUE(mStack.RemovePass(&first));
    Run(scene, dst, rect, 0.6f);
    EXPECT_EQ(1, first.calls);
    EXPECT_EQ(2, second.calls);
    ASSERT_TRUE(mStack.RemovePass(&second));
    const std::vector<uint8_t> afterRemoval = Run(scene, dst, rect, 0.6f);
    EXPECT_EQ(2, second.calls);
    for (uint16_t y = 0; y < 16; ++y)
        for (uint16_t x = 0; x < 16; ++x)
            EXPECT_TRUE(Near(PixelAt(reference, 16, x, y), PixelAt(afterRemoval, 16, x, y), 1)) << "after removal " << x << "," << y;

    RestoreIdentityViewOrder();
    ReleaseView();
    dst.Destroy();
    scene.Destroy();
}
