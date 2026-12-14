// TestCellFieldBakeWorld.cpp - BakeWorld parallel whole-world bake (Parallel/Tiled/Incremental feature, AC 1 and 4)

#include <gtest/gtest.h>
#include <DiaCellFieldBake/BakeWorld.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/CellFieldTiles.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>
#include <DiaCellFieldBake/Testing/ThreadedTestExecutor.h>
#include <DiaParallelExecutor/SerialExecutor.h>

#include <cstring>
#include <memory>
#include <vector>

using namespace Dia::CellFieldBake;
using Dia::CellFieldBake::Testing::HexTestGrid;
using Dia::CellFieldBake::Testing::ThreadedTestExecutor;

namespace
{
    struct WorldFixture
    {
        uint32_t w, h;
        HexTestGrid grid;
        HexFlatTopOddQOwner owner;
        std::vector<uint8_t> prim, sec;
        std::vector<float> layerA, layerB, layerC;
        const float* layers[3];
        float outside[3] = { 7.0f, -3.0f, 0.5f };
        BakeInputs inputs;
        BakeParams params;

        WorldFixture(uint32_t width, uint32_t height, float tpu, uint32_t scalarCount)
            : w(width), h(height), grid(width, height), owner(width, height)
        {
            const size_t n = static_cast<size_t>(w) * h;
            prim.resize(n); sec.resize(n); layerA.resize(n); layerB.resize(n); layerC.resize(n);
            for (size_t i = 0; i < n; ++i)
            {
                prim[i] = (i % w < w / 2) ? 0 : (i % 3 == 0 ? 2 : 1);
                sec[i] = static_cast<uint8_t>(i % 5);
                layerA[i] = 0.25f * static_cast<float>(i % 7);
                layerB[i] = 1.5f + static_cast<float>(i % 3);
                layerC[i] = static_cast<float>((i * 31) % 11);
            }
            layers[0] = layerA.data(); layers[1] = layerB.data(); layers[2] = layerC.data();
            inputs.grid = &grid.desc;
            inputs.primaryClass = prim.data();
            inputs.secondaryClass = sec.data();
            inputs.scalarLayers = layers;
            inputs.outsideScalars = outside;
            inputs.scalarCount = scalarCount;
            params.texelsPerUnit = tpu;
        }
    };

    void ExpectBytesEqual(const BakedFields& a, const BakedFields& b)
    {
        ASSERT_EQ(a.ByteSize(), b.ByteSize());
        const size_t n = static_cast<size_t>(a.rect.w) * a.rect.h;
        EXPECT_EQ(std::memcmp(a.scalars, b.scalars, n * a.scalarCount * 2), 0);
        EXPECT_EQ(std::memcmp(a.primaryFraction, b.primaryFraction, n * kMaxPrimary), 0);
        EXPECT_EQ(std::memcmp(a.primary, b.primary, n), 0);
        EXPECT_EQ(std::memcmp(a.secondary, b.secondary, n), 0);
        EXPECT_EQ(std::memcmp(a.margin, b.margin, n), 0);
        EXPECT_EQ(std::memcmp(a.owner, b.owner, n * 2), 0);
    }

    void CheckAgainstSingleBake(WorldFixture& fx, uint32_t tileSize)
    {
        BakedFields whole;
        ASSERT_TRUE(Bake(fx.inputs, fx.owner, fx.params, whole));

        Dia::ParallelExecutor::SerialExecutor serial;
        BakedFields s;
        ASSERT_TRUE(BakeWorld(fx.inputs, fx.owner, fx.params, tileSize, serial, ProgressFn(), s));
        EXPECT_EQ(s.Hash(), whole.Hash()) << "serial, tile " << tileSize;
        ExpectBytesEqual(s, whole);

        for (uint32_t workers : { 1u, 2u, 4u, 8u })
        {
            ThreadedTestExecutor ex(workers);
            BakedFields r;
            ASSERT_TRUE(BakeWorld(fx.inputs, fx.owner, fx.params, tileSize, ex, ProgressFn(), r));
            EXPECT_EQ(r.Hash(), whole.Hash()) << workers << " workers, tile " << tileSize;
            ExpectBytesEqual(r, whole);
        }
    }
}

TEST(CellFieldBakeWorld, IdenticalToSingleBakeAcrossExecutorsAndTileSizes)
{
    WorldFixture fx(8, 6, 16.0f, 2);
    for (uint32_t size : { 64u, 97u })
        CheckAgainstSingleBake(fx, size);
}

TEST(CellFieldBakeWorld, IdenticalOnLargerGridWithThreeScalars)
{
    WorldFixture fx(14, 10, 12.0f, 3);
    for (uint32_t size : { 64u, 97u })
        CheckAgainstSingleBake(fx, size);
}

TEST(CellFieldBakeWorld, ProgressIsMonotonicAndExact)
{
    WorldFixture fx(14, 10, 12.0f, 2);
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(fx.owner, fx.params, tg));
    TileGridInfo info;
    ASSERT_TRUE(ComputeTileGrid(tg, 64, info));
    ASSERT_GT(info.Count(), 4u);

    for (uint32_t workers : { 1u, 4u, 8u })
    {
        ThreadedTestExecutor ex(workers);
        std::vector<uint32_t> seen;
        uint32_t totalSeen = 0;
        BakedFields out;
        ASSERT_TRUE(BakeWorld(fx.inputs, fx.owner, fx.params, 64, ex,
            [&](uint32_t done, uint32_t total) { seen.push_back(done); totalSeen = total; }, out));
        ASSERT_EQ(seen.size(), info.Count()) << workers << " workers";
        EXPECT_EQ(totalSeen, info.Count());
        for (size_t i = 1; i < seen.size(); ++i)
            EXPECT_GE(seen[i], seen[i - 1]);
        EXPECT_EQ(seen.back(), info.Count());
    }
}

TEST(CellFieldBakeWorld, EmptyProgressCallbackAccepted)
{
    WorldFixture fx(8, 6, 16.0f, 2);
    Dia::ParallelExecutor::SerialExecutor serial;
    BakedFields out;
    EXPECT_TRUE(BakeWorld(fx.inputs, fx.owner, fx.params, 64, serial, ProgressFn(), out));
}

TEST(CellFieldBakeWorld, FailurePathsReturnFalse)
{
    WorldFixture fx(8, 6, 16.0f, 2);
    Dia::ParallelExecutor::SerialExecutor serial;
    BakedFields out;
    EXPECT_FALSE(BakeWorld(fx.inputs, fx.owner, fx.params, 0, serial, ProgressFn(), out));

    BakeParams bad = fx.params;
    bad.texelsPerUnit = 0.0f;
    EXPECT_FALSE(BakeWorld(fx.inputs, fx.owner, bad, 64, serial, ProgressFn(), out));

    BakeInputs noGrid = fx.inputs;
    noGrid.primaryClass = nullptr;
    ThreadedTestExecutor ex(4);
    int calls = 0;
    EXPECT_FALSE(BakeWorld(noGrid, fx.owner, fx.params, 64, ex, [&](uint32_t, uint32_t) { ++calls; }, out));
}
