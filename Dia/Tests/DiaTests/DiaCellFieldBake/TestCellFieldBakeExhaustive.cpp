// TestCellFieldBakeExhaustive.cpp - gap-audit edge tests for the Parallel/Tiled/Incremental feature (task 11)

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
#include <DiaParallelExecutor/IParallelExecutor.h>
#include <DiaParallelExecutor/SerialExecutor.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <numeric>
#include <vector>

using namespace Dia::CellFieldBake;
using namespace Dia::CellFieldBake::Testing;
using Dia::ParallelExecutor::SerialExecutor;
namespace Metric = Dia::Observation::Metric;

namespace
{
    constexpr float kBakeT = 4.0f;
    constexpr uint32_t kTile = 64;

    PostPassList List(ITilePostPass** p, uint32_t n) { PostPassList l; l.passes = p; l.count = n; return l; }

    double GaugeValue(const char* name)
    {
        Metric::Gauge* g = Metric::MetricRegistry::Instance().FindGauge(Dia::Core::StringCRC(name));
        return g ? g->Value() : -1.0;
    }

    void ExpectSameBytes(const BakedFields& a, const BakedFields& b, const char* what)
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

    // Runs the ranges in REVERSE order, on the calling thread.
    class ReverseExecutor final : public Dia::ParallelExecutor::IParallelExecutor
    {
    public:
        void ParallelFor(uint32_t count, uint32_t minRange, const Dia::ParallelExecutor::RangeFn& fn) override
        {
            const uint32_t step = minRange == 0 ? 1 : minRange;
            const uint32_t ranges = (count + step - 1) / step;
            mLast = ranges;
            for (uint32_t r = ranges; r-- > 0;)
                fn(r * step, std::min(count, r * step + step));
        }
        uint32_t GetLastRangeCount() const override { return mLast; }
    private:
        uint32_t mLast = 0;
    };

    // WorldHash of a fresh serial BakedWorld with one TestTilePostPass of the given config.
    uint64_t FreshWorldHash(World& w, uint32_t tile, float radius = 3.0f, float constant = 1.0f)
    {
        SerialExecutor ex;
        TestTilePostPass pass;
        pass.radius = radius;
        pass.constant = constant;
        ITilePostPass* arr[] = { &pass };
        BakedWorld bw;
        EXPECT_TRUE(bw.Bake(w.inputs, w.owner, w.params, tile, ex, {}, List(arr, 1)));
        return bw.WorldHash();
    }

    // A pass whose Hash changes only when a rebake is committed.
    class GenerationPass final : public ITilePostPass
    {
    public:
        uint64_t generation = 1;
        float InfluenceRadius() const override { return 1.0f; }
        uint32_t ExtraBytesPerTexel() const override { return 0; }
        void Allocate(uint32_t, uint32_t) override {}
        void CommitAllocate() override {}
        void DiscardAllocate() override {}
        void Run(const TexelRect&, const BakeParams&, BakedFields&) override {}
        void RebakeBegin() override {}
        void Commit(const TexelRect&) override { ++generation; }
        void Discard() override {}
        uint64_t Hash() const override { return generation * 0x9E3779B97F4A7C15ull; }
    };
}

// ---- BakeWorld tile geometry edges ----

TEST(CellFieldBakeExhaustive, TileSizeLargerThanTexelGridIsOneTile)
{
    World w(kSmall, 1, kBakeT);
    SerialExecutor serial;
    BakedFields whole;
    ASSERT_TRUE(Bake(w.inputs, w.owner, w.params, whole));
    uint32_t calls = 0, lastDone = 0, lastTotal = 0;
    BakedFields out;
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, 1000000u, serial,
                          [&](uint32_t d, uint32_t t) { ++calls; lastDone = d; lastTotal = t; }, out));
    EXPECT_EQ(calls, 1u);
    EXPECT_EQ(lastDone, 1u);
    EXPECT_EQ(lastTotal, 1u);
    ExpectSameBytes(out, whole, "single tile");

    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, 1000000u, serial, ProgressFn()));
    EXPECT_EQ(bw.TileGrid().Count(), 1u);
    const std::vector<uint16_t> ids = w.ChangeCells(1, 4);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 1, serial));
    EXPECT_EQ(bw.PendingTileCount(), 1u);
    const TexelRect r = bw.Commit();
    EXPECT_GT(r.w, 0u);
    BakedFields fresh;
    ASSERT_TRUE(Bake(w.inputs, w.owner, w.params, fresh));
    ExpectSameBytes(bw.Fields(), fresh, "single tile rebake");
}

TEST(CellFieldBakeExhaustive, TileSizeOneOnTinyGridMatchesSingleBake)
{
    World w(SizeDef{ "Tiny", 2, 2 }, 1, 2.0f);
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(w.owner, w.params, tg));
    ASSERT_LE(static_cast<uint64_t>(tg.width) * tg.height, 200u);   // keep it small: many one-texel tiles

    BakedFields whole;
    ASSERT_TRUE(Bake(w.inputs, w.owner, w.params, whole));
    ThreadedTestExecutor ex(8);
    uint32_t calls = 0;
    BakedFields out;
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, 1, ex, [&](uint32_t, uint32_t) { ++calls; }, out));
    EXPECT_EQ(calls, tg.width * tg.height);
    ExpectSameBytes(out, whole, "tile size 1");

    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, 1, ex, ProgressFn()));
    EXPECT_EQ(bw.TileGrid().Count(), tg.width * tg.height);
    const std::vector<uint16_t> ids = w.ChangeCells(1, 2);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 1, ex));
    bw.Commit();
    BakedFields fresh;
    ASSERT_TRUE(Bake(w.inputs, w.owner, w.params, fresh));
    ExpectSameBytes(bw.Fields(), fresh, "tile size 1 rebake");
}

TEST(CellFieldBakeExhaustive, OneByOneCellWorld)
{
    World w(SizeDef{ "One", 1, 1 }, 1, kBakeT);
    ThreadedTestExecutor ex(4);
    BakedFields whole;
    ASSERT_TRUE(Bake(w.inputs, w.owner, w.params, whole));
    BakedFields out;
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, 3, ex, ProgressFn(), out));
    ExpectSameBytes(out, whole, "1x1 cell");

    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, 4, ex, ProgressFn()));
    const std::vector<uint16_t> ids = w.ChangeCells(1, 3);
    ASSERT_EQ(ids.size(), 1u);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 1, ex));
    EXPECT_EQ(bw.PendingTileCount(), bw.TileGrid().Count());   // one cell reaches every tile
    bw.Commit();
    BakedFields fresh;
    ASSERT_TRUE(Bake(w.inputs, w.owner, w.params, fresh));
    ExpectSameBytes(bw.Fields(), fresh, "1x1 rebake");

    BakeParams np = w.params;
    np.warpAmplitude = 1.2f;
    ASSERT_TRUE(bw.RebakeAll(w.inputs, np, ex));
    bw.Commit();
    ASSERT_TRUE(Bake(w.inputs, w.owner, np, fresh));
    ExpectSameBytes(bw.Fields(), fresh, "1x1 rebake all");
}

TEST(CellFieldBakeExhaustive, GridExactlyDivisibleByTileSizeHasNoRaggedTiles)
{
    World w(SizeDef{ "Div", 5, 4 }, 1, kBakeT);
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(w.owner, w.params, tg));
    ASSERT_EQ(tg.width, 32u);
    ASSERT_EQ(tg.height, 32u);

    BakedFields whole;
    ASSERT_TRUE(Bake(w.inputs, w.owner, w.params, whole));
    ThreadedTestExecutor ex(4);
    for (uint32_t tile : { 8u, 16u, 32u })
    {
        TileGridInfo info;
        ASSERT_TRUE(ComputeTileGrid(tg, tile, info));
        EXPECT_EQ(info.tilesX, 32u / tile);
        EXPECT_EQ(info.tilesY, 32u / tile);
        for (uint32_t i = 0; i < info.Count(); ++i)
        {
            const TexelRect r = TileRect(info, tg, TileKeyFromIndex(info, i));
            ASSERT_EQ(r.w, tile);
            ASSERT_EQ(r.h, tile);
        }
        BakedFields out;
        ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, tile, ex, ProgressFn(), out));
        ExpectSameBytes(out, whole, "divisible");
    }
}

TEST(CellFieldBakeExhaustive, BakeWorldSizesFromSpecAllGiveSameBytes)
{
    // AC 2 through BakeWorld: 64, 256, 1000 and one that does not divide the grid, on a grid larger than 256.
    World w(kSmall, 2, kBakeT);
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(w.owner, w.params, tg));
    ASSERT_GT(tg.width, 256u);
    BakedFields whole;
    ASSERT_TRUE(Bake(w.inputs, w.owner, w.params, whole));
    ThreadedTestExecutor ex(4);
    for (uint32_t tile : { 64u, 256u, 1000u, 97u })
    {
        BakedFields out;
        ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, tile, ex, ProgressFn(), out));
        ExpectSameBytes(out, whole, "tile size");
    }
}

// ---- progress and execution order ----

TEST(CellFieldBakeExhaustive, ProgressCallbackIsSerialisedSoPlainSharedStateIsSafe)
{
    World w(kSmall, 1, kBakeT);
    ThreadedTestExecutor ex(8);
    uint32_t total = 0;
    {
        TexelGrid tg;
        TileGridInfo info;
        ASSERT_TRUE(ComputeTexelGrid(w.owner, w.params, tg));
        ASSERT_TRUE(ComputeTileGrid(tg, 32, info));
        total = info.Count();
    }
    ASSERT_GT(total, 50u);
    // Deliberately non-atomic, unlocked state: only safe if the calls are serialised.
    uint32_t calls = 0;
    uint64_t sum = 0;
    std::vector<uint8_t> seen(total + 1, 0);
    BakedFields out;
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, 32, ex,
                          [&](uint32_t d, uint32_t t) { ++calls; sum += d; ASSERT_EQ(t, total); ++seen[d]; }, out));
    EXPECT_EQ(calls, total);
    EXPECT_EQ(sum, static_cast<uint64_t>(total) * (total + 1) / 2);
    for (uint32_t d = 1; d <= total; ++d)
        ASSERT_EQ(seen[d], 1) << "done value " << d << " delivered once";
}

TEST(CellFieldBakeExhaustive, ReverseOrderExecutorGivesSameBytesForBakeAndRebake)
{
    World w(kSmall, 3, kBakeT);
    SerialExecutor serial;
    ReverseExecutor rev;

    BakedFields a, b;
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, kTile, serial, ProgressFn(), a));
    ASSERT_TRUE(BakeWorld(w.inputs, w.owner, w.params, kTile, rev, ProgressFn(), b));
    ExpectSameBytes(a, b, "bake world reverse");

    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, rev, ProgressFn(), List(arr, 1)));
    EXPECT_EQ(bw.WorldHash(), FreshWorldHash(w, kTile));
    const std::vector<uint16_t> ids = w.ChangeCells(6, 7);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 6, rev));
    bw.Commit();
    EXPECT_EQ(bw.WorldHash(), FreshWorldHash(w, kTile));

    BakeParams np = w.params;
    np.warpAmplitude = 1.2f;
    ASSERT_TRUE(bw.RebakeAll(w.inputs, np, rev));
    bw.Commit();
    World w2(kSmall, 3, kBakeT);
    w2.ChangeCells(6, 7);
    w2.params = np;
    EXPECT_EQ(bw.WorldHash(), FreshWorldHash(w2, kTile));
}

// ---- BakedWorld lifecycle edges ----

TEST(CellFieldBakeExhaustive, SecondBakeReplacesLiveWorldAndResetsPending)
{
    World w(kSmall, 1, kBakeT);
    World w2(kSmall, 2, kBakeT);
    SerialExecutor ex;
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
    const std::vector<uint16_t> ids = w.ChangeCells(4, 2);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 4, ex));
    ASSERT_TRUE(bw.HasPending());

    ASSERT_TRUE(bw.Bake(w2.inputs, w2.owner, w2.params, 97, ex, {}, List(arr, 1)));   // new seed, new tile size
    EXPECT_FALSE(bw.HasPending());
    EXPECT_EQ(bw.PendingTileCount(), 0u);
    EXPECT_EQ(bw.TileGrid().tileSize, 97u);
    for (uint32_t i = 0; i < bw.TileGrid().Count(); ++i)
        ASSERT_EQ(bw.PendingTile(i), nullptr);
    EXPECT_EQ(pass.discardCount, 1u);
    EXPECT_FALSE(pass.PendingMode());
    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), 0.0);
    EXPECT_EQ(GaugeValue("cfb.resident_bytes"), static_cast<double>(bw.Fields().ByteSize()));
    EXPECT_EQ(bw.WorldHash(), FreshWorldHash(w2, 97));
    EXPECT_EQ(bw.Commit().w, 0u);

    // The new world rebakes against ITS inputs.
    const std::vector<uint16_t> ids2 = w2.ChangeCells(3, 5);
    ASSERT_TRUE(bw.RebakeBegin(w2.inputs, ids2.data(), 3, ex));
    bw.Commit();
    EXPECT_EQ(bw.WorldHash(), FreshWorldHash(w2, 97));
}

TEST(CellFieldBakeExhaustive, FailedSecondBakeKeepsPreviousWorldAndPending)
{
    World w(kSmall, 1, kBakeT);
    SerialExecutor ex;
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
    const std::vector<uint16_t> ids = w.ChangeCells(4, 2);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 4, ex));
    const uint64_t live = bw.Fields().Hash();
    const uint32_t pending = bw.PendingTileCount();

    EXPECT_FALSE(bw.Bake(w.inputs, w.owner, w.params, 0, ex, ProgressFn(), List(arr, 1)));   // tileSize 0
    BakeParams bad = w.params;
    bad.texelsPerUnit = 0.0f;
    EXPECT_FALSE(bw.Bake(w.inputs, w.owner, bad, kTile, ex, ProgressFn(), List(arr, 1)));
    EXPECT_EQ(bw.Fields().Hash(), live);
    EXPECT_EQ(bw.PendingTileCount(), pending);
    EXPECT_TRUE(pass.PendingMode());
    EXPECT_EQ(pass.discardCount, 0u);
    bw.Commit();
    EXPECT_EQ(bw.WorldHash(), FreshWorldHash(w, kTile));
}

TEST(CellFieldBakeExhaustive, MidBakeFailureOfFreshBakeKeepsLivePassArraysAndPending)
{
    World w(kSmall, 1, kBakeT);
    SerialExecutor ex;
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
    const uint64_t before = bw.WorldHash();
    const uint64_t passHash = pass.Hash();
    const std::vector<uint16_t> ids = w.ChangeCells(4, 2);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 4, ex));
    const uint32_t pending = bw.PendingTileCount();

    // Allocate runs, then every tile fails (scalar layers declared but null): the failure is mid-bake.
    BakeInputs bad = w.inputs;
    ASSERT_GT(bad.scalarCount, 0u);
    bad.scalarLayers = nullptr;
    EXPECT_FALSE(bw.Bake(bad, w.owner, w.params, kTile, ex, ProgressFn(), List(arr, 1)));

    EXPECT_EQ(pass.discardAllocateCount, 1u);
    EXPECT_EQ(pass.Hash(), passHash);                 // live pass arrays survived the failed bake
    EXPECT_EQ(bw.PendingTileCount(), pending);        // pending rebake untouched
    EXPECT_TRUE(pass.PendingMode());
    bw.Commit();
    EXPECT_NE(bw.WorldHash(), before);
    EXPECT_EQ(bw.WorldHash(), FreshWorldHash(w, kTile));
}

TEST(CellFieldBakeExhaustive, BakeAgainWithFewerAndNoPasses)
{
    World w(kSmall, 1, kBakeT);
    SerialExecutor ex;
    TestTilePostPass p1, p2;
    p1.constant = 1.0f;
    p2.constant = 2.0f;
    ITilePostPass* both[] = { &p1, &p2 };
    ITilePostPass* one[] = { &p1 };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(both, 2)));
    const uint64_t h2 = bw.WorldHash();

    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(one, 1)));
    EXPECT_NE(bw.WorldHash(), h2);
    EXPECT_EQ(bw.WorldHash(), FreshWorldHash(w, kTile, 3.0f, 1.0f));

    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}));
    EXPECT_EQ(bw.WorldHash(), bw.Fields().Hash());
    BakedFields plain;
    ASSERT_TRUE(Bake(w.inputs, w.owner, w.params, plain));
    ExpectSameBytes(bw.Fields(), plain, "no passes");

    const std::vector<uint16_t> ids = w.ChangeCells(5, 3);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 5, ex));
    const uint32_t beginsBefore = p1.rebakeBeginCount;
    bw.Commit();
    ASSERT_TRUE(Bake(w.inputs, w.owner, w.params, plain));
    ExpectSameBytes(bw.Fields(), plain, "no passes rebake");
    EXPECT_EQ(p1.commitCount, 0u);
    EXPECT_EQ(p2.commitCount, 0u);
    EXPECT_EQ(p1.rebakeBeginCount, beginsBefore);
}

TEST(CellFieldBakeExhaustive, RebakeBeginToleratesDuplicateOutOfRangeAndNoOwnerIds)
{
    World w(kSmall, 1, kBakeT);
    SerialExecutor ex;
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));

    const std::vector<uint16_t> real = w.ChangeCells(5, 3);
    std::vector<uint16_t> messy = real;
    messy.insert(messy.end(), real.begin(), real.end());   // duplicates
    messy.push_back(kNoOwner);
    messy.push_back(60000);
    messy.push_back(static_cast<uint16_t>(w.w * w.h));       // first id past the grid
    messy.push_back(real[0]);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, messy.data(), static_cast<uint32_t>(messy.size()), ex));
    bw.Commit();
    EXPECT_EQ(bw.WorldHash(), FreshWorldHash(w, kTile));
}

TEST(CellFieldBakeExhaustive, RebakeBeginWithOnlyInvalidIdsIsANoOpAndKeepsPassesConsistent)
{
    World w(kSmall, 1, kBakeT);
    SerialExecutor ex;
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
    const uint64_t before = bw.WorldHash();
    const uint16_t bad[] = { kNoOwner, 60000, kNoOwner };
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, bad, 3, ex));
    EXPECT_FALSE(bw.HasPending());
    EXPECT_EQ(bw.LastRebakeTileCount(), 0u);
    EXPECT_FALSE(pass.PendingMode());
    EXPECT_EQ(bw.WorldHash(), before);
    EXPECT_EQ(bw.Commit().w, 0u);
}

TEST(CellFieldBakeExhaustive, ManyRebakeCommitAndDiscardCyclesStayEqualToFreshBake)
{
    World w(kSmall, 1, kBakeT);
    ThreadedTestExecutor ex(4);
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
    uint32_t commits = 0, discards = 0;
    for (uint32_t cycle = 0; cycle < 20; ++cycle)
    {
        const std::vector<uint8_t> prim = w.prim, sec = w.sec;
        const std::vector<float> l0 = w.layer[0], l2 = w.layer[2];
        const std::vector<uint16_t> ids = w.ChangeCells(1 + cycle % 4, 100 + cycle, cycle % 3 == 0 ? 8 : 0);
        ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), static_cast<uint32_t>(ids.size()), ex)) << cycle;
        if (cycle % 2 == 0)
        {
            bw.Commit();
            ++commits;
        }
        else
        {
            bw.DiscardPending();
            ++discards;
            std::copy(prim.begin(), prim.end(), w.prim.begin());   // the discarded edit never happened
            std::copy(sec.begin(), sec.end(), w.sec.begin());
            std::copy(l0.begin(), l0.end(), w.layer[0].begin());
            std::copy(l2.begin(), l2.end(), w.layer[2].begin());
        }
        ASSERT_FALSE(bw.HasPending()) << cycle;
        ASSERT_EQ(bw.WorldHash(), FreshWorldHash(w, kTile)) << "cycle " << cycle;
    }
    EXPECT_EQ(pass.commitCount, commits);
    EXPECT_EQ(pass.discardCount, discards);
    EXPECT_EQ(pass.rebakeBeginCount, 20u);
    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), 0.0);
    EXPECT_EQ(GaugeValue("cfb.resident_bytes"), static_cast<double>(bw.Fields().ByteSize()));
}

TEST(CellFieldBakeExhaustive, DestroyingWorldWithPendingTilesAndBegunPassesIsClean)
{
    World w(kSmall, 1, kBakeT);
    ThreadedTestExecutor ex(4);
    TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    {
        BakedWorld bw;
        ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
        const std::vector<uint16_t> ids = w.ChangeCells(8, 4);
        ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 8, ex));
        ASSERT_TRUE(bw.HasPending());
    }   // destroyed with pending tiles and a begun pass
    BakedWorld again;
    ASSERT_TRUE(again.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));   // the pass is reusable
    EXPECT_EQ(again.WorldHash(), FreshWorldHash(w, kTile));
}

TEST(CellFieldBakeExhaustive, NeverBakedWorldIsInertAndCrashFree)
{
    World w(kSmall, 1, kBakeT);
    SerialExecutor ex;
    BakedWorld bw;
    const double pendingGauge = GaugeValue("cfb.pending_tiles");
    const uint16_t cell = 3;
    EXPECT_FALSE(bw.HasPending());
    EXPECT_EQ(bw.PendingTileCount(), 0u);
    EXPECT_EQ(bw.PendingTile(0), nullptr);
    EXPECT_EQ(bw.Commit().w, 0u);
    bw.DiscardPending();
    EXPECT_FALSE(bw.RebakeBegin(w.inputs, &cell, 1, ex));
    EXPECT_FALSE(bw.RebakeBegin(w.inputs, nullptr, 0, ex));
    EXPECT_FALSE(bw.RebakeAll(w.inputs, w.params, ex));
    EXPECT_EQ(bw.Fields().ByteSize(), 0u);
    EXPECT_EQ(bw.WorldHash(), bw.Fields().Hash());
    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), pendingGauge);
}

// ---- post-pass list edges ----

TEST(CellFieldBakeExhaustive, InvalidPostPassListsAreRejectedNotDereferenced)
{
    World w(kSmall, 1, kBakeT);
    SerialExecutor ex;
    TestTilePostPass pass;
    ITilePostPass* withNull[] = { &pass, nullptr };
    ITilePostPass* leadingNull[] = { nullptr };
    PostPassList nullArray;
    nullArray.passes = nullptr;
    nullArray.count = 3;

    EXPECT_FALSE(List(withNull, 2).IsValid());
    EXPECT_FALSE(List(leadingNull, 1).IsValid());
    EXPECT_FALSE(nullArray.IsValid());
    EXPECT_TRUE(List(withNull, 1).IsValid());
    EXPECT_TRUE(PostPassList().IsValid());

    BakedFields out;
    EXPECT_FALSE(BakeWorld(w.inputs, w.owner, w.params, kTile, ex, ProgressFn(), out, List(withNull, 2)));
    EXPECT_EQ(out.rect.w, 0u);
    EXPECT_FALSE(BakeWorld(w.inputs, w.owner, w.params, kTile, ex, ProgressFn(), out, nullArray));
    EXPECT_FALSE(BakeWorld(w.inputs, w.owner, w.params, kTile, ex, ProgressFn(), out, List(leadingNull, 1)));
    EXPECT_EQ(pass.runCount.load(), 0u);

    // A rejected Bake keeps the previous world and pending set.
    BakedWorld bw;
    ITilePostPass* good[] = { &pass };
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(good, 1)));
    const std::vector<uint16_t> ids = w.ChangeCells(3, 2);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 3, ex));
    const uint64_t live = bw.Fields().Hash();
    const uint32_t pending = bw.PendingTileCount();
    EXPECT_FALSE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, ProgressFn(), List(withNull, 2)));
    EXPECT_FALSE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, ProgressFn(), nullArray));
    EXPECT_EQ(bw.Fields().Hash(), live);
    EXPECT_EQ(bw.PendingTileCount(), pending);
    EXPECT_TRUE(pass.PendingMode());
    bw.Commit();
    EXPECT_EQ(bw.WorldHash(), FreshWorldHash(w, kTile));

    // Aggregates skip null entries instead of crashing.
    EXPECT_EQ(List(withNull, 2).TotalExtraBytesPerTexel(), pass.extraBytes);
    EXPECT_EQ(nullArray.TotalExtraBytesPerTexel(), 0u);
    EXPECT_EQ(nullArray.MaxInfluenceRadius(), 0.0f);
    EXPECT_EQ(List(withNull, 2).MaxInfluenceRadius(), pass.radius);
    ResolutionPolicy policy;
    EXPECT_EQ(ChooseTexelsPerUnit(400.0f, 400.0f, 2, nullArray, policy), ChooseTexelsPerUnit(400.0f, 400.0f, 2, 0u, policy));
}

TEST(CellFieldBakeExhaustive, ZeroRadiusZeroExtraBytesPassIsNeutralToPolicyAndRect)
{
    World w(kSmall, 1, kBakeT);
    SerialExecutor ex;
    TestTilePostPass pass;
    pass.radius = 0.0f;
    pass.extraBytes = 0;
    ITilePostPass* arr[] = { &pass };
    ResolutionPolicy policy;
    EXPECT_EQ(ChooseTexelsPerUnit(400.0f, 400.0f, 2, List(arr, 1), policy), ChooseTexelsPerUnit(400.0f, 400.0f, 2, 0u, policy));
    EXPECT_EQ(List(arr, 1).MaxInfluenceRadius(), 0.0f);

    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
    const std::vector<uint16_t> ids = w.ChangeCells(2, 6, 6);
    const TexelRect r = AffectedRect(w.owner, w.params, ids.data(), 2);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 2, ex));
    uint32_t expected = 0;
    for (uint32_t i = 0; i < bw.TileGrid().Count(); ++i)
    {
        const TexelRect t = TileRect(bw.TileGrid(), bw.TexelGridSize(), TileKeyFromIndex(bw.TileGrid(), i));
        if (r.x < t.x + t.w && t.x < r.x + r.w && r.y < t.y + t.h && t.y < r.y + r.h) ++expected;
    }
    EXPECT_EQ(bw.LastRebakeTileCount(), expected);
    bw.Commit();
    EXPECT_EQ(bw.WorldHash(), FreshWorldHash(w, kTile, 0.0f));
}

TEST(CellFieldBakeExhaustive, PassHashThatChangesOnlyOnCommitIsFoldedIntoWorldHash)
{
    World w(kSmall, 1, kBakeT);
    SerialExecutor ex;
    GenerationPass pass;
    ITilePostPass* arr[] = { &pass };
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, {}, List(arr, 1)));
    const uint64_t h0 = bw.WorldHash();
    EXPECT_NE(h0, bw.Fields().Hash());

    const std::vector<uint16_t> ids = w.ChangeCells(1, 3);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 1, ex));
    EXPECT_EQ(bw.WorldHash(), h0);   // unchanged while pending
    bw.DiscardPending();
    EXPECT_EQ(bw.WorldHash(), h0);   // unchanged by Discard
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 1, ex));
    const uint64_t fieldsBefore = bw.Fields().Hash();
    bw.Commit();
    EXPECT_NE(bw.Fields().Hash(), fieldsBefore);
    EXPECT_NE(bw.WorldHash(), h0);   // changed by Commit through the pass hash
    EXPECT_EQ(pass.generation, 2u);
}

// ---- ResolutionPolicy edges ----

TEST(CellFieldBakeExhaustive, ResolutionInvertedRangeIsTreatedAsSwapped)
{
    ResolutionPolicy inverted;
    inverted.tMin = 14.0f;
    inverted.tMax = 4.0f;
    ResolutionPolicy normal;
    for (float extent : { 1.0f, 300.0f, 400.0f, 20000.0f })
    {
        const float t = ChooseTexelsPerUnit(extent, extent, 2, 0, inverted);
        EXPECT_GE(t, 4.0f);
        EXPECT_LE(t, 14.0f);
        EXPECT_EQ(t, ChooseTexelsPerUnit(extent, extent, 2, 0, normal)) << extent;
    }
}

TEST(CellFieldBakeExhaustive, ResolutionNonFiniteExtents)
{
    ResolutionPolicy policy;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    EXPECT_EQ(ChooseTexelsPerUnit(nan, 100.0f, 2, 0, policy), policy.tMax);
    EXPECT_EQ(ChooseTexelsPerUnit(100.0f, nan, 2, 0, policy), policy.tMax);
    EXPECT_EQ(ChooseTexelsPerUnit(nan, nan, 2, 0, policy), policy.tMax);
    EXPECT_EQ(ChooseTexelsPerUnit(inf, 100.0f, 2, 0, policy), policy.tMin);   // unbounded world: coarsest
    EXPECT_EQ(ChooseTexelsPerUnit(inf, inf, 2, 0, policy), policy.tMin);
    EXPECT_EQ(ChooseTexelsPerUnit(-inf, 100.0f, 2, 0, policy), policy.tMax);  // non-positive
}

TEST(CellFieldBakeExhaustive, ResolutionZeroScalarsMatchesFormula)
{
    ResolutionPolicy policy;
    const double bytesPerTexel = 9.0;   // no scalars, no extra
    const double expected = std::sqrt(static_cast<double>(policy.budgetBytes) / (bytesPerTexel * 400.0 * 400.0));
    ASSERT_GT(expected, policy.tMin);
    ASSERT_LT(expected, policy.tMax);
    EXPECT_NEAR(ChooseTexelsPerUnit(400.0f, 400.0f, 0, 0, policy), static_cast<float>(expected), 1e-4f);
}

TEST(CellFieldBakeExhaustive, ResolutionHugeByteCountsDoNotOverflow)
{
    ResolutionPolicy policy;
    const uint32_t big = std::numeric_limits<uint32_t>::max();
    // A 4 GiB per-texel pass cannot fit any budget: the coarsest resolution, not a wrapped-around small byte count.
    EXPECT_EQ(ChooseTexelsPerUnit(400.0f, 400.0f, 2, big, policy), policy.tMin);
    EXPECT_EQ(ChooseTexelsPerUnit(400.0f, 400.0f, 2, big - 8, policy), policy.tMin);   // 2*2 + 9 + big - 8 wraps to 4 in 32 bits
    EXPECT_EQ(ChooseTexelsPerUnit(400.0f, 400.0f, big, 0, policy), policy.tMin);
    EXPECT_EQ(ChooseTexelsPerUnit(400.0f, 400.0f, big, big, policy), policy.tMin);
    // Huge budget with a huge grid: still finite and clamped.
    ResolutionPolicy huge = policy;
    huge.budgetBytes = std::numeric_limits<size_t>::max();
    const float t = ChooseTexelsPerUnit(400.0f, 400.0f, 2, 0, huge);
    EXPECT_EQ(t, huge.tMax);
}

// ---- AffectedRect edges ----

TEST(CellFieldBakeExhaustive, AffectedRectNonFiniteWarpIsConservativeWholeGrid)
{
    World w(kSmall, 1, kBakeT);
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(w.owner, w.params, tg));
    const uint16_t cell = 1000;
    for (float amp : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                       -std::numeric_limits<float>::infinity() })
    {
        BakeParams p = w.params;
        p.warpAmplitude = amp;
        const TexelRect r = AffectedRect(w.owner, p, &cell, 1);
        EXPECT_EQ(r.x, 0u);
        EXPECT_EQ(r.y, 0u);
        EXPECT_EQ(r.w, tg.width);
        EXPECT_EQ(r.h, tg.height);
        // No valid cell: still empty.
        const uint16_t none = kNoOwner;
        EXPECT_EQ(AffectedRect(w.owner, p, &none, 1).w, 0u);
    }
    const TexelRect inf = AffectedRect(w.owner, w.params, &cell, 1, std::numeric_limits<float>::infinity());
    EXPECT_EQ(inf.w, tg.width);
    const TexelRect nanMargin = AffectedRect(w.owner, w.params, &cell, 1, 0.0f, std::numeric_limits<float>::quiet_NaN());
    const TexelRect noMargin = AffectedRect(w.owner, w.params, &cell, 1, 0.0f, 0.0f);
    EXPECT_EQ(nanMargin.x, noMargin.x);   // NaN margin is ignored like a negative one
    EXPECT_EQ(nanMargin.w, noMargin.w);
}

TEST(CellFieldBakeExhaustive, AffectedRectNegativeWarpDilatesLikeItsMagnitude)
{
    World w(kSmall, 1, kBakeT);
    const uint16_t cell = 1000;
    for (float amp : { 0.5f, 1.5f, 3.0f })
    {
        BakeParams pos = w.params, neg = w.params;
        pos.warpAmplitude = amp;
        neg.warpAmplitude = -amp;
        const TexelRect a = AffectedRect(w.owner, pos, &cell, 1);
        const TexelRect b = AffectedRect(w.owner, neg, &cell, 1);
        EXPECT_EQ(a.x, b.x);
        EXPECT_EQ(a.y, b.y);
        EXPECT_EQ(a.w, b.w);
        EXPECT_EQ(a.h, b.h);
    }
}

TEST(CellFieldBakeExhaustive, AffectedRectAllCellsIsTheWholeGridAndDuplicatesChangeNothing)
{
    World w(kSmall, 1, kBakeT);
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(w.owner, w.params, tg));
    std::vector<uint16_t> all(w.w * w.h);
    std::iota(all.begin(), all.end(), static_cast<uint16_t>(0));
    const TexelRect r = AffectedRect(w.owner, w.params, all.data(), static_cast<uint32_t>(all.size()));
    EXPECT_EQ(r.x, 0u);
    EXPECT_EQ(r.y, 0u);
    EXPECT_EQ(r.w, tg.width);
    EXPECT_EQ(r.h, tg.height);

    const uint16_t one = 1500;
    const uint16_t dup[] = { one, one, one, one };
    const TexelRect a = AffectedRect(w.owner, w.params, &one, 1);
    const TexelRect b = AffectedRect(w.owner, w.params, dup, 4);
    EXPECT_EQ(a.x, b.x);
    EXPECT_EQ(a.y, b.y);
    EXPECT_EQ(a.w, b.w);
    EXPECT_EQ(a.h, b.h);

    // All cells through the incremental path: every tile pending, result equals a fresh bake.
    SerialExecutor ex;
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, ProgressFn()));
    const std::vector<uint16_t> ids = w.ChangeCells(40, 9);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, all.data(), static_cast<uint32_t>(all.size()), ex));
    EXPECT_EQ(bw.PendingTileCount(), bw.TileGrid().Count());
    bw.Commit();
    BakedFields fresh;
    ASSERT_TRUE(Bake(w.inputs, w.owner, w.params, fresh));
    ExpectSameBytes(bw.Fields(), fresh, "all cells");
}

// ---- observability of partial rebakes ----

TEST(CellFieldBakeExhaustive, TilesBakedGaugeFollowsTheLastRebakeNotTheWholeBake)
{
    World w(kSmall, 1, kBakeT);
    SerialExecutor ex;
    BakedWorld bw;
    ASSERT_TRUE(bw.Bake(w.inputs, w.owner, w.params, kTile, ex, ProgressFn()));
    const uint32_t all = bw.TileGrid().Count();
    EXPECT_EQ(GaugeValue("cfb.tiles_baked"), static_cast<double>(all));

    const std::vector<uint16_t> ids = w.ChangeCells(1, 4, 4);
    ASSERT_TRUE(bw.RebakeBegin(w.inputs, ids.data(), 1, ex));
    const uint32_t few = bw.LastRebakeTileCount();
    ASSERT_GT(few, 0u);
    ASSERT_LT(few, all);
    EXPECT_EQ(GaugeValue("cfb.tiles_baked"), static_cast<double>(few));
    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), static_cast<double>(bw.PendingTileCount()));

    BakeParams np = w.params;
    np.warpAmplitude = 1.2f;
    ASSERT_TRUE(bw.RebakeAll(w.inputs, np, ex));
    EXPECT_EQ(GaugeValue("cfb.tiles_baked"), static_cast<double>(all));
    EXPECT_EQ(bw.LastRebakeTileCount(), all);
    bw.Commit();
    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), 0.0);
    EXPECT_EQ(GaugeValue("cfb.resident_bytes"), static_cast<double>(bw.Fields().ByteSize()));
}
