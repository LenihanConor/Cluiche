// TestSpriteDraw.cpp - the pure CPU parts of SpriteInstanceRenderer::Draw (Feature B task 4):
// camera basis from the view matrix, the uniform block, the per-layer render state, the unknown
// atlas index scan and the in-memory atlas size helper. The GPU submission itself is covered by the
// RenderTarget3D E2E (sprite phases).

#include <gtest/gtest.h>
#include <DiaBgfx3D/SpriteInstanceRenderer.h>
#include <DiaBgfx3D/SpriteAtlas.h>
#include <DiaBgfx3D/RenderPipeline.h>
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
    s.uprightBlend = 0.25f; s.cutoff = 0.4f;
    SwayParams sw;
    sw.swayFreq = 2.0f; sw.swayBaseAmp = 0.1f; sw.swayGustAmp = 0.3f;
    sw.swayPhaseScale = 10.0f; sw.swayFalloffPower = 3.0f;
    SpriteAtlasDesc d; d.cols = 4; d.rows = 2; d.cellPx = 16;
    SpriteCameraBasis b;
    b.right[0] = 1.0f; b.up[1] = 1.0f;

    const SpriteUniformBlock u = BuildSpriteUniforms(s, &sw, d, b, 7.0f);
    EXPECT_FLOAT_EQ(1.0f, u.camRight[0]);
    EXPECT_FLOAT_EQ(1.0f, u.camUp[1]);
    EXPECT_FLOAT_EQ(0.0f, u.worldUp[0]);
    EXPECT_FLOAT_EQ(1.0f, u.worldUp[1]);
    EXPECT_FLOAT_EQ(0.0f, u.worldUp[2]);
    EXPECT_FLOAT_EQ(s.groundDepthBias, u.worldUp[3]);
    EXPECT_FLOAT_EQ(0.05f, SpriteStyle().groundDepthBias);
    EXPECT_FLOAT_EQ(7.0f, u.sway0[0]);
    EXPECT_FLOAT_EQ(2.0f, u.sway0[1]);
    EXPECT_FLOAT_EQ(0.1f, u.sway0[2]);
    EXPECT_FLOAT_EQ(0.3f, u.sway0[3]);
    EXPECT_FLOAT_EQ(10.0f, u.sway1[0]);
    EXPECT_FLOAT_EQ(3.0f, u.sway1[1]);
    EXPECT_FLOAT_EQ(1.0f, u.sway1[2]); // sway mode 1: sway on, no gust texture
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

// ---- Gust texture binding (Feature B task 6, AC 10) ---------------------------------------

#include <DiaBgfx3D/SpriteMath.h>
#include <cmath>

TEST(SpriteInstanceGust, SetAndClearStoreStateWithoutGpu)
{
    SpriteInstanceRenderer r;
    EXPECT_FALSE(r.HasGustTexture());
    const float w[4] = { 0.5f, 0.25f, 0.1f, 0.2f };
    r.SetGustTexture(7, w);
    EXPECT_TRUE(r.HasGustTexture());
    EXPECT_EQ(7, r.GustTextureIdx());
    EXPECT_FLOAT_EQ(0.5f, r.GustWorldToUV()[0]);
    EXPECT_FLOAT_EQ(0.25f, r.GustWorldToUV()[1]);
    EXPECT_FLOAT_EQ(0.1f, r.GustWorldToUV()[2]);
    EXPECT_FLOAT_EQ(0.2f, r.GustWorldToUV()[3]);
    r.SetGustTexture(0xFFFF, w);
    EXPECT_FALSE(r.HasGustTexture());
    EXPECT_FLOAT_EQ(0.0f, r.GustWorldToUV()[0]);
    r.SetGustTexture(3, w);
    r.SetGustTexture(3, nullptr);
    EXPECT_FALSE(r.HasGustTexture());
}

TEST(SpriteInstanceGust, UniformBlockCarriesGustFlagAndTransform)
{
    SpriteStyle s; SwayParams sw; SpriteAtlasDesc d; d.cols = 1; d.rows = 1; d.cellPx = 8;
    SpriteCameraBasis b;
    const float w[4] = { 0.5f, 0.25f, 0.1f, 0.2f };
    const SpriteUniformBlock none = BuildSpriteUniforms(s, &sw, d, b, 1.0f);
    EXPECT_FLOAT_EQ(1.0f, none.sway1[2]);
    const SpriteUniformBlock with = BuildSpriteUniforms(s, &sw, d, b, 1.0f, w);
    EXPECT_FLOAT_EQ(2.0f, with.sway1[2]);
    EXPECT_FLOAT_EQ(0.5f, with.gust[0]);
    EXPECT_FLOAT_EQ(0.25f, with.gust[1]);
    EXPECT_FLOAT_EQ(0.1f, with.gust[2]);
    EXPECT_FLOAT_EQ(0.2f, with.gust[3]);
}

TEST(SpriteInstanceGust, GustTransformIgnoredWithoutSwayParams)
{
    SpriteStyle s; SpriteAtlasDesc d; d.cols = 1; d.rows = 1; d.cellPx = 8;
    SpriteCameraBasis b;
    const float w[4] = { 0.5f, 0.25f, 0.1f, 0.2f };
    const SpriteUniformBlock u = BuildSpriteUniforms(s, nullptr, d, b, 1.0f, w);
    EXPECT_FLOAT_EQ(0.0f, u.sway1[2]);
    for (int c = 0; c < 4; ++c) EXPECT_FLOAT_EQ(0.0f, u.gust[c]);
}

TEST(SpriteSway, ParamsDefaults)
{
    const SwayParams p;
    EXPECT_FLOAT_EQ(1.6f, p.swayFreq);
    EXPECT_FLOAT_EQ(0.0f, p.swayBaseAmp);
    EXPECT_FLOAT_EQ(0.0f, p.swayGustAmp);
    EXPECT_FLOAT_EQ(40.0f, p.swayPhaseScale);
    EXPECT_FLOAT_EQ(2.0f, p.swayFalloffPower);
}

TEST(SpriteSway, NullSwayParamsGivesZeroAmplitudeAndFlagOff)
{
    SpriteStyle s; s.uprightBlend = 0.4f;
    SpriteAtlasDesc d; d.cols = 1; d.rows = 1; d.cellPx = 8;
    SpriteCameraBasis b;
    const SpriteUniformBlock u = BuildSpriteUniforms(s, nullptr, d, b, 3.0f);
    EXPECT_FLOAT_EQ(0.0f, u.sway0[2]);
    EXPECT_FLOAT_EQ(0.0f, u.sway0[3]);
    EXPECT_FLOAT_EQ(0.0f, u.sway1[2]);
    EXPECT_FLOAT_EQ(0.4f, u.sway1[3]); // uprightBlend stays in the style
}

TEST(SpriteSway, NullSwayParamsGivesZeroOffset)
{
    EXPECT_FLOAT_EQ(0.0f, SwayOffset(1.7f, nullptr, 0.3f, 1.0f, 1.0f, false));
    SwayParams p; p.swayBaseAmp = 0.2f;
    EXPECT_NE(0.0f, SwayOffset(1.7f, &p, 0.3f, 0.0f, 1.0f, false));
    EXPECT_FLOAT_EQ(0.0f, SwayOffset(1.7f, &p, 0.3f, 0.0f, 1.0f, true));
}

TEST(SpriteInstanceGust, GustChangesAmplitudeOnlyNoPhaseJump)
{
    const float freq = 1.6f, phaseSeed = 0.37f, phaseScale = 40.0f, base = 0.05f, gustAmp = 0.2f, y = 0.8f, pw = 2.0f;
    for (float t = 0.0f; t < 5.0f; t += 0.173f)
    {
        const float s0 = SwayOffset(t, freq, phaseSeed, phaseScale, base, 0.0f, gustAmp, y, pw, false);
        const float s1 = SwayOffset(t, freq, phaseSeed, phaseScale, base, 1.0f, gustAmp, y, pw, false);
        const float arg = std::sin(t * freq + phaseSeed * phaseScale);
        const float fall = std::pow(y, pw);
        EXPECT_NEAR(arg * base * fall, s0, 1e-6f);
        EXPECT_NEAR(arg * (base + gustAmp) * fall, s1, 1e-6f);
        // Same sin argument: ratio equals the amplitude ratio wherever sin is non-negligible.
        if (std::fabs(arg) > 0.05f)
            EXPECT_NEAR((base + gustAmp) / base, s1 / s0, 1e-3f);
    }
    // Continuity as gust ramps between frames: no jump bigger than the amplitude change.
    float prev = SwayOffset(2.0f, freq, phaseSeed, phaseScale, base, 0.0f, gustAmp, y, pw, false);
    for (int i = 1; i <= 100; ++i)
    {
        const float cur = SwayOffset(2.0f, freq, phaseSeed, phaseScale, base, i / 100.0f, gustAmp, y, pw, false);
        EXPECT_LE(std::fabs(cur - prev), gustAmp * std::pow(y, pw) / 100.0f + 1e-6f);
        prev = cur;
    }
}

TEST(SpriteInstanceGust, RigidInstancesDoNotMoveWhateverTheGust)
{
    for (float g = 0.0f; g <= 1.0f; g += 0.25f)
        EXPECT_FLOAT_EQ(0.0f, SwayOffset(3.3f, 1.6f, 0.2f, 40.0f, 0.05f, g, 0.2f, 1.0f, 2.0f, true));
}

// ---- Palette table (Feature B task 8, AC 14 / AC 15) ----------------------------------------

namespace
{
    SpriteInstance PaletteInstance(uint32_t index, uint16_t flags = kSpriteFlagUsePaletteTable)
    {
        SpriteInstance i = {};
        i.flags = flags;
        i.primary = index;
        i.secondary = 0xFF0000FFu; // must be ignored with the flag
        i.accent = 0xFF00FF00u;
        return i;
    }
}

TEST(SpritePalette, TableLookupResolvesThreeSlots)
{
    const uint32_t table[6] = { 0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u,   // entry 0: r, g, b
                                0xFF102030u, 0xFF405060u, 0xFF708090u }; // entry 1
    const SpritePaletteSlots s = ResolvePaletteSlots(PaletteInstance(1), table, 2, 0xFF000000u);
    EXPECT_FALSE(s.wasInvalid);
    EXPECT_NEAR(0x30 / 255.0f, s.primary.r, 1e-5f);
    EXPECT_NEAR(0x20 / 255.0f, s.primary.g, 1e-5f);
    EXPECT_NEAR(0x10 / 255.0f, s.primary.b, 1e-5f);
    EXPECT_NEAR(0x60 / 255.0f, s.secondary.r, 1e-5f);
    EXPECT_NEAR(0x90 / 255.0f, s.accent.r, 1e-5f);
}

TEST(SpritePalette, OutOfRangeAndNoTableResolveToInk)
{
    const uint32_t table[3] = { 0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u };
    const uint32_t ink = 0xFF8040C0u;
    for (int pass = 0; pass < 2; ++pass)
    {
        const SpritePaletteSlots s = pass == 0 ? ResolvePaletteSlots(PaletteInstance(1), table, 1, ink)
                                               : ResolvePaletteSlots(PaletteInstance(0), nullptr, 0, ink);
        EXPECT_TRUE(s.wasInvalid);
        EXPECT_NEAR(0xC0 / 255.0f, s.primary.r, 1e-5f);
        EXPECT_NEAR(0x40 / 255.0f, s.secondary.g, 1e-5f);
        EXPECT_NEAR(0x80 / 255.0f, s.accent.b, 1e-5f);
    }
}

TEST(SpritePalette, NonFlaggedInstanceUnaffectedByTable)
{
    const uint32_t table[3] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
    SpriteInstance i = PaletteInstance(0, 0);
    i.primary = 0xFF0000FFu; // a colour, not an index
    const SpritePaletteSlots s = ResolvePaletteSlots(i, table, 1, 0xFF000000u);
    EXPECT_FALSE(s.wasInvalid);
    EXPECT_NEAR(1.0f, s.primary.r, 1e-5f);
    EXPECT_NEAR(0.0f, s.primary.g, 1e-5f);
    EXPECT_NEAR(1.0f, s.secondary.r, 1e-5f); // instance's own secondary 0xFF0000FF
    EXPECT_NEAR(1.0f, s.accent.g, 1e-5f);
}

TEST(SpritePalette, ScanFlagsOnlyPaletteUsersAndInvalidIndex)
{
    SpriteInstance a[3] = { PaletteInstance(2), PaletteInstance(9, 0), PaletteInstance(5) };
    const PaletteIndexScan s = ScanPaletteIndex(a, 3);
    EXPECT_EQ(2u, s.users);
    EXPECT_EQ(5u, s.maxIndex);
    EXPECT_TRUE(PaletteScanInvalid(s, 5));
    EXPECT_FALSE(PaletteScanInvalid(s, 6));
    EXPECT_TRUE(PaletteScanInvalid(s, 0));
    EXPECT_FALSE(PaletteScanInvalid(ScanPaletteIndex(a + 1, 1), 0)); // non-flagged only
    EXPECT_EQ(0u, ScanPaletteIndex(nullptr, 4).users);
}

TEST(SpritePalette, TableSwapUploadsNoInstances)
{
    SpriteInstanceRenderer r;
    ASSERT_TRUE(r.Init());
    // The accepted instance upload needs bgfx (covered by the E2E); here the counter must stay put
    // across table changes, and the table is only uploaded by Draw (not before InitGpu).
    const uint32_t uploads = r.InstanceUploadCount();

    const uint32_t t1[6] = { 1, 2, 3, 4, 5, 6 };
    const uint32_t t2[6] = { 7, 8, 9, 10, 11, 12 };
    EXPECT_TRUE(r.SetPaletteTable(t1, 2));
    EXPECT_EQ(2u, r.PaletteEntryCount());
    EXPECT_TRUE(r.SetPaletteTable(t2, 2));
    EXPECT_EQ(uploads, r.InstanceUploadCount());
    EXPECT_EQ(0u, r.PaletteUploadCount());
}

TEST(SpritePalette, SizeLimitAndNullRejectedKeepingPreviousTable)
{
    SpriteInstanceRenderer r;
    ASSERT_TRUE(r.Init());
    uint32_t big[(kMaxPaletteEntries + 1) * 3] = {};
    EXPECT_TRUE(r.SetPaletteTable(big, kMaxPaletteEntries));
    EXPECT_EQ(kMaxPaletteEntries, r.PaletteEntryCount());
    EXPECT_FALSE(r.SetPaletteTable(big, kMaxPaletteEntries + 1));
    EXPECT_FALSE(r.SetPaletteTable(nullptr, 3));
    EXPECT_EQ(kMaxPaletteEntries, r.PaletteEntryCount());
    EXPECT_TRUE(r.SetPaletteTable(nullptr, 0));
    EXPECT_EQ(0u, r.PaletteEntryCount());
}

TEST(SpriteDraw, LayerStateDecalTestsDepthNoWriteBlends)
{
    const SpriteLayerState s = LayerState(SpriteLayer::Decal);
    EXPECT_TRUE(s.depthTest);
    EXPECT_FALSE(s.depthWrite);
    EXPECT_TRUE(s.blend);
}

TEST(SpriteDraw, LayerEnumValuesKeepCutoutAndTranslucentAndAddDecal)
{
    EXPECT_EQ(0u, static_cast<uint32_t>(SpriteLayer::Cutout));
    EXPECT_EQ(1u, static_cast<uint32_t>(SpriteLayer::Translucent));
    EXPECT_EQ(2u, static_cast<uint32_t>(SpriteLayer::Decal));
    EXPECT_EQ(3u, kSpriteLayerCount);
    EXPECT_STREQ("decal", SpriteLayerName(SpriteLayer::Decal));
}

TEST(SpriteDraw, DecalViewDefaultsToSkip)
{
    SpriteDrawViews v;
    EXPECT_EQ(kSpriteViewSkip, v.decalView);
}

TEST(SpriteDraw, RejectedDecalSetLeavesOtherLayersEmpty)
{
    // Accepted sets need bgfx (covered by the E2E); the rejection path is CPU only.
    SpriteInstanceRenderer r;
    ASSERT_TRUE(r.Init());
    EXPECT_FALSE(r.SetStaticInstances(SpriteLayer::Decal, nullptr, 3));
    EXPECT_TRUE(r.SetStaticInstances(SpriteLayer::Decal, nullptr, 0));
    EXPECT_EQ(0u, r.StaticCount(SpriteLayer::Decal));
    EXPECT_EQ(0u, r.StaticCount(SpriteLayer::Cutout));
    EXPECT_EQ(0u, r.StaticCount(SpriteLayer::Translucent));
    EXPECT_EQ(0u, r.DynamicCount(SpriteLayer::Decal));
}

TEST(SpriteDraw, MakeViewsResolvesAllThreeLayersFromDefaultPipeline)
{
    Dia::Bgfx3D::RenderPipeline p;
    p.SetDefault();
    const SpriteDrawViews v = MakeSpriteDrawViews(p, 640, 480);
    EXPECT_EQ(p.ViewIdForLayer(Dia::Core::StringCRC("cutout")), v.cutoutView);
    EXPECT_EQ(p.ViewIdForLayer(Dia::Core::StringCRC("translucent")), v.translucentView);
    EXPECT_EQ(p.ViewIdForLayer(Dia::Core::StringCRC("decal")), v.decalView);
    EXPECT_NE(v.decalView, v.cutoutView);
    EXPECT_EQ(640u, v.width);
    EXPECT_EQ(480u, v.height);
}

TEST(SpriteDraw, ViewForUnknownLayerIsSkip)
{
    Dia::Bgfx3D::RenderPipeline p;
    EXPECT_EQ(kSpriteViewSkip, SpriteViewForLayer(p, Dia::Core::StringCRC("nonexistent")));
    EXPECT_NE(kSpriteViewSkip, SpriteViewForLayer(p, Dia::Core::StringCRC("decal")));
}

// ---- Observability (AC 13) ----

#include <DiaObservation/Metric/Gauge.h>

TEST(SpriteMetrics, PublishWritesInstancesAndDrawCalls)
{
    Dia::Observation::Metric::Gauge drawn, draws;
    DrawCounters c;
    c.drawCalls = 3;
    c.instancesDrawn = 1234;
    PublishSpriteMetrics(&drawn, &draws, c);
    EXPECT_DOUBLE_EQ(1234.0, drawn.Value());
    EXPECT_DOUBLE_EQ(3.0, draws.Value());
}

TEST(SpriteMetrics, PublishToleratesNullGauges)
{
    Dia::Observation::Metric::Gauge drawn;
    DrawCounters c;
    c.instancesDrawn = 7;
    PublishSpriteMetrics(&drawn, nullptr, c);
    EXPECT_DOUBLE_EQ(7.0, drawn.Value());
    PublishSpriteMetrics(nullptr, nullptr, c); // must not crash
}

TEST(SpriteMetrics, DrawWithoutGpuPublishesZeros)
{
    SpriteInstanceRenderer r;
    ASSERT_TRUE(r.Init());
    Dia::Observation::Metric::Gauge drawn, draws;
    drawn.Set(5.0);
    draws.Set(9.0);
    r.SetMetrics(&drawn, &draws);

    Dia::Graphics3D::Camera3D camera;
    SpriteAtlas atlas;
    r.Draw(SpriteDrawViews(), camera, atlas, SpriteStyle(), 0.0f);
    EXPECT_DOUBLE_EQ(0.0, drawn.Value());
    EXPECT_DOUBLE_EQ(0.0, draws.Value());
    EXPECT_EQ(0u, r.LastInstancesDrawn());
}
