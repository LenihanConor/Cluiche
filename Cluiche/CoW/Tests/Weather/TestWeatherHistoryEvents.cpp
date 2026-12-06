// A4 Weather-Debug task 20: the four history events (weather.storm, storm_track, drought, drought_end) emitted from the
// stage's commit through an injected sink. ACs 22, 23, 27-31.
#include <gtest/gtest.h>

#include <Modules/WeatherDebug/WeatherHistoryEvents.h>
#include <Shared/Weather/Debug/PrecipitationHistoryAdapter.h>
#include <Shared/World/WorldSimNames.h>

#include <DiaCellHistory/CellHistoryRecorder.h>
#include <DiaCellHistory/Testing/StubGrid.h>
#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaObservation/Log/ISink.h>
#include <DiaObservation/Log/LogEntry.h>
#include <DiaObservation/Log/Logger.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>

#include <DiaCore/Json/external/json/json.h>

#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace
{
using CoW::WeatherDebug::IWeatherEventSink;
using CoW::WeatherDebug::WeatherCommitView;
using CoW::WeatherDebug::WeatherEventConfig;
using CoW::WeatherDebug::WeatherHistoryEvents;
using Dia::CellHistory::EmitResult;
using Dia::CellHistory::HistoryEvent;

constexpr uint32_t kWidth = 16;
constexpr uint32_t kHeight = 6;
constexpr uint32_t kCells = kWidth * kHeight;
constexpr uint32_t kRow2 = 2 * kWidth;

struct Recorded
{
    std::string type;
    uint32_t cell = HistoryEvent::kNoCell;
    std::string payload;
    std::string text;
    Json::Value json;
};

class RecordingSink : public IWeatherEventSink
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
        EXPECT_TRUE(r.json.isObject()) << r.payload;
        EXPECT_LT(r.payload.size(), 1024u) << "payload over 1 KB";
        EXPECT_LE(r.text.size(), 64u);
        events.push_back(r);
        return result;
    }
    unsigned Count(const char* type) const
    {
        unsigned n = 0;
        for (const Recorded& e : events) { if (e.type == type) { ++n; } }
        return n;
    }
    std::vector<const Recorded*> Of(const char* type) const
    {
        std::vector<const Recorded*> out;
        for (const Recorded& e : events) { if (e.type == type) { out.push_back(&e); } }
        return out;
    }
    std::vector<Recorded> events;
    EmitResult result = EmitResult::Ok;
};

class LogCounter : public Dia::Observation::Log::ISink
{
public:
    void OnLogEntry(const Dia::Observation::Log::LogEntry& e) override
    {
        if (strstr(e.message, "WTH") == nullptr) { return; }
        if (e.level == Dia::Observation::Log::LogLevel::kInfo)
        {
            if (strstr(e.message, "not tracked") != nullptr) { ++notTracked; }
            if (strstr(e.message, "no history event sink") != nullptr) { ++noSink; }
            if (strstr(e.message, "unavailable") != nullptr) { ++unavailable; }
        }
        if (e.level == Dia::Observation::Log::LogLevel::kWarning && strstr(e.message, "refused") != nullptr) { ++refused; }
    }
    const char* GetName() const override { return "WeatherHistoryEventsSink"; }
    unsigned notTracked = 0, noSink = 0, unavailable = 0, refused = 0;
};

class WeatherHistoryEventsTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.RegisterThreadBuffer();
        l.RegisterSink(&log);
        Dia::Geometry2D::HexTopology topo(static_cast<int>(kWidth), static_cast<int>(kHeight));
        neighbours.resize(kCells * 6);
        for (uint32_t c = 0; c < kCells; ++c)
        {
            for (uint32_t d = 0; d < 6; ++d) { neighbours[c * 6 + d] = topo.NeighbourAt(c, d); }
        }
        pressure.assign(kCells, 1.0f);
        precip.assign(kCells, 1.0f);
        regions.assign(kCells, 0);
        for (uint32_t c = 0; c < kCells; ++c) { regions[c] = c < 2 * kWidth ? 1 : (c < 4 * kWidth ? 2 : 0); }
        WeatherEventConfig cfg;
        cfg.droughtCadenceWeeks = 0;   // storm tests: drought off
        events.SetConfig(cfg);
        events.SetEventSink(&sink);
    }
    void TearDown() override
    {
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.FlushSync();
        l.UnregisterSink(&log);
        l.UnregisterThreadBuffer();
    }

    WeatherCommitView View()
    {
        WeatherCommitView v;
        v.source = &sourceToken;
        v.width = kWidth;
        v.height = kHeight;
        v.week = ++week;
        v.stateReplaceCount = replaceCount;
        v.pressure = pressure.data();
        v.precipitation = precip.data();
        v.neighbours = neighbours.data();
        return v;
    }
    void Commit() { events.OnCommit(View()); }
    void Calm() { pressure.assign(kCells, 1.0f); }
    // Low pressure on [first, last] of `row`.
    void Low(uint32_t row, uint32_t first, uint32_t last, float p = 0.2f)
    {
        for (uint32_t c = first; c <= last; ++c) { pressure[row * kWidth + c] = p; }
    }
    unsigned Infos(unsigned LogCounter::*field)
    {
        Dia::Observation::Log::Logger::Instance().FlushSync();
        return log.*field;
    }

    RecordingSink sink;
    LogCounter log;
    WeatherHistoryEvents events;
    std::vector<uint32_t> neighbours;
    std::vector<float> pressure, precip;
    std::vector<Draoi::HexWorld::RegionId> regions;
    int sourceToken = 0;
    uint64_t week = 0;
    uint32_t replaceCount = 0;
};

// ---- storms ----------------------------------------------------------------------------------------------------------

// AC 22, 27
TEST_F(WeatherHistoryEventsTest, ARegionOfThreeCellsFiresOneStormAndAPersistingStormDoesNotRefire)
{
    Low(2, 0, 2, 0.15f);
    Commit();
    ASSERT_EQ(1u, sink.Count("weather.storm"));
    const Recorded& storm = *sink.Of("weather.storm")[0];
    EXPECT_EQ(1u, storm.json["id"].asUInt());
    EXPECT_EQ(3u, storm.json["size"].asUInt());
    EXPECT_EQ(kRow2, storm.json["anchor"].asUInt());   // equal pressure: the lowest index
    EXPECT_EQ(kRow2, storm.cell);
    EXPECT_NEAR(0.15, storm.json["minPressure"].asDouble(), 1e-4);

    Commit();
    Commit();
    EXPECT_EQ(1u, sink.Count("weather.storm"));   // persisting: no refire
    EXPECT_EQ(3u, sink.Count("weather.storm_track"));   // one track per applied week, same id
    for (const Recorded* t : sink.Of("weather.storm_track")) { EXPECT_EQ(1u, (*t).json["id"].asUInt()); }
}

TEST_F(WeatherHistoryEventsTest, ARegionOfTwoCellsIsNotAStormAndTakesNoId)
{
    Low(2, 0, 1);
    Commit();
    EXPECT_TRUE(sink.events.empty());
    Calm();
    Low(4, 0, 2);   // a real storm later gets id 1, the two-cell region consumed none
    Commit();
    ASSERT_EQ(1u, sink.Count("weather.storm"));
    EXPECT_EQ(1u, sink.Of("weather.storm")[0]->json["id"].asUInt());
}

// AC 27: the centroid is hex axial [q, r] (odd-q): cells (col 0..2, row 2) have q = 0,1,2 and r = 2,2,1
TEST_F(WeatherHistoryEventsTest, TheTrackCentroidIsAveragedInHexAxialSpace)
{
    Low(2, 0, 2);
    Commit();
    const Recorded& track = *sink.Of("weather.storm_track")[0];
    ASSERT_TRUE(track.json["centroid"].isArray());
    ASSERT_EQ(2u, track.json["centroid"].size());
    EXPECT_NEAR(1.0, track.json["centroid"][0u].asDouble(), 1e-3);
    EXPECT_NEAR(5.0 / 3.0, track.json["centroid"][1u].asDouble(), 1e-3);
    EXPECT_EQ(3u, track.json["size"].asUInt());
    EXPECT_EQ(kRow2, track.json["anchor"].asUInt());
}

// AC 27: the week a storm starts emits both events; the track follows the region
TEST_F(WeatherHistoryEventsTest, TheStartWeekEmitsStormThenTrackAndCentroidsFollowTheRegion)
{
    Low(2, 0, 2);
    Commit();
    ASSERT_EQ(2u, sink.events.size());
    EXPECT_EQ("weather.storm", sink.events[0].type);
    EXPECT_EQ("weather.storm_track", sink.events[1].type);
    Calm();
    Low(2, 1, 3);   // drifts one column east, still overlapping
    Commit();
    const std::vector<const Recorded*> tracks = sink.Of("weather.storm_track");
    ASSERT_EQ(2u, tracks.size());
    EXPECT_EQ(1u, tracks[1]->json["id"].asUInt());
    EXPECT_GT(tracks[1]->json["centroid"][0u].asDouble(), tracks[0]->json["centroid"][0u].asDouble());
    EXPECT_EQ(1u, sink.Count("weather.storm"));
}

// AC 22: at most 4 storms announced per week, the largest first
TEST_F(WeatherHistoryEventsTest, AtMostFourStormEventsPerWeekLargestFirst)
{
    // 12 regions of 3 cells: rows 0, 2, 4 with four segments each (gap column between them).
    for (uint32_t row = 0; row < kHeight; row += 2)
    {
        for (uint32_t seg = 0; seg < 4; ++seg) { Low(row, seg * 4, seg * 4 + 2, 0.2f); }
    }
    pressure[5 * kWidth + 0] = 0.25f;   // makes the (row 4, seg 0) region 4 cells: the largest
    Commit();
    const std::vector<const Recorded*> storms = sink.Of("weather.storm");
    ASSERT_EQ(4u, storms.size());
    EXPECT_EQ(4u, storms[0]->json["size"].asUInt());
    EXPECT_EQ(4u * kWidth, storms[0]->json["anchor"].asUInt());
    Commit();
    EXPECT_EQ(4u, sink.Count("weather.storm"));   // the unannounced eight stay silent, nothing refires
}

// AC 29: at most 8 tracks, largest first, the excess counted
TEST_F(WeatherHistoryEventsTest, AtMostEightTracksPerWeekLargestFirstAndTheExcessIsCounted)
{
    for (uint32_t row = 0; row < kHeight; row += 2)
    {
        for (uint32_t seg = 0; seg < 4; ++seg) { Low(row, seg * 4, seg * 4 + 2, 0.2f); }
    }
    pressure[5 * kWidth + 0] = 0.25f;
    Commit();
    const std::vector<const Recorded*> tracks = sink.Of("weather.storm_track");
    ASSERT_EQ(8u, tracks.size());
    EXPECT_EQ(4u, tracks[0]->json["size"].asUInt());   // largest first
    for (size_t i = 1; i < tracks.size(); ++i) { EXPECT_EQ(3u, tracks[i]->json["size"].asUInt()); }
    EXPECT_EQ(4u, events.LastTracksDropped());
    Commit();
    EXPECT_EQ(16u, sink.Count("weather.storm_track"));
    EXPECT_EQ(4u, events.LastTracksDropped());
    Calm();
    Commit();
    EXPECT_EQ(0u, events.LastTracksDropped());
}

// AC 28 (event side): a split gives the smaller part a new id and a storm event
TEST_F(WeatherHistoryEventsTest, ASplitKeepsTheIdOnTheLargerPartAndAnnouncesTheSmallerWithANewId)
{
    Low(2, 0, 7);   // one storm of 8
    Commit();
    ASSERT_EQ(1u, sink.Count("weather.storm"));
    Calm();
    Low(2, 0, 3);   // 4 cells
    Low(2, 5, 7);   // 3 cells (column 4 is calm)
    Commit();
    const std::vector<const Recorded*> storms = sink.Of("weather.storm");
    ASSERT_EQ(2u, storms.size());
    EXPECT_EQ(2u, storms[1]->json["id"].asUInt());
    EXPECT_EQ(3u, storms[1]->json["size"].asUInt());
    const std::vector<const Recorded*> tracks = sink.Of("weather.storm_track");
    ASSERT_EQ(3u, tracks.size());   // week 1: one; week 2: two (4-cell id 1 first, then id 2)
    EXPECT_EQ(1u, tracks[1]->json["id"].asUInt());
    EXPECT_EQ(4u, tracks[1]->json["size"].asUInt());
    EXPECT_EQ(2u, tracks[2]->json["id"].asUInt());
}

// AC 28 (event side): a merge keeps the older id and announces nothing
TEST_F(WeatherHistoryEventsTest, AMergeKeepsTheOlderIdAndEmitsNoStormEvent)
{
    Low(2, 0, 3);
    Low(2, 5, 7);
    Commit();
    ASSERT_EQ(2u, sink.Count("weather.storm"));
    Calm();
    Low(2, 0, 7);
    Commit();
    EXPECT_EQ(2u, sink.Count("weather.storm"));
    const std::vector<const Recorded*> tracks = sink.Of("weather.storm_track");
    ASSERT_EQ(3u, tracks.size());   // two in week 1, one in week 2
    EXPECT_EQ(1u, tracks[2]->json["id"].asUInt());
    EXPECT_EQ(8u, tracks[2]->json["size"].asUInt());
}

TEST_F(WeatherHistoryEventsTest, AStateReplaceRestartsIdsAndReannouncesTheLiveStorm)
{
    Low(2, 0, 2);
    Commit();
    Low(4, 0, 2);   // a second storm, id 2
    Commit();
    ASSERT_EQ(2u, sink.Count("weather.storm"));
    ++replaceCount;
    Commit();   // the state was swapped: ids restart from 1, both live storms are announced again
    const std::vector<const Recorded*> storms = sink.Of("weather.storm");
    ASSERT_EQ(4u, storms.size());
    EXPECT_EQ(1u, storms[2]->json["id"].asUInt());
    EXPECT_EQ(2u, storms[3]->json["id"].asUInt());
}

TEST_F(WeatherHistoryEventsTest, ANewSimOrAWorldResetReannouncesTheLiveStorm)
{
    Low(2, 0, 2);
    Commit();
    int other = 0;
    WeatherCommitView v = View();
    v.source = &other;   // a restore or a new world built a new sim
    events.OnCommit(v);
    EXPECT_EQ(2u, sink.Count("weather.storm"));
    events.ResetWorld();
    Commit();
    EXPECT_EQ(3u, sink.Count("weather.storm"));
    EXPECT_EQ(1u, sink.events.back().json["id"].asUInt());
}

TEST_F(WeatherHistoryEventsTest, NoSinkEmitsNothingAndLogsOneInfoPerWorld)
{
    events.SetEventSink(nullptr);
    Low(2, 0, 2);
    Commit();
    Commit();
    Commit();
    EXPECT_TRUE(sink.events.empty());
    EXPECT_EQ(1u, Infos(&LogCounter::noSink));
    events.ResetWorld();
    Commit();
    EXPECT_EQ(2u, Infos(&LogCounter::noSink));
}

TEST_F(WeatherHistoryEventsTest, ARefusedEmitLogsOneWarningPerWorldAndNeverCrashes)
{
    sink.result = EmitResult::PayloadTooLarge;
    Low(2, 0, 2);
    Commit();
    Commit();
    EXPECT_EQ(1u, Infos(&LogCounter::refused));
}

// ---- droughts --------------------------------------------------------------------------------------------------------

// Real recorder: the precipitation layer is tracked, and the driver samples AFTER the commit (as in production).
class WeatherHistoryEventsDroughtTest : public WeatherHistoryEventsTest
{
protected:
    void SetUp() override
    {
        WeatherHistoryEventsTest::SetUp();
        mGrid = std::make_unique<Dia::CellHistory::Testing::StubGrid>(kWidth, kHeight, "hex.flat.oddq");
        mGrid->AddCategoryLayer("weather.precipitation", 0, "weather");
        mGrid->AddFloatLayer("other.layer", 0.0f, "test");
        mRegistry = std::make_unique<Dia::CellLayers::CellLayerRegistry>();
        mGrid->RegisterAll(*mRegistry);
        Dia::CellHistory::HistoryConfig config;
        config.mGrid.SetText("test.stubgrid");
        config.mMaxAggregateLayers = 64;
        config.mCellBudgetMB = 10;
        config.mAggregateBudgetMB = 10;
        config.mEventBudgetMB = 10;
        mRecorder = std::make_unique<Dia::CellHistory::CellHistoryRecorder>(*mRegistry, nullptr, config, 1);
        Sample();
        const Dia::Core::StringCRC id(CoW::World::LayerId("weather", "precipitation").c_str());
        Dia::CellHistory::CellHistoryRecorder::TrackResult tr;
        mRecorder->Track(&id, 1, tr);
        Sample();
        mAdapter = std::make_unique<CoW::Weather::PrecipitationHistoryAdapter>(*mRecorder, id);
        events.SetHistoryProvider(mAdapter.get());
        events.SetRegionIds(regions.data());
        WeatherEventConfig cfg;
        cfg.droughtWeeks = 3;
        cfg.droughtCadenceWeeks = 1;
        events.SetConfig(cfg);
    }
    void Sample()
    {
        Dia::CellHistory::SampleInfo info;
        info.tick = mTick++;
        info.label = "week";
        info.band = 0;
        mRecorder->Sample(info);
    }
    // One applied week: the events see it first (Commit), then the driver samples it.
    void Week(float rain)
    {
        precip.assign(kCells, rain);
        Commit();
        for (uint32_t i = 0; i < kCells; ++i) { mGrid->Set("weather.precipitation", i, rain); }
        mGrid->BumpVersion("weather.precipitation");
        Sample();
    }
    void Weeks(float rain, uint32_t n) { for (uint32_t i = 0; i < n; ++i) { Week(rain); } }

    std::unique_ptr<Dia::CellHistory::Testing::StubGrid> mGrid;
    std::unique_ptr<Dia::CellLayers::CellLayerRegistry> mRegistry;
    std::unique_ptr<Dia::CellHistory::CellHistoryRecorder> mRecorder;
    std::unique_ptr<CoW::Weather::PrecipitationHistoryAdapter> mAdapter;
    uint64_t mTick = 0;
};

// AC 23, plus the just-committed week counts: the drought fires on the commit that completes the dry window
TEST_F(WeatherHistoryEventsDroughtTest, ADroughtFiresOncePerRegionOnTheCommitThatCompletesTheWindow)
{
    Weeks(1.0f, 3);
    Week(0.0f);
    Week(0.0f);
    EXPECT_EQ(0u, sink.Count("weather.drought"));   // two dry weeks of three
    Week(0.0f);
    const std::vector<const Recorded*> d = sink.Of("weather.drought");
    ASSERT_EQ(2u, d.size());   // regions 1 and 2 (rows 4-5 have no region)
    EXPECT_EQ(1u, d[0]->json["region"].asUInt());
    EXPECT_EQ(2u, d[1]->json["region"].asUInt());
    EXPECT_EQ(2u * kWidth, d[0]->json["cells"].asUInt());
    EXPECT_EQ(3u, d[0]->json["weeks"].asUInt());
    EXPECT_EQ(HistoryEvent::kNoCell, d[0]->cell);
    Week(0.0f);
    Week(0.0f);
    EXPECT_EQ(2u, sink.Count("weather.drought"));   // still the same episode
}

// AC 30: exactly one drought_end on the first non-dry evaluation, none while it runs
TEST_F(WeatherHistoryEventsDroughtTest, DroughtEndFiresOnceOnTheFirstNonDryEvaluationWithTheEpisodeLength)
{
    Weeks(1.0f, 3);
    Weeks(0.0f, 4);   // reported on the third dry week, runs on
    EXPECT_EQ(0u, sink.Count("weather.drought_end"));
    Week(1.0f);
    const std::vector<const Recorded*> ends = sink.Of("weather.drought_end");
    ASSERT_EQ(2u, ends.size());
    EXPECT_EQ(1u, ends[0]->json["region"].asUInt());
    EXPECT_EQ(5u, ends[0]->json["weeks"].asUInt());   // four dry weeks plus the evaluating week
    Week(1.0f);
    Week(1.0f);
    EXPECT_EQ(2u, sink.Count("weather.drought_end"));
}

// AC 23: reported again only after a non-dry week
TEST_F(WeatherHistoryEventsDroughtTest, ARegionIsReportedAgainOnlyAfterANonDryWeek)
{
    Weeks(1.0f, 3);
    Weeks(0.0f, 3);
    ASSERT_EQ(2u, sink.Count("weather.drought"));
    EXPECT_EQ(2u, events.ActiveDroughtRegions());   // regions 1 and 2 are in drought
    Week(1.0f);   // the drought ends
    EXPECT_EQ(0u, events.ActiveDroughtRegions());
    Weeks(0.0f, 3);
    EXPECT_EQ(2u, events.ActiveDroughtRegions());
    EXPECT_EQ(4u, sink.Count("weather.drought"));
    EXPECT_EQ(2u, sink.Count("weather.drought_end"));
}

// Cadence: evaluated on every 4th applied week only
TEST_F(WeatherHistoryEventsDroughtTest, DroughtIsEvaluatedOnEveryFourthAppliedWeek)
{
    WeatherEventConfig cfg = events.Config();
    cfg.droughtCadenceWeeks = 4;
    events.SetConfig(cfg);
    Weeks(1.0f, 3);   // applied 1-3
    Weeks(0.0f, 4);   // applied 4-7: the window is dry from week 6 on, but no evaluation yet
    EXPECT_EQ(0u, sink.Count("weather.drought"));
    Week(0.0f);       // applied 8: evaluated
    EXPECT_EQ(2u, sink.Count("weather.drought"));
}

// AC 23: an untracked layer gives no event and one Info
TEST_F(WeatherHistoryEventsDroughtTest, AnUntrackedLayerGivesNoEventAndOneInfoPerWorld)
{
    CoW::Weather::PrecipitationHistoryAdapter untracked(*mRecorder, Dia::Core::StringCRC("not.tracked"));
    events.SetHistoryProvider(&untracked);
    Weeks(0.0f, 8);
    EXPECT_EQ(0u, sink.Count("weather.drought"));
    EXPECT_EQ(1u, Infos(&LogCounter::notTracked));
    events.ResetWorld();
    Weeks(0.0f, 2);
    EXPECT_EQ(2u, Infos(&LogCounter::notTracked));
}

TEST_F(WeatherHistoryEventsDroughtTest, MissingRegionIdsOrHistorySkipsDroughtWithOneInfo)
{
    events.SetRegionIds(nullptr);
    Weeks(0.0f, 6);
    EXPECT_EQ(0u, sink.Count("weather.drought"));
    EXPECT_EQ(1u, Infos(&LogCounter::unavailable));
}

// A state replace forgets the open episodes: no stale drought_end after it
TEST_F(WeatherHistoryEventsDroughtTest, AStateReplaceForgetsOpenEpisodes)
{
    Weeks(1.0f, 3);
    Weeks(0.0f, 3);
    ASSERT_EQ(2u, sink.Count("weather.drought"));
    ++replaceCount;
    Week(1.0f);
    EXPECT_EQ(0u, sink.Count("weather.drought_end"));
}

// AC 31 / production sink: a real recorder accepts every payload with its schema (no Debug warning, event stored)
TEST(WeatherHistoryEventsRecorderSink, TheRecorderSinkEmitsTheEventTypeByName)
{
    Dia::CellHistory::Testing::StubGrid grid(8, 6, "hex.flat.oddq");
    grid.AddFloatLayer("weather.pressure", 0.0f, "weather");
    Dia::CellLayers::CellLayerRegistry registry;
    grid.RegisterAll(registry);
    Dia::CellHistory::HistoryConfig config;
    config.mGrid.SetText("test.stubgrid");
    config.mMaxAggregateLayers = 64;
    config.mCellBudgetMB = 10;
    config.mAggregateBudgetMB = 10;
    config.mEventBudgetMB = 10;
    Dia::CellHistory::CellHistoryRecorder recorder(registry, nullptr, config, 1);
    CoW::WeatherDebug::RecorderEventSink sink(recorder);
    EXPECT_EQ(EmitResult::Ok, sink.Emit("weather.storm", 5, "{\"id\":1,\"size\":3,\"minPressure\":0.1,\"anchor\":5}", "Storm 1"));
    Dia::CellHistory::SampleInfo info;
    info.tick = 0;
    info.label = "week";
    info.band = 0;
    recorder.Sample(info);
    EXPECT_EQ(1u, recorder.Events(0, 0).Count());
}
}
