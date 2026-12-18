// TestCellFieldBakeObservability.cpp - CFB log channel and cfb.bake_ms / cfb.bake_bytes gauges

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>
#include <DiaCellFieldBake/Testing/TestTilePostPass.h>
#include <DiaCellFieldBake/CellFieldTiles.h>
#include <DiaCellFieldBake/BakeWorld.h>
#include <DiaCellFieldBake/BakedWorld.h>
#include <DiaObservation/Log/Logger.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaObservation/Testing/MockSink.h>
#include <DiaParallelExecutor/IParallelExecutor.h>

#include <cstring>
#include <functional>
#include <string>
#include <vector>

using namespace Dia::CellFieldBake;
using Dia::CellFieldBake::Testing::HexTestGrid;
using namespace Dia::Observation;

namespace
{
    constexpr uint32_t kW = 4;
    constexpr uint32_t kH = 3;

    class SerialExecutor : public Dia::ParallelExecutor::IParallelExecutor
    {
    public:
        void ParallelFor(uint32_t count, uint32_t minRange, const Dia::ParallelExecutor::RangeFn& fn) override
        {
            fn(0, count);
            mLastRangeCount = 1;
        }
        uint32_t GetLastRangeCount() const override { return mLastRangeCount; }

    private:
        mutable uint32_t mLastRangeCount = 1;
    };

    struct Fixture
    {
        HexTestGrid grid{ kW, kH };
        HexFlatTopOddQOwner owner{ kW, kH };
        std::vector<uint8_t> prim, sec;
        std::vector<float> layerA;
        const float* layers[1];
        float outside[1] = { 0.0f };
        BakeInputs inputs;
        BakeParams params;

        Fixture()
        {
            const size_t n = static_cast<size_t>(kW) * kH;
            prim.assign(n, 1); sec.assign(n, 0); layerA.assign(n, 0.5f);
            layers[0] = layerA.data();
            inputs.grid = &grid.desc;
            inputs.primaryClass = prim.data();
            inputs.secondaryClass = sec.data();
            inputs.scalarLayers = layers;
            inputs.outsideScalars = outside;
            inputs.scalarCount = 1;
            params.texelsPerUnit = 4.0f;
        }
    };

    struct LogCapture
    {
        Log::MockSink sink;
        Log::LogLevel savedLevel;

        LogCapture()
        {
            Log::Logger::Instance().RegisterThreadBuffer();
            Log::Logger::Instance().RegisterSink(&sink);
            savedLevel = Log::Logger::Instance().GetMinLevel();
            Log::Logger::Instance().SetMinLevel(Log::LogLevel::kInfo);
        }
        ~LogCapture()
        {
            Log::Logger::Instance().SetMinLevel(savedLevel);
            Log::Logger::Instance().UnregisterSink(&sink);
            Log::Logger::Instance().UnregisterThreadBuffer();
        }

        // Entries on channel CFB at `level` (after a synchronous drain).
        std::vector<std::string> Collect(Log::LogLevel level)
        {
            Log::Logger::Instance().FlushSync();
            std::vector<std::string> out;
            std::lock_guard<std::mutex> lock(sink.mutex);
            for (unsigned i = 0; i < sink.count; ++i)
            {
                const Log::LogEntry& e = sink.entries[i].entry;
                if (e.channel == Dia::Core::StringCRC("CFB") && e.level == level) out.push_back(e.message);
            }
            return out;
        }
    };

    double GaugeValue(const char* name)
    {
        Metric::Gauge* g = Metric::MetricRegistry::Instance().FindGauge(Dia::Core::StringCRC(name));
        return g ? g->Value() : -1.0;
    }
}

TEST(CellFieldBakeObservability, SuccessfulBakeLogsOneInfoWithSize)
{
    Fixture f;
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(f.owner, f.params, tg));
    LogCapture cap;
    BakedFields out;
    ASSERT_TRUE(Bake(f.inputs, f.owner, f.params, out));

    const auto infos = cap.Collect(Log::LogLevel::kInfo);
    ASSERT_EQ(infos.size(), 1u);
    const std::string expect = std::to_string(tg.width) + " x " + std::to_string(tg.height);
    EXPECT_NE(infos[0].find(expect), std::string::npos) << infos[0];
    EXPECT_NE(infos[0].find(std::to_string(out.ByteSize())), std::string::npos) << infos[0];
    EXPECT_TRUE(cap.Collect(Log::LogLevel::kError).empty());
}

TEST(CellFieldBakeObservability, MetricsHoldLastBake)
{
    Fixture f;
    BakedFields out;
    ASSERT_TRUE(Bake(f.inputs, f.owner, f.params, out));
    EXPECT_EQ(GaugeValue("cfb.bake_bytes"), static_cast<double>(out.ByteSize()));
    EXPECT_GE(GaugeValue("cfb.bake_ms"), 0.0);

    TexelRect r;
    r.x = 0; r.y = 0; r.w = 3; r.h = 2;
    BakedFields part;
    ASSERT_TRUE(BakeRegion(f.inputs, f.owner, f.params, r, part));
    EXPECT_EQ(GaugeValue("cfb.bake_bytes"), static_cast<double>(part.ByteSize()));
    EXPECT_NE(part.ByteSize(), out.ByteSize());
}

TEST(CellFieldBakeObservability, RejectedBakeRegionLogsErrorAndAllocatesNothing)
{
    Fixture f;
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(f.owner, f.params, tg));
    BakedFields good;
    ASSERT_TRUE(Bake(f.inputs, f.owner, f.params, good));
    const double bytesBefore = GaugeValue("cfb.bake_bytes");

    LogCapture cap;
    BakedFields out;
    TexelRect outside;
    outside.x = tg.width; outside.y = 0; outside.w = 1; outside.h = 1;
    EXPECT_FALSE(BakeRegion(f.inputs, f.owner, f.params, outside, out));
    EXPECT_EQ(out.ByteSize(), 0u);
    EXPECT_EQ(out.primary, nullptr);

    TexelRect empty;
    empty.x = 0; empty.y = 0; empty.w = 0; empty.h = 4;
    EXPECT_FALSE(BakeRegion(f.inputs, f.owner, f.params, empty, out));

    BakeInputs bad = f.inputs;
    bad.primaryClass = nullptr;
    TexelRect all;
    all.x = 0; all.y = 0; all.w = 1; all.h = 1;
    EXPECT_FALSE(BakeRegion(bad, f.owner, f.params, all, out));

    const auto errors = cap.Collect(Log::LogLevel::kError);
    ASSERT_EQ(errors.size(), 3u);
    EXPECT_NE(errors[0].find("outside"), std::string::npos) << errors[0];
    EXPECT_NE(errors[1].find("empty"), std::string::npos) << errors[1];
    EXPECT_NE(errors[2].find("null"), std::string::npos) << errors[2];
    EXPECT_TRUE(cap.Collect(Log::LogLevel::kInfo).empty());
    EXPECT_EQ(GaugeValue("cfb.bake_bytes"), bytesBefore);   // metrics only move on success
}

TEST(CellFieldBakeObservability, BakeWorldTilesBakedGauge)
{
    Fixture f;
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(f.owner, f.params, tg));
    SerialExecutor executor;

    BakedFields out;
    ASSERT_TRUE(BakeWorld(f.inputs, f.owner, f.params, 256, executor, nullptr, out));

    TileGridInfo info;
    ASSERT_TRUE(ComputeTileGrid(tg, 256, info));
    EXPECT_EQ(GaugeValue("cfb.tiles_baked"), static_cast<double>(info.Count()));

    // A finer tiling bakes more tiles and the gauge follows.
    ASSERT_TRUE(BakeWorld(f.inputs, f.owner, f.params, 8, executor, nullptr, out));
    ASSERT_TRUE(ComputeTileGrid(tg, 8, info));
    ASSERT_GT(info.Count(), 1u);
    EXPECT_EQ(GaugeValue("cfb.tiles_baked"), static_cast<double>(info.Count()));

    const double tileBakeMs = GaugeValue("cfb.tile_bake_ms");
    EXPECT_GE(tileBakeMs, 0.0);
}

TEST(CellFieldBakeObservability, BakedWorldBakeMetrics)
{
    Fixture f;
    SerialExecutor executor;

    BakedWorld world;
    ASSERT_TRUE(world.Bake(f.inputs, f.owner, f.params, 256, executor, nullptr));

    const double residentBytes = GaugeValue("cfb.resident_bytes");
    EXPECT_EQ(residentBytes, static_cast<double>(world.Fields().ByteSize()));

    const double pendingTiles = GaugeValue("cfb.pending_tiles");
    EXPECT_EQ(pendingTiles, 0.0);
}

TEST(CellFieldBakeObservability, RebakeBeginMetrics)
{
    Fixture f;
    SerialExecutor executor;

    BakedWorld world;
    ASSERT_TRUE(world.Bake(f.inputs, f.owner, f.params, 256, executor, nullptr));

    // Change a cell to trigger rebake
    std::vector<uint8_t> newPrim = f.prim;
    newPrim[0] = 2;  // Change first cell
    BakeInputs newInputs = f.inputs;
    newInputs.primaryClass = newPrim.data();

    std::vector<uint16_t> cells{ 0 };
    ASSERT_TRUE(world.RebakeBegin(newInputs, cells.data(), 1, executor));

    const double rebakeMs = GaugeValue("cfb.rebake_ms");
    EXPECT_GE(rebakeMs, 0.0);

    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), static_cast<double>(world.PendingTileCount()));
    EXPECT_GT(world.PendingTileCount(), 0u);
    EXPECT_EQ(GaugeValue("cfb.tiles_baked"), static_cast<double>(world.LastRebakeTileCount()));
}

TEST(CellFieldBakeObservability, CommitAndDiscardPendingMetrics)
{
    Fixture f;
    SerialExecutor executor;

    BakedWorld world;
    ASSERT_TRUE(world.Bake(f.inputs, f.owner, f.params, 256, executor, nullptr));

    // Change a cell to trigger rebake
    std::vector<uint8_t> newPrim = f.prim;
    newPrim[0] = 2;
    BakeInputs newInputs = f.inputs;
    newInputs.primaryClass = newPrim.data();

    std::vector<uint16_t> cells{ 0 };
    ASSERT_TRUE(world.RebakeBegin(newInputs, cells.data(), 1, executor));

    // Before commit, pending should be > 0
    double pendingBefore = GaugeValue("cfb.pending_tiles");
    EXPECT_GT(pendingBefore, 0.0);

    world.Commit();

    // After commit, pending should be 0
    double pendingAfter = GaugeValue("cfb.pending_tiles");
    EXPECT_EQ(pendingAfter, 0.0);

    // resident_bytes should equal the live world's ByteSize
    double residentBytes = GaugeValue("cfb.resident_bytes");
    EXPECT_EQ(residentBytes, static_cast<double>(world.Fields().ByteSize()));
}

namespace
{
    // Runs a hook after the first range so later tiles can be made to fail mid-bake.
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

    size_t CountContaining(const std::vector<std::string>& lines, const char* needle)
    {
        size_t n = 0;
        for (const std::string& l : lines)
            if (l.find(needle) != std::string::npos) ++n;
        return n;
    }

}

TEST(CellFieldBakeObservability, RebakeBeginAndRebakeAllLogOneInfoLineEach)
{
    Fixture f;
    SerialExecutor executor;
    BakedWorld world;
    ASSERT_TRUE(world.Bake(f.inputs, f.owner, f.params, 8, executor, nullptr));
    ASSERT_GT(world.TileGrid().Count(), 4u);

    std::vector<uint8_t> newPrim = f.prim;
    newPrim[0] = 2;
    BakeInputs newInputs = f.inputs;
    newInputs.primaryClass = newPrim.data();
    const uint16_t cell = 0;

    LogCapture cap;
    ASSERT_TRUE(world.RebakeBegin(newInputs, &cell, 1, executor));
    auto infos = cap.Collect(Log::LogLevel::kInfo);
    EXPECT_EQ(CountContaining(infos, "RebakeBegin"), 1u);
    EXPECT_EQ(CountContaining(infos, "RebakeAll"), 0u);

    BakeParams np = f.params;
    np.warpAmplitude = 1.2f;
    ASSERT_TRUE(world.RebakeAll(newInputs, np, executor));
    infos = cap.Collect(Log::LogLevel::kInfo);
    EXPECT_EQ(CountContaining(infos, "RebakeAll"), 1u);
    EXPECT_NE(CountContaining(infos, std::to_string(world.TileGrid().Count()).c_str()), 0u);
    EXPECT_TRUE(cap.Collect(Log::LogLevel::kError).empty());
}

TEST(CellFieldBakeObservability, RebakeAllSetsTilesBakedToEveryTileAndFailureLeavesGaugesAlone)
{
    Fixture f;
    SerialExecutor executor;
    BakedWorld world;
    ASSERT_TRUE(world.Bake(f.inputs, f.owner, f.params, 8, executor, nullptr));
    const uint32_t all = world.TileGrid().Count();
    ASSERT_GT(all, 4u);

    // A one-cell rebake sets tiles_baked to its own count; RebakeAll then sets it to every tile.
    std::vector<uint8_t> newPrim = f.prim;
    newPrim[0] = 2;
    BakeInputs newInputs = f.inputs;
    newInputs.primaryClass = newPrim.data();
    TexelGrid tg;
    ASSERT_TRUE(ComputeTexelGrid(f.owner, f.params, tg));
    const uint16_t cell = 0;
    ASSERT_TRUE(world.RebakeBegin(newInputs, &cell, 1, executor));
    EXPECT_EQ(GaugeValue("cfb.tiles_baked"), static_cast<double>(world.LastRebakeTileCount()));
    world.DiscardPending();

    BakeParams np = f.params;
    np.warpAmplitude = 1.2f;
    ASSERT_TRUE(world.RebakeAll(f.inputs, np, executor));
    EXPECT_EQ(GaugeValue("cfb.tiles_baked"), static_cast<double>(all));
    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), static_cast<double>(all));
    EXPECT_GT(GaugeValue("cfb.resident_bytes"), static_cast<double>(world.Fields().ByteSize()));

    // Failed rebakes (no passes): gauges unchanged, pending kept.
    const double tiles = GaugeValue("cfb.tiles_baked");
    const double pending = GaugeValue("cfb.pending_tiles");
    const double resident = GaugeValue("cfb.resident_bytes");
    BakeInputs bad = f.inputs;
    SabotageExecutor sab;
    sab.afterFirst = [&] { bad.primaryClass = nullptr; };
    EXPECT_FALSE(world.RebakeAll(bad, np, sab));
    BakeInputs bad2 = f.inputs;
    SabotageExecutor sab2;
    sab2.afterFirst = [&] { bad2.primaryClass = nullptr; };
    EXPECT_FALSE(world.RebakeBegin(bad2, &cell, 1, sab2));
    EXPECT_EQ(GaugeValue("cfb.tiles_baked"), tiles);
    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), pending);
    EXPECT_EQ(GaugeValue("cfb.resident_bytes"), resident);
    EXPECT_EQ(world.PendingTileCount(), all);

    // Discard returns every gauge to the live world.
    world.DiscardPending();
    EXPECT_EQ(GaugeValue("cfb.pending_tiles"), 0.0);
    EXPECT_EQ(GaugeValue("cfb.resident_bytes"), static_cast<double>(world.Fields().ByteSize()));
}

TEST(CellFieldBakeObservability, MidBakeFailureWithPassesLogsTheDroppedPendingSet)
{
    Fixture f;
    SerialExecutor executor;
    Dia::CellFieldBake::Testing::TestTilePostPass pass;
    ITilePostPass* arr[] = { &pass };
    PostPassList list;
    list.passes = arr;
    list.count = 1;
    BakedWorld world;
    ASSERT_TRUE(world.Bake(f.inputs, f.owner, f.params, 8, executor, nullptr, list));

    const uint16_t cell = 0;
    ASSERT_TRUE(world.RebakeBegin(f.inputs, &cell, 1, executor));
    const uint32_t pending = world.PendingTileCount();
    ASSERT_GT(pending, 1u);

    LogCapture cap;
    BakeInputs bad = f.inputs;
    SabotageExecutor sab;
    sab.afterFirst = [&] { bad.primaryClass = nullptr; };
    EXPECT_FALSE(world.RebakeBegin(bad, &cell, 1, sab));
    const auto errors = cap.Collect(Log::LogLevel::kError);
    EXPECT_EQ(CountContaining(errors, "dropped"), 1u);
    EXPECT_EQ(CountContaining(errors, std::to_string(pending).c_str()), 1u);
    EXPECT_FALSE(world.HasPending());
}

TEST(CellFieldBakeObservability, InvalidPostPassListLogsAnError)
{
    Fixture f;
    SerialExecutor executor;
    ITilePostPass* arr[] = { nullptr };
    PostPassList list;
    list.passes = arr;
    list.count = 1;
    LogCapture cap;
    BakedFields out;
    EXPECT_FALSE(BakeWorld(f.inputs, f.owner, f.params, 8, executor, nullptr, out, list));
    const auto errors = cap.Collect(Log::LogLevel::kError);
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_NE(errors[0].find("post-pass"), std::string::npos) << errors[0];
}
