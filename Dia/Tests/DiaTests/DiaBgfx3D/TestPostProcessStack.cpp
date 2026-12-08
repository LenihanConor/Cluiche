// TestPostProcessStack.cpp - Feature D task 1: composite skeleton, view order, identity, viewport rect.
//
// Uses the headless BgfxTestDevice and the cooked vs/fs_post_composite shaders (located via
// BgfxTestShaders.h; a missing shader root FAILS the test). A RenderTarget stands in for the
// backbuffer: the composite view's framebuffer is set to it and it is read back.

#include <gtest/gtest.h>
#include <DiaBgfx3D/PostProcessStack.h>
#include <DiaBgfx3D/SceneTargetPresent.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestReadback.h>
#include <DiaBgfx/Testing/BgfxTestShaders.h>

#include <algorithm>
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
    p.sky.cloudEdgeInk = 0.25f; p.sky.depthThreshold = 0.9f;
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
    EXPECT_FLOAT_EQ(0.25f, u[4][0]); EXPECT_FLOAT_EQ(0.9f, u[4][1]);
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
