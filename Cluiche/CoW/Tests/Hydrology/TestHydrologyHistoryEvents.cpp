// A5 Hydrology-Debug task 26: HydrologyHistoryEvents (tracked layers, the five events, caps, resets). ACs 9 to 16.
// Suite prefix HydrologyHistoryEvents. A recording sink stands in for the recorder, except in the AC 9 test.
#include <gtest/gtest.h>

#include <Shared/WorldSimNames.h>
#include <World/Hydrology/Debug/HydrologyHistoryEvents.h>
#include <World/Hydrology/Debug/HydrologyLayerSource.h>

#include <DiaCellHistory/CellHistoryRecorder.h>
#include <DiaCellHistory/Testing/HistoryTestRig.h>
#include <DiaCellHistory/Testing/StubGrid.h>
#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaCellLayers/Testing/LogCapture.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaGeometry2D/Grid/HexTopology.h>

#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace
{
using namespace CoW::Hydrology;
using Dia::CellHistory::EmitResult;
using Dia::CellHistory::HistoryEvent;

constexpr uint32_t kGW = 8;
constexpr uint32_t kGH = 6;
constexpr uint32_t kGN = kGW * kGH;

uint32_t Cell(uint32_t x, uint32_t y) { return y * kGW + x; }

struct Recorded
{
    std::string type;
    uint32_t cell = HistoryEvent::kNoCell;
    std::string payload;
    std::string text;
    Json::Value json;
};

class RecordingSink : public IHydrologyEventSink
{
public:
    EmitResult Emit(const char* type, uint32_t cell, const char* payloadJson, const char* text) override
    {
        Recorded r;
        r.type = type;
        r.cell = cell;
        r.payload = payloadJson != nullptr ? payloadJson : "";
        r.text = text != nullptr ? text : "";
        Json::Reader reader;
        EXPECT_TRUE(reader.parse(r.payload, r.json, false)) << r.payload;
        EXPECT_LT(r.payload.size(), 1024u);
        EXPECT_LE(r.text.size(), 64u);
        events.push_back(r);
        return result;
    }
    std::vector<const Recorded*> Of(const char* type) const
    {
        std::vector<const Recorded*> out;
        for (const Recorded& e : events) { if (e.type == type) { out.push_back(&e); } }
        return out;
    }
    unsigned Count(const char* type) const { return static_cast<unsigned>(Of(type).size()); }
    std::vector<Recorded> events;
    EmitResult result = EmitResult::Ok;
};

// A hand-built world: rivers are cells with meanFlow 1; tests set flooded / riverFlow / ice / basin levels per week.
class HydrologyHistoryEventsTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        HydroEventConfig cfg;
        cfg.floodMinCells = 1;
        cfg.dryMinCells = 2;
        cfg.recordMargin = 0.05f;
        cfg.recordWarmupWeeks = 0;
        cfg.freezeUpFraction = 0.5f;
        events.SetConfig(cfg);
        events.SetEventSink(&sink);
        Resize(kGN, kGW, kGH);
        for (uint32_t i = 0; i < kBasins; ++i) { level[i] = 0.5f; capacity[i] = 10.0f; }
    }

    void Resize(uint32_t n, uint32_t w, uint32_t h)
    {
        width = w;
        height = h;
        flooded.assign(n, 0);
        riverFlow.assign(n, 0.0f);
        meanFlow.assign(n, 0.0f);
        ice.assign(n, 0.0f);
        regions.assign(n, 0);
    }

    HydrologyCommitView View()
    {
        HydrologyCommitView v;
        v.source = &token;
        v.width = width;
        v.height = height;
        v.week = ++week;
        v.stateReplaceCount = replaceCount;
        v.flooded = flooded.data();
        v.riverFlow = riverFlow.data();
        v.meanFlow = meanFlow.data();
        v.ice = ice.data();
        v.regionOf = regions.data();
        v.basinCount = basinCount;
        v.basinLevel = level;
        v.basinCapacity = capacity;
        v.floodBankfullFactor = 2.0f;
        v.floodMinFlow = 0.1f;
        v.lowFlowFraction = 0.1f;
        v.iceCrossingMin = 0.5f;
        return v;
    }
    void Commit() { events.OnCommit(View()); }

    void SetFlooded(const std::vector<uint32_t>& cells, float flow = 3.0f)
    {
        std::fill(flooded.begin(), flooded.end(), 0);
        std::fill(riverFlow.begin(), riverFlow.end(), 0.0f);
        for (uint32_t c : cells) { flooded[c] = 1; riverFlow[c] = flow; meanFlow[c] = 1.0f; }
    }

    // Cells of six disjoint horizontal runs (rows 0, 2, 4; a two-cell gap or a free row between runs): sizes 2, 4, 3, 3, 1, 5.
    static std::vector<std::vector<uint32_t>> SixSets()
    {
        std::vector<std::vector<uint32_t>> sets(6);
        for (uint32_t x = 0; x <= 1; ++x) { sets[0].push_back(Cell(x, 0)); }
        for (uint32_t x = 4; x <= 7; ++x) { sets[1].push_back(Cell(x, 0)); }
        for (uint32_t x = 0; x <= 2; ++x) { sets[2].push_back(Cell(x, 2)); }
        for (uint32_t x = 5; x <= 7; ++x) { sets[3].push_back(Cell(x, 2)); }
        sets[4].push_back(Cell(0, 4));
        for (uint32_t x = 3; x <= 7; ++x) { sets[5].push_back(Cell(x, 4)); }
        return sets;
    }

    static constexpr uint32_t kBasins = 6;
    HydrologyHistoryEvents events;
    RecordingSink sink;
    int token = 0;
    uint32_t width = kGW, height = kGH;
    uint64_t week = 0;
    uint32_t replaceCount = 0;
    std::vector<uint8_t> flooded;
    std::vector<float> riverFlow, meanFlow, ice;
    std::vector<uint32_t> regions;
    uint32_t basinCount = kBasins;
    float level[kBasins] = {};
    float capacity[kBasins] = {};
};

// ---- AC 9 re-expressed: tracked layers ----

TEST(HydrologyHistoryEventsLayers, TheFourTrackedLayerNamesAreHydroLayerIds)
{
    EXPECT_EQ(4u, kDefaultTrackedHydroLayerCount);
    const char* fields[] = {"river_flow", "soil_moisture", "flooded", "glacier"};
    for (uint32_t i = 0; i < 4; ++i)
    {
        EXPECT_STREQ(CoW::World::LayerId(CoW::World::kHydro, fields[i]).c_str(), kDefaultTrackedHydroLayers[i]);
        EXPECT_EQ(Dia::Core::StringCRC(kDefaultTrackedHydroLayers[i]), TrackedHydroLayers()[i]);
    }
}

TEST(HydrologyHistoryEventsLayers, EveryTrackedLayerIsOneOfTheEightViewableLayers)
{
    std::set<std::string> eight;
    for (uint32_t i = 0; i < kHydrologyFieldCount; ++i)
    {
        eight.insert(CoW::World::LayerId(CoW::World::kHydro, HydrologyFieldName(static_cast<HydrologyField>(i))).c_str());
    }
    ASSERT_EQ(8u, eight.size());
    for (uint32_t i = 0; i < kDefaultTrackedHydroLayerCount; ++i) { EXPECT_EQ(1u, eight.count(kDefaultTrackedHydroLayers[i])); }
}

// A real recorder over a stub grid holding exactly the eight hydro layers, and a fake sampling driver (the test calls Sample).
TEST(HydrologyHistoryEventsLayers, TrackedLayersHaveWorldAggregatesAndTheEventsNeverSample)
{
    Dia::CellHistory::Testing::StubGrid grid(kGW, kGH, "hex.flat.oddq");
    HistoryRig::SchemaSet schema;
    std::vector<std::string> entries;
    for (uint32_t i = 0; i < kHydrologyFieldCount; ++i)
    {
        const std::string id = CoW::World::LayerId(CoW::World::kHydro, HydrologyFieldName(static_cast<HydrologyField>(i))).c_str();
        grid.AddFloatLayer(id.c_str(), 1.0f, "hydro");
        entries.push_back(HistoryRig::FloatEntry(id.c_str(), 0.0, 100.0));
    }
    ASSERT_TRUE(schema.Load(entries));
    Dia::CellLayers::CellLayerRegistry registry;
    HistoryRig::RegisterWithKeys(grid, registry);
    Dia::CellHistory::HistoryConfig config;
    config.mGrid.SetText("test.stubgrid");
    config.mMaxAggregateLayers = 64;
    config.mCellBudgetMB = 10;
    config.mAggregateBudgetMB = 10;
    config.mEventBudgetMB = 10;
    Dia::CellHistory::CellHistoryRecorder recorder(registry, schema.service.get(), config, 1);
    uint32_t tick = 0;
    auto sample = [&]() {
        Dia::CellHistory::SampleInfo info;
        info.tick = tick++;
        info.label = "week";
        return recorder.Sample(info);
    };
    sample();
    Dia::CellHistory::CellHistoryRecorder::TrackResult tr;
    ASSERT_TRUE(recorder.Track(TrackedHydroLayers(), kDefaultTrackedHydroLayerCount, tr)) << tr.mError;
    const uint32_t last = sample().mSample;

    EXPECT_EQ(8u, recorder.RecordedLayerCount());   // no history layers beyond the eight
    for (uint32_t i = 0; i < kDefaultTrackedHydroLayerCount; ++i)
    {
        Dia::CellHistory::AggregateStats stats;
        EXPECT_TRUE(recorder.IsTracked(TrackedHydroLayers()[i])) << kDefaultTrackedHydroLayers[i];
        EXPECT_TRUE(recorder.Aggregate(last, TrackedHydroLayers()[i], Dia::CellHistory::AggregateStore::WorldGroup(), stats))
            << kDefaultTrackedHydroLayers[i];
    }
    EXPECT_FALSE(recorder.IsTracked(Dia::Core::StringCRC("hydro.passability")));

    // Emitting through the recorder adapter never samples.
    RecorderEventSink recorderSink(recorder);
    HydrologyHistoryEvents ev;
    ev.SetEventSink(&recorderSink);
    HydroEventConfig cfg;
    cfg.floodMinCells = 1;
    ev.SetConfig(cfg);
    std::vector<uint8_t> fl(kGN, 0);
    std::vector<float> zero(kGN, 0.0f);
    fl[3] = 1;
    HydrologyCommitView v;
    int token = 0;
    v.source = &token;
    v.width = kGW;
    v.height = kGH;
    v.week = 1;
    v.flooded = fl.data();
    v.riverFlow = zero.data();
    v.meanFlow = zero.data();
    v.ice = zero.data();
    const uint32_t samplesBefore = recorder.SampleCount();
    ev.OnCommit(v);
    EXPECT_EQ(samplesBefore, recorder.SampleCount());
    const uint32_t after = sample().mSample;   // the driver samples; the event is then committed to that sample
    EXPECT_EQ(1u, recorder.Events(0, after).Count());
}

// AC 9, scalar half. The recorder API has no way to enumerate scalar series (only per-layer world aggregates, cell windows and
// events), so the honest check is: the recorder holds exactly the eight layers, tracks exactly the four, and a multi-week run of
// OnCommit adds no samples and no tracked or recorded entries (nothing scalar-shaped is registered through the events path).
TEST(HydrologyHistoryEventsLayers, HistoryTracksNoScalarSeriesAndEventsAddNoSamplesOrSeries)
{
    Dia::CellHistory::Testing::StubGrid grid(kGW, kGH, "hex.flat.oddq");
    HistoryRig::SchemaSet schema;
    std::vector<std::string> entries;
    for (uint32_t i = 0; i < kHydrologyFieldCount; ++i)
    {
        const std::string id = CoW::World::LayerId(CoW::World::kHydro, HydrologyFieldName(static_cast<HydrologyField>(i))).c_str();
        grid.AddFloatLayer(id.c_str(), 1.0f, "hydro");
        entries.push_back(HistoryRig::FloatEntry(id.c_str(), 0.0, 100.0));
    }
    ASSERT_TRUE(schema.Load(entries));
    Dia::CellLayers::CellLayerRegistry registry;
    HistoryRig::RegisterWithKeys(grid, registry);
    Dia::CellHistory::HistoryConfig config;
    config.mGrid.SetText("test.stubgrid");
    config.mMaxAggregateLayers = 64;
    config.mCellBudgetMB = 10;
    config.mAggregateBudgetMB = 10;
    config.mEventBudgetMB = 10;
    Dia::CellHistory::CellHistoryRecorder recorder(registry, schema.service.get(), config, 1);
    Dia::CellHistory::SampleInfo info;
    info.tick = 0;
    info.label = "week";
    recorder.Sample(info);
    Dia::CellHistory::CellHistoryRecorder::TrackResult tr;
    ASSERT_TRUE(recorder.Track(TrackedHydroLayers(), kDefaultTrackedHydroLayerCount, tr)) << tr.mError;

    Dia::CellHistory::CellHistoryRecorder::HistoryStatus before;
    recorder.BuildStatus(before);
    EXPECT_EQ(kDefaultTrackedHydroLayerCount, before.mTrackedCount);
    EXPECT_EQ(8u, before.mRecordedLayers);

    RecorderEventSink recorderSink(recorder);
    HydrologyHistoryEvents ev;
    ev.SetEventSink(&recorderSink);
    HydroEventConfig cfg;
    cfg.floodMinCells = 1;
    ev.SetConfig(cfg);
    std::vector<uint8_t> fl(kGN, 0);
    std::vector<float> zero(kGN, 0.0f);
    int token = 0;
    for (uint32_t week = 1; week <= 12; ++week)
    {
        fl[3] = (week % 2 == 0) ? 1 : 0;
        HydrologyCommitView v;
        v.source = &token;
        v.width = kGW;
        v.height = kGH;
        v.week = week;
        v.flooded = fl.data();
        v.riverFlow = zero.data();
        v.meanFlow = zero.data();
        v.ice = zero.data();
        ev.OnCommit(v);
    }

    Dia::CellHistory::CellHistoryRecorder::HistoryStatus afterStatus;
    recorder.BuildStatus(afterStatus);
    EXPECT_EQ(before.mSampleCount, afterStatus.mSampleCount);
    EXPECT_EQ(before.mTrackedCount, afterStatus.mTrackedCount);
    EXPECT_EQ(before.mRecordedLayers, afterStatus.mRecordedLayers);
    // Series exist only per tracked layer; a scalar-style name is neither tracked nor recorded.
    EXPECT_FALSE(recorder.IsTracked(Dia::Core::StringCRC("hydro.total_surface_water")));
}

// ---- AC 12: floods ----

TEST_F(HydrologyHistoryEventsTest, FloodStartsOnceAndEndsOnce)
{
    SetFlooded({Cell(1, 1), Cell(2, 1), Cell(3, 1)});
    riverFlow[Cell(2, 1)] = 4.0f;   // ratio 4 / (2 * 1) = 2 at the anchor
    Commit();
    ASSERT_EQ(1u, sink.Count(HydroEventType::kFloodStart));
    const Recorded& s = *sink.Of(HydroEventType::kFloodStart)[0];
    EXPECT_EQ(Cell(2, 1), s.cell);
    EXPECT_EQ("{\"id\":1,\"size\":3,\"anchor\":" + std::to_string(Cell(2, 1)) + ",\"peakRatio\":2}", s.payload);

    Commit();   // still flooded: nothing new
    EXPECT_EQ(1u, sink.Count(HydroEventType::kFloodStart));
    EXPECT_EQ(0u, sink.Count(HydroEventType::kFloodEnd));

    SetFlooded({});
    Commit();
    ASSERT_EQ(1u, sink.Count(HydroEventType::kFloodEnd));
    const Recorded& e = *sink.Of(HydroEventType::kFloodEnd)[0];
    EXPECT_EQ(HistoryEvent::kNoCell, e.cell);
    EXPECT_EQ("{\"id\":1,\"weeks\":2,\"peakSize\":3}", e.payload);
    Commit();
    EXPECT_EQ(1u, sink.Count(HydroEventType::kFloodEnd));
    EXPECT_EQ(1u, sink.Count(HydroEventType::kFloodStart));
}

// ---- AC 13: dry rivers ----

TEST_F(HydrologyHistoryEventsTest, ADryRiverIsReportedOncePerEpisode)
{
    for (uint32_t x = 0; x < 4; ++x) { meanFlow[Cell(x, 1)] = 1.0f; regions[Cell(x, 1)] = 5; }
    for (uint32_t x = 0; x < 4; ++x) { riverFlow[Cell(x, 1)] = 0.0f; }
    Commit();
    ASSERT_EQ(1u, sink.Count(HydroEventType::kRiverDry));
    const Recorded& r = *sink.Of(HydroEventType::kRiverDry)[0];
    EXPECT_EQ(Cell(0, 1), r.cell);
    EXPECT_EQ("{\"id\":1,\"size\":4,\"anchor\":" + std::to_string(Cell(0, 1)) + ",\"region\":5}", r.payload);
    Commit();
    Commit();
    EXPECT_EQ(1u, sink.Count(HydroEventType::kRiverDry));   // same episode

    for (uint32_t x = 0; x < 4; ++x) { riverFlow[Cell(x, 1)] = 1.0f; }
    Commit();
    for (uint32_t x = 0; x < 4; ++x) { riverFlow[Cell(x, 1)] = 0.0f; }
    Commit();
    EXPECT_EQ(2u, sink.Count(HydroEventType::kRiverDry));   // a new episode
}

// ---- AC 14: lake records ----

TEST_F(HydrologyHistoryEventsTest, ALakeRecordIsReportedOnce)
{
    Commit();                  // baseline
    EXPECT_EQ(0u, sink.Count(HydroEventType::kLakeRecord));
    level[0] = 0.75f;
    Commit();
    ASSERT_EQ(1u, sink.Count(HydroEventType::kLakeRecord));
    EXPECT_EQ("{\"basin\":0,\"level\":0.75,\"kind\":\"high\",\"previous\":0.5}", sink.Of(HydroEventType::kLakeRecord)[0]->payload);
    EXPECT_EQ(HistoryEvent::kNoCell, sink.Of(HydroEventType::kLakeRecord)[0]->cell);
    Commit();                  // same level: not a new record
    EXPECT_EQ(1u, sink.Count(HydroEventType::kLakeRecord));
    level[1] = 0.25f;
    Commit();
    ASSERT_EQ(2u, sink.Count(HydroEventType::kLakeRecord));
    EXPECT_EQ("{\"basin\":1,\"level\":0.25,\"kind\":\"low\",\"previous\":0.5}", sink.Of(HydroEventType::kLakeRecord)[1]->payload);
}

// ---- AC 15: freeze-up ----

TEST_F(HydrologyHistoryEventsTest, FreezeUpFiresOncePerCrossing)
{
    for (uint32_t x = 0; x < 4; ++x) { meanFlow[Cell(x, 1)] = 1.0f; riverFlow[Cell(x, 1)] = 1.0f; }
    Commit();
    EXPECT_EQ(0u, sink.Count(HydroEventType::kFreezeUp));
    for (uint32_t x = 0; x < 3; ++x) { ice[Cell(x, 1)] = 1.0f; }
    Commit();
    ASSERT_EQ(1u, sink.Count(HydroEventType::kFreezeUp));
    EXPECT_EQ("{\"riverFraction\":0.75,\"week\":2}", sink.Of(HydroEventType::kFreezeUp)[0]->payload);
    Commit();
    Commit();
    EXPECT_EQ(1u, sink.Count(HydroEventType::kFreezeUp));
}

// ---- AC 16: caps ----

TEST_F(HydrologyHistoryEventsTest, FloodsAreCappedAtFourLargestFirstAndTheRestCounted)
{
    std::vector<uint32_t> all;
    for (const auto& s : SixSets()) { all.insert(all.end(), s.begin(), s.end()); }
    SetFlooded(all);
    Commit();
    const auto starts = sink.Of(HydroEventType::kFloodStart);
    ASSERT_EQ(4u, starts.size());
    const unsigned expectedSizes[4] = {5, 4, 3, 3};
    for (uint32_t i = 0; i < 4; ++i) { EXPECT_EQ(expectedSizes[i], starts[i]->json["size"].asUInt()) << i; }
    EXPECT_EQ(2u, events.EventsDropped());
    EXPECT_EQ(2u, events.LastEventsDropped());
    Commit();   // nothing new: nothing more dropped
    EXPECT_EQ(2u, events.EventsDropped());
    EXPECT_EQ(0u, events.LastEventsDropped());
}

TEST_F(HydrologyHistoryEventsTest, DryRiversAreCappedAtFourLargestFirst)
{
    for (const auto& s : SixSets()) { for (uint32_t c : s) { meanFlow[c] = 1.0f; } }
    // the size-1 set is below dry_min_cells (2): five qualify, four are kept
    Commit();
    const auto dry = sink.Of(HydroEventType::kRiverDry);
    ASSERT_EQ(4u, dry.size());
    const unsigned expectedSizes[4] = {5, 4, 3, 3};
    for (uint32_t i = 0; i < 4; ++i) { EXPECT_EQ(expectedSizes[i], dry[i]->json["size"].asUInt()) << i; }
    EXPECT_EQ(1u, events.EventsDropped());
}

TEST_F(HydrologyHistoryEventsTest, LakeRecordsAreCappedAtFourLargestMoveFirst)
{
    Commit();   // baseline at 0.5 for six basins
    for (uint32_t i = 0; i < kBasins; ++i) { level[i] = 0.5f + 0.25f * static_cast<float>(i + 1); }
    Commit();
    const auto rec = sink.Of(HydroEventType::kLakeRecord);
    ASSERT_EQ(4u, rec.size());
    const unsigned expectedBasins[4] = {5, 4, 3, 2};
    for (uint32_t i = 0; i < 4; ++i) { EXPECT_EQ(expectedBasins[i], rec[i]->json["basin"].asUInt()) << i; }
    EXPECT_EQ(2u, events.EventsDropped());
}

// ---- AC 10, 11: no totals event ----

TEST_F(HydrologyHistoryEventsTest, OnlyTheFiveEventTypesAreEverEmittedAndNeverHydroTotals)
{
    for (uint32_t x = 0; x < 4; ++x) { meanFlow[Cell(x, 1)] = 1.0f; }
    for (uint32_t w = 0; w < 12; ++w)
    {
        SetFlooded(w % 4 < 2 ? std::vector<uint32_t>{Cell(5, 3), Cell(6, 3)} : std::vector<uint32_t>{});
        for (uint32_t x = 0; x < 4; ++x) { riverFlow[Cell(x, 1)] = (w % 3 == 0) ? 0.0f : 1.0f; ice[Cell(x, 1)] = (w % 5 < 3) ? 1.0f : 0.0f; }
        level[0] = 0.5f + 0.1f * static_cast<float>(w % 4);
        Commit();
    }
    const std::set<std::string> allowed = {HydroEventType::kFloodStart, HydroEventType::kFloodEnd, HydroEventType::kRiverDry,
                                           HydroEventType::kLakeRecord, HydroEventType::kFreezeUp};
    EXPECT_FALSE(sink.events.empty());
    for (const Recorded& e : sink.events)
    {
        EXPECT_EQ(1u, allowed.count(e.type)) << e.type;
        EXPECT_NE("hydro.totals", e.type);
    }
    EXPECT_EQ(12u, events.AppliedWeeks());
}

// ---- resets ----

TEST_F(HydrologyHistoryEventsTest, ANewWorldRestartsEpisodeIds)
{
    SetFlooded({Cell(1, 1), Cell(2, 1)});
    Commit();
    SetFlooded({});
    Commit();   // episode 1 ends
    SetFlooded({Cell(1, 1), Cell(2, 1)});
    Commit();   // episode 2
    ASSERT_EQ(2u, sink.Count(HydroEventType::kFloodStart));
    EXPECT_EQ(2u, sink.Of(HydroEventType::kFloodStart)[1]->json["id"].asUInt());

    int otherWorld = 0;
    HydrologyCommitView v = View();
    v.source = &otherWorld;
    events.OnCommit(v);   // a new source: the flooded set is a fresh episode with id 1, no end for the old one
    ASSERT_EQ(3u, sink.Count(HydroEventType::kFloodStart));
    EXPECT_EQ(1u, sink.Of(HydroEventType::kFloodStart)[2]->json["id"].asUInt());
    EXPECT_EQ(1u, sink.Count(HydroEventType::kFloodEnd));
}

TEST_F(HydrologyHistoryEventsTest, ALoadResetsEveryDetector)
{
    SetFlooded({Cell(1, 1), Cell(2, 1)});
    Commit();
    Commit();
    ASSERT_EQ(1u, sink.Count(HydroEventType::kFloodStart));
    level[0] = 0.75f;
    Commit();
    ASSERT_EQ(1u, sink.Count(HydroEventType::kLakeRecord));

    ++replaceCount;   // a load replaced the committed state
    level[0] = 0.9f;
    Commit();
    EXPECT_EQ(2u, sink.Count(HydroEventType::kFloodStart));   // forgot last week's flood: a fresh episode, id 1 again
    EXPECT_EQ(1u, sink.Of(HydroEventType::kFloodStart)[1]->json["id"].asUInt());
    EXPECT_EQ(1u, sink.Count(HydroEventType::kLakeRecord));   // this week is only the new baseline
    level[0] = 1.0f;
    Commit();
    EXPECT_EQ(2u, sink.Count(HydroEventType::kLakeRecord));
}

TEST_F(HydrologyHistoryEventsTest, AGridSizeChangeResetsAndRebuildsTheDetectors)
{
    SetFlooded({Cell(1, 1), Cell(2, 1)});
    Commit();
    Resize(4 * 4, 4, 4);
    flooded[5] = 1;
    riverFlow[5] = 1.0f;
    meanFlow[5] = 1.0f;
    Commit();
    ASSERT_EQ(2u, sink.Count(HydroEventType::kFloodStart));
    EXPECT_EQ(1u, sink.Of(HydroEventType::kFloodStart)[1]->json["id"].asUInt());
    EXPECT_EQ(5u, sink.Of(HydroEventType::kFloodStart)[1]->cell);
}

TEST_F(HydrologyHistoryEventsTest, ResetWorldForgetsEpisodes)
{
    SetFlooded({Cell(1, 1), Cell(2, 1)});
    Commit();
    events.ResetWorld();
    Commit();   // same view: a fresh world starts the flood again
    EXPECT_EQ(2u, sink.Count(HydroEventType::kFloodStart));
}

// ---- failure paths ----

TEST_F(HydrologyHistoryEventsTest, ARefusedEmitLogsOneWarningPerWorld)
{
    Dia::CellLayers::Testing::LogCapture log("HYD");
    sink.result = EmitResult::PendingFull;
    const auto all = SixSets();
    std::vector<uint32_t> cells;
    for (const auto& s : all) { cells.insert(cells.end(), s.begin(), s.end()); }
    SetFlooded(cells);
    Commit();
    Commit();
    EXPECT_EQ(1u, log.Warnings("refused"));
    events.ResetWorld();
    Commit();
    EXPECT_EQ(2u, log.Warnings("refused"));
}

TEST_F(HydrologyHistoryEventsTest, NoSinkEmitsNothingAndLogsOneInfoPerWorld)
{
    Dia::CellLayers::Testing::LogCapture log("HYD");
    events.SetEventSink(nullptr);
    SetFlooded({Cell(1, 1)});
    Commit();
    Commit();
    EXPECT_TRUE(sink.events.empty());
    EXPECT_EQ(1u, log.Count(Dia::Observation::Log::LogLevel::kInfo, "no history event sink"));
}

TEST_F(HydrologyHistoryEventsTest, AViewWithMissingArraysIsSkippedWithOneWarning)
{
    Dia::CellLayers::Testing::LogCapture log("HYD");
    HydrologyCommitView v = View();
    v.flooded = nullptr;
    events.OnCommit(v);
    events.OnCommit(v);
    EXPECT_TRUE(sink.events.empty());
    EXPECT_EQ(1u, log.Warnings("missing array"));
}

// Task 32: a 0 x 0 commit view (no world) is skipped with one Warning per world and never reaches the detectors, whose
// HexTopology needs at least 1 x 1; a following real view works.
TEST_F(HydrologyHistoryEventsTest, AZeroByZeroViewIsSkippedWithOneWarningAndALaterRealViewStillWorks)
{
    Dia::CellLayers::Testing::LogCapture log("HYD");
    HydrologyCommitView v = View();
    v.width = 0;
    v.height = 0;
    events.OnCommit(v);
    events.OnCommit(v);
    EXPECT_TRUE(sink.events.empty());
    EXPECT_EQ(1u, log.Warnings("0x0 grid"));
    SetFlooded({Cell(1, 1), Cell(2, 1)});
    Commit();
    EXPECT_EQ(1u, sink.Count("hydro.flood_start"));
}
}
