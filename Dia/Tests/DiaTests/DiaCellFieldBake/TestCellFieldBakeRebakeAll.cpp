// TestCellFieldBakeRebakeAll.cpp - BakedWorld::RebakeAll (Parallel/Tiled/Incremental AC 15)

#include <gtest/gtest.h>
#include <DiaCellFieldBake/BakeWorld.h>
#include <DiaCellFieldBake/BakedWorld.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TilePostPass.h>
#include <DiaCellFieldBake/Testing/SyntheticWorld.h>
#include <DiaCellFieldBake/Testing/TestTilePostPass.h>
#include <DiaCellFieldBake/Testing/ThreadedTestExecutor.h>
#include <DiaParallelExecutor/SerialExecutor.h>

#include <cstring>
#include <vector>

using namespace Dia::CellFieldBake;
using namespace Dia::CellFieldBake::Testing;
using Dia::ParallelExecutor::SerialExecutor;

namespace
{
    constexpr float kTestT = 4.0f;   // Small 66x42 -> 264x168 texels
    constexpr uint32_t kTile = 64;

    PostPassList List(ITilePostPass** p, uint32_t n) { PostPassList l; l.passes = p; l.count = n; return l; }

    void ExpectIdentical(const BakedFields& a, const BakedFields& b, const char* what)
    {
        EXPECT_EQ(a.Hash(), b.Hash()) << what;
        ASSERT_EQ(a.rect.w, b.rect.w) << what;
        ASSERT_EQ(a.rect.h, b.rect.h) << what;
        ASSERT_EQ(a.scalarCount, b.scalarCount) << what;
        const size_t n = static_cast<size_t>(a.rect.w) * a.rect.h;
        EXPECT_EQ(0, std::memcmp(a.scalars, b.scalars, n * a.scalarCount * sizeof(uint16_t))) << what << " scalars";
        EXPECT_EQ(0, std::memcmp(a.primaryFraction, b.primaryFraction, n * kMaxPrimary)) << what << " primaryFraction";
        EXPECT_EQ(0, std::memcmp(a.primary, b.primary, n)) << what << " primary";
        EXPECT_EQ(0, std::memcmp(a.secondary, b.secondary, n)) << what << " secondary";
        EXPECT_EQ(0, std::memcmp(a.margin, b.margin, n)) << what << " margin";
        EXPECT_EQ(0, std::memcmp(a.owner, b.owner, n * sizeof(uint16_t))) << what << " owner";
    }

    BakeParams Variant(const BakeParams& p, int which)
    {
        BakeParams q = p;
        if (which == 0) q.warpAmplitude = 1.2f;
        else if (which == 1) q.seed = p.seed + 77;
        else q.sigma2 = 1.3f;
        return q;
    }
}

TEST(CellFieldBakeRebakeAll, MatchesFreshBakeAfterParamChange)
{
    for (uint32_t workers : { 0u, 4u })
        for (int which = 0; which < 3; ++which)
        {
            World w(kSmall, 1, kTestT);
            SerialExecutor serial;
            ThreadedTestExecutor threaded(workers ? workers : 1);
            Dia::ParallelExecutor::IParallelExecutor& ex = workers ? static_cast<Dia::ParallelExecutor::IParallelExecutor&>(threaded) : serial;
            BakedWorld bw;
            ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}));
            const BakeParams np = Variant(w.params, which);
            ASSERT_TRUE(bw.RebakeAll(w.inputs, np, ex));
            bw.Commit();

            BakedFields fresh;
            ASSERT_TRUE(BakeWorld(w.inputs, w.owner, np, kTile, ex, {}, fresh));
            ExpectIdentical(bw.Fields(), fresh, "variant");
        }
}

TEST(CellFieldBakeRebakeAll, PostPassParameterChangeMatchesFreshBake)
{
    World w(kSmall, 2, kTestT);
    ThreadedTestExecutor ex(4);
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));

    pass.constant = 2.5f;
    ASSERT_TRUE(bw.RebakeAll(w.inputs, w.params, ex));
    bw.Commit();

    TestTilePostPass freshPass;
    freshPass.constant = 2.5f;
    ITilePostPass* freshArr[] = { &freshPass };
    BakedWorld fresh;
    ASSERT_TRUE(fresh.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(freshArr, 1)));
    ExpectIdentical(bw.Fields(), fresh.Fields(), "pass");
    EXPECT_EQ(pass.Hash(), freshPass.Hash());
    EXPECT_EQ(bw.WorldHash(), fresh.WorldHash());
}

TEST(CellFieldBakeRebakeAll, PendingLeavesLiveUntouchedAndDiscardKeepsOldParams)
{
    World w(kSmall, 1, kTestT);
    ThreadedTestExecutor ex(2);
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}));
    const uint64_t live = bw.Fields().Hash();

    BakeParams np = w.params;
    np.warpAmplitude = 1.2f;
    ASSERT_TRUE(bw.RebakeAll(w.inputs, np, ex));
    EXPECT_EQ(bw.Fields().Hash(), live);
    EXPECT_TRUE(bw.HasPending());
    EXPECT_EQ(bw.PendingTileCount(), bw.TileGrid().Count());
    EXPECT_EQ(bw.LastRebakeTileCount(), bw.TileGrid().Count());

    bw.DiscardPending();
    EXPECT_FALSE(bw.HasPending());
    EXPECT_EQ(bw.Fields().Hash(), live);

    // Old params still in force: a RebakeBegin matches a fresh bake with the OLD params.
    const std::vector<uint16_t> ids = w.ChangeCells(5, 3);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 5, ex));
    bw.Commit();
    BakedFields fresh;
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, kTile, ex, {}, fresh));
    ExpectIdentical(bw.Fields(), fresh, "old params");
}

TEST(CellFieldBakeRebakeAll, RebakeBeginWhilePendingMergesWithPendingParams)
{
    World w(kSmall, 1, kTestT);
    ThreadedTestExecutor ex(4);
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}));
    BakeParams np = w.params;
    np.warpAmplitude = 1.2f;
    ASSERT_TRUE(bw.RebakeAll(w.inputs, np, ex));

    const std::vector<uint16_t> ids = w.ChangeCells(6, 4, 8);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 6, ex));
    EXPECT_EQ(bw.PendingTileCount(), bw.TileGrid().Count());
    bw.Commit();

    BakedFields fresh;
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, np, kTile, ex, {}, fresh));
    ExpectIdentical(bw.Fields(), fresh, "merge");
}

TEST(CellFieldBakeRebakeAll, CommitAdoptsParamsForLaterRebakeBegin)
{
    World w(kSmall, 1, kTestT);
    ThreadedTestExecutor ex(2);
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}));
    BakeParams np = w.params;
    np.warpAmplitude = 1.2f;
    ASSERT_TRUE(bw.RebakeAll(w.inputs, np, ex));
    bw.Commit();

    const std::vector<uint16_t> ids = w.ChangeCells(7, 5, 10);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 7, ex));
    bw.Commit();
    BakedFields fresh;
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, np, kTile, ex, {}, fresh));
    ExpectIdentical(bw.Fields(), fresh, "adopted");
}

TEST(CellFieldBakeRebakeAll, FailurePathsLeaveStateUntouched)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor ex;
    BakedWorld never;
    EXPECT_FALSE(never.RebakeAll(w.inputs, w.params, ex));
    EXPECT_FALSE(never.HasPending());

    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}));
    const uint64_t live = bw.Fields().Hash();

    BakeParams coarser = w.params;
    coarser.texelsPerUnit = kTestT * 2.0f;
    EXPECT_FALSE(bw.RebakeAll(w.inputs, coarser, ex));
    EXPECT_FALSE(bw.HasPending());

    BakeInputs bad = w.inputs;
    bad.scalarCount = 3;
    EXPECT_FALSE(bw.RebakeAll(bad, w.params, ex));
    EXPECT_FALSE(bw.HasPending());

    BakeInputs nullGrid = w.inputs;
    nullGrid.grid = nullptr;
    EXPECT_FALSE(bw.RebakeAll(nullGrid, w.params, ex));
    EXPECT_FALSE(bw.HasPending());
    EXPECT_EQ(bw.Fields().Hash(), live);
}

TEST(CellFieldBakeRebakeAll, FailureKeepsExistingPending)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor ex;
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}));
    const std::vector<uint16_t> ids = w.ChangeCells(3, 2, 6);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 3, ex));
    const uint32_t pending = bw.PendingTileCount();
    BakeParams coarser = w.params;
    coarser.texelsPerUnit = kTestT * 2.0f;
    EXPECT_FALSE(bw.RebakeAll(w.inputs, coarser, ex));
    EXPECT_EQ(bw.PendingTileCount(), pending);
}

TEST(CellFieldBakeRebakeAll, ProgressCalledOncePerTileMonotonic)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor ex;
    std::vector<uint32_t> dones;
    uint32_t totalSeen = 0;
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, [&](uint32_t d, uint32_t t) { dones.push_back(d); totalSeen = t; }));
    dones.clear();
    BakeParams np = w.params;
    np.warpAmplitude = 1.2f;
    ASSERT_TRUE(bw.RebakeAll(w.inputs, np, ex));
    const uint32_t n = bw.TileGrid().Count();
    ASSERT_EQ(dones.size(), n);
    EXPECT_EQ(totalSeen, n);
    for (uint32_t i = 0; i < n; ++i)
        EXPECT_EQ(dones[i], i + 1);
}

TEST(CellFieldBakeRebakeAll, CommitRectCoversWholeTexelGrid)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor ex;
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}));
    BakeParams np = w.params;
    np.warpAmplitude = 1.2f;
    ASSERT_TRUE(bw.RebakeAll(w.inputs, np, ex));
    const TexelRect r = bw.Commit();
    EXPECT_EQ(r.x, 0u);
    EXPECT_EQ(r.y, 0u);
    EXPECT_EQ(r.w, bw.TexelGridSize().width);
    EXPECT_EQ(r.h, bw.TexelGridSize().height);
}

TEST(CellFieldBakeRebakeAll, ReplacesPendingRebakeBegin)
{
    World w(kSmall, 1, kTestT);
    ThreadedTestExecutor ex(4);
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}));
    const std::vector<uint16_t> ids = w.ChangeCells(4, 6, 6);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 4, ex));
    ASSERT_TRUE(bw.HasPending());

    BakeParams np = w.params;
    np.warpAmplitude = 1.2f;
    ASSERT_TRUE(bw.RebakeAll(w.inputs, np, ex));
    EXPECT_EQ(bw.PendingTileCount(), bw.TileGrid().Count());
    bw.Commit();

    BakedFields fresh;
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, np, kTile, ex, {}, fresh));
    ExpectIdentical(bw.Fields(), fresh, "replace");
}
