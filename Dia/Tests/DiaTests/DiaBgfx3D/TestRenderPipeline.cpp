// TestRenderPipeline.cpp - default layer map, view order and lookup (no GPU needed)

#include <gtest/gtest.h>
#include <DiaBgfx3D/RenderPipeline.h>
#include <DiaBgfx3D/RenderPipelineReloader.h>
#include <DiaBgfx3D/SceneTargetPresent.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>

using Dia::Bgfx3D::RenderPipeline;
using Dia::Bgfx3D::ViewOrder;
using Dia::Bgfx3D::kViewOrderCount;
using Dia::Core::StringCRC;

namespace
{
    size_t PositionOf(const ViewOrder& o, uint16_t view)
    {
        for (size_t i = 0; i < kViewOrderCount; ++i)
            if (o.ids[i] == view) return i;
        return kViewOrderCount;
    }
}

TEST(RenderPipeline, DefaultViewIdsMatchCurrentCanvas3D)
{
    RenderPipeline p;
    EXPECT_EQ(1, p.ViewIdForLayer(StringCRC("shadow")));
    EXPECT_EQ(2, p.ViewIdForLayer(StringCRC("opaque")));
    EXPECT_EQ(3, p.ViewIdForLayer(StringCRC("debug3d")));
    EXPECT_EQ(6, p.ViewIdForLayer(StringCRC("ui")));
}

TEST(RenderPipeline, NewLayersGetNonCollidingViewIds)
{
    RenderPipeline p;
    const char* names[] = { "decal", "cutout", "particles", "translucent", "post" };
    for (const char* n : names)
    {
        const uint16_t id = p.ViewIdForLayer(StringCRC(n));
        EXPECT_GE(id, 10) << n;
        EXPECT_LT(id, kViewOrderCount) << n;
    }
    EXPECT_NE(p.ViewIdForLayer(StringCRC("decal")), p.ViewIdForLayer(StringCRC("cutout")));
}

TEST(RenderPipeline, DefaultLayerOrder)
{
    RenderPipeline p;
    const char* expected[] = { "shadow", "opaque", "decal", "cutout", "particles",
                               "translucent", "post", "debug3d", "ui" };
    ASSERT_EQ(9u, p.LayerCount());
    for (size_t i = 0; i < 9; ++i)
        EXPECT_TRUE(p.LayerNameAt(i) == StringCRC(expected[i])) << i;
}

TEST(RenderPipeline, DefaultViewOrderKeepsExistingSequenceWithoutSceneTarget)
{
    RenderPipeline p;
    // Removing the new (empty) views 10..14 must leave exactly the previous order 0,1,2,3,4..9.
    for (int cf = 0; cf < 2; ++cf)
    {
        const ViewOrder o = p.BuildViewOrder(false, cf != 0);
        const auto tail = Dia::Bgfx3D::BuildScenePresentViewRemap(false, cf != 0);
        uint16_t filtered[kViewOrderCount];
        size_t n = 0;
        for (size_t i = 0; i < kViewOrderCount; ++i)
            if (o.ids[i] < 10) filtered[n++] = o.ids[i];
        ASSERT_EQ(10u, n);
        for (uint16_t v = 0; v < 4; ++v) EXPECT_EQ(v, filtered[v]);
        for (size_t i = 0; i < 6; ++i) EXPECT_EQ(tail[i], filtered[4 + i]);
    }
}

TEST(RenderPipeline, NewViewsSitBetweenOpaqueAndDebug3d)
{
    RenderPipeline p;
    const ViewOrder o = p.BuildViewOrder(false, false);
    EXPECT_LT(PositionOf(o, 2), PositionOf(o, 10));
    EXPECT_LT(PositionOf(o, 10), PositionOf(o, 11));
    EXPECT_LT(PositionOf(o, 11), PositionOf(o, 12));
    EXPECT_LT(PositionOf(o, 12), PositionOf(o, 13));
    EXPECT_LT(PositionOf(o, 13), PositionOf(o, 14));
    EXPECT_LT(PositionOf(o, 14), PositionOf(o, 3));
}

TEST(RenderPipeline, ViewOrderIsPermutationOfAllViews)
{
    RenderPipeline p;
    for (int pa = 0; pa < 2; ++pa)
        for (int cf = 0; cf < 2; ++cf)
        {
            const ViewOrder o = p.BuildViewOrder(pa != 0, cf != 0);
            bool seen[kViewOrderCount] = {};
            for (size_t i = 0; i < kViewOrderCount; ++i)
            {
                ASSERT_LT(o.ids[i], kViewOrderCount);
                EXPECT_FALSE(seen[o.ids[i]]);
                seen[o.ids[i]] = true;
            }
        }
}

TEST(RenderPipeline, PresentOrderStillPutsPresentBeforeEntity)
{
    RenderPipeline p;
    const ViewOrder o = p.BuildViewOrder(true, false);
    EXPECT_LT(PositionOf(o, 3), PositionOf(o, 9));
    EXPECT_LT(PositionOf(o, 9), PositionOf(o, 4));
}

TEST(RenderPipeline, SwapParticlesAndTranslucentChangesOrderNotViewIds)
{
    RenderPipeline p;
    const uint16_t particles = p.ViewIdForLayer(StringCRC("particles"));
    const uint16_t translucent = p.ViewIdForLayer(StringCRC("translucent"));
    ViewOrder before = p.BuildViewOrder(false, false);
    ASSERT_LT(PositionOf(before, particles), PositionOf(before, translucent));

    ASSERT_TRUE(p.SwapLayers(StringCRC("particles"), StringCRC("translucent")));

    ViewOrder after = p.BuildViewOrder(false, false);
    EXPECT_GT(PositionOf(after, particles), PositionOf(after, translucent));
    EXPECT_EQ(particles, p.ViewIdForLayer(StringCRC("particles")));
    EXPECT_EQ(translucent, p.ViewIdForLayer(StringCRC("translucent")));
    EXPECT_EQ(1, p.ViewIdForLayer(StringCRC("shadow")));
}

TEST(RenderPipeline, SwapUnknownLayerFails)
{
    RenderPipeline p;
    EXPECT_FALSE(p.SwapLayers(StringCRC("nope"), StringCRC("opaque")));
}

TEST(RenderPipeline, UnknownLayerFallsBackToOpaque)
{
    RenderPipeline p;
    EXPECT_FALSE(p.HasLayer(StringCRC("nonexistent")));
    EXPECT_EQ(2, p.ViewIdForLayer(StringCRC("nonexistent")));
    EXPECT_EQ(2, p.ViewIdForLayer(StringCRC("nonexistent"))); // second call also falls back (logs once)
}

TEST(RenderPipeline, SetDefaultRestoresAfterSwap)
{
    RenderPipeline p;
    p.SwapLayers(StringCRC("shadow"), StringCRC("ui"));
    p.SetDefault();
    EXPECT_TRUE(p.LayerNameAt(0) == StringCRC("shadow"));
    EXPECT_TRUE(p.LayerNameAt(8) == StringCRC("ui"));
}

TEST(RenderPipeline, LookupIsBoundedTable)
{
    RenderPipeline p;
    // O(1): fixed-size table built once; worst probe length is a small constant.
    EXPECT_EQ(32u, p.LookupTableSize());
    EXPECT_GE(p.MaxProbeLength(), 1u);
    EXPECT_LE(p.MaxProbeLength(), p.LayerCount());
    const size_t probe = p.MaxProbeLength();
    for (int i = 0; i < 100; ++i) p.ViewIdForLayer(StringCRC("translucent"));
    EXPECT_EQ(probe, p.MaxProbeLength()); // no growth, no rebuild on lookup
    p.SwapLayers(StringCRC("decal"), StringCRC("post"));
    EXPECT_LE(p.MaxProbeLength(), p.LayerCount());
}

TEST(RenderPipeline, DefaultViewOrderIsComplete)
{
    RenderPipeline p;
    for (int present = 0; present < 2; ++present)
        for (int cell = 0; cell < 2; ++cell)
            EXPECT_TRUE(IsCompleteViewOrder(p.BuildViewOrder(present != 0, cell != 0)));
}

TEST(RenderPipeline, SwappedViewOrderStaysComplete)
{
    RenderPipeline p;
    p.SwapLayers(StringCRC("particles"), StringCRC("translucent"));
    EXPECT_TRUE(IsCompleteViewOrder(p.BuildViewOrder(true, true)));
}

TEST(RenderPipeline, IncompleteViewOrderIsRejected)
{
    RenderPipeline p;
    ViewOrder missing = p.BuildViewOrder(false, false);
    missing.ids[14] = missing.ids[0];      // duplicate, so one view is absent
    EXPECT_FALSE(IsCompleteViewOrder(missing));
    ViewOrder outOfRange = p.BuildViewOrder(false, false);
    outOfRange.ids[3] = 15;                // a view outside 0..14
    EXPECT_FALSE(IsCompleteViewOrder(outOfRange));
}

// ---------------------------------------------------------------------------
// Pipeline file loader (LoadFromString; no files, no GPU)
// ---------------------------------------------------------------------------
namespace
{
    const char* const kDefaultOrderJson =
        R"({"layers":["shadow","opaque","decal","cutout","particles","translucent","post","debug3d","ui"]})";

    const char* const kFullJson = R"({
        "layers": ["shadow","opaque","decal","cutout","particles","translucent","post","debug3d","ui"],
        "sceneTarget": { "hdr": true, "sampleDepth": false },
        "passes": [
            { "id": "composite", "program": "post/composite", "inputs": ["scene.colour","scene.depth"], "params": "composite" }
        ],
        "paramSets": { "composite": {} }
    })";

    bool SameOrder(const ViewOrder& a, const ViewOrder& b)
    {
        for (size_t i = 0; i < kViewOrderCount; ++i)
            if (a.ids[i] != b.ids[i]) return false;
        return true;
    }

    // A pipeline in a distinctive non-default state, for "failed load keeps previous" checks.
    void MakeDistinct(RenderPipeline& p)
    {
        ASSERT_TRUE(p.LoadFromString(R"({
            "layers": ["shadow","opaque","decal","cutout","translucent","particles","post","debug3d","ui"],
            "passes": [ { "id": "composite", "program": "post/composite", "inputs": ["prev"] } ]
        })"));
    }

    void ExpectUnchangedFromDistinct(const RenderPipeline& p)
    {
        RenderPipeline ref;
        MakeDistinct(ref);
        ASSERT_EQ(ref.LayerCount(), p.LayerCount());
        for (size_t i = 0; i < ref.LayerCount(); ++i)
            EXPECT_EQ(ref.LayerNameAt(i), p.LayerNameAt(i));
        EXPECT_TRUE(SameOrder(ref.BuildViewOrder(true, true), p.BuildViewOrder(true, true)));
        ASSERT_EQ(1u, p.PassCount());
        EXPECT_EQ(StringCRC("composite"), p.PassAt(0).id);
        EXPECT_EQ(1u, p.PassAt(0).inputCount);
    }
}

TEST(RenderPipelineFile, ValidFileExposesLayersAndPasses)
{
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kFullJson));
    EXPECT_EQ(9u, p.LayerCount());
    EXPECT_EQ(StringCRC("shadow"), p.LayerNameAt(0));
    EXPECT_EQ(StringCRC("ui"), p.LayerNameAt(8));
    EXPECT_TRUE(p.GetSceneTargetConfig().hdr);
    EXPECT_FALSE(p.GetSceneTargetConfig().sampleDepth);
    ASSERT_EQ(1u, p.PassCount());
    const auto& pass = p.PassAt(0);
    EXPECT_EQ(StringCRC("composite"), pass.id);
    EXPECT_EQ(StringCRC("post/composite"), pass.program);
    EXPECT_EQ(StringCRC("composite"), pass.params);
    ASSERT_EQ(2u, pass.inputCount);
    EXPECT_EQ(Dia::Bgfx3D::PipelineInputKind::SceneColour, pass.inputs[0]);
    EXPECT_EQ(Dia::Bgfx3D::PipelineInputKind::SceneDepth, pass.inputs[1]);
}

TEST(RenderPipelineFile, DefaultOrderFileEqualsSetDefault)
{
    RenderPipeline def;
    RenderPipeline p;
    p.SwapLayers(StringCRC("decal"), StringCRC("post"));
    ASSERT_TRUE(p.LoadFromString(kDefaultOrderJson));
    ASSERT_EQ(def.LayerCount(), p.LayerCount());
    for (size_t i = 0; i < def.LayerCount(); ++i)
    {
        EXPECT_EQ(def.LayerNameAt(i), p.LayerNameAt(i));
        EXPECT_EQ(def.ViewIdForLayer(def.LayerNameAt(i)), p.ViewIdForLayer(p.LayerNameAt(i)));
    }
    for (int present = 0; present < 2; ++present)
        for (int cell = 0; cell < 2; ++cell)
            EXPECT_TRUE(SameOrder(def.BuildViewOrder(present != 0, cell != 0), p.BuildViewOrder(present != 0, cell != 0)));
    EXPECT_EQ(0u, p.PassCount());
}

TEST(RenderPipelineFile, MinimalFileWithOnlyLayers)
{
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kDefaultOrderJson));
    EXPECT_EQ(0u, p.PassCount());
    EXPECT_FALSE(p.GetSceneTargetConfig().hdr);
}

TEST(RenderPipelineFile, ReorderedLayersChangeViewOrderWithNoCodeChange)
{
    RenderPipeline def;
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(
        R"({"layers":["shadow","opaque","decal","cutout","translucent","particles","post","debug3d","ui"]})"));
    const ViewOrder d = def.BuildViewOrder(true, true);
    const ViewOrder o = p.BuildViewOrder(true, true);
    EXPECT_TRUE(IsCompleteViewOrder(o));
    EXPECT_FALSE(SameOrder(d, o));
    EXPECT_LT(PositionOf(o, 13), PositionOf(o, 12)); // translucent now before particles
    EXPECT_LT(PositionOf(d, 12), PositionOf(d, 13));
    EXPECT_EQ(12u, p.ViewIdForLayer(StringCRC("particles"))); // view ids stay with their layer
}

TEST(RenderPipelineFile, InvalidJsonFailsAndKeepsPrevious)
{
    RenderPipeline p;
    MakeDistinct(p);
    EXPECT_FALSE(p.LoadFromString("{ not json"));
    ExpectUnchangedFromDistinct(p);
    EXPECT_FALSE(p.LoadFromString(nullptr));
    ExpectUnchangedFromDistinct(p);
    EXPECT_FALSE(p.LoadFromString("[1,2]"));
    ExpectUnchangedFromDistinct(p);
}

TEST(RenderPipelineFile, UnknownProgramFailsAndKeepsPrevious)
{
    RenderPipeline p;
    MakeDistinct(p);
    EXPECT_FALSE(p.LoadFromString(R"({
        "layers": ["shadow","opaque","decal","cutout","particles","translucent","post","debug3d","ui"],
        "passes": [ { "id": "x", "program": "post/doesnotexist", "inputs": ["scene.colour"] } ] })"));
    ExpectUnchangedFromDistinct(p);
}

TEST(RenderPipelineFile, UnknownInputFailsAndKeepsPrevious)
{
    RenderPipeline p;
    MakeDistinct(p);
    EXPECT_FALSE(p.LoadFromString(R"({
        "layers": ["shadow","opaque","decal","cutout","particles","translucent","post","debug3d","ui"],
        "passes": [ { "id": "x", "program": "post/composite", "inputs": ["scene.normals"] } ] })"));
    ExpectUnchangedFromDistinct(p);
}

TEST(RenderPipelineFile, DuplicateLayerFailsAndKeepsPrevious)
{
    RenderPipeline p;
    MakeDistinct(p);
    EXPECT_FALSE(p.LoadFromString(
        R"({"layers":["shadow","opaque","opaque","cutout","particles","translucent","post","debug3d","ui"]})"));
    ExpectUnchangedFromDistinct(p);
}

TEST(RenderPipelineFile, TooManyLayersFailsAndKeepsPrevious)
{
    RenderPipeline p;
    MakeDistinct(p);
    EXPECT_FALSE(p.LoadFromString(
        R"({"layers":["a","b","c","d","e","f","g","h","i","j","k","l","m","n","o","p","q"]})"));
    ExpectUnchangedFromDistinct(p);
}

TEST(RenderPipelineFile, CustomLayerNameOrIncompleteSetFailsAndKeepsPrevious)
{
    RenderPipeline p;
    MakeDistinct(p);
    EXPECT_FALSE(p.LoadFromString(
        R"({"layers":["shadow","opaque","decal","cutout","particles","translucent","post","debug3d","ui","mylayer"]})"));
    ExpectUnchangedFromDistinct(p);
    // A default layer left out would leave a view undrawn: incomplete order is rejected.
    EXPECT_FALSE(p.LoadFromString(R"({"layers":["shadow","opaque","debug3d","ui"]})"));
    ExpectUnchangedFromDistinct(p);
}

TEST(RenderPipelineFile, MissingFileFailsAndKeepsPrevious)
{
    RenderPipeline p;
    MakeDistinct(p);
    EXPECT_FALSE(p.LoadFromFile("this/file/does/not/exist.renderpipeline.json"));
    EXPECT_FALSE(p.LoadFromFile(nullptr));
    ExpectUnchangedFromDistinct(p);
}

TEST(RenderPipelineFile, SetDefaultClearsPasses)
{
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kFullJson));
    p.SetDefault();
    EXPECT_EQ(0u, p.PassCount());
    EXPECT_FALSE(p.GetSceneTargetConfig().hdr);
}

TEST(RenderPipelineFile, KnownProgramRegistrySeededWithComposite)
{
    EXPECT_TRUE(Dia::Bgfx3D::IsKnownPostProgram(StringCRC("post/composite")));
    EXPECT_FALSE(Dia::Bgfx3D::IsKnownPostProgram(StringCRC("post/nope")));
}

// ---- Post pass execution plan + enable/disable (Feature F task 3; no GPU needed) ----

namespace
{
    const char* const kTwoPassJson = R"({
      "layers": ["shadow","opaque","decal","cutout","particles","translucent","post","debug3d","ui"],
      "passes": [
        { "id": "first",  "program": "post/composite", "inputs": ["scene.colour", "scene.depth"] },
        { "id": "second", "program": "post/composite", "inputs": ["prev"] }
      ] })";
}

TEST(RenderPipelinePasses, PassesDefaultToEnabledAfterLoad)
{
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kTwoPassJson));
    EXPECT_TRUE(p.IsPassEnabled(StringCRC("first")));
    EXPECT_TRUE(p.IsPassEnabled(StringCRC("second")));
}

TEST(RenderPipelinePasses, UnknownIdReturnsFalseAndIsNotEnabled)
{
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kTwoPassJson));
    EXPECT_FALSE(p.SetPassEnabled(StringCRC("nope"), false));
    EXPECT_FALSE(p.IsPassEnabled(StringCRC("nope")));
}

TEST(RenderPipelinePasses, NoPipelineFileMeansEmptyPlan)
{
    RenderPipeline p;
    const Dia::Bgfx3D::PostPlan plan = p.BuildPostPlan(true, true);
    EXPECT_EQ(0u, plan.stepCount);
    EXPECT_EQ(Dia::Bgfx3D::PostSource::SceneColour, plan.presentSource);
}

TEST(RenderPipelinePasses, NoSceneTargetMeansEmptyPlanEvenWithPasses)
{
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kTwoPassJson));
    EXPECT_EQ(0u, p.BuildPostPlan(false, true).stepCount);
}

TEST(RenderPipelinePasses, AllDisabledPresentsSceneColourDirectly)
{
    using namespace Dia::Bgfx3D;
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kTwoPassJson));
    ASSERT_TRUE(p.SetPassEnabled(StringCRC("first"), false));
    ASSERT_TRUE(p.SetPassEnabled(StringCRC("second"), false));
    const PostPlan plan = p.BuildPostPlan(true, true);
    EXPECT_EQ(0u, plan.stepCount);
    EXPECT_EQ(PostSource::SceneColour, plan.presentSource);
}

TEST(RenderPipelinePasses, OneEnabledGivesOneStepReadingSceneAndPresentingItsTarget)
{
    using namespace Dia::Bgfx3D;
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kTwoPassJson));
    ASSERT_TRUE(p.SetPassEnabled(StringCRC("second"), false));
    const PostPlan plan = p.BuildPostPlan(true, true);
    ASSERT_EQ(1u, plan.stepCount);
    EXPECT_EQ(0u, plan.steps[0].passIndex);
    EXPECT_TRUE(plan.steps[0].program == StringCRC("post/composite"));
    EXPECT_EQ(p.ViewIdForLayer(StringCRC("post")), plan.steps[0].viewId);
    EXPECT_EQ(PostSource::PingA, plan.steps[0].target);
    EXPECT_EQ(PostSource::PingA, plan.presentSource);
    ASSERT_EQ(2u, plan.steps[0].inputCount);
    EXPECT_EQ(PostSource::SceneColour, plan.steps[0].inputs[0].source);
    EXPECT_EQ(PostSource::SceneDepth, plan.steps[0].inputs[1].source);
}

TEST(RenderPipelinePasses, DisableThenReenableRestoresStep)
{
    using namespace Dia::Bgfx3D;
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kTwoPassJson));
    ASSERT_TRUE(p.SetPassEnabled(StringCRC("first"), false));
    ASSERT_TRUE(p.SetPassEnabled(StringCRC("second"), false));
    EXPECT_EQ(0u, p.BuildPostPlan(true, true).stepCount);
    ASSERT_TRUE(p.SetPassEnabled(StringCRC("first"), true));
    EXPECT_EQ(1u, p.BuildPostPlan(true, true).stepCount);
    EXPECT_TRUE(p.IsPassEnabled(StringCRC("first")));
    EXPECT_FALSE(p.IsPassEnabled(StringCRC("second")));
}

TEST(RenderPipelinePasses, TwoEnabledPingPongAndPrevChains)
{
    using namespace Dia::Bgfx3D;
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kTwoPassJson));
    const PostPlan plan = p.BuildPostPlan(true, true);
    ASSERT_EQ(2u, plan.stepCount);
    EXPECT_EQ(PostSource::PingA, plan.steps[0].target);
    EXPECT_EQ(PostSource::PingB, plan.steps[1].target);
    ASSERT_EQ(1u, plan.steps[1].inputCount);
    EXPECT_EQ(PostSource::PingA, plan.steps[1].inputs[0].source); // prev = step 0 output
    EXPECT_EQ(PostSource::PingB, plan.presentSource);
    EXPECT_LT(p.ViewIdForLayer(StringCRC("post")), plan.steps[1].viewId);
}

TEST(RenderPipelinePasses, PrevOnFirstEnabledPassReadsSceneColour)
{
    using namespace Dia::Bgfx3D;
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kTwoPassJson));
    ASSERT_TRUE(p.SetPassEnabled(StringCRC("first"), false));
    const PostPlan plan = p.BuildPostPlan(true, true);
    ASSERT_EQ(1u, plan.stepCount);
    EXPECT_EQ(1u, plan.steps[0].passIndex);
    EXPECT_EQ(PostSource::SceneColour, plan.steps[0].inputs[0].source);
}

TEST(RenderPipelinePasses, DepthInputDroppedWhenDepthNotSampleable)
{
    using namespace Dia::Bgfx3D;
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kTwoPassJson));
    const PostPlan plan = p.BuildPostPlan(true, false);
    ASSERT_GE(plan.stepCount, 1u);
    EXPECT_EQ(1u, plan.steps[0].inputCount);
}

TEST(RenderPipelinePasses, PassViewsAreInTheOrderBetweenPostAndDebug3dAndOrderStaysComplete)
{
    using namespace Dia::Bgfx3D;
    RenderPipeline p;
    for (int pa = 0; pa < 2; ++pa)
        for (int cf = 0; cf < 2; ++cf)
        {
            const ViewOrder o = p.BuildViewOrder(pa != 0, cf != 0);
            EXPECT_TRUE(IsCompleteViewOrder(o));
            uint16_t prev = 14;
            for (size_t k = 1; k < kRenderPipelineMaxPasses; ++k)
            {
                const uint16_t v = kPipelinePostExtraFirstViewId + static_cast<uint16_t>(k - 1);
                EXPECT_GT(PositionOf(o, v), PositionOf(o, prev)) << k;
                EXPECT_LT(PositionOf(o, v), PositionOf(o, 3)) << k;
                prev = v;
            }
        }
}

TEST(RenderPipelinePasses, ReloadResetsEnabledFlags)
{
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kTwoPassJson));
    ASSERT_TRUE(p.SetPassEnabled(StringCRC("first"), false));
    ASSERT_TRUE(p.LoadFromString(kTwoPassJson));
    EXPECT_TRUE(p.IsPassEnabled(StringCRC("first")));
}


// ---- Task 4: pass parameters and live reload (no GPU) ----
namespace
{
    const char* const kParamJson = R"({
        "layers": ["shadow","opaque","decal","cutout","particles","translucent","post","debug3d","ui"],
        "paramSets": { "grade": { "exposure": 2.5 } },
        "passes": [
            { "id": "a", "program": "post/composite", "inputs": ["prev"], "params": "grade" },
            { "id": "b", "program": "post/composite", "inputs": ["prev"] }
        ]
    })";
    const char* const kReorderedJson = R"({
        "layers": ["shadow","opaque","decal","cutout","particles","translucent","debug3d","post","ui"],
        "paramSets": { "grade": {} },
        "passes": [ { "id": "a", "program": "post/composite", "params": "grade" } ]
    })";
    const char* const kUnknownParamsJson = R"({
        "layers": ["shadow","opaque","decal","cutout","particles","translucent","post","debug3d","ui"],
        "passes": [ { "id": "a", "program": "post/composite", "params": "nope" } ]
    })";

    std::string TempPath(const char* name)
    {
        return (std::filesystem::temp_directory_path() / name).string();
    }
    void WriteText(const std::string& path, const char* text)
    {
        FILE* f = fopen(path.c_str(), "wb");
        ASSERT_NE(nullptr, f);
        fputs(text, f);
        fclose(f);
    }
}

TEST(RenderPipelineParams, FileValueIsSnapshottedIntoPlanAndUnnamedPassGetsDefault)
{
    using namespace Dia::Bgfx3D;
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kParamJson));
    EXPECT_EQ(1u, p.ParamSetCount());
    const PostPlan plan = p.BuildPostPlan(true, true);
    ASSERT_EQ(2u, plan.stepCount);
    EXPECT_FLOAT_EQ(2.5f, plan.steps[0].params.exposure);
    EXPECT_FLOAT_EQ(1.0f, plan.steps[1].params.exposure);
}

TEST(RenderPipelineParams, SetPassParamsTakesEffectInNextPlanWithoutReload)
{
    using namespace Dia::Bgfx3D;
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kParamJson));
    PostCompositeParams v;
    v.exposure = 0.25f;
    ASSERT_TRUE(p.SetPassParams(StringCRC("grade"), v));
    EXPECT_FLOAT_EQ(0.25f, p.BuildPostPlan(true, true).steps[0].params.exposure);
    EXPECT_FALSE(p.SetPassParams(StringCRC("missing"), v));
}

TEST(RenderPipelineParams, UnknownParamsNameFailsLoadAndKeepsPrevious)
{
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kParamJson));
    EXPECT_FALSE(p.LoadFromString(kUnknownParamsJson));
    EXPECT_EQ(2u, p.PassCount());
    EXPECT_EQ(1u, p.ParamSetCount());
}

TEST(RenderPipelineParams, EmptyOrOmittedParamsIsAllowed)
{
    RenderPipeline p;
    EXPECT_TRUE(p.LoadFromString(R"({"layers":["shadow","opaque","decal","cutout","particles","translucent","post","debug3d","ui"],
        "passes":[{"id":"a","program":"post/composite","params":""}]})"));
}

TEST(RenderPipelineParams, BadExposureTypeFailsLoad)
{
    RenderPipeline p;
    EXPECT_FALSE(p.LoadFromString(R"({"layers":["shadow","opaque","decal","cutout","particles","translucent","post","debug3d","ui"],
        "paramSets":{"g":{"exposure":"bright"}}})"));
}

TEST(RenderPipelineReloader, GoodEditSwapsOrderBadEditKeepsPrevious)
{
    using namespace Dia::Bgfx3D;
    const std::string path = TempPath("dia_test_reload_a.renderpipeline.json");
    WriteText(path, kParamJson);
    RenderPipeline p;
    RenderPipelineReloader r;
    ASSERT_TRUE(r.Watch(p, path.c_str()));
    EXPECT_EQ(1u, r.WatchCount());
    EXPECT_EQ(2u, p.PassCount());
    const size_t sets = p.ParamSetCount();

    WriteText(path, kReorderedJson);
    EXPECT_TRUE(r.HandleChange(Dia::Core::FileWatchEvent::Modified));
    EXPECT_EQ(1u, p.PassCount());
    EXPECT_LT(PositionOf(p.BuildViewOrder(false, false), 3), PositionOf(p.BuildViewOrder(false, false), 14));
    EXPECT_EQ(sets, p.ParamSetCount());

    WriteText(path, "{ not json");
    EXPECT_FALSE(r.HandleChange(Dia::Core::FileWatchEvent::Modified));
    EXPECT_EQ(1u, p.PassCount());
    EXPECT_LT(PositionOf(p.BuildViewOrder(false, false), 3), PositionOf(p.BuildViewOrder(false, false), 14));
    EXPECT_EQ(1u, r.ReloadCount());
    EXPECT_EQ(1u, r.FailedReloadCount());

    WriteText(path, kUnknownParamsJson);
    EXPECT_FALSE(r.HandleChange(Dia::Core::FileWatchEvent::Modified));
    EXPECT_EQ(1u, p.ParamSetCount());
    std::filesystem::remove(path);
}

TEST(RenderPipelineReloader, DeletedFileKeepsPipelineAndPollWithoutChangeDoesNothing)
{
    using namespace Dia::Bgfx3D;
    const std::string path = TempPath("dia_test_reload_b.renderpipeline.json");
    WriteText(path, kParamJson);
    RenderPipeline p;
    RenderPipelineReloader r;
    ASSERT_TRUE(r.Watch(p, path.c_str()));
    r.Poll();
    EXPECT_EQ(0u, r.ReloadCount());
    EXPECT_FALSE(r.HandleChange(Dia::Core::FileWatchEvent::Deleted));
    EXPECT_EQ(2u, p.PassCount());
    std::filesystem::remove(path);
}

TEST(RenderPipelineReloader, MissingFileAtWatchFailsAndKeepsDefault)
{
    using namespace Dia::Bgfx3D;
    RenderPipeline p;
    RenderPipelineReloader r;
    EXPECT_FALSE(r.Watch(p, TempPath("dia_test_does_not_exist.json").c_str()));
    EXPECT_EQ(0u, p.PassCount());
    EXPECT_EQ(9u, p.LayerCount());
}

// Feature D task 5: the post stack's intermediate composite view renders after every layer / post view and
// before view 9 (whose passes sample it) and the UI views 4-7.
TEST(RenderPipeline, PostStackIntermediateViewSitsAfterLayersAndBeforeTheTail)
{
    RenderPipeline p;
    for (int pa = 0; pa < 2; ++pa)
        for (int cf = 0; cf < 2; ++cf)
        {
            const ViewOrder o = p.BuildViewOrder(pa != 0, cf != 0);
            const size_t inter = PositionOf(o, Dia::Bgfx3D::kPostStackIntermediateViewId);
            ASSERT_LT(inter, kViewOrderCount);
            for (uint16_t v = 0; v <= 3; ++v)
                EXPECT_LT(PositionOf(o, v), inter) << "view " << v;
            for (uint16_t v = 10; v <= 21; ++v)
                EXPECT_LT(PositionOf(o, v), inter) << "view " << v;
            for (uint16_t v = 4; v <= 9; ++v)
                EXPECT_GT(PositionOf(o, v), inter) << "view " << v;
        }
}

// ---- Pipeline file names the Feature D post stack (Feature D AC 12 amendment) ----

namespace
{
    const char* const kStackJson = R"({
      "layers": ["shadow","opaque","decal","cutout","particles","translucent","post","debug3d","ui"],
      "passes": [
        { "id": "grade", "program": "post/composite", "inputs": ["scene.colour"] },
        { "id": "stack", "program": "post/stack" }
      ] })";
}

TEST(RenderPipelineStackPass, StackProgramIsKnownAndParses)
{
    using namespace Dia::Bgfx3D;
    EXPECT_TRUE(IsKnownPostProgram(StringCRC("post/stack")));
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kStackJson));
    ASSERT_EQ(2u, p.PassCount());
    EXPECT_TRUE(p.PassAt(1).program == StringCRC("post/stack"));
}

TEST(RenderPipelineStackPass, StackPassIsNotAPlanStep)
{
    using namespace Dia::Bgfx3D;
    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kStackJson));
    const PostPlan plan = p.BuildPostPlan(true, true);
    ASSERT_EQ(1u, plan.stepCount);
    EXPECT_EQ(0u, plan.steps[0].passIndex);
    EXPECT_EQ(PostSource::PingA, plan.presentSource);
}

TEST(RenderPipelineStackPass, EnabledFollowsListingAndToggle)
{
    using namespace Dia::Bgfx3D;
    RenderPipeline defaults;
    EXPECT_TRUE(defaults.IsPostStackEnabled());   // not listed: behaviour unchanged

    RenderPipeline noStack;
    ASSERT_TRUE(noStack.LoadFromString(kTwoPassJson));
    EXPECT_TRUE(noStack.IsPostStackEnabled());

    RenderPipeline p;
    ASSERT_TRUE(p.LoadFromString(kStackJson));
    EXPECT_TRUE(p.IsPostStackEnabled());
    ASSERT_TRUE(p.SetPassEnabled(StringCRC("stack"), false));
    EXPECT_FALSE(p.IsPostStackEnabled());
    EXPECT_EQ(1u, p.BuildPostPlan(true, true).stepCount); // other passes unaffected
    ASSERT_TRUE(p.SetPassEnabled(StringCRC("stack"), true));
    EXPECT_TRUE(p.IsPostStackEnabled());
}
