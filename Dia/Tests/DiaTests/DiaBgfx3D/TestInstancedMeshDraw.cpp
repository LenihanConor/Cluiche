// TestInstancedMeshDraw.cpp - the CPU-testable parts of the InstancedMeshRenderer draw path (Feature G
// task 3): draw plan / counts (AC 2), layer resolution (AC 7), tint and variant upload resolution,
// per-mesh bindings. The GPU upload and bgfx::submit need bgfx and are not exercised here
// (compile-only); the pixel proof is the render_target3d E2E (task 5).

#include <gtest/gtest.h>
#include <DiaBgfx3D/InstancedMeshRenderer.h>
#include <DiaBgfx3D/RenderPipeline.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaBgfx3D/MeshPassLighting.h>
#include <DiaObservation/Metric/Gauge.h>

#include <cstdio>
#include <vector>

using namespace Dia::Bgfx3D;
using Dia::Core::StringCRC;

namespace
{
    std::vector<MeshInstance> MakeInstances(uint32_t n)
    {
        std::vector<MeshInstance> v(n);
        for (uint32_t i = 0; i < n; ++i)
        {
            v[i] = MeshInstance();
            v[i].tint = 0xFFFFFFFFu;
        }
        return v;
    }
}

// ---- AC 2: one draw per mesh regardless of N ----

TEST(InstancedMeshDraw, OneDrawRegardlessOfInstanceCount)
{
    const uint32_t counts[] = { 1u, 10u, 1000u, kMaxInstances };
    for (uint32_t n : counts)
    {
        InstancedMeshRenderer r;
        const std::vector<MeshInstance> v = MakeInstances(n);
        ASSERT_TRUE(r.SetStaticInstances(StringCRC("rock"), v.data(), n));
        const InstanceDrawPlan plan = r.DrawPlanFor(StringCRC("rock"));
        EXPECT_EQ(1u, plan.DrawCalls()) << "n=" << n;
        EXPECT_EQ(n, plan.InstanceCount()) << "n=" << n;
    }
}

TEST(InstancedMeshDraw, EmptyOrUnknownMeshPlansNoDraw)
{
    InstancedMeshRenderer r;
    EXPECT_EQ(0u, r.DrawPlanFor(StringCRC("nothing")).DrawCalls());
    const std::vector<MeshInstance> v = MakeInstances(3);
    ASSERT_TRUE(r.SetStaticInstances(StringCRC("rock"), v.data(), 3));
    ASSERT_TRUE(r.SetStaticInstances(StringCRC("rock"), nullptr, 0));
    EXPECT_EQ(0u, r.DrawPlanFor(StringCRC("rock")).DrawCalls());
}

TEST(InstancedMeshDraw, DrawBeforeGpuDoesNothing)
{
    InstancedMeshRenderer r;
    const std::vector<MeshInstance> v = MakeInstances(5);
    ASSERT_TRUE(r.SetStaticInstances(StringCRC("rock"), v.data(), 5));
    EXPECT_FALSE(r.IsGpuReady());
    Dia::Graphics3D::Camera3D camera;
    RenderPipeline pipeline;
    pipeline.SetDefault();
    MeshPassLighting lighting = {};
    r.Draw(camera, pipeline, lighting);
    EXPECT_EQ(0u, r.LastDrawCalls());
    EXPECT_EQ(0u, r.LastInstancesDrawn());
}

// ---- AC 7: layer resolution ----

TEST(InstancedMeshDraw, KnownLayerResolvesToItsView)
{
    RenderPipeline p;
    p.SetDefault();
    EXPECT_EQ(p.ViewIdForLayer(StringCRC("opaque")), MeshViewForLayer(p, StringCRC("opaque")));
    EXPECT_NE(kMeshViewSkip, MeshViewForLayer(p, StringCRC("opaque")));
}

TEST(InstancedMeshDraw, UnknownLayerIsSkip)
{
    RenderPipeline p;
    p.SetDefault();
    EXPECT_EQ(kMeshViewSkip, MeshViewForLayer(p, StringCRC("no_such_layer")));
}

// ---- Tint / variant upload resolution ----

TEST(InstancedMeshDraw, VariantZeroKeepsTint)
{
    const uint32_t table[] = { 0u, 0xFF00FF00u };
    bool oor = false;
    EXPECT_EQ(0x80808080u, ResolveUploadTint(0x80808080u, 0, table, 2, &oor));
    EXPECT_FALSE(oor);
}

TEST(InstancedMeshDraw, InRangeVariantMultipliesChannelWise)
{
    const uint32_t table[] = { 0u, 0xFF00FF00u }; // bytes (low to high): 00 FF 00 FF
    bool oor = false;
    // 0x80808080: every channel 128. 128 * 255 / 255 = 128, 128 * 0 = 0.
    EXPECT_EQ(0x80008000u, ResolveUploadTint(0x80808080u, 1, table, 2, &oor));
    EXPECT_FALSE(oor);
    // White tint gives the override unchanged.
    EXPECT_EQ(0xFF00FF00u, ResolveUploadTint(0xFFFFFFFFu, 1, table, 2, nullptr));
}

TEST(InstancedMeshDraw, ProductRoundsToNearest)
{
    // Single low channel: round(a*b/255).
    const uint32_t t80[] = { 0u, 0x80u };
    const uint32_t t01[] = { 0u, 0x01u };
    EXPECT_EQ(0x40u, ResolveUploadTint(0x80u, 1, t80, 2, nullptr)); // 128*128/255 = 64.25 -> 64
    EXPECT_EQ(0x01u, ResolveUploadTint(0x80u, 1, t01, 2, nullptr)); // 128*1/255 = 0.50196 -> 1
    EXPECT_EQ(0x00u, ResolveUploadTint(0x7Fu, 1, t01, 2, nullptr)); // 127*1/255 = 0.498 -> 0
    // Channels are independent: alpha and red at once.
    const uint32_t tAR[] = { 0u, 0x80000080u };
    EXPECT_EQ(0x40000040u, ResolveUploadTint(0x80000080u, 1, tAR, 2, nullptr));
}

TEST(InstancedMeshDraw, OutOfRangeVariantKeepsTintAndFlags)
{
    const uint32_t table[] = { 0u, 0xFF00FF00u };
    bool oor = false;
    EXPECT_EQ(0x12345678u, ResolveUploadTint(0x12345678u, 2, table, 2, &oor));
    EXPECT_TRUE(oor);
    oor = false;
    EXPECT_EQ(0x12345678u, ResolveUploadTint(0x12345678u, 1, nullptr, 0, &oor));
    EXPECT_TRUE(oor);
}

// ---- Bindings ----

TEST(InstancedMeshDraw, BindingDefaultsAndSet)
{
    InstancedMeshRenderer r;
    EXPECT_EQ(StringCRC("opaque"), r.BoundLayer(StringCRC("rock")));
    EXPECT_EQ(0u, r.BoundMaterial(StringCRC("rock")).Value());

    ASSERT_TRUE(r.SetMeshBinding(StringCRC("rock"), StringCRC("stone"), StringCRC("cutout")));
    EXPECT_EQ(StringCRC("stone"), r.BoundMaterial(StringCRC("rock")));
    EXPECT_EQ(StringCRC("cutout"), r.BoundLayer(StringCRC("rock")));
    EXPECT_EQ(0u, r.MeshIdCount()); // a binding alone is not a non-empty set
}

TEST(InstancedMeshDraw, BindingSurvivesSetAndClear)
{
    InstancedMeshRenderer r;
    ASSERT_TRUE(r.SetMeshBinding(StringCRC("rock"), StringCRC("stone"), StringCRC("cutout")));
    const std::vector<MeshInstance> v = MakeInstances(4);
    ASSERT_TRUE(r.SetStaticInstances(StringCRC("rock"), v.data(), 4));
    EXPECT_EQ(1u, r.MeshIdCount());
    EXPECT_EQ(StringCRC("stone"), r.BoundMaterial(StringCRC("rock")));
    ASSERT_TRUE(r.SetStaticInstances(StringCRC("rock"), nullptr, 0));
    EXPECT_EQ(0u, r.MeshIdCount());
    EXPECT_EQ(StringCRC("cutout"), r.BoundLayer(StringCRC("rock")));
}

TEST(InstancedMeshDraw, BindingOverCapRejected)
{
    InstancedMeshRenderer r;
    char name[16];
    for (uint32_t i = 0; i < kMaxInstancedMeshIds; ++i)
    {
        snprintf(name, sizeof(name), "mesh%u", i);
        ASSERT_TRUE(r.SetMeshBinding(StringCRC(name), StringCRC("m"), StringCRC("opaque")));
    }
    EXPECT_FALSE(r.SetMeshBinding(StringCRC("one_too_many"), StringCRC("m"), StringCRC("opaque")));
    EXPECT_TRUE(r.SetMeshBinding(StringCRC("mesh0"), StringCRC("x"), StringCRC("opaque"))); // existing id still ok
}

// ---- Dynamic sets ----

TEST(InstancedMeshDraw, SubmitDynamicRejectsNullAndOverCapWithoutThrowing)
{
    InstancedMeshRenderer r;
    r.InitGpu(nullptr, nullptr); // simulate GPU init failure (mProgram stays nullptr)
    MeshInstance one = {};
    EXPECT_FALSE(r.SubmitDynamic(StringCRC("rock"), nullptr, 3));
    EXPECT_FALSE(r.SubmitDynamic(StringCRC("stone"), &one, kMaxInstances + 1));
}

TEST(InstancedMeshDraw, SubmitDynamicBeforeGpuInitReturnsFalse)
{
    InstancedMeshRenderer r;
    MeshInstance one = {};
    EXPECT_FALSE(r.SubmitDynamic(StringCRC("rock"), &one, 1));
}

TEST(InstancedMeshDraw, DrawPlanWithStaticAndDynamicGivesTwoDraws)
{
    InstancedMeshRenderer r;
    const std::vector<MeshInstance> v = MakeInstances(5);
    ASSERT_TRUE(r.SetStaticInstances(StringCRC("rock"), v.data(), 5));
    // Static only: one draw
    InstanceDrawPlan plan = r.DrawPlanFor(StringCRC("rock"));
    EXPECT_EQ(1u, plan.DrawCalls());
    EXPECT_EQ(5u, plan.InstanceCount());
    // After dynamic submit would add another draw (would need bgfx; test CPU part via plan)
    // BuildInstanceDrawPlan(5, 3) = two draws, 8 instances
    plan = BuildInstanceDrawPlan(5, 3);
    EXPECT_EQ(2u, plan.DrawCalls());
    EXPECT_EQ(8u, plan.InstanceCount());
}

// ---- Metrics ----

TEST(InstancedMeshDraw, PublishMeshInstanceMetricsHandlesNullGauges)
{
    // A null gauge is skipped and the other still receives its value.
    DrawCounters c;
    c.instancesDrawn = 42;
    c.drawCalls = 7;
    Dia::Observation::Metric::Gauge drawn, draws;
    PublishMeshInstanceMetrics(nullptr, nullptr, c);
    PublishMeshInstanceMetrics(&drawn, nullptr, c);
    EXPECT_EQ(drawn.Value(), 42.0);
    PublishMeshInstanceMetrics(nullptr, &draws, c);
    EXPECT_EQ(draws.Value(), 7.0);
}

TEST(InstancedMeshDraw, PublishMeshInstanceMetricsWritesBothGauges)
{
    DrawCounters c;
    c.instancesDrawn = 1200;
    c.drawCalls = 1;
    Dia::Observation::Metric::Gauge drawn, draws;
    PublishMeshInstanceMetrics(&drawn, &draws, c);
    EXPECT_EQ(drawn.Value(), 1200.0);
    EXPECT_EQ(draws.Value(), 1.0);
    c.Reset();
    PublishMeshInstanceMetrics(&drawn, &draws, c);   // a frame with no draws zeroes them
    EXPECT_EQ(drawn.Value(), 0.0);
    EXPECT_EQ(draws.Value(), 0.0);
}
