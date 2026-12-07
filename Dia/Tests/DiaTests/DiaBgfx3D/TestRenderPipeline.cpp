// TestRenderPipeline.cpp - default layer map, view order and lookup (no GPU needed)

#include <gtest/gtest.h>
#include <DiaBgfx3D/RenderPipeline.h>
#include <DiaBgfx3D/SceneTargetPresent.h>

#include <algorithm>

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
