// TestCellFieldBakePostPass.cpp - ITilePostPass hook in BakeWorld / BakedWorld (Parallel/Tiled/Incremental AC 13)

#include <gtest/gtest.h>
#include <DiaCellFieldBake/AffectedRect.h>
#include <DiaCellFieldBake/BakeWorld.h>
#include <DiaCellFieldBake/BakedWorld.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/CellFieldTiles.h>
#include <DiaCellFieldBake/ResolutionPolicy.h>
#include <DiaCellFieldBake/TilePostPass.h>
#include <DiaCellFieldBake/Testing/SyntheticWorld.h>
#include <DiaCellFieldBake/Testing/TestTilePostPass.h>
#include <DiaCellFieldBake/Testing/ThreadedTestExecutor.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaParallelExecutor/SerialExecutor.h>

#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <vector>

using namespace Dia::CellFieldBake;
using namespace Dia::CellFieldBake::Testing;
using Dia::ParallelExecutor::SerialExecutor;
namespace Metric = Dia::Observation::Metric;

namespace
{
    constexpr float kTestT = 4.0f;   // keeps the suite fast; Small 66x42 -> 264x168 texels
    constexpr uint32_t kTile = 64;

    PostPassList List(ITilePostPass** p, uint32_t n) { PostPassList l; l.passes = p; l.count = n; return l; }

    struct Baked { uint64_t fields = 0; uint64_t pass = 0; bool ok = false; };

    Baked BakeFresh(World& w, uint32_t tile, Dia::ParallelExecutor::IParallelExecutor& ex)
    {
        TestTilePostPass pass;
        ITilePostPass* arr[] = { &pass };
        BakedFields f;
        Baked b;
        b.ok = BakeWorld(w.inputs, w.owner, w.params, tile, ex, {}, f, List(arr, 1));
        b.fields = f.Hash();
        b.pass = pass.Hash();
        return b;
    }

    bool Overlaps(TexelRect a, TexelRect b)
    {
        return a.w && a.h && b.w && b.h && a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
    }

    uint32_t ExpectedTileCount(const BakedWorld& bw, const World& w, const uint16_t* cells, uint32_t n, float radius)
    {
        const TexelRect r = AffectedRect(w.owner, w.params, cells, n, radius);
        uint32_t c = 0;
        for (uint32_t i = 0; i < bw.TileGrid().Count(); ++i)
            if (Overlaps(r, TileRect(bw.TileGrid(), bw.TexelGridSize(), TileKeyFromIndex(bw.TileGrid(), i)))) ++c;
        return c;
    }

    double GaugeValue(const char* name)
    {
        Metric::Gauge* g = Metric::MetricRegistry::Instance().FindGauge(Dia::Core::StringCRC(name));
        return g ? g->Value() : -1.0;
    }

    // Records, per region, the tile's scalar 0 at its first texel as seen when this pass runs.
    class RecorderPass final : public ITilePostPass
    {
    public:
        std::mutex mutex;
        std::map<uint64_t, float> seen;
        std::vector<int>* events = nullptr;
        int id = 0;
        float InfluenceRadius() const override { return 0.0f; }
        uint32_t ExtraBytesPerTexel() const override { return 1; }
        void Allocate(uint32_t, uint32_t) override {}
        void CommitAllocate() override {}
        void DiscardAllocate() override {}
        void Run(const TexelRect& r, const BakeParams&, BakedFields& tile) override
        {
            std::lock_guard<std::mutex> lock(mutex);
            seen[(static_cast<uint64_t>(r.x) << 32) | r.y] = HalfToFloat(tile.scalars[0]);
        }
        void RebakeBegin() override { if (events) events->push_back(id * 10 + 1); }
        void Commit(const TexelRect&) override { if (events) events->push_back(id * 10 + 2); }
        void Discard() override { if (events) events->push_back(id * 10 + 3); }
        uint64_t Hash() const override { return 7; }
    };
}

TEST(CellFieldBakePostPass, SerialAndThreadedAreIdenticalIncludingPassArray)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor serial;
    const Baked ref = BakeFresh(w, kTile, serial);
    ASSERT_TRUE(ref.ok);
    for (uint32_t workers : { 1u, 2u, 4u, 8u })
    {
        ThreadedTestExecutor ex(workers);
        const Baked b = BakeFresh(w, kTile, ex);
        ASSERT_TRUE(b.ok);
        EXPECT_EQ(b.fields, ref.fields) << workers << " workers";
        EXPECT_EQ(b.pass, ref.pass) << workers << " workers";
    }
}

TEST(CellFieldBakePostPass, TileSizeAndWorkerCountDoNotChangeResult)
{
    World w(kSmall, 2, kTestT);
    SerialExecutor serial;
    const Baked ref = BakeFresh(w, 256, serial);
    ASSERT_TRUE(ref.ok);
    for (uint32_t tile : { 64u, 97u, 256u })
        for (uint32_t workers : { 1u, 4u })
        {
            ThreadedTestExecutor ex(workers);
            const Baked b = BakeFresh(w, tile, ex);
            ASSERT_TRUE(b.ok);
            EXPECT_EQ(b.fields, ref.fields) << "tile " << tile << " workers " << workers;
            EXPECT_EQ(b.pass, ref.pass) << "tile " << tile << " workers " << workers;
        }
}

TEST(CellFieldBakePostPass, PassActuallyRunsAndChangesScalar0)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor serial;
    BakedFields plain;
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, kTile, serial, {}, plain));
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedFields with;
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, kTile, serial, {}, with, List(arr, 1)));
    EXPECT_GT(pass.runCount.load(), 1u);
    EXPECT_NE(plain.Hash(), with.Hash());
}

TEST(CellFieldBakePostPass, IncrementalRebakeMatchesFreshBakeForFieldsAndPassArray)
{
    for (uint32_t k : { 1u, 5u, 50u })
    {
        World w(kSmall, 3, kTestT);
        ThreadedTestExecutor ex(4);
        TestTilePostPass pass;
        ITilePostPass* arr[] = { &pass };
        BakedWorld bw;
        ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
        const uint64_t before = bw.WorldHash();

        const std::vector<uint16_t> ids = w.ChangeCells(k, 5);
        ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), static_cast<uint32_t>(ids.size()), ex));
        EXPECT_EQ(bw.WorldHash(), before) << "live world must not change before Commit, K=" << k;
        bw.Commit();

        TestTilePostPass freshPass;
        ITilePostPass* freshArr[] = { &freshPass };
        BakedWorld fresh;
        ASSERT_TRUE(fresh.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(freshArr, 1)));
        EXPECT_EQ(bw.Fields().Hash(), fresh.Fields().Hash()) << "K=" << k;
        EXPECT_EQ(pass.Hash(), freshPass.Hash()) << "K=" << k;
        EXPECT_EQ(bw.WorldHash(), fresh.WorldHash()) << "K=" << k;
        EXPECT_NE(bw.WorldHash(), before) << "change did not alter the world, K=" << k;
    }
}

TEST(CellFieldBakePostPass, InfluenceRadiusGrowsRebakedTiles)
{
    for (float radius : { 0.0f, 3.0f, 40.0f })
    {
        World w(kSmall, 1, kTestT);
        SerialExecutor ex;
        TestTilePostPass pass;
        pass.radius = radius;
        ITilePostPass* arr[] = { &pass };
        BakedWorld bw;
        ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
        const std::vector<uint16_t> ids = w.ChangeCells(1, 9, 4);
        ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 1, ex));
        EXPECT_EQ(bw.LastRebakeTileCount(), ExpectedTileCount(bw, w, ids.data(), 1, radius)) << "radius " << radius;
        EXPECT_GE(bw.LastRebakeTileCount(), ExpectedTileCount(bw, w, ids.data(), 1, 0.0f));
    }

    // Huge radius rebakes strictly more tiles than none.
    auto count = [](float radius)
    {
        World w(kSmall, 1, kTestT);
        SerialExecutor ex;
        TestTilePostPass pass;
        pass.radius = radius;
        ITilePostPass* arr[] = { &pass };
        BakedWorld bw;
        EXPECT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
        const std::vector<uint16_t> ids = w.ChangeCells(1, 9, 4);
        EXPECT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 1, ex));
        return bw.LastRebakeTileCount();
    };
    EXPECT_GT(count(40.0f), count(0.0f));
}

TEST(CellFieldBakePostPass, LiveStateUntouchedUntilCommitAndDiscardRestores)
{
    World w(kSmall, 1, kTestT);
    ThreadedTestExecutor ex(2);
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
    const uint64_t live = bw.Fields().Hash();
    const uint64_t passLive = pass.Hash();

    const std::vector<uint16_t> ids = w.ChangeCells(5, 4);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 5, ex));
    ASSERT_TRUE(bw.HasPending());
    EXPECT_TRUE(pass.PendingMode());
    EXPECT_EQ(bw.Fields().Hash(), live);
    EXPECT_EQ(pass.Hash(), passLive);

    bw.DiscardPending();
    EXPECT_FALSE(pass.PendingMode());
    EXPECT_EQ(pass.discardCount, 1u);
    EXPECT_EQ(bw.Fields().Hash(), live);
    EXPECT_EQ(pass.Hash(), passLive);

    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 5, ex));
    bw.Commit();
    EXPECT_EQ(pass.commitCount, 1u);
    EXPECT_NE(bw.Fields().Hash(), live);   // pass array depends on warped points only, so it need not change

    TestTilePostPass freshPass;
    ITilePostPass* freshArr[] = { &freshPass };
    BakedWorld fresh;
    ASSERT_TRUE(fresh.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(freshArr, 1)));
    EXPECT_EQ(bw.WorldHash(), fresh.WorldHash());
}

TEST(CellFieldBakePostPass, MergedRebakesBeginPassesOnlyOnce)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor ex;
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
    const std::vector<uint16_t> a = w.ChangeCells(2, 1, 6);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, a.data(), 2, ex));
    const std::vector<uint16_t> b = w.ChangeCells(2, 2);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, b.data(), 2, ex));
    EXPECT_EQ(pass.rebakeBeginCount, 1u);
    bw.Commit();

    TestTilePostPass freshPass;
    ITilePostPass* freshArr[] = { &freshPass };
    BakedWorld fresh;
    ASSERT_TRUE(fresh.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(freshArr, 1)));
    EXPECT_EQ(bw.WorldHash(), fresh.WorldHash());
}

TEST(CellFieldBakePostPass, FailedRebakeDiscardsPasses)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor ex;
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
    const uint64_t passLive = pass.Hash();
    BakeInputs bad = w.inputs;
    bad.primaryClass = nullptr;   // every tile bake fails
    const uint16_t cell = 100;
    EXPECT_FALSE(bw.RebakeBegin(bad, &cell, 1, ex));
    EXPECT_FALSE(pass.PendingMode());
    EXPECT_EQ(pass.discardCount, 1u);
    EXPECT_EQ(pass.Hash(), passLive);
    EXPECT_FALSE(bw.HasPending());
}

TEST(CellFieldBakePostPass, NoPassesIsByteIdenticalToOldCallAndGolden)
{
    World w(kSmall, 1);   // golden is pinned at the default T
    SerialExecutor ex;
    BakedFields oldCall, emptyList;
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, 256, ex, {}, oldCall));
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, 256, ex, {}, emptyList, PostPassList()));
    EXPECT_EQ(oldCall.Hash(), emptyList.Hash());
    const Golden* g = nullptr;
    for (const Golden& e : kGoldens) if (e.size == &kSmall && e.seed == 1) g = &e;
    ASSERT_NE(g, nullptr);
    EXPECT_EQ(oldCall.Hash(), g->hash);

    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, 256, ex, {}));
    EXPECT_EQ(bw.WorldHash(), bw.Fields().Hash());
}

TEST(CellFieldBakePostPass, ChooseTexelsPerUnitSumsPassBytes)
{
    TestTilePostPass a, b;
    a.extraBytes = 4;
    b.extraBytes = 9;
    ITilePostPass* one[] = { &a };
    ITilePostPass* two[] = { &a, &b };
    ResolutionPolicy policy;
    policy.budgetBytes = 20u << 20;
    policy.tMin = 1.0f;
    policy.tMax = 50.0f;
    EXPECT_EQ(List(two, 2).TotalExtraBytesPerTexel(), 13u);
    EXPECT_EQ(ChooseTexelsPerUnit(100.0f, 80.0f, 3, List(one, 1), policy), ChooseTexelsPerUnit(100.0f, 80.0f, 3, 4u, policy));
    EXPECT_EQ(ChooseTexelsPerUnit(100.0f, 80.0f, 3, List(two, 2), policy), ChooseTexelsPerUnit(100.0f, 80.0f, 3, 13u, policy));
    EXPECT_EQ(ChooseTexelsPerUnit(100.0f, 80.0f, 3, PostPassList(), policy), ChooseTexelsPerUnit(100.0f, 80.0f, 3, 0u, policy));
    EXPECT_LT(ChooseTexelsPerUnit(100.0f, 80.0f, 3, List(two, 2), policy), ChooseTexelsPerUnit(100.0f, 80.0f, 3, PostPassList(), policy));
}

TEST(CellFieldBakePostPass, PassesRunInRegistrationOrderAndCommitDiscardAreForwarded)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor ex;
    BakedFields plain;
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, kTile, ex, {}, plain));

    // Recorder after the mutating pass sees plain + constant; recorder before it sees plain.
    std::vector<int> events;
    TestTilePostPass mut;
    RecorderPass before, after;
    before.id = 1; after.id = 2;
    before.events = &events; after.events = &events;
    ITilePostPass* arr[] = { &before, &mut, &after };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 3)));
    ASSERT_FALSE(before.seen.empty());
    ASSERT_EQ(before.seen.size(), after.seen.size());
    for (const auto& kv : before.seen)
    {
        const uint32_t x = static_cast<uint32_t>(kv.first >> 32), y = static_cast<uint32_t>(kv.first & 0xFFFFFFFFu);
        const float p = HalfToFloat(plain.scalars[(static_cast<size_t>(y) * plain.rect.w + x) * plain.scalarCount]);
        EXPECT_EQ(kv.second, p);
        EXPECT_EQ(after.seen[kv.first], HalfToFloat(FloatToHalf(p + mut.constant)));
    }

    const std::vector<uint16_t> ids = w.ChangeCells(3, 6);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 3, ex));
    bw.DiscardPending();
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 3, ex));
    bw.Commit();
    const std::vector<int> expect = { 11, 21, 13, 23, 11, 21, 12, 22 };
    EXPECT_EQ(events, expect);
    EXPECT_EQ(mut.discardCount, 1u);
    EXPECT_EQ(mut.commitCount, 1u);
}

TEST(CellFieldBakePostPass, DiscardPendingUpdatesResidentBytesGauge)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor ex;
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}));
    const std::vector<uint16_t> ids = w.ChangeCells(5, 3);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 5, ex));
    EXPECT_GT(GaugeValue("cfb.resident_bytes"), static_cast<double>(bw.Fields().ByteSize()));
    bw.DiscardPending();
    EXPECT_EQ(GaugeValue("cfb.resident_bytes"), static_cast<double>(bw.Fields().ByteSize()));
    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), 0.0);
}

// ---- Task 11: failed rebakes while a rebake is pending (merged) ----

namespace
{
    // Serial executor that runs a hook after the first range. The hook can sabotage the inputs so later tiles fail
    // while the first tile has already been baked and passed through the post-passes (a MID-bake failure).
    class SabotageExecutor final : public Dia::ParallelExecutor::IParallelExecutor
    {
    public:
        std::function<void()> afterFirst;
        void ParallelFor(uint32_t count, uint32_t, const Dia::ParallelExecutor::RangeFn& fn) override
        {
            mLast = count;
            for (uint32_t i = 0; i < count; ++i)
            {
                fn(i, i + 1);
                if (i == 0 && afterFirst) afterFirst();
            }
        }
        uint32_t GetLastRangeCount() const override { return mLast; }
    private:
        uint32_t mLast = 0;
    };

    // Concatenates cell id lists.
    std::vector<uint16_t> Concat(const std::vector<uint16_t>& a, const std::vector<uint16_t>& b)
    {
        std::vector<uint16_t> out = a;
        out.insert(out.end(), b.begin(), b.end());
        return out;
    }
}

TEST(CellFieldBakePostPass, MidBakeFailureOfMergedRebakeBeginDropsWholePendingSet)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor ex;
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
    const uint64_t live = bw.Fields().Hash();
    const uint64_t passLive = pass.Hash();

    const std::vector<uint16_t> first = w.ChangeCells(3, 2, 6);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, first.data(), 3, ex));
    ASSERT_TRUE(bw.HasPending());
    ASSERT_EQ(pass.rebakeBeginCount, 1u);

    const std::vector<uint16_t> second = w.ChangeCells(8, 5);
    ASSERT_GE(ExpectedTileCount(bw, w, second.data(), 8, pass.radius), 2u) << "test needs a rebake of >= 2 tiles";
    BakeInputs bad = w.inputs;
    SabotageExecutor sab;
    sab.afterFirst = [&] { bad.primaryClass = nullptr; };
    EXPECT_FALSE(bw.RebakeBegin(bad, second.data(), 8, sab));

    EXPECT_FALSE(bw.HasPending());
    EXPECT_EQ(bw.PendingTileCount(), 0u);
    for (uint32_t i = 0; i < bw.TileGrid().Count(); ++i)
        ASSERT_EQ(bw.PendingTile(i), nullptr) << "tile " << i;
    EXPECT_FALSE(pass.PendingMode());
    EXPECT_EQ(pass.discardCount, 1u);
    EXPECT_EQ(pass.commitCount, 0u);
    EXPECT_EQ(pass.Hash(), passLive);
    EXPECT_EQ(bw.Fields().Hash(), live);
    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), 0.0);
    EXPECT_EQ(GaugeValue("cfb.resident_bytes"), static_cast<double>(bw.Fields().ByteSize()));
    const TexelRect none = bw.Commit();
    EXPECT_EQ(none.w, 0u);
    EXPECT_EQ(pass.commitCount, 0u);

    // The consumer re-submits everything that changed since the last Commit; the result is exact.
    const std::vector<uint16_t> all = Concat(first, second);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, all.data(), static_cast<uint32_t>(all.size()), ex));
    EXPECT_EQ(pass.rebakeBeginCount, 2u);
    bw.Commit();
    TestTilePostPass freshPass;
    ITilePostPass* freshArr[] = { &freshPass };
    BakedWorld fresh;
    ASSERT_TRUE(fresh.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(freshArr, 1)));
    EXPECT_EQ(bw.WorldHash(), fresh.WorldHash());
}

TEST(CellFieldBakePostPass, MidBakeFailureOfMergedRebakeAllDropsWholePendingSetAndParams)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor ex;
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
    const uint64_t live = bw.Fields().Hash();
    const uint64_t passLive = pass.Hash();

    const std::vector<uint16_t> first = w.ChangeCells(3, 2, 6);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, first.data(), 3, ex));
    ASSERT_TRUE(bw.HasPending());

    BakeParams np = w.params;
    np.warpAmplitude = 1.2f;
    BakeInputs bad = w.inputs;
    SabotageExecutor sab;
    sab.afterFirst = [&] { bad.primaryClass = nullptr; };
    EXPECT_FALSE(bw.RebakeAll(bad, np, sab));

    EXPECT_FALSE(bw.HasPending());
    EXPECT_FALSE(pass.PendingMode());
    EXPECT_EQ(pass.discardCount, 1u);
    EXPECT_EQ(pass.Hash(), passLive);
    EXPECT_EQ(bw.Fields().Hash(), live);
    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), 0.0);
    EXPECT_EQ(GaugeValue("cfb.resident_bytes"), static_cast<double>(bw.Fields().ByteSize()));

    // The rejected params must not leak into the next rebake: it uses the live (original) params.
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, first.data(), 3, ex));
    bw.Commit();
    TestTilePostPass freshPass;
    ITilePostPass* freshArr[] = { &freshPass };
    BakedWorld fresh;
    ASSERT_TRUE(fresh.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(freshArr, 1)));
    EXPECT_EQ(bw.WorldHash(), fresh.WorldHash());
}

TEST(CellFieldBakePostPass, MidBakeFailureWithoutPendingDiscardsBegunPasses)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor ex;
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
    const uint64_t passLive = pass.Hash();
    const std::vector<uint16_t> ids = w.ChangeCells(8, 5);
    ASSERT_GE(ExpectedTileCount(bw, w, ids.data(), 8, pass.radius), 2u);
    BakeInputs bad = w.inputs;
    SabotageExecutor sab;
    sab.afterFirst = [&] { bad.primaryClass = nullptr; };
    EXPECT_FALSE(bw.RebakeBegin(bad, ids.data(), 8, sab));
    EXPECT_GE(pass.runCount.load(), 1u);   // the first tile did go through the pass
    EXPECT_FALSE(pass.PendingMode());
    EXPECT_EQ(pass.discardCount, 1u);
    EXPECT_EQ(pass.Hash(), passLive);
    EXPECT_FALSE(bw.HasPending());
}

TEST(CellFieldBakePostPass, MidBakeFailureWithoutPassesKeepsExistingPending)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor ex;
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}));
    const std::vector<uint16_t> first = w.ChangeCells(3, 2, 6);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, first.data(), 3, ex));
    const uint32_t pending = bw.PendingTileCount();
    ASSERT_GT(pending, 0u);
    BakedFields freshFirst;
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, kTile, ex, {}, freshFirst));
    const double pendingGauge = GaugeValue("cfb.pending_tiles");
    const double residentGauge = GaugeValue("cfb.resident_bytes");

    const std::vector<uint16_t> second = w.ChangeCells(8, 5);
    BakeInputs bad = w.inputs;
    SabotageExecutor sab;
    sab.afterFirst = [&] { bad.primaryClass = nullptr; };
    EXPECT_FALSE(bw.RebakeBegin(bad, second.data(), 8, sab));
    EXPECT_EQ(bw.PendingTileCount(), pending);
    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), pendingGauge);
    EXPECT_EQ(GaugeValue("cfb.resident_bytes"), residentGauge);

    BakeParams np = w.params;
    np.warpAmplitude = 1.2f;
    BakeInputs bad2 = w.inputs;
    SabotageExecutor sab2;
    sab2.afterFirst = [&] { bad2.primaryClass = nullptr; };
    EXPECT_FALSE(bw.RebakeAll(bad2, np, sab2));
    EXPECT_EQ(bw.PendingTileCount(), pending);
    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), pendingGauge);

    bw.Commit();
    EXPECT_EQ(bw.Fields().Hash(), freshFirst.Hash());
}

TEST(CellFieldBakePostPass, EarlyGuardFailuresLeavePendingAndPassesUntouched)
{
    World w(kSmall, 1, kTestT);
    SerialExecutor ex;
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
    const std::vector<uint16_t> ids = w.ChangeCells(3, 2, 6);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 3, ex));
    const uint32_t pending = bw.PendingTileCount();
    const double pendingGauge = GaugeValue("cfb.pending_tiles");

    BakeInputs badScalars = w.inputs;
    badScalars.scalarCount = 1;
    EXPECT_FALSE(bw.RebakeBegin(badScalars, ids.data(), 3, ex));
    EXPECT_FALSE(bw.RebakeBegin(w.inputs, nullptr, 3, ex));
    EXPECT_FALSE(bw.RebakeAll(badScalars, w.params, ex));
    BakeInputs nullGrid = w.inputs;
    nullGrid.grid = nullptr;
    EXPECT_FALSE(bw.RebakeAll(nullGrid, w.params, ex));
    BakeParams coarser = w.params;
    coarser.texelsPerUnit = kTestT * 2.0f;
    EXPECT_FALSE(bw.RebakeAll(w.inputs, coarser, ex));

    EXPECT_EQ(bw.PendingTileCount(), pending);
    EXPECT_TRUE(pass.PendingMode());
    EXPECT_EQ(pass.discardCount, 0u);
    EXPECT_EQ(pass.rebakeBeginCount, 1u);
    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), pendingGauge);
    bw.Commit();
    EXPECT_EQ(pass.commitCount, 1u);
}
