// TestSceneTargetRouting.cpp - Google Test unit tests for scene-target view routing
//
// Uses the headless BgfxTestDevice. The device has no swapchain backbuffer, so a
// second RenderTarget stands in for the "backbuffer" (views 4-7). Draws are
// clear-only views (setViewClear + touch); the cooked shaders are not reachable
// from the test process.

#include <gtest/gtest.h>
#include <DiaBgfx3D/Canvas3D.h>
#include <DiaBgfx3D/SceneTargetRouting.h>
#include <DiaBgfx3D/SceneTargetPresent.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestReadback.h>

using Dia::Bgfx::RenderTarget;
using Dia::Bgfx::RenderTargetDesc;
using Dia::Bgfx3D::SceneTargetRouting;
using Dia::Bgfx::Testing::ReadPixelRGBA8;

namespace
{
    constexpr uint16_t kInvalid = bgfx::kInvalidHandle;
    constexpr uint16_t kCellFieldView = 8;
    constexpr uint16_t kSize = 16;

    struct Call { uint16_t view; uint16_t fb; };
    Call gCalls[32];
    unsigned int gCallCount = 0;

    void RecordingSetter(uint16_t view, uint16_t fb)
    {
        if (gCallCount < 32)
            gCalls[gCallCount++] = { view, fb };
    }

    bool CalledWith(uint16_t view, uint16_t fb)
    {
        for (unsigned int i = 0; i < gCallCount; ++i)
            if (gCalls[i].view == view && gCalls[i].fb == fb)
                return true;
        return false;
    }

    bool CalledView(uint16_t view)
    {
        for (unsigned int i = 0; i < gCallCount; ++i)
            if (gCalls[i].view == view)
                return true;
        return false;
    }

    RenderTargetDesc MakeDesc(uint16_t w, uint16_t h)
    {
        RenderTargetDesc d;
        d.width = w;
        d.height = h;
        return d;
    }

    // Clear a view (routed to whatever framebuffer it has) to colour and touch it.
    void ClearView(uint16_t view, uint32_t rgba)
    {
        bgfx::setViewRect(view, 0, 0, kSize, kSize);
        bgfx::setViewClear(view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, rgba, 1.0f, 0);
        bgfx::touch(view);
    }

    bool PixelIs(const RenderTarget& rt, uint8_t r, uint8_t g, uint8_t b)
    {
        uint8_t px[4] = {};
        if (!ReadPixelRGBA8(rt.ColourTextureIdx(), rt.Width(), rt.Height(), 0, 0, px))
            return false;
        return px[0] == r && px[1] == g && px[2] == b;
    }
}

class DiaBgfx3D_SceneTargetRoutingTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        gCallCount = 0;
        if (!mDevice.Init())
            GTEST_SKIP() << mDevice.FailureReason();
    }
    void TearDown() override { mDevice.Shutdown(); }

    Dia::Bgfx::Testing::BgfxTestDevice mDevice;
};

TEST_F(DiaBgfx3D_SceneTargetRoutingTest, RoutedViewRendersIntoTarget)
{
    RenderTarget scene;
    ASSERT_TRUE(scene.Create(MakeDesc(kSize, kSize)));

    SceneTargetRouting::Apply(&scene, false, kCellFieldView);
    ClearView(2, 0xFF0000FF); // red
    bgfx::frame();

    EXPECT_TRUE(PixelIs(scene, 255, 0, 0));

    // Un-route before destroying so the view no longer references the framebuffer.
    SceneTargetRouting::Apply(nullptr, false, kCellFieldView);
    bgfx::frame();
    scene.Destroy();
}

TEST_F(DiaBgfx3D_SceneTargetRoutingTest, UnroutedStandInBackbufferKeepsOwnContent)
{
    RenderTarget scene, backbuffer;
    ASSERT_TRUE(scene.Create(MakeDesc(kSize, kSize)));
    ASSERT_TRUE(backbuffer.Create(MakeDesc(kSize, kSize)));

    SceneTargetRouting::Apply(&scene, true, kCellFieldView);
    // View 6 (UI) is never touched by Apply: the test pins it to the stand-in backbuffer.
    bgfx::FrameBufferHandle bb;
    bb.idx = backbuffer.FramebufferIdx();
    bgfx::setViewFrameBuffer(6, bb);

    ClearView(2, 0xFF0000FF); // scene: red
    ClearView(6, 0x00FF00FF); // UI: green
    bgfx::frame();

    EXPECT_TRUE(PixelIs(scene, 255, 0, 0));
    EXPECT_TRUE(PixelIs(backbuffer, 0, 255, 0));

    SceneTargetRouting::Apply(nullptr, true, kCellFieldView);
    bgfx::setViewFrameBuffer(6, BGFX_INVALID_HANDLE);
    bgfx::frame();
    scene.Destroy();
    backbuffer.Destroy();
}

TEST_F(DiaBgfx3D_SceneTargetRoutingTest, NullTargetRestoresDefaultFramebuffer)
{
    RenderTarget scene;
    ASSERT_TRUE(scene.Create(MakeDesc(kSize, kSize)));

    SceneTargetRouting::Apply(&scene, false, kCellFieldView);
    ClearView(2, 0xFF0000FF); // red into the target
    bgfx::frame();
    ASSERT_TRUE(PixelIs(scene, 255, 0, 0));

    SceneTargetRouting::Apply(nullptr, false, kCellFieldView);
    ClearView(2, 0x0000FFFF); // blue now goes to the default framebuffer, not the target
    bgfx::frame();
    EXPECT_TRUE(PixelIs(scene, 255, 0, 0));

    scene.Destroy();
}

TEST_F(DiaBgfx3D_SceneTargetRoutingTest, NullTargetCallsSetterWithInvalidHandle)
{
    const unsigned int calls = SceneTargetRouting::Apply(nullptr, true, kCellFieldView, &RecordingSetter);
    EXPECT_EQ(calls, 4u);
    EXPECT_EQ(gCallCount, 4u);
    EXPECT_TRUE(CalledWith(0, kInvalid));
    EXPECT_TRUE(CalledWith(2, kInvalid));
    EXPECT_TRUE(CalledWith(3, kInvalid));
    EXPECT_TRUE(CalledWith(kCellFieldView, kInvalid));
}

TEST_F(DiaBgfx3D_SceneTargetRoutingTest, ApplyViewsRoutesEveryGivenViewToTheTarget)
{
    RenderTarget scene;
    ASSERT_TRUE(scene.Create(MakeDesc(kSize, kSize)));
    const uint16_t views[] = { 11, 13 };

    EXPECT_EQ(2u, SceneTargetRouting::ApplyViews(&scene, views, 2, &RecordingSetter));
    EXPECT_EQ(2u, gCallCount);
    EXPECT_TRUE(CalledWith(11, scene.FramebufferIdx()));
    EXPECT_TRUE(CalledWith(13, scene.FramebufferIdx()));

    gCallCount = 0;
    EXPECT_EQ(2u, SceneTargetRouting::ApplyViews(nullptr, views, 2, &RecordingSetter));
    EXPECT_TRUE(CalledWith(11, kInvalid));
    EXPECT_TRUE(CalledWith(13, kInvalid));

    gCallCount = 0;
    EXPECT_EQ(0u, SceneTargetRouting::ApplyViews(&scene, nullptr, 2, &RecordingSetter));
    EXPECT_EQ(0u, gCallCount);
    scene.Destroy();
}

TEST_F(DiaBgfx3D_SceneTargetRoutingTest, SetTargetCallsSetterWithTargetFramebuffer)
{
    RenderTarget scene;
    ASSERT_TRUE(scene.Create(MakeDesc(kSize, kSize)));
    ASSERT_NE(scene.FramebufferIdx(), kInvalid);

    SceneTargetRouting::Apply(&scene, true, kCellFieldView, &RecordingSetter);
    EXPECT_EQ(gCallCount, 4u);
    EXPECT_TRUE(CalledWith(0, scene.FramebufferIdx()));
    EXPECT_TRUE(CalledWith(2, scene.FramebufferIdx()));
    EXPECT_TRUE(CalledWith(3, scene.FramebufferIdx()));
    EXPECT_TRUE(CalledWith(kCellFieldView, scene.FramebufferIdx()));
    scene.Destroy();
}

TEST_F(DiaBgfx3D_SceneTargetRoutingTest, CellFieldViewOnlyRoutedWhenAsked)
{
    RenderTarget scene;
    ASSERT_TRUE(scene.Create(MakeDesc(kSize, kSize)));

    SceneTargetRouting::Apply(&scene, false, kCellFieldView, &RecordingSetter);
    EXPECT_EQ(gCallCount, 3u);
    EXPECT_FALSE(CalledView(kCellFieldView));
    scene.Destroy();
}

TEST_F(DiaBgfx3D_SceneTargetRoutingTest, ShadowAndUiViewsNeverRouted)
{
    RenderTarget scene;
    ASSERT_TRUE(scene.Create(MakeDesc(kSize, kSize)));

    // Two applies (target set, then null), both with the CellField view included: 4 + 4 calls.
    SceneTargetRouting::Apply(&scene, true, kCellFieldView, &RecordingSetter);
    SceneTargetRouting::Apply(nullptr, true, kCellFieldView, &RecordingSetter);
    ASSERT_EQ(gCallCount, 8u); // non-vacuous: the setter really ran

    // Every routed view is in the allowed set {0, 2, 3, 8}: so 1 (shadow), 4-7 (entity, debug2D,
    // UI, ImGui) and 9 (present) can never be touched, whichever of those a regression added.
    for (unsigned int i = 0; i < gCallCount; ++i)
    {
        const uint16_t v = gCalls[i].view;
        EXPECT_TRUE(v == 0 || v == 2 || v == 3 || v == kCellFieldView) << "unexpected routed view " << v;
    }
    for (uint16_t v : { uint16_t(1), uint16_t(4), uint16_t(5), uint16_t(6), uint16_t(7), uint16_t(9) })
        EXPECT_FALSE(CalledView(v)) << "view " << v;
    scene.Destroy();
}

// AC 1: with no scene target, every scene view is pointed at the backbuffer (invalid handle) and
// the present decision is "do not submit", so the frame is the same as before the feature.
TEST_F(DiaBgfx3D_SceneTargetRoutingTest, NoSceneTargetRoutesEverythingToBackbufferAndNeverPresents)
{
    EXPECT_EQ(SceneTargetRouting::EffectiveSceneTarget(nullptr), nullptr);
    Dia::Bgfx::RenderTarget uncreated;
    EXPECT_EQ(SceneTargetRouting::EffectiveSceneTarget(&uncreated), nullptr);

    SceneTargetRouting::Apply(SceneTargetRouting::EffectiveSceneTarget(nullptr), true, kCellFieldView, &RecordingSetter);
    ASSERT_EQ(gCallCount, 4u);
    for (unsigned int i = 0; i < gCallCount; ++i)
        EXPECT_EQ(gCalls[i].fb, kInvalid) << "view " << gCalls[i].view << " must stay on the backbuffer";

    // Present defaults on and the present shader being loaded must still not submit without a target.
    const bool hasTarget = SceneTargetRouting::EffectiveSceneTarget(nullptr) != nullptr;
    EXPECT_FALSE(Dia::Bgfx3D::ShouldPresentSceneTarget(hasTarget, true, true));
    Dia::Bgfx3D::Canvas3D canvas;
    EXPECT_EQ(canvas.GetSceneTarget(), nullptr);
    EXPECT_TRUE(canvas.GetPresentSceneTarget()); // default on, yet nothing presents without a target
}

TEST_F(DiaBgfx3D_SceneTargetRoutingTest, SyncSizeResizesOnlyWhenDifferent)
{
    RenderTarget scene;
    ASSERT_TRUE(scene.Create(MakeDesc(64, 32)));
    const uint16_t fb = scene.FramebufferIdx();

    EXPECT_FALSE(SceneTargetRouting::SyncSize(&scene, 64, 32));
    EXPECT_EQ(scene.FramebufferIdx(), fb); // untouched: no recreation

    EXPECT_TRUE(SceneTargetRouting::SyncSize(&scene, 128, 48));
    EXPECT_EQ(scene.Width(), 128);
    EXPECT_EQ(scene.Height(), 48);

    EXPECT_FALSE(SceneTargetRouting::SyncSize(nullptr, 10, 10));
    EXPECT_FALSE(SceneTargetRouting::SyncSize(&scene, 0, 10)); // invalid size: resize fails, old kept
    EXPECT_EQ(scene.Width(), 128);
    scene.Destroy();
}

// Canvas3D construction defers all GPU work, so no device is needed.
TEST(DiaBgfx3D_SceneTargetRoutingCanvasTest, SetGetRoundTrip)
{
    Dia::Bgfx3D::Canvas3D canvas;
    EXPECT_EQ(canvas.GetSceneTarget(), nullptr);

    RenderTarget rt;
    canvas.SetSceneTarget(&rt);
    EXPECT_EQ(canvas.GetSceneTarget(), &rt);

    canvas.SetSceneTarget(nullptr);
    EXPECT_EQ(canvas.GetSceneTarget(), nullptr);
}
