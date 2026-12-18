// TestCellFieldBakeTiles.cpp - Tile geometry, TileSink and StitchSink (Parallel/Tiled/Incremental feature, AC 2 and 3)

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/CellFieldTiles.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>

#include <algorithm>
#include <cstring>
#include <vector>

using namespace Dia::CellFieldBake;
using Dia::CellFieldBake::Testing::HexTestGrid;

namespace
{
    constexpr uint32_t kW = 8;
    constexpr uint32_t kH = 6;

    struct TileFixture
    {
        HexTestGrid grid{ kW, kH };
        HexFlatTopOddQOwner owner{ kW, kH };
        std::vector<uint8_t> prim, sec;
        std::vector<float> layerA, layerB;
        const float* layers[2];
        float outside[2] = { 7.0f, -3.0f };
        BakeInputs inputs;
        BakeParams params;
        TexelGrid tg;

        TileFixture()
        {
            const size_t n = static_cast<size_t>(kW) * kH;
            prim.resize(n); sec.resize(n); layerA.resize(n); layerB.resize(n);
            for (size_t i = 0; i < n; ++i)
            {
                prim[i] = (i % kW < 4) ? 0 : (i % 3 == 0 ? 2 : 1);
                sec[i] = static_cast<uint8_t>(i % 5);
                layerA[i] = 0.25f * static_cast<float>(i % 7);
                layerB[i] = 1.5f;
            }
            layers[0] = layerA.data();
            layers[1] = layerB.data();
            inputs.grid = &grid.desc;
            inputs.primaryClass = prim.data();
            inputs.secondaryClass = sec.data();
            inputs.scalarLayers = layers;
            inputs.outsideScalars = outside;
            inputs.scalarCount = 2;
            params.texelsPerUnit = 16.0f;
            ComputeTexelGrid(owner, params, tg);
        }

        // Bakes every tile at `tileSize` and delivers them in the order given by `order` (0 = row-major, 1 = reverse, 2 = shuffled).
        bool StitchAt(uint32_t tileSize, int order, StitchSink& sink)
        {
            TileGridInfo info;
            if (!ComputeTileGrid(tg, tileSize, info)) return false;
            if (!sink.Init(tg, info, inputs.scalarCount)) return false;
            std::vector<uint32_t> idx(info.Count());
            for (uint32_t i = 0; i < idx.size(); ++i) idx[i] = i;
            if (order == 1) std::reverse(idx.begin(), idx.end());
            if (order == 2)
            {
                uint32_t s = 12345u;
                for (size_t i = idx.size(); i > 1; --i)
                {
                    s = s * 1664525u + 1013904223u;
                    std::swap(idx[i - 1], idx[(s >> 8) % i]);
                }
            }
            for (uint32_t i : idx)
            {
                const TileKey k = TileKeyFromIndex(info, i);
                BakedFields f;
                if (!BakeRegion(inputs, owner, params, TileRect(info, tg, k), f)) return false;
                sink.Deliver(k, static_cast<BakedFields&&>(f));
            }
            return true;
        }
    };
}

TEST(CellFieldBakeTiles, ComputeTileGridCounts)
{
    TileGridInfo info;
    ASSERT_TRUE(ComputeTileGrid({ 1000, 513 }, 256, info));
    EXPECT_EQ(info.tilesX, 4u);
    EXPECT_EQ(info.tilesY, 3u);
    EXPECT_EQ(info.Count(), 12u);
    ASSERT_TRUE(ComputeTileGrid({ 512, 256 }, 256, info));
    EXPECT_EQ(info.tilesX, 2u);
    EXPECT_EQ(info.tilesY, 1u);
}

TEST(CellFieldBakeTiles, ComputeTileGridEdgeCases)
{
    TileGridInfo info;
    EXPECT_FALSE(ComputeTileGrid({ 100, 100 }, 0, info));
    EXPECT_FALSE(ComputeTileGrid({ 0, 100 }, 64, info));
    EXPECT_FALSE(ComputeTileGrid({ 100, 0 }, 64, info));
    ASSERT_TRUE(ComputeTileGrid({ 100, 50 }, 1000, info));
    EXPECT_EQ(info.Count(), 1u);
    const TexelRect r = TileRect(info, { 100, 50 }, { 0, 0 });
    EXPECT_EQ(r.w, 100u);
    EXPECT_EQ(r.h, 50u);
}

TEST(CellFieldBakeTiles, IndexKeyRoundTripRowMajor)
{
    TileGridInfo info;
    ASSERT_TRUE(ComputeTileGrid({ 1000, 513 }, 256, info));
    for (uint32_t i = 0; i < info.Count(); ++i)
    {
        const TileKey k = TileKeyFromIndex(info, i);
        EXPECT_EQ(TileIndex(info, k), i);
        EXPECT_EQ(i, k.ty * info.tilesX + k.tx);
    }
}

TEST(CellFieldBakeTiles, RaggedEdgeTilesAreClipped)
{
    const TexelGrid g{ 1000, 513 };
    TileGridInfo info;
    ASSERT_TRUE(ComputeTileGrid(g, 256, info));
    const TexelRect last = TileRect(info, g, { 3, 2 });
    EXPECT_EQ(last.x, 768u);
    EXPECT_EQ(last.y, 512u);
    EXPECT_EQ(last.w, 232u);
    EXPECT_EQ(last.h, 1u);
    const TexelRect inner = TileRect(info, g, { 1, 1 });
    EXPECT_EQ(inner.w, 256u);
    EXPECT_EQ(inner.h, 256u);
    const TexelRect outside = TileRect(info, g, { 4, 0 });
    EXPECT_EQ(outside.w, 0u);
}

TEST(CellFieldBakeTiles, TilesCoverGridExactlyOnce)
{
    for (uint32_t size : { 64u, 97u, 256u, 1000u })
    {
        const TexelGrid g{ 1000, 513 };
        TileGridInfo info;
        ASSERT_TRUE(ComputeTileGrid(g, size, info));
        std::vector<uint8_t> cover(static_cast<size_t>(g.width) * g.height, 0);
        for (uint32_t i = 0; i < info.Count(); ++i)
        {
            const TexelRect r = TileRect(info, g, TileKeyFromIndex(info, i));
            ASSERT_GT(r.w, 0u);
            ASSERT_GT(r.h, 0u);
            ASSERT_LE(r.x + r.w, g.width);
            ASSERT_LE(r.y + r.h, g.height);
            for (uint32_t y = r.y; y < r.y + r.h; ++y)
                for (uint32_t x = r.x; x < r.x + r.w; ++x)
                    ++cover[static_cast<size_t>(y) * g.width + x];
        }
        for (uint8_t c : cover) ASSERT_EQ(c, 1) << "tile size " << size;
    }
}

TEST(CellFieldBakeTiles, StitchMatchesSingleBakeAtSeveralTileSizes)
{
    TileFixture fx;
    BakedFields whole;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, whole));
    for (uint32_t size : { 64u, 97u, 256u, 1000u })
    {
        StitchSink sink;
        ASSERT_TRUE(fx.StitchAt(size, 0, sink)) << "tile size " << size;
        EXPECT_TRUE(sink.Complete());
        EXPECT_EQ(sink.Result().ByteSize(), whole.ByteSize());
        EXPECT_EQ(sink.Result().Hash(), whole.Hash()) << "tile size " << size;
    }
}

TEST(CellFieldBakeTiles, StitchBytesIdenticalToSingleBake)
{
    TileFixture fx;
    BakedFields whole;
    ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, whole));
    StitchSink sink;
    ASSERT_TRUE(fx.StitchAt(97, 0, sink));
    const BakedFields& s = sink.Result();
    const size_t n = static_cast<size_t>(fx.tg.width) * fx.tg.height;
    EXPECT_EQ(std::memcmp(s.scalars, whole.scalars, n * 2 * 2), 0);
    EXPECT_EQ(std::memcmp(s.primaryFraction, whole.primaryFraction, n * kMaxPrimary), 0);
    EXPECT_EQ(std::memcmp(s.primary, whole.primary, n), 0);
    EXPECT_EQ(std::memcmp(s.secondary, whole.secondary, n), 0);
    EXPECT_EQ(std::memcmp(s.margin, whole.margin, n), 0);
    EXPECT_EQ(std::memcmp(s.owner, whole.owner, n * 2), 0);
}

TEST(CellFieldBakeTiles, DeliveryOrderDoesNotMatter)
{
    TileFixture fx;
    StitchSink fwd, rev, shuf;
    ASSERT_TRUE(fx.StitchAt(97, 0, fwd));
    ASSERT_TRUE(fx.StitchAt(97, 1, rev));
    ASSERT_TRUE(fx.StitchAt(97, 2, shuf));
    EXPECT_EQ(fwd.Result().Hash(), rev.Result().Hash());
    EXPECT_EQ(fwd.Result().Hash(), shuf.Result().Hash());
}

TEST(CellFieldBakeTiles, StitchSinkCountsAndRejectsBadTiles)
{
    TileFixture fx;
    TileGridInfo info;
    ASSERT_TRUE(ComputeTileGrid(fx.tg, 97, info));
    StitchSink sink;
    ASSERT_TRUE(sink.Init(fx.tg, info, 2));
    EXPECT_FALSE(sink.Complete());
    EXPECT_EQ(sink.DeliveredCount(), 0u);
    BakedFields f;
    ASSERT_TRUE(BakeRegion(fx.inputs, fx.owner, fx.params, TileRect(info, fx.tg, { 0, 0 }), f));
    sink.Deliver({ 1, 0 }, static_cast<BakedFields&&>(f));   // wrong key for this rect
    EXPECT_EQ(sink.DeliveredCount(), 0u);
}

TEST(CellFieldBakeTiles, TileSinkCollectsInDeliveryOrder)
{
    TileFixture fx;
    TileGridInfo info;
    ASSERT_TRUE(ComputeTileGrid(fx.tg, 97, info));
    TileSink sink;
    for (uint32_t i = info.Count(); i-- > 0;)
    {
        const TileKey k = TileKeyFromIndex(info, i);
        BakedFields f;
        ASSERT_TRUE(BakeRegion(fx.inputs, fx.owner, fx.params, TileRect(info, fx.tg, k), f));
        sink.Deliver(k, static_cast<BakedFields&&>(f));
    }
    ASSERT_EQ(sink.Count(), info.Count());
    EXPECT_EQ(TileIndex(info, sink.At(0).key), info.Count() - 1);
    EXPECT_EQ(sink.At(0).fields.rect.w, TileRect(info, fx.tg, sink.At(0).key).w);
}
