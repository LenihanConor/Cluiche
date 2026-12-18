// TestCellFieldBakeIncremental.cpp - BakedWorld incremental rebake (Parallel/Tiled/Incremental feature, AC 5, 8, 9)

#include <gtest/gtest.h>
#include <DiaCellFieldBake/AffectedRect.h>
#include <DiaCellFieldBake/BakedWorld.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/CellFieldTiles.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>
#include <DiaCellFieldBake/Testing/ThreadedTestExecutor.h>
#include <DiaParallelExecutor/SerialExecutor.h>

#include <cstring>
#include <random>
#include <set>
#include <vector>

using namespace Dia::CellFieldBake;
using Dia::CellFieldBake::Testing::HexTestGrid;
using Dia::CellFieldBake::Testing::ThreadedTestExecutor;

namespace
{
    // Mutable per-cell data; Inputs() rebuilds the borrowed-pointer view each call.
    struct World
    {
        uint32_t w, h;
        std::vector<uint8_t> prim, sec;
        std::vector<float> layerA, layerB;
        float outside[2] = { 7.0f, -3.0f };
        const float* layers[2] = {};

        World(uint32_t width, uint32_t height) : w(width), h(height)
        {
            const size_t n = static_cast<size_t>(w) * h;
            prim.resize(n); sec.resize(n); layerA.resize(n); layerB.resize(n);
            for (size_t i = 0; i < n; ++i)
            {
                prim[i] = (i % w < w / 2) ? 0 : (i % 3 == 0 ? 2 : 1);
                sec[i] = static_cast<uint8_t>(i % 5);
                layerA[i] = 0.25f * static_cast<float>(i % 7);
                layerB[i] = 1.5f + static_cast<float>(i % 3);
            }
        }

        BakeInputs Inputs(const HexTestGrid& grid)
        {
            layers[0] = layerA.data(); layers[1] = layerB.data();
            BakeInputs in;
            in.grid = &grid.desc;
            in.primaryClass = prim.data();
            in.secondaryClass = sec.data();
            in.scalarLayers = layers;
            in.outsideScalars = outside;
            in.scalarCount = 2;
            return in;
        }

        // Changes both class and scalar inputs of one cell.
        void Mutate(uint32_t cell, uint32_t salt)
        {
            prim[cell] = static_cast<uint8_t>((prim[cell] + 1 + salt) % kMaxPrimary);
            sec[cell] = static_cast<uint8_t>((sec[cell] + 7 + salt) % kMaxSecondary);
            layerA[cell] += 3.0f + static_cast<float>(salt);
            layerB[cell] -= 2.0f;
        }
    };

    struct Rig
    {
        HexTestGrid grid;
        HexFlatTopOddQOwner owner;
        BakeParams params;
        Rig(uint32_t w, uint32_t h, float tpu) : grid(w, h), owner(w, h) { params.texelsPerUnit = tpu; }
    };

    // Compares texel (x, y) of two fields that each carry their own rect.
    void ExpectTexelEqual(const BakedFields& a, const BakedFields& b, uint32_t x, uint32_t y)
    {
        const size_t ia = static_cast<size_t>(y - a.rect.y) * a.rect.w + (x - a.rect.x);
        const size_t ib = static_cast<size_t>(y - b.rect.y) * b.rect.w + (x - b.rect.x);
        ASSERT_EQ(a.scalarCount, b.scalarCount);
        ASSERT_EQ(std::memcmp(a.scalars + ia * a.scalarCount, b.scalars + ib * b.scalarCount, a.scalarCount * 2), 0) << x << "," << y;
        ASSERT_EQ(std::memcmp(a.primaryFraction + ia * kMaxPrimary, b.primaryFraction + ib * kMaxPrimary, kMaxPrimary), 0) << x << "," << y;
        ASSERT_EQ(a.primary[ia], b.primary[ib]) << x << "," << y;
        ASSERT_EQ(a.secondary[ia], b.secondary[ib]) << x << "," << y;
        ASSERT_EQ(a.margin[ia], b.margin[ib]) << x << "," << y;
        ASSERT_EQ(a.owner[ia], b.owner[ib]) << x << "," << y;
    }

    void ExpectRectEqual(const BakedFields& a, const BakedFields& b, TexelRect r)
    {
        for (uint32_t y = r.y; y < r.y + r.h; ++y)
            for (uint32_t x = r.x; x < r.x + r.w; ++x)
            {
                ExpectTexelEqual(a, b, x, y);
                if (::testing::Test::HasFatalFailure())
                    return;
            }
    }

    bool Overlaps(TexelRect a, TexelRect b)
    {
        return a.w && a.h && b.w && b.h && a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
    }

    // Independent expected set of tile indices overlapping AffectedRect of `cells`.
    std::set<uint32_t> ExpectedTiles(const BakedWorld& bw, const Rig& rig, const uint16_t* cells, uint32_t count)
    {
        const TexelRect r = AffectedRect(rig.owner, rig.params, cells, count);
        std::set<uint32_t> out;
        for (uint32_t i = 0; i < bw.TileGrid().Count(); ++i)
            if (Overlaps(r, TileRect(bw.TileGrid(), bw.TexelGridSize(), TileKeyFromIndex(bw.TileGrid(), i))))
                out.insert(i);
        return out;
    }

    // AC 8 core: after a rebake, pending tiles equal the fresh new bake, non-pending tiles are unchanged old vs new.
    void CheckRebake(uint32_t k, Dia::ParallelExecutor::IParallelExecutor& ex)
    {
        Rig rig(24, 18, 8.0f);
        World oldW(24, 18);
        World newW = oldW;
        std::mt19937 rng(1234u + k);
        std::vector<uint16_t> cells;
        for (uint32_t i = 0; i < k; ++i)
        {
            const uint32_t c = rng() % (24 * 18);
            cells.push_back(static_cast<uint16_t>(c));
            newW.Mutate(c, i % 3);
        }

        BakedWorld bw;
        ASSERT_TRUE(bw.Bake(oldW.Inputs(rig.grid), rig.owner, rig.params, 64, ex, ProgressFn()));
        const uint64_t liveHash = bw.Fields().Hash();
        ASSERT_GT(bw.TileGrid().Count(), 4u);

        const BakeInputs newIn = newW.Inputs(rig.grid);
        ASSERT_TRUE(bw.RebakeBegin(newIn, cells.data(), k, ex));
        EXPECT_TRUE(bw.HasPending());
        EXPECT_EQ(bw.Fields().Hash(), liveHash) << "live world must be untouched";

        BakedFields freshNew;
        ASSERT_TRUE(Bake(newIn, rig.owner, rig.params, freshNew));

        const std::set<uint32_t> expected = ExpectedTiles(bw, rig, cells.data(), k);
        uint32_t pending = 0;
        for (uint32_t i = 0; i < bw.TileGrid().Count(); ++i)
        {
            const TexelRect tr = TileRect(bw.TileGrid(), bw.TexelGridSize(), TileKeyFromIndex(bw.TileGrid(), i));
            const BakedFields* tile = bw.PendingTile(i);
            if (tile)
            {
                ++pending;
                EXPECT_EQ(expected.count(i), 1u) << "tile " << i;
                ASSERT_EQ(tile->rect.x, tr.x); ASSERT_EQ(tile->rect.w, tr.w);
                ExpectRectEqual(*tile, freshNew, tr);
            }
            else
            {
                ExpectRectEqual(bw.Fields(), freshNew, tr);   // not pending => old == new there
            }
            ASSERT_FALSE(::testing::Test::HasFatalFailure()) << "tile " << i << " k " << k;
        }
        EXPECT_EQ(pending, bw.PendingTileCount());
        EXPECT_EQ(pending, static_cast<uint32_t>(expected.size()));
        EXPECT_EQ(bw.LastRebakeTileCount(), pending);
    }
}

TEST(CellFieldBakeIncremental, FieldsIdenticalToSingleBake)
{
    Rig rig(14, 10, 12.0f);
    World wd(14, 10);
    const BakeInputs in = wd.Inputs(rig.grid);
    BakedFields whole;
    ASSERT_TRUE(Bake(in, rig.owner, rig.params, whole));

    Dia::ParallelExecutor::SerialExecutor serial;
    BakedWorld a;
    ASSERT_TRUE(a.Bake(in, rig.owner, rig.params, 64, serial, ProgressFn()));
    EXPECT_EQ(a.Fields().Hash(), whole.Hash());
    ASSERT_EQ(a.Fields().ByteSize(), whole.ByteSize());
    EXPECT_EQ(std::memcmp(a.Fields().scalars, whole.scalars, static_cast<size_t>(whole.rect.w) * whole.rect.h * 2 * 2), 0);
    EXPECT_FALSE(a.HasPending());

    ThreadedTestExecutor threaded(4);
    BakedWorld b;
    ASSERT_TRUE(b.Bake(in, rig.owner, rig.params, 97, threaded, ProgressFn()));
    EXPECT_EQ(b.Fields().Hash(), whole.Hash());
}

TEST(CellFieldBakeIncremental, RebakedTilesMatchFullBakeSerial)
{
    Dia::ParallelExecutor::SerialExecutor serial;
    for (uint32_t k : { 1u, 5u, 50u })
        CheckRebake(k, serial);
}

TEST(CellFieldBakeIncremental, RebakedTilesMatchFullBakeThreaded)
{
    ThreadedTestExecutor ex(4);
    for (uint32_t k : { 1u, 5u, 50u })
        CheckRebake(k, ex);
}

TEST(CellFieldBakeIncremental, SingleCellRebakesOnlyOverlappingTiles)
{
    Rig rig(40, 30, 8.0f);
    World oldW(40, 30);
    Dia::ParallelExecutor::SerialExecutor serial;
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(oldW.Inputs(rig.grid), rig.owner, rig.params, 64, serial, ProgressFn()));
    const uint32_t total = bw.TileGrid().Count();
    ASSERT_GT(total, 20u);

    for (uint16_t cell : { uint16_t(0), uint16_t(15 * 40 + 20), uint16_t(40 * 30 - 1) })
    {
        World newW = oldW;
        newW.Mutate(cell, 0);
        ASSERT_TRUE(bw.RebakeBegin(newW.Inputs(rig.grid), &cell, 1, serial));
        const std::set<uint32_t> expected = ExpectedTiles(bw, rig, &cell, 1);
        EXPECT_EQ(bw.LastRebakeTileCount(), static_cast<uint32_t>(expected.size())) << "cell " << cell;
        EXPECT_GE(bw.LastRebakeTileCount(), 1u);
        EXPECT_LT(bw.LastRebakeTileCount(), total);
    }
}

TEST(CellFieldBakeIncremental, SecondRebakeMergesAndReplacesOverlap)
{
    Rig rig(40, 30, 8.0f);
    World w0(40, 30);
    Dia::ParallelExecutor::SerialExecutor serial;
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w0.Inputs(rig.grid), rig.owner, rig.params, 64, serial, ProgressFn()));
    const uint64_t liveHash = bw.Fields().Hash();

    const uint16_t first = 0, second = 40 * 30 - 1;
    World w1 = w0;
    w1.Mutate(first, 0);
    ASSERT_TRUE(bw.RebakeBegin(w1.Inputs(rig.grid), &first, 1, serial));
    const std::set<uint32_t> p1 = ExpectedTiles(bw, rig, &first, 1);
    EXPECT_EQ(bw.PendingTileCount(), p1.size());

    // Cumulative inputs: both changes.
    World w2 = w1;
    w2.Mutate(second, 0);
    ASSERT_TRUE(bw.RebakeBegin(w2.Inputs(rig.grid), &second, 1, serial));
    std::set<uint32_t> u = p1;
    const std::set<uint32_t> p2 = ExpectedTiles(bw, rig, &second, 1);
    u.insert(p2.begin(), p2.end());
    EXPECT_EQ(bw.PendingTileCount(), u.size());
    EXPECT_EQ(bw.LastRebakeTileCount(), p2.size());

    // Re-touch the first cell with a further change: its tiles must be replaced from the newest inputs.
    World w3 = w2;
    w3.Mutate(first, 1);
    ASSERT_TRUE(bw.RebakeBegin(w3.Inputs(rig.grid), &first, 1, serial));
    EXPECT_EQ(bw.PendingTileCount(), u.size());

    BakedFields fresh;
    ASSERT_TRUE(Bake(w3.Inputs(rig.grid), rig.owner, rig.params, fresh));
    for (uint32_t i : u)
    {
        const BakedFields* t = bw.PendingTile(i);
        ASSERT_NE(t, nullptr) << i;
        ExpectRectEqual(*t, fresh, t->rect);
        ASSERT_FALSE(::testing::Test::HasFatalFailure()) << "tile " << i;
    }
    EXPECT_EQ(bw.Fields().Hash(), liveHash);
}

TEST(CellFieldBakeIncremental, FailurePathsLeaveStateUntouched)
{
    Rig rig(24, 18, 8.0f);
    World wd(24, 18);
    Dia::ParallelExecutor::SerialExecutor serial;
    const uint16_t cell = 5;

    BakedWorld bw;
    EXPECT_FALSE(bw.RebakeBegin(wd.Inputs(rig.grid), &cell, 1, serial));   // never baked
    EXPECT_FALSE(bw.HasPending());

    ASSERT_TRUE(bw.Bake(wd.Inputs(rig.grid), rig.owner, rig.params, 64, serial, ProgressFn()));
    World w1 = wd;
    w1.Mutate(cell, 0);
    ASSERT_TRUE(bw.RebakeBegin(w1.Inputs(rig.grid), &cell, 1, serial));
    const uint32_t pending = bw.PendingTileCount();
    const uint32_t last = bw.LastRebakeTileCount();
    const uint64_t hash = bw.Fields().Hash();
    ASSERT_GT(pending, 0u);

    BakeInputs badScalars = w1.Inputs(rig.grid);
    badScalars.scalarCount = 1;
    EXPECT_FALSE(bw.RebakeBegin(badScalars, &cell, 1, serial));
    EXPECT_FALSE(bw.RebakeBegin(w1.Inputs(rig.grid), nullptr, 3, serial));
    BakeInputs noGrid = w1.Inputs(rig.grid);
    noGrid.grid = nullptr;
    EXPECT_FALSE(bw.RebakeBegin(noGrid, &cell, 1, serial));

    EXPECT_EQ(bw.PendingTileCount(), pending);
    EXPECT_EQ(bw.LastRebakeTileCount(), last);
    EXPECT_EQ(bw.Fields().Hash(), hash);
}

TEST(CellFieldBakeIncremental, ZeroCountIsNoOp)
{
    Rig rig(24, 18, 8.0f);
    World wd(24, 18);
    Dia::ParallelExecutor::SerialExecutor serial;
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(wd.Inputs(rig.grid), rig.owner, rig.params, 64, serial, ProgressFn()));
    const uint64_t hash = bw.Fields().Hash();
    EXPECT_TRUE(bw.RebakeBegin(wd.Inputs(rig.grid), nullptr, 0, serial));
    EXPECT_FALSE(bw.HasPending());
    EXPECT_EQ(bw.PendingTileCount(), 0u);
    EXPECT_EQ(bw.LastRebakeTileCount(), 0u);
    EXPECT_EQ(bw.Fields().Hash(), hash);
}

// ---- Commit / DiscardPending (task 6, AC 10) ----

namespace
{
    void ExpectFieldsIdentical(const BakedFields& a, const BakedFields& b)
    {
        EXPECT_EQ(a.Hash(), b.Hash());
        ASSERT_EQ(a.rect.w, b.rect.w);
        ASSERT_EQ(a.rect.h, b.rect.h);
        ASSERT_EQ(a.scalarCount, b.scalarCount);
        const size_t n = static_cast<size_t>(a.rect.w) * a.rect.h;
        EXPECT_EQ(std::memcmp(a.scalars, b.scalars, n * a.scalarCount * 2), 0);
        EXPECT_EQ(std::memcmp(a.primaryFraction, b.primaryFraction, n * kMaxPrimary), 0);
        EXPECT_EQ(std::memcmp(a.primary, b.primary, n), 0);
        EXPECT_EQ(std::memcmp(a.secondary, b.secondary, n), 0);
        EXPECT_EQ(std::memcmp(a.margin, b.margin, n), 0);
        EXPECT_EQ(std::memcmp(a.owner, b.owner, n * 2), 0);
    }

    bool InRect(TexelRect r, uint32_t x, uint32_t y)
    {
        return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
    }

    bool TexelsEqual(const BakedFields& a, const BakedFields& b, uint32_t x, uint32_t y)
    {
        const size_t i = static_cast<size_t>(y) * a.rect.w + x;
        return std::memcmp(a.scalars + i * a.scalarCount, b.scalars + i * b.scalarCount, a.scalarCount * 2) == 0
            && std::memcmp(a.primaryFraction + i * kMaxPrimary, b.primaryFraction + i * kMaxPrimary, kMaxPrimary) == 0
            && a.primary[i] == b.primary[i] && a.secondary[i] == b.secondary[i]
            && a.margin[i] == b.margin[i] && a.owner[i] == b.owner[i];
    }

    void CheckCommit(uint32_t k, Dia::ParallelExecutor::IParallelExecutor& ex)
    {
        Rig rig(24, 18, 8.0f);
        World oldW(24, 18);
        World newW = oldW;
        std::mt19937 rng(777u + k);
        std::vector<uint16_t> cells;
        for (uint32_t i = 0; i < k; ++i)
        {
            const uint32_t c = rng() % (24 * 18);
            cells.push_back(static_cast<uint16_t>(c));
            newW.Mutate(c, i % 3);
        }

        BakedWorld bw;
        ASSERT_TRUE(bw.Bake(oldW.Inputs(rig.grid), rig.owner, rig.params, 64, ex, ProgressFn()));
        BakedFields oldCopy;   // a fresh bake of the old inputs is byte-identical to the live world
        ASSERT_TRUE(Bake(oldW.Inputs(rig.grid), rig.owner, rig.params, oldCopy));
        const uint64_t liveHash = bw.Fields().Hash();

        const BakeInputs newIn = newW.Inputs(rig.grid);
        ASSERT_TRUE(bw.RebakeBegin(newIn, cells.data(), k, ex));
        ASSERT_TRUE(bw.HasPending());
        ExpectFieldsIdentical(bw.Fields(), oldCopy);   // (a) untouched between RebakeBegin and Commit
        EXPECT_EQ(bw.Fields().Hash(), liveHash);

        const TexelRect r = bw.Commit();
        EXPECT_FALSE(bw.HasPending());
        EXPECT_EQ(bw.PendingTileCount(), 0u);

        BakedFields freshNew;
        ASSERT_TRUE(Bake(newIn, rig.owner, rig.params, freshNew));
        ExpectFieldsIdentical(bw.Fields(), freshNew);   // (b)

        // (c) every changed texel is inside r; every texel outside r is unchanged.
        uint32_t changed = 0;
        for (uint32_t y = 0; y < oldCopy.rect.h; ++y)
            for (uint32_t x = 0; x < oldCopy.rect.w; ++x)
            {
                const bool same = TexelsEqual(oldCopy, bw.Fields(), x, y);
                if (!same)
                {
                    ++changed;
                    ASSERT_TRUE(InRect(r, x, y)) << x << "," << y;
                }
                if (!InRect(r, x, y))
                    ASSERT_TRUE(same) << x << "," << y;
            }
        EXPECT_GT(changed, 0u);
    }
}

TEST(CellFieldBakeCommit, MatchesFreshBakeSerial)
{
    Dia::ParallelExecutor::SerialExecutor serial;
    for (uint32_t k : { 1u, 5u, 50u })
        CheckCommit(k, serial);
}

TEST(CellFieldBakeCommit, MatchesFreshBakeThreaded)
{
    ThreadedTestExecutor ex(4);
    for (uint32_t k : { 1u, 5u, 50u })
        CheckCommit(k, ex);
}

TEST(CellFieldBakeCommit, DiscardLeavesLiveUntouchedAndLaterRebakeWorks)
{
    Rig rig(24, 18, 8.0f);
    World oldW(24, 18);
    Dia::ParallelExecutor::SerialExecutor serial;
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(oldW.Inputs(rig.grid), rig.owner, rig.params, 64, serial, ProgressFn()));
    const uint64_t hash = bw.Fields().Hash();

    const uint16_t c1 = 100;
    World w1 = oldW;
    w1.Mutate(c1, 0);
    ASSERT_TRUE(bw.RebakeBegin(w1.Inputs(rig.grid), &c1, 1, serial));
    ASSERT_TRUE(bw.HasPending());
    bw.DiscardPending();
    EXPECT_FALSE(bw.HasPending());
    EXPECT_EQ(bw.PendingTileCount(), 0u);
    EXPECT_EQ(bw.Fields().Hash(), hash);
    EXPECT_EQ(bw.PendingTile(0), nullptr);

    // Rebake against the (still old) live world with different inputs.
    const uint16_t c2 = 300;
    World w2 = oldW;
    w2.Mutate(c2, 1);
    ASSERT_TRUE(bw.RebakeBegin(w2.Inputs(rig.grid), &c2, 1, serial));
    const TexelRect r = bw.Commit();
    EXPECT_GT(r.w, 0u);
    BakedFields fresh;
    ASSERT_TRUE(Bake(w2.Inputs(rig.grid), rig.owner, rig.params, fresh));
    ExpectFieldsIdentical(bw.Fields(), fresh);
}

TEST(CellFieldBakeCommit, SecondRebakeMergesThenCommitMatchesFinalInputs)
{
    Rig rig(40, 30, 8.0f);
    World w0(40, 30);
    Dia::ParallelExecutor::SerialExecutor serial;
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w0.Inputs(rig.grid), rig.owner, rig.params, 64, serial, ProgressFn()));

    const uint16_t first = 0, second = 40 * 30 - 1;
    World w1 = w0;
    w1.Mutate(first, 0);
    ASSERT_TRUE(bw.RebakeBegin(w1.Inputs(rig.grid), &first, 1, serial));
    World w2 = w1;
    w2.Mutate(second, 0);
    ASSERT_TRUE(bw.RebakeBegin(w2.Inputs(rig.grid), &second, 1, serial));
    std::set<uint32_t> u = ExpectedTiles(bw, rig, &first, 1);
    const std::set<uint32_t> p2 = ExpectedTiles(bw, rig, &second, 1);
    u.insert(p2.begin(), p2.end());
    EXPECT_EQ(bw.PendingTileCount(), u.size());

    bw.Commit();
    BakedFields fresh;
    ASSERT_TRUE(Bake(w2.Inputs(rig.grid), rig.owner, rig.params, fresh));
    ExpectFieldsIdentical(bw.Fields(), fresh);
}

TEST(CellFieldBakeCommit, NothingPendingReturnsEmptyRectAndTwiceIsEmpty)
{
    Rig rig(24, 18, 8.0f);
    World wd(24, 18);
    Dia::ParallelExecutor::SerialExecutor serial;
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(wd.Inputs(rig.grid), rig.owner, rig.params, 64, serial, ProgressFn()));
    const uint64_t hash = bw.Fields().Hash();

    TexelRect r = bw.Commit();   // (f)
    EXPECT_EQ(r.x, 0u); EXPECT_EQ(r.y, 0u); EXPECT_EQ(r.w, 0u); EXPECT_EQ(r.h, 0u);
    EXPECT_EQ(bw.Fields().Hash(), hash);
    bw.DiscardPending();   // no-op
    EXPECT_EQ(bw.Fields().Hash(), hash);

    const uint16_t c = 50;
    World w1 = wd;
    w1.Mutate(c, 0);
    ASSERT_TRUE(bw.RebakeBegin(w1.Inputs(rig.grid), &c, 1, serial));
    r = bw.Commit();
    EXPECT_GT(r.w, 0u);
    const uint64_t committed = bw.Fields().Hash();
    r = bw.Commit();   // (g)
    EXPECT_EQ(r.x, 0u); EXPECT_EQ(r.y, 0u); EXPECT_EQ(r.w, 0u); EXPECT_EQ(r.h, 0u);
    EXPECT_EQ(bw.Fields().Hash(), committed);

    BakedWorld unbaked;
    r = unbaked.Commit();
    EXPECT_EQ(r.w, 0u);
    unbaked.DiscardPending();
}
