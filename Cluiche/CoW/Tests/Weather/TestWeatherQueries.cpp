// A4 weather-debug task 15b: the logic behind `cow.weather.find` and `cow.weather.info` (AC 18, AC 21).
#include "WeatherParamTestKit.h"

#include <Shared/Weather/Debug/DroughtDetector.h>
#include <Shared/Weather/Debug/IPrecipitationHistory.h>
#include <Shared/Weather/Debug/StormDetector.h>
#include <Shared/Weather/Debug/WeatherQueries.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldWeather/WeatherPipeline.h>

#include <vector>

namespace
{
using namespace CoW::Weather;
using Draoi::HexWorld::Weather::WeatherFields;
using Draoi::HexWorld::Weather::WeatherStepProfile;

constexpr uint32_t kWidth = 8;
constexpr uint32_t kHeight = 6;
constexpr uint32_t kCells = kWidth * kHeight;
constexpr float kHalfPi = 1.57079632679f;

std::vector<uint32_t> MakeNeighbours(uint32_t w = kWidth, uint32_t h = kHeight)
{
    std::vector<uint32_t> n;
    Dia::Geometry2D::HexTopology topo(static_cast<int>(w), static_cast<int>(h));
    for (uint32_t c = 0; c < w * h; ++c)
        for (uint32_t d = 0; d < 6; ++d) n.push_back(topo.NeighbourAt(c, d));
    return n;
}

class FakeHistory : public IPrecipitationHistory
{
public:
    FakeHistory(uint32_t weeks, bool tracked) : mWeeks(weeks), mTracked(tracked), mData(weeks * kCells, 0.5f) {}
    void Set(uint32_t cell, uint32_t weeksAgo, float v) { mData[weeksAgo * kCells + cell] = v; }
    bool IsTracked() const override { return mTracked; }
    uint32_t RetainedWeeks() const override { return mTracked ? mWeeks : 0; }
    uint32_t CellCount() const override { return kCells; }
    bool ReadWeek(uint32_t weeksAgo, float* out, uint32_t n) const override
    {
        if (!mTracked || weeksAgo >= mWeeks || n != kCells) return false;
        for (uint32_t i = 0; i < n; ++i) out[i] = mData[weeksAgo * kCells + i];
        return true;
    }
private:
    uint32_t mWeeks;
    bool mTracked;
    std::vector<float> mData;
};
}

// ---- find storms ---------------------------------------------------------------------------------------------------

class WeatherQueriesStorms : public ::testing::Test
{
protected:
    void SetUp() override { mNb = MakeNeighbours(); mPressure.assign(kCells, 0.9f); }
    Json::Value Find(float threshold = 0.3f) { return FindStormsReply(mPressure.data(), mNb.data(), kCells, kWidth, threshold); }
    std::vector<uint32_t> mNb;
    std::vector<float> mPressure;
};

TEST_F(WeatherQueriesStorms, NoLowPressureGivesEmptyList)
{
    const Json::Value r = Find();
    EXPECT_EQ(0u, r["count"].asUInt());
    EXPECT_TRUE(r["storms"].isArray());
    EXPECT_EQ(0u, r["storms"].size());
    EXPECT_FALSE(r.isMember("truncated"));
}

TEST_F(WeatherQueriesStorms, PlantedRegionReportsSizeAnchorMinPressureAndCentroid)
{
    // Row 2, columns 2..4: a connected strip on this hex layout (checked by the size assertion).
    const uint32_t row2 = 2 * kWidth;
    mPressure[row2 + 2] = 0.10f;   // anchor
    mPressure[row2 + 3] = 0.25f;
    mPressure[row2 + 4] = 0.25f;
    const Json::Value r = Find();
    ASSERT_EQ(1u, r["count"].asUInt());
    const Json::Value& s = r["storms"][0u];
    EXPECT_EQ(3u, s["size"].asUInt());
    EXPECT_EQ(row2 + 2, s["anchor"].asUInt());
    EXPECT_NEAR(0.10, s["min_pressure"].asDouble(), 1e-6);
    ASSERT_EQ(2u, s["centroid"].size());
    EXPECT_NEAR(3.0, s["centroid"][0u].asDouble(), 1e-5);
    EXPECT_NEAR(2.0, s["centroid"][1u].asDouble(), 1e-5);
}

TEST_F(WeatherQueriesStorms, SortedLargestFirstThenLowestAnchor)
{
    mPressure[0] = 0.1f;                                  // size 1, anchor 0
    mPressure[5 * kWidth + 6] = 0.1f;                     // size 1, anchor 46
    mPressure[3 * kWidth + 1] = 0.1f;                     // size 2 (vertical pair, same column)
    mPressure[4 * kWidth + 1] = 0.1f;
    const Json::Value r = Find();
    ASSERT_EQ(3u, r["count"].asUInt());
    EXPECT_EQ(2u, r["storms"][0u]["size"].asUInt());
    EXPECT_EQ(0u, r["storms"][1u]["anchor"].asUInt());
    EXPECT_EQ(5u * kWidth + 6u, r["storms"][2u]["anchor"].asUInt());
}

TEST_F(WeatherQueriesStorms, ListIsCappedAtThirtyTwoWithTruncatedFlag)
{
    // A wider grid so 36+ unconnected single cells fit.
    constexpr uint32_t w = 40, h = 4, n = w * h;
    const std::vector<uint32_t> nb = MakeNeighbours(w, h);
    std::vector<float> p(n, 0.9f);
    uint32_t planted = 0;
    for (uint32_t c = 0; c < n; ++c)
    {
        bool lonely = true;
        for (uint32_t d = 0; d < 6; ++d) { const uint32_t o = nb[c * 6 + d]; if (o < n && p[o] < 0.3f) lonely = false; }
        if (lonely && (c % 2) == 0) { p[c] = 0.1f; ++planted; }
    }
    ASSERT_GT(planted, kMaxStormsListed);
    const Json::Value r = FindStormsReply(p.data(), nb.data(), n, w, 0.3f);
    EXPECT_EQ(planted, r["count"].asUInt());
    EXPECT_EQ(kMaxStormsListed, r["storms"].size());
    EXPECT_TRUE(r["truncated"].asBool());
}

TEST_F(WeatherQueriesStorms, ThresholdIsExclusiveAndConfigurable)
{
    mPressure[10] = 0.3f;
    EXPECT_EQ(0u, Find(0.3f)["count"].asUInt());
    EXPECT_EQ(1u, Find(0.31f)["count"].asUInt());
}

TEST_F(WeatherQueriesStorms, ReadDoesNotAdvanceTheStormIdTracker)
{
    mPressure[20] = 0.1f;
    StormDetector detector(kCells, kWidth, kHeight);
    Dia::Core::Containers::DynamicArray<StormInfo> out;
    out.Reserve(kCells);
    Find(); Find(); Find();
    detector.Detect(out, mPressure.data(), mNb.data(), 0.3f);
    ASSERT_EQ(1u, out.Size());
    EXPECT_EQ(1u, out[0].id);
    EXPECT_EQ(2u, detector.NextId());
}

// ---- find droughts -------------------------------------------------------------------------------------------------

class WeatherQueriesDroughts : public ::testing::Test
{
protected:
    void SetUp() override { mRegions.assign(kCells, 0); }
    std::vector<Draoi::HexWorld::RegionId> mRegions;
};

TEST_F(WeatherQueriesDroughts, ReportsDryCellsGroupedByRegionWithCappedCellList)
{
    FakeHistory h(4, true);
    for (uint32_t c = 0; c < 20; ++c) { mRegions[c] = 3; for (uint32_t w = 0; w < 3; ++w) h.Set(c, w, 0.0f); }
    mRegions[30] = 5; for (uint32_t w = 0; w < 3; ++w) h.Set(30, w, 0.01f);
    h.Set(31, 0, 0.0f); mRegions[31] = 5;   // dry only one week: not reported
    mRegions[40] = 0; for (uint32_t w = 0; w < 3; ++w) h.Set(40, w, 0.0f);   // no region: skipped
    const Json::Value r = FindDroughtsReply(h, mRegions.data(), 3, 0.02f);
    EXPECT_FALSE(r.isMember("error"));
    EXPECT_EQ(3u, r["weeks"].asUInt());
    EXPECT_NEAR(0.02, r["dry_threshold"].asDouble(), 1e-6);
    EXPECT_EQ(4u, r["retained_weeks"].asUInt());
    ASSERT_EQ(2u, r["regions"].size());
    EXPECT_EQ(3u, r["regions"][0u]["region"].asUInt());
    EXPECT_EQ(20u, r["regions"][0u]["cell_count"].asUInt());
    EXPECT_EQ(kMaxDroughtCellsListed, r["regions"][0u]["cells"].size());
    EXPECT_EQ(0u, r["regions"][0u]["cells"][0u].asUInt());
    EXPECT_EQ(5u, r["regions"][1u]["region"].asUInt());
    EXPECT_EQ(1u, r["regions"][1u]["cell_count"].asUInt());
    EXPECT_EQ(30u, r["regions"][1u]["cells"][0u].asUInt());
}

TEST_F(WeatherQueriesDroughts, NoDroughtGivesEmptyRegionList)
{
    FakeHistory h(2, true);
    const Json::Value r = FindDroughtsReply(h, mRegions.data(), 2);
    EXPECT_FALSE(r.isMember("error"));
    EXPECT_EQ(0u, r["regions"].size());
}

TEST_F(WeatherQueriesDroughts, UntrackedPrecipitationIsAnError)
{
    FakeHistory h(4, false);
    const Json::Value r = FindDroughtsReply(h, mRegions.data(), 2);
    ASSERT_TRUE(r["error"].isString());
    EXPECT_NE(std::string::npos, r["error"].asString().find("not tracked"));
}

TEST_F(WeatherQueriesDroughts, ShortWindowErrorNamesTheRetainedWeeks)
{
    FakeHistory h(3, true);
    const Json::Value r = FindDroughtsReply(h, mRegions.data(), 10);
    ASSERT_TRUE(r["error"].isString());
    const std::string text = r["error"].asString();
    EXPECT_NE(std::string::npos, text.find("3"));
    EXPECT_NE(std::string::npos, text.find("10"));
    EXPECT_EQ(3u, r["retained_weeks"].asUInt());
}

TEST_F(WeatherQueriesDroughts, MissingRegionIdsIsAnErrorNotOneBigRegion)
{
    FakeHistory h(2, true);
    const Json::Value r = FindDroughtsReply(h, nullptr, 2);
    ASSERT_TRUE(r["error"].isString());
    EXPECT_NE(std::string::npos, r["error"].asString().find("region ids unavailable"));
}

// ---- find rain_shadow ----------------------------------------------------------------------------------------------
// Wind angle pi/2 snaps to direction 1 (north: the cell above, same column), so upwind is south (direction 4) and
// downwind is north. Column 3 is therefore the line the means are planted along: one cell per step.

class WeatherQueriesRainShadow : public ::testing::Test
{
protected:
    void SetUp() override
    {
        mNb = MakeNeighbours();
        mFields.Resize(kCells);
        for (uint32_t c = 0; c < kCells; ++c) { mFields.windDirection[c] = kHalfPi; mFields.precipitation[c] = 9.0f; }
        for (uint32_t r = 0; r < kHeight; ++r) { mFields.precipitation[r * kWidth + 3] = 0.1f * static_cast<float>(r); }
    }
    Json::Value Find(uint32_t cell) { return FindRainShadowReply(mFields, mNb.data(), kWidth, cell); }
    std::vector<uint32_t> mNb;
    WeatherFields mFields;
};

TEST_F(WeatherQueriesRainShadow, ExactWindwardAndLeewardMeansForAPlantedColumn)
{
    const Json::Value r = Find(3 * kWidth + 3);
    EXPECT_FALSE(r.isMember("error"));
    EXPECT_EQ(3u * kWidth + 3u, r["cell"].asUInt());
    EXPECT_EQ(1u, r["direction_index"].asUInt());
    EXPECT_EQ(2u, r["windward_cells"].asUInt());   // rows 4, 5 (row 6 is off the grid)
    EXPECT_EQ(3u, r["leeward_cells"].asUInt());    // rows 2, 1, 0
    EXPECT_NEAR(0.45, r["windward_mean"].asDouble(), 1e-5);
    EXPECT_NEAR(0.10, r["leeward_mean"].asDouble(), 1e-5);
}

TEST_F(WeatherQueriesRainShadow, CellAtTheEdgeReportsNullMeanForTheEmptySide)
{
    const Json::Value r = Find(0 * kWidth + 3);   // top row: nothing downwind
    EXPECT_EQ(0u, r["leeward_cells"].asUInt());
    EXPECT_TRUE(r["leeward_mean"].isNull());
    EXPECT_EQ(3u, r["windward_cells"].asUInt());
    EXPECT_NEAR(0.2, r["windward_mean"].asDouble(), 1e-5);   // rows 1, 2, 3
}

TEST_F(WeatherQueriesRainShadow, TheCellItselfIsExcluded)
{
    mFields.precipitation[3 * kWidth + 3] = 100.0f;
    const Json::Value r = Find(3 * kWidth + 3);
    EXPECT_NEAR(0.45, r["windward_mean"].asDouble(), 1e-5);
    EXPECT_NEAR(0.10, r["leeward_mean"].asDouble(), 1e-5);
}

TEST_F(WeatherQueriesRainShadow, EastWindUsesTheColumnParityTieOfTheSnap)
{
    for (uint32_t c = 0; c < kCells; ++c) { mFields.windDirection[c] = 0.0f; }
    EXPECT_EQ(5u, Find(2)["direction_index"].asUInt());   // even column
    EXPECT_EQ(0u, Find(3)["direction_index"].asUInt());   // odd column
}

TEST_F(WeatherQueriesRainShadow, CellOutOfRangeIsAnError)
{
    EXPECT_TRUE(Find(kCells)["error"].isString());
}

// ---- info profile / memory -----------------------------------------------------------------------------------------

TEST(WeatherQueriesInfo, ProfileHasOneEntryPerPassWithNamesInOrder)
{
    WeatherStepProfile p;
    for (uint32_t i = 0; i < WeatherStepProfile::kPassCount; ++i) { p.wallMicros[i] = 100 + i; p.cpuMicros[i] = 200 + i; }
    p.totalCpuMicros = 12345;
    p.lastRangeCount = 7;
    const Json::Value r = InfoProfileReply(p);
    ASSERT_EQ(WeatherStepProfile::kPassCount, r["passes"].size());
    EXPECT_EQ(14u, r["passes"].size());
    for (uint32_t i = 0; i < WeatherStepProfile::kPassCount; ++i)
    {
        EXPECT_EQ(std::string(Draoi::HexWorld::Weather::PassName(i)), r["passes"][i]["name"].asString());
        EXPECT_EQ(100u + i, r["passes"][i]["wall_us"].asUInt());
        EXPECT_EQ(200u + i, r["passes"][i]["cpu_us"].asUInt());
    }
    EXPECT_EQ("0 Influence", r["passes"][0u]["name"].asString());
    EXPECT_EQ("Finish", r["passes"][13u]["name"].asString());
    EXPECT_EQ(7u, r["range_count"].asUInt());
    EXPECT_EQ(12345u, r["total_cpu_us"].asUInt());
}

TEST(WeatherQueriesInfo, MemoryReplyCarriesEveryDocumentedKey)
{
    WeatherMemoryInfo m;
    m.cellCount = 48; m.committedBytes = 1920; m.workingBytes = 1920; m.queueDepth = 2; m.queueCapacity = 128;
    m.parameterSource = "file"; m.baselineProvider = "table"; m.week = 30; m.season = 2; m.influenceCount = 3; m.influenceCapacity = 64; m.pooledCells = 40; m.pooledCellCapacity = 65536;
    m.layersRegistered = true;
    const Json::Value r = InfoMemoryReply(m);
    const char* keys[] = { "cell_count", "committed_bytes", "working_bytes", "queue_depth", "queue_capacity",
                           "parameter_source", "baseline_provider", "week", "season", "influence_count", "influence_capacity", "pooled_cells", "pooled_cell_capacity", "layers_registered" };
    for (const char* k : keys) { EXPECT_TRUE(r.isMember(k)) << k; }
    EXPECT_EQ(48u, r["cell_count"].asUInt());
    EXPECT_EQ(128u, r["queue_capacity"].asUInt());
    EXPECT_EQ("file", r["parameter_source"].asString());
    EXPECT_EQ("table", r["baseline_provider"].asString());
    EXPECT_EQ(30u, r["week"].asUInt());
    EXPECT_EQ(3u, r["influence_count"].asUInt());
    EXPECT_EQ(64u, r["influence_capacity"].asUInt());
    EXPECT_EQ(40u, r["pooled_cells"].asUInt());
    EXPECT_EQ(65536u, r["pooled_cell_capacity"].asUInt());
    EXPECT_TRUE(r["layers_registered"].asBool());
}

class WeatherQueriesStage : public WeatherParamKit::ParamStageTest
{
protected:
    void SetUp() override
    {
        ParamStageTest::SetUp();
        ASSERT_TRUE(Load());
        SpinUp(1);
        ASSERT_TRUE(stage.IsReadyForRevision(1));
    }
};

TEST_F(WeatherQueriesStage, MemoryAfterSpinUpHasSaneValues)
{
    stage.QueueClearWindOverrides();
    const WeatherMemoryInfo m = GatherMemoryInfo(stage, false);
    EXPECT_EQ(48u, m.cellCount);
    EXPECT_EQ(48u * 10u * sizeof(float), m.committedBytes);
    EXPECT_EQ(m.committedBytes, m.workingBytes);
    EXPECT_EQ(1u, m.queueDepth);
    EXPECT_EQ(128u, m.queueCapacity);
    EXPECT_EQ("file", m.parameterSource);
    EXPECT_EQ("table", m.baselineProvider);
    EXPECT_EQ(WeatherParamKit::kSpinUpWeeks, m.week);
    EXPECT_EQ(0u, m.season);
    EXPECT_EQ(0u, m.influenceCount);
    EXPECT_EQ(64u, m.influenceCapacity);   // the sidecar default influence.max_active
    EXPECT_EQ(0u, m.pooledCells);
    EXPECT_EQ(65536u, m.pooledCellCapacity);
    EXPECT_FALSE(m.layersRegistered);
    const Json::Value r = InfoMemoryReply(m);
    EXPECT_EQ(1u, r["queue_depth"].asUInt());
}

TEST_F(WeatherQueriesStage, ProfileAfterAStepComesFromTheCommittedSim)
{
    Step(0);
    const auto* sim = stage.CommittedSim();
    ASSERT_NE(nullptr, sim);
    const Json::Value r = InfoProfileReply(sim->GetLastProfile());
    EXPECT_EQ(WeatherStepProfile::kPassCount, r["passes"].size());
    EXPECT_GT(r["range_count"].asUInt(), 0u);
}
