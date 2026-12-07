// TestSpriteDraw.cpp - the pure CPU parts of SpriteInstanceRenderer::Draw (Feature B task 4):
// camera basis from the view matrix, the uniform block, the per-layer render state, the unknown
// atlas index scan and the in-memory atlas size helper. The GPU submission itself is covered by the
// RenderTarget3D E2E (sprite phases).

#include <gtest/gtest.h>
#include <DiaBgfx3D/SpriteInstanceRenderer.h>
#include <DiaBgfx3D/SpriteAtlas.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaMaths/Vector/Vector3D.h>

using namespace Dia::Bgfx3D;

TEST(SpriteDraw, CameraBasisFromLookAtIsRightAndUpRows)
{
    // Eye (0,0,-5) looking +z with up +y, right-handed view: camera right is world -x.
    Dia::Graphics3D::Camera3D cam;
    cam.SetView(Dia::Maths::Vector3D(0.0f, 0.0f, -5.0f), Dia::Maths::Vector3D(0.0f, 0.0f, 0.0f), Dia::Maths::Vector3D(0.0f, 1.0f, 0.0f));
    const SpriteCameraBasis b = CameraBasisFromView(cam.view);
    EXPECT_NEAR(-1.0f, b.right[0], 1e-5f);
    EXPECT_NEAR(0.0f, b.right[1], 1e-5f);
    EXPECT_NEAR(0.0f, b.right[2], 1e-5f);
    EXPECT_NEAR(0.0f, b.up[0], 1e-5f);
    EXPECT_NEAR(1.0f, b.up[1], 1e-5f);
    EXPECT_NEAR(0.0f, b.up[2], 1e-5f);
}

TEST(SpriteDraw, CameraBasisTiltedCameraUpLeansTowardsLookDirection)
{
    // Looking down 45 degrees from above: camera up has a +z component and a +y component.
    Dia::Graphics3D::Camera3D cam;
    cam.SetView(Dia::Maths::Vector3D(0.0f, 5.0f, -5.0f), Dia::Maths::Vector3D(0.0f, 0.0f, 0.0f), Dia::Maths::Vector3D(0.0f, 1.0f, 0.0f));
    const SpriteCameraBasis b = CameraBasisFromView(cam.view);
    EXPECT_NEAR(0.7071f, b.up[1], 1e-3f);
    EXPECT_NEAR(0.7071f, b.up[2], 1e-3f);
    const float len = b.up[0] * b.up[0] + b.up[1] * b.up[1] + b.up[2] * b.up[2];
    EXPECT_NEAR(1.0f, len, 1e-4f);
}

TEST(SpriteDraw, UniformBlockMatchesShaderContract)
{
    SpriteStyle s;
    s.inkColour = 0x80402010u; // a=0x80 b=0x40 g=0x20 r=0x10
    s.alpha = 0.5f;
    s.swayFreq = 2.0f; s.swayBaseAmp = 0.1f; s.swayGustAmp = 0.3f;
    s.swayPhaseScale = 10.0f; s.swayFalloffPower = 3.0f; s.uprightBlend = 0.25f; s.cutoff = 0.4f;
    SpriteAtlasDesc d; d.cols = 4; d.rows = 2; d.cellPx = 16;
    SpriteCameraBasis b;
    b.right[0] = 1.0f; b.up[1] = 1.0f;

    const SpriteUniformBlock u = BuildSpriteUniforms(s, d, b, 7.0f);
    EXPECT_FLOAT_EQ(1.0f, u.camRight[0]);
    EXPECT_FLOAT_EQ(1.0f, u.camUp[1]);
    EXPECT_FLOAT_EQ(0.0f, u.worldUp[0]);
    EXPECT_FLOAT_EQ(1.0f, u.worldUp[1]);
    EXPECT_FLOAT_EQ(0.0f, u.worldUp[2]);
    EXPECT_FLOAT_EQ(7.0f, u.sway0[0]);
    EXPECT_FLOAT_EQ(2.0f, u.sway0[1]);
    EXPECT_FLOAT_EQ(0.1f, u.sway0[2]);
    EXPECT_FLOAT_EQ(0.3f, u.sway0[3]);
    EXPECT_FLOAT_EQ(10.0f, u.sway1[0]);
    EXPECT_FLOAT_EQ(3.0f, u.sway1[1]);
    EXPECT_FLOAT_EQ(0.0f, u.sway1[2]); // gust: 0 until the gust texture exists
    EXPECT_FLOAT_EQ(0.25f, u.sway1[3]);
    EXPECT_FLOAT_EQ(4.0f, u.atlas[0]);
    EXPECT_FLOAT_EQ(2.0f, u.atlas[1]);
    EXPECT_FLOAT_EQ(0.4f, u.atlas[2]);
    EXPECT_FLOAT_EQ(0.5f, u.atlas[3]);
    EXPECT_NEAR(16.0f / 255.0f, u.ink[0], 1e-6f);
    EXPECT_NEAR(32.0f / 255.0f, u.ink[1], 1e-6f);
    EXPECT_NEAR(64.0f / 255.0f, u.ink[2], 1e-6f);
    EXPECT_NEAR(128.0f / 255.0f, u.ink[3], 1e-6f);
}

TEST(SpriteDraw, LayerStateCutoutWritesDepthNoBlend)
{
    const SpriteLayerState s = LayerState(SpriteLayer::Cutout);
    EXPECT_TRUE(s.depthTest);
    EXPECT_TRUE(s.depthWrite);
    EXPECT_FALSE(s.blend);
}

TEST(SpriteDraw, LayerStateTranslucentTestsDepthNoWriteBlends)
{
    const SpriteLayerState s = LayerState(SpriteLayer::Translucent);
    EXPECT_TRUE(s.depthTest);
    EXPECT_FALSE(s.depthWrite);
    EXPECT_TRUE(s.blend);
}

TEST(SpriteDraw, MaxAtlasIndexScansAllInstances)
{
    SpriteInstance a[3] = {};
    a[0].atlasIndex = 2; a[1].atlasIndex = 99; a[2].atlasIndex = 5;
    EXPECT_EQ(99u, MaxAtlasIndex(a, 3));
    EXPECT_EQ(2u, MaxAtlasIndex(a, 1));
    EXPECT_EQ(0u, MaxAtlasIndex(a, 0));
    EXPECT_EQ(0u, MaxAtlasIndex(nullptr, 3));
}

TEST(SpriteDraw, AtlasRgba8ByteSizeIsFourBytesPerPixel)
{
    SpriteAtlasDesc d; d.cols = 4; d.rows = 1; d.cellPx = 16;
    EXPECT_EQ(64u * 16u * 4u, AtlasRgba8ByteSize(d));
    SpriteAtlasDesc bad;
    EXPECT_EQ(0u, AtlasRgba8ByteSize(bad));
}

TEST(SpriteDraw, DrawPlanIsAtMostTwoDrawsPerLayerForAnyNandM)
{
    // AC 3: N static + M dynamic -> one draw each, however large.
    const uint32_t sizes[] = { 1u, 100u, kMaxInstances };
    for (uint32_t n : sizes)
    {
        for (uint32_t m : sizes)
        {
            DrawCounters c;
            c.Add(BuildInstanceDrawPlan(n, 0));
            c.Add(BuildInstanceDrawPlan(0, m));
            EXPECT_EQ(2u, c.drawCalls);
            EXPECT_EQ(n + m, c.instancesDrawn);
        }
    }
}

TEST(SpriteDraw, SubmitDynamicRejectsNullAndOverCapWithoutThrowing)
{
    SpriteInstanceRenderer r;
    ASSERT_TRUE(r.Init());
    SpriteInstance one = {};
    EXPECT_FALSE(r.SubmitDynamic(SpriteLayer::Cutout, nullptr, 3));
    EXPECT_FALSE(r.SubmitDynamic(SpriteLayer::Translucent, &one, kMaxInstances + 1));
    EXPECT_EQ(0u, r.DynamicCount(SpriteLayer::Cutout));
    EXPECT_EQ(0u, r.DynamicCount(SpriteLayer::Translucent));
}

TEST(SpriteDraw, SubmitDynamicBeforeGpuInitKeepsNothing)
{
    SpriteInstanceRenderer r;
    ASSERT_TRUE(r.Init());
    SpriteInstance one = {};
    EXPECT_FALSE(r.SubmitDynamic(SpriteLayer::Cutout, &one, 1));
    EXPECT_EQ(0u, r.DynamicCount(SpriteLayer::Cutout));
}

TEST(SpriteDraw, ThousandFramesOfDynamicSubmitsLeakNothing)
{
    // AC 11 (CPU side): per-frame submit + Draw cycles keep no state; the GPU transient path is
    // compile-only here.
    SpriteInstanceRenderer r;
    ASSERT_TRUE(r.Init());
    SpriteInstance one = {};
    Dia::Graphics3D::Camera3D cam;
    SpriteAtlas atlas;
    SpriteDrawViews views;
    SpriteStyle style;
    for (int frame = 0; frame < 1000; ++frame)
    {
        r.SubmitDynamic(SpriteLayer::Cutout, &one, 1);
        r.SubmitDynamic(SpriteLayer::Translucent, nullptr, 5);
        r.Draw(views, cam, atlas, style, 0.0f);
        EXPECT_EQ(0u, r.DynamicCount(SpriteLayer::Cutout));
        EXPECT_EQ(0u, r.DynamicCount(SpriteLayer::Translucent));
        EXPECT_EQ(0u, r.LastDrawCalls());
    }
}

TEST(SpriteDraw, DrawBeforeGpuInitDrawsNothing)
{
    SpriteInstanceRenderer r;
    ASSERT_TRUE(r.Init());
    EXPECT_EQ(0u, r.LastDrawCalls());
    EXPECT_EQ(0u, r.LastInstancesDrawn());
    EXPECT_FALSE(r.IsGpuReady());
}
