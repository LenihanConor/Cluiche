// TestCellFieldBakeWorldGolden.cpp - whole-world parallel/tiled/incremental goldens on synthetic hex grids
// (Parallel/Tiled/Incremental AC 1, 9, 12, 14). Worlds and pinned hashes live in Testing/SyntheticWorld.h
// (one table shared with TestCellFieldBakeGolden.cpp; regenerate there with CFB_PRINT_GOLDENS=1).
// Timing lines start with CFB_TIMING; they are informational, never gates.
// Run: dia run googletest --layer dia --all --filter="*CellFieldBakeWorldGolden*"

#include <gtest/gtest.h>
#include <DiaCellFieldBake/BakeWorld.h>
#include <DiaCellFieldBake/BakedWorld.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/CellFieldTiles.h>
#include <DiaCellFieldBake/ResolutionPolicy.h>
#include <DiaCellFieldBake/Testing/SyntheticWorld.h>
#include <DiaCellFieldBake/Testing/ThreadedTestExecutor.h>
#include <DiaParallelExecutor/SerialExecutor.h>

#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

using namespace Dia::CellFieldBake;
using namespace Dia::CellFieldBake::Testing;
using Dia::ParallelExecutor::SerialExecutor;

namespace
{
    const Golden* FindGolden(const SizeDef& size, uint32_t seed)
    {
        for (const Golden& e : kGoldens) if (e.size == &size && e.seed == seed) return &e;
        return nullptr;
    }

    struct Case { const SizeDef* size; uint32_t seed; };
    const Case kAll[] = {
        { &kSmall, 1 }, { &kSmall, 2 }, { &kSmall, 3 }, { &kStandard, 1 }, { &kStandard, 2 }, { &kStandard, 3 },
        { &kLarge, 1 }, { &kLarge, 2 }, { &kLarge, 3 } };

    uint64_t HashWorld(World& w, uint32_t tileSize, Dia::ParallelExecutor::IParallelExecutor& ex, double* ms = nullptr)
    {
        BakedFields f;
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = BakeWorld(w.inputs, w.owner, w.params, tileSize, ex, {}, f);
        if (ms) *ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return ok ? f.Hash() : 0;
    }

    void ExpectPolicyIsDefault(const World& w)
    {
        float ex = 0, ey = 0;
        w.owner.Bounds(ex, ey);
        EXPECT_EQ(ChooseTexelsPerUnit(ex, ey, w.inputs.scalarCount, 0, ResolutionPolicy{}), kT);
    }

    // AC 9 on Large seed 1: change K cells, rebake touches far fewer than all tiles, Commit == fresh bake.
    void RunIncremental(uint32_t k, uint32_t clusterSpan)
    {
        World w(kLarge, 1);
        ThreadedTestExecutor ex(4);
        BakedWorld bw;
        ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kDefaultTileSize, ex, {}));
        ASSERT_EQ(bw.Fields().Hash(), FindGolden(kLarge, 1)->hash);

        const std::vector<uint16_t> ids = w.ChangeCells(k, 7, clusterSpan);
        ASSERT_EQ(ids.size(), k);
        ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), static_cast<uint32_t>(ids.size()), ex));
        const uint32_t total = bw.TileGrid().Count();
        EXPECT_GT(bw.LastRebakeTileCount(), 0u);
        EXPECT_LT(bw.LastRebakeTileCount() * 4u, total) << bw.LastRebakeTileCount() << " of " << total << " tiles";
        std::printf("CFB_TIMING rebake K=%u rebuilt %u of %u tiles\n", k, bw.LastRebakeTileCount(), total);

        bw.Commit();
        SerialExecutor serial;
        const uint64_t fresh = HashWorld(w, kDefaultTileSize, serial);
        EXPECT_NE(fresh, 0u);
        EXPECT_EQ(bw.Fields().Hash(), fresh);
        EXPECT_NE(fresh, FindGolden(kLarge, 1)->hash) << "change did not alter the output";
    }
}

// AC 12 + 1: whole-world hash equals the pinned golden, serial and 4 workers, all nine worlds.
TEST(SLOW_CellFieldBakeWorldGolden, AllWorldsMatchGoldenSerialAndFourWorkers)
{
    for (const Case& c : kAll)
    {
        const Golden* g = FindGolden(*c.size, c.seed);
        ASSERT_NE(g, nullptr);
        World w(*c.size, c.seed);
        ExpectPolicyIsDefault(w);
        SerialExecutor serial;
        ThreadedTestExecutor four(4);
        const uint64_t hs = HashWorld(w, kDefaultTileSize, serial);
        const uint64_t h4 = HashWorld(w, kDefaultTileSize, four);
        if (PrintMode()) { std::printf("CFB_WORLD %s %u 0x%016llX\n", c.size->name, c.seed, static_cast<unsigned long long>(hs)); continue; }
        EXPECT_EQ(hs, g->hash) << c.size->name << " seed " << c.seed << " serial";
        EXPECT_EQ(h4, g->hash) << c.size->name << " seed " << c.seed << " 4 workers";
    }
}

// AC 1: 1, 2, 4, 8 workers on Large seed 1.
TEST(SLOW_CellFieldBakeWorldGolden, LargeWorkerSweepMatchesGolden)
{
    World w(kLarge, 1);
    const uint64_t golden = FindGolden(kLarge, 1)->hash;
    for (uint32_t workers : { 1u, 2u, 4u, 8u })
    {
        ThreadedTestExecutor ex(workers);
        EXPECT_EQ(HashWorld(w, kDefaultTileSize, ex), golden) << workers << " workers";
    }
}

// BakedWorld::Bake equals the golden on all nine worlds.
TEST(SLOW_CellFieldBakeWorldGolden, BakedWorldBakeMatchesGolden)
{
    for (const Case& c : kAll)
    {
        World w(*c.size, c.seed);
        ThreadedTestExecutor ex(4);
        BakedWorld bw;
        ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kDefaultTileSize, ex, {}));
        EXPECT_EQ(bw.Fields().Hash(), FindGolden(*c.size, c.seed)->hash) << c.size->name << " seed " << c.seed;
    }
}

// AC 9: one cell, and 50 clustered cells.
TEST(SLOW_CellFieldBakeWorldGolden, LargeRebakeOneCellTouchesFewTiles) { RunIncremental(1, 0); }
TEST(SLOW_CellFieldBakeWorldGolden, LargeRebakeFiftyClusteredCellsTouchFewTiles) { RunIncremental(50, 12); }

// Cheap: the policy resolution is the golden resolution for every size.
TEST(CellFieldBakeWorldGolden, PolicyResolutionIsDefaultForAllSizes)
{
    for (const SizeDef* s : { &kSmall, &kStandard, &kLarge })
    {
        World w(*s, 1);
        ExpectPolicyIsDefault(w);
    }
}

// Cheap: the change helper is deterministic, distinct and actually changes the inputs.
TEST(CellFieldBakeWorldGolden, ChangeCellsIsDeterministicAndDistinct)
{
    World a(kSmall, 1), b(kSmall, 1);
    const auto ia = a.ChangeCells(20, 3, 6);
    const auto ib = b.ChangeCells(20, 3, 6);
    ASSERT_EQ(ia.size(), 20u);
    EXPECT_EQ(ia, ib);
    std::vector<uint16_t> sorted = ia;
    std::sort(sorted.begin(), sorted.end());
    EXPECT_EQ(std::adjacent_find(sorted.begin(), sorted.end()), sorted.end());
    World fresh(kSmall, 1);
    EXPECT_NE(a.layer[0], fresh.layer[0]);
    EXPECT_NE(a.prim, fresh.prim);
}

// AC 14 + ODQ 1: timing only. Lines start with CFB_TIMING; no pass/fail depends on the numbers.
TEST(SLOW_CellFieldBakeWorldGolden, TimingWholeWorldBake)
{
    for (const SizeDef* s : { &kSmall, &kStandard, &kLarge })
    {
        World w(*s, 1);
        SerialExecutor serial;
        ThreadedTestExecutor four(4);
        double msSerial = 0, ms4 = 0;
        const uint64_t hs = HashWorld(w, kDefaultTileSize, serial, &msSerial);
        const uint64_t h4 = HashWorld(w, kDefaultTileSize, four, &ms4);
        EXPECT_EQ(hs, h4);
        std::printf("CFB_TIMING whole-world %s tile=%u serial=%.0f ms threaded4=%.0f ms\n", s->name, kDefaultTileSize, msSerial, ms4);
        RecordProperty((std::string("ms_serial_") + s->name).c_str(), static_cast<int>(msSerial));
        RecordProperty((std::string("ms_threaded4_") + s->name).c_str(), static_cast<int>(ms4));
    }
}

TEST(SLOW_CellFieldBakeWorldGolden, TimingTileSizesOnLarge)
{
    World w(kLarge, 1);
    const uint64_t golden = FindGolden(kLarge, 1)->hash;
    for (uint32_t tile : { 64u, 128u, 256u, 512u })
    {
        SerialExecutor serial;
        ThreadedTestExecutor four(4);
        double msSerial = 0, ms4 = 0;
        const uint64_t hs = HashWorld(w, tile, serial, &msSerial);
        const uint64_t h4 = HashWorld(w, tile, four, &ms4);
        EXPECT_EQ(hs, golden) << "tile " << tile;
        EXPECT_EQ(h4, golden) << "tile " << tile;
        std::printf("CFB_TIMING tile-size Large tile=%u serial=%.0f ms threaded4=%.0f ms\n", tile, msSerial, ms4);
    }
}
