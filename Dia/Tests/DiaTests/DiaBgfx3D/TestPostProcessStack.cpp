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
                                        "3d/vs_post_composite.bin", "3d/fs_post_composite.bin");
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
