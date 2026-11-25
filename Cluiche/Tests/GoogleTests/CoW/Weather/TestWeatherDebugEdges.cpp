// A4 weather-debug Feature 5, task 24: gap audit and edge cases. Only what the AC coverage matrix showed as missing or
// partial, plus the degenerate-input edges (empty and one-cell grids, hex-adjacency corners, window limits, off-by-one
// cells, commands before the first world, a full queue that drains). Existing tests are not repeated.
#include <Modules/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <Modules/Weather/WeatherMessages.h>
#include <Modules/WorldGen/WorldGenerationMessages.h>

#include "WeatherParamTestKit.h"

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <Modules/WeatherDebug/WeatherCommands.h>
#include <Shared/Weather/Debug/DroughtDetector.h>
#include <Shared/Weather/Debug/StormDetector.h>
#include <Shared/Weather/Debug/WeatherCommand.h>
#include <Shared/Weather/Debug/WeatherCommandSink.h>
#include <Shared/Weather/Debug/WeatherQueries.h>
#include <Shared/Weather/Debug/WeatherStateCommands.h>
#include <Shared/Weather/Debug/WindOverlayPlan.h>
#include <Shared/Weather/WeatherSaveFields.h>
#include <Shared/World/WorldSimNames.h>

namespace
{
using namespace WeatherParamKit;
using CoW::Weather::DroughtDetector;
using CoW::Weather::DroughtError;
using CoW::Weather::IPrecipitationHistory;
using CoW::Weather::StormDetector;
using CoW::Weather::StormInfo;
using CoW::Weather::WeatherCommand;
using CoW::Weather::WeatherCommandKind;
using CoW::Weather::WindOverlayConfig;
using CoW::Weather::WindOverlayPlan;
using CoW::WeatherDebug::WeatherCommands;
using Draoi::HexWorld::RegionId;
namespace fs = std::filesystem;

std::vector<uint32_t> NeighbourTable(uint32_t w, uint32_t h)
{
    std::vector<uint32_t> n;
    Dia::Geometry2D::HexTopology topo(static_cast<int>(w), static_cast<int>(h));
    for (uint32_t c = 0; c < w * h; ++c)
    {
        for (uint32_t d = 0; d < 6; ++d) { n.push_back(topo.NeighbourAt(c, d)); }
    }
    return n;
}

// A precipitation history over a flat vector: weeksAgo 0 is the newest week.
class VectorHistory : public IPrecipitationHistory
{
public:
    VectorHistory(uint32_t cells, uint32_t weeks, float fill = 0.5f) : mCells(cells), mWeeks(weeks), mData(cells * weeks, fill) {}
    void Set(uint32_t cell, uint32_t weeksAgo, float v) { mData[weeksAgo * mCells + cell] = v; }
    bool IsTracked() const override { return true; }
    uint32_t RetainedWeeks() const override { return mWeeks; }
    uint32_t CellCount() const override { return mCells; }
    bool ReadWeek(uint32_t weeksAgo, float* out, uint32_t n) const override
    {
        if (weeksAgo >= mWeeks || n != mCells) { return false; }
        for (uint32_t i = 0; i < n; ++i) { out[i] = mData[weeksAgo * mCells + i]; }
        return true;
    }

private:
    uint32_t mCells;
    uint32_t mWeeks;
    std::vector<float> mData;
};

const Draoi::HexWorld::RegionId* RegionData(const std::vector<RegionId>& r) { return r.empty() ? nullptr : r.data(); }

// ---- AC 4-7 edges: the overlay plan on degenerate grids ------------------------------------------------------------------

TEST(WeatherDebugEdgesOverlay, AnEmptyGridPlansNothingAndDoesNotCrash)
{
    WindOverlayPlan plan(0, 0, WindOverlayConfig());
    float dummy = 0.5f;
    EXPECT_TRUE(plan.Update(1, &dummy, &dummy, &dummy));
    EXPECT_EQ(0u, plan.ArrowCount());
    EXPECT_EQ(0u, plan.BlockCount());
    EXPECT_FALSE(plan.Truncated());
    EXPECT_FALSE(plan.Update(1, &dummy, &dummy, &dummy));   // version-gated even when empty
}

TEST(WeatherDebugEdgesOverlay, GridsNotDivisibleByFourClampTheBaseCellOnEachAxis)
{
    // 7 x 5: blocks 2 x 2. Block (1, 1) starts at col 4 / row 4; base offset +2 is col 6 (in range) and row 6 (clamps to 4).
    const uint32_t w = 7, h = 5;
    std::vector<float> dir(w * h, 0.0f), speed(w * h, 0.5f), pressure(w * h, 0.8f);
    WindOverlayPlan plan(w, h, WindOverlayConfig());
    plan.Update(1, dir.data(), speed.data(), pressure.data());
    ASSERT_EQ(4u, plan.BlockCount());
    ASSERT_EQ(4u, plan.ArrowCount());
    EXPECT_EQ(2u * w + 2u, plan.Plan()[0].cell);
    EXPECT_EQ(2u * w + 6u, plan.Plan()[1].cell);
    EXPECT_EQ(4u * w + 2u, plan.Plan()[2].cell);
    EXPECT_EQ(4u * w + 6u, plan.Plan()[3].cell);

    // 3 x 3: one block, base cell (2, 2).
    std::vector<float> d3(9, 0.0f), s3(9, 0.5f), p3(9, 0.8f);
    WindOverlayPlan tiny(3, 3, WindOverlayConfig());
    tiny.Update(1, d3.data(), s3.data(), p3.data());
    ASSERT_EQ(1u, tiny.BlockCount());
    ASSERT_EQ(1u, tiny.ArrowCount());
    EXPECT_EQ(8u, tiny.Plan()[0].cell);
}

// ---- AC 18 edges: the storm detector and `find storms` on degenerate worlds ------------------------------------------------

TEST(WeatherDebugEdgesStorm, AnEmptyGridDetectsNothingAndAnswersAnEmptyList)
{
    StormDetector detector(0, 0, 0);
    float dummyPressure = 0.0f;
    uint32_t dummyNeighbour = 0;
    Dia::Core::Containers::DynamicArray<StormInfo> out;
    detector.Detect(out, &dummyPressure, &dummyNeighbour, 0.3f);
    EXPECT_EQ(0u, out.Size());
    const Json::Value r = CoW::Weather::FindStormsReply(&dummyPressure, &dummyNeighbour, 0, 0, 0.3f);
    EXPECT_FALSE(r.isMember("error")) << DumpJson(r);
    EXPECT_EQ(0u, r["count"].asUInt());
}

TEST(WeatherDebugEdgesStorm, AOneCellGridIsAStormOnlyBelowTheThreshold)
{
    const std::vector<uint32_t> nb = NeighbourTable(1, 1);
    StormDetector detector(1, 1, 1);
    Dia::Core::Containers::DynamicArray<StormInfo> out;
    float low = 0.1f;
    detector.Detect(out, &low, nb.data(), 0.3f);
    ASSERT_EQ(1u, out.Size());
    EXPECT_EQ(1u, out[0].size);
    EXPECT_EQ(0u, out[0].anchor);
    EXPECT_EQ(1u, CoW::Weather::FindStormsReply(&low, nb.data(), 1, 1, 0.3f)["count"].asUInt());
    float high = 0.9f;
    detector.Detect(out, &high, nb.data(), 0.3f);
    EXPECT_EQ(0u, out.Size());
    EXPECT_EQ(0u, CoW::Weather::FindStormsReply(&high, nb.data(), 1, 1, 0.3f)["count"].asUInt());
}

TEST(WeatherDebugEdgesStorm, AnAllCalmWorldHasNoStormAndAnAllStormWorldIsOneRegionOfEveryCell)
{
    const uint32_t w = 8, h = 6, n = w * h;
    const std::vector<uint32_t> nb = NeighbourTable(w, h);
    std::vector<float> pressure(n, 1.0f);
    StormDetector detector(n, w, h);
    Dia::Core::Containers::DynamicArray<StormInfo> out;
    detector.Detect(out, pressure.data(), nb.data(), 0.3f);
    EXPECT_EQ(0u, out.Size());
    EXPECT_EQ(0u, CoW::Weather::FindStormsReply(pressure.data(), nb.data(), n, w, 0.3f)["count"].asUInt());

    pressure.assign(n, 0.0f);
    detector.Detect(out, pressure.data(), nb.data(), 0.3f);
    ASSERT_EQ(1u, out.Size());
    EXPECT_EQ(n, out[0].size);
    EXPECT_EQ(0u, out[0].anchor);   // equal pressure: the lowest index
    const Json::Value r = CoW::Weather::FindStormsReply(pressure.data(), nb.data(), n, w, 0.3f);
    ASSERT_EQ(1u, r["storms"].size());
    EXPECT_EQ(n, r["storms"][0u]["size"].asUInt());
}

// Hex adjacency is edge adjacency on the six-neighbour table: two cells that merely touch at a "corner" of the offset
// grid are NOT neighbours and are two storms; two true neighbours are one storm. (2,2) and (3,3) are the corner case in
// this layout; (2,2) and (3,2) share an edge.
TEST(WeatherDebugEdgesStorm, TwoLowCellsTouchingOnlyAtAnOffsetCornerAreTwoStormsAndEdgeNeighboursAreOne)
{
    const uint32_t w = 8, h = 6, n = w * h;
    const std::vector<uint32_t> nb = NeighbourTable(w, h);
    const uint32_t a = 2 * w + 2, corner = 3 * w + 3, edge = 2 * w + 3;
    bool aTouchesCorner = false, aTouchesEdge = false;
    for (uint32_t d = 0; d < 6; ++d)
    {
        aTouchesCorner |= nb[a * 6 + d] == corner;
        aTouchesEdge |= nb[a * 6 + d] == edge;
    }
    ASSERT_FALSE(aTouchesCorner) << "premise: (3,3) is not a hex neighbour of (2,2)";
    ASSERT_TRUE(aTouchesEdge) << "premise: (3,2) is a hex neighbour of (2,2)";

    StormDetector detector(n, w, h);
    Dia::Core::Containers::DynamicArray<StormInfo> out;
    std::vector<float> pressure(n, 1.0f);
    pressure[a] = 0.1f;
    pressure[corner] = 0.1f;
    detector.Detect(out, pressure.data(), nb.data(), 0.3f);
    ASSERT_EQ(2u, out.Size());
    EXPECT_EQ(1u, out[0].size);
    EXPECT_EQ(1u, out[1].size);
    EXPECT_EQ(2u, CoW::Weather::FindStormsReply(pressure.data(), nb.data(), n, w, 0.3f)["count"].asUInt());

    pressure.assign(n, 1.0f);
    pressure[a] = 0.1f;
    pressure[edge] = 0.1f;
    StormDetector fresh(n, w, h);
    fresh.Detect(out, pressure.data(), nb.data(), 0.3f);
    ASSERT_EQ(1u, out.Size());
    EXPECT_EQ(2u, out[0].size);
}

// AC 28: a storm that splits into THREE parts. The largest keeps the id; the others take new ids in region order (the
// lowest seed cell first), and an identical replay gives identical ids.
TEST(WeatherDebugEdgesStorm, AStormSplittingIntoThreePartsKeepsTheIdOnTheLargestAndNumbersTheOthersDeterministically)
{
    const uint32_t w = 8, h = 6, n = w * h, row2 = 2 * w;
    const std::vector<uint32_t> nb = NeighbourTable(w, h);
    auto run = [&](Dia::Core::Containers::DynamicArray<StormInfo>& last) {
        StormDetector detector(n, w, h);
        std::vector<float> pressure(n, 1.0f);
        for (uint32_t c = 0; c < 8; ++c) { pressure[row2 + c] = 0.1f; }
        Dia::Core::Containers::DynamicArray<StormInfo> first;
        detector.Detect(first, pressure.data(), nb.data(), 0.3f);
        EXPECT_EQ(1u, first.Size());
        EXPECT_EQ(1u, first[0].id);
        pressure.assign(n, 1.0f);
        for (uint32_t c : { 0u, 1u, 2u, 4u, 5u, 7u }) { pressure[row2 + c] = 0.1f; }   // parts of 3, 2 and 1 cells
        detector.Detect(last, pressure.data(), nb.data(), 0.3f);
    };
    Dia::Core::Containers::DynamicArray<StormInfo> a, b;
    run(a);
    run(b);
    ASSERT_EQ(3u, a.Size());
    const StormInfo* part[4] = { nullptr, nullptr, nullptr, nullptr };
    for (uint32_t i = 0; i < a.Size(); ++i) { part[a[i].size] = &a[i]; }
    ASSERT_NE(nullptr, part[3]);
    ASSERT_NE(nullptr, part[2]);
    ASSERT_NE(nullptr, part[1]);
    EXPECT_EQ(1u, part[3]->id);
    EXPECT_FALSE(part[3]->isNew);
    EXPECT_EQ(2u, part[2]->id);   // seeded second in cell order
    EXPECT_EQ(3u, part[1]->id);
    EXPECT_TRUE(part[2]->isNew);
    EXPECT_TRUE(part[1]->isNew);
    ASSERT_EQ(3u, b.Size());
    for (uint32_t i = 0; i < 3; ++i)
    {
        EXPECT_EQ(a[i].id, b[i].id) << i;
        EXPECT_EQ(a[i].size, b[i].size) << i;
        EXPECT_EQ(a[i].anchor, b[i].anchor) << i;
    }
}

// ---- AC 20, 21 edges: the drought detector -----------------------------------------------------------------------------------

TEST(WeatherDebugEdgesDrought, AOneCellGridFlagsTheCellOnlyWhileTheWholeWindowIsDry)
{
    VectorHistory history(1, 3);
    std::vector<RegionId> regions(1, 4);
    for (uint32_t w = 0; w < 3; ++w) { history.Set(0, w, 0.0f); }
    DroughtDetector detector(1);
    EXPECT_EQ(DroughtError::None, detector.Detect(history, regions.data(), 3));
    ASSERT_EQ(1u, detector.RegionCount());
    EXPECT_EQ(4u, detector.Region(0).region);
    EXPECT_EQ(1u, detector.Region(0).count);
    history.Set(0, 2, 0.5f);   // the oldest week of the window is wet
    EXPECT_EQ(DroughtError::None, detector.Detect(history, regions.data(), 3));
    EXPECT_EQ(0u, detector.RegionCount());
    const Json::Value r = CoW::Weather::FindDroughtsReply(history, regions.data(), 2);   // a shorter window excludes it
    ASSERT_EQ(1u, r["regions"].size());
    EXPECT_EQ(1u, r["regions"][0u]["cell_count"].asUInt());
}

TEST(WeatherDebugEdgesDrought, AnAllDryWorldIsOneRegionOfEveryCellAndAnAllWetWorldHasNone)
{
    const uint32_t n = 48;
    std::vector<RegionId> regions(n, 2);
    VectorHistory dry(n, 4, 0.0f);
    DroughtDetector detector(n);
    EXPECT_EQ(DroughtError::None, detector.Detect(dry, regions.data(), 4));
    ASSERT_EQ(1u, detector.RegionCount());
    EXPECT_EQ(n, detector.Region(0).count);
    EXPECT_EQ(n, detector.DryCellCount());
    VectorHistory wet(n, 4, 0.5f);
    EXPECT_EQ(DroughtError::None, detector.Detect(wet, regions.data(), 4));
    EXPECT_EQ(0u, detector.RegionCount());
}

TEST(WeatherDebugEdgesDrought, OneWeekLooksOnlyAtTheNewestWeek)
{
    const uint32_t n = 48;
    std::vector<RegionId> regions(n, 1);
    VectorHistory history(n, 6);
    history.Set(7, 0, 0.0f);                                       // dry now only
    for (uint32_t w = 1; w < 6; ++w) { history.Set(8, w, 0.0f); }  // dry in every OLDER week, wet now
    DroughtDetector detector(n);
    ASSERT_EQ(DroughtError::None, detector.Detect(history, regions.data(), 1));
    ASSERT_EQ(1u, detector.RegionCount());
    ASSERT_EQ(1u, detector.Region(0).count);
    EXPECT_EQ(7u, detector.RegionCells(0)[0]);
}

TEST(WeatherDebugEdgesDrought, FiftyTwoWeeksIsTheWholeRetainedYearAndFiftyThreeNamesTheRetainedWindow)
{
    const uint32_t n = 48;
    std::vector<RegionId> regions(n, 1);
    VectorHistory history(n, 52);
    for (uint32_t w = 0; w < 52; ++w) { history.Set(5, w, 0.0f); }   // dry all year
    for (uint32_t w = 0; w < 51; ++w) { history.Set(6, w, 0.0f); }   // wet only in the oldest retained week
    DroughtDetector detector(n);
    ASSERT_EQ(DroughtError::None, detector.Detect(history, regions.data(), 52));
    ASSERT_EQ(1u, detector.RegionCount());
    ASSERT_EQ(1u, detector.Region(0).count);
    EXPECT_EQ(5u, detector.RegionCells(0)[0]);
    ASSERT_EQ(DroughtError::None, detector.Detect(history, regions.data(), 51));
    EXPECT_EQ(2u, detector.Region(0).count);   // cells 5 and 6
    EXPECT_EQ(DroughtError::WindowTooShort, detector.Detect(history, regions.data(), 53));
    EXPECT_EQ(52u, detector.RetainedWeeks());
    const Json::Value r = CoW::Weather::FindDroughtsReply(history, regions.data(), 53);
    ASSERT_TRUE(r["error"].isString());
    EXPECT_NE(std::string::npos, r["error"].asString().find("52")) << DumpJson(r);
}

// ---- AC 18 edges: rain shadow on degenerate grids -----------------------------------------------------------------------------

TEST(WeatherDebugEdgesRainShadow, AOneCellGridHasNoWindwardOrLeewardCellsAndAnEmptyGridIsAnError)
{
    using Draoi::HexWorld::Weather::WeatherFields;
    {
        const std::vector<uint32_t> nb = NeighbourTable(1, 1);
        WeatherFields fields;
        fields.Resize(1);
        fields.windDirection[0] = 1.0f;
        fields.precipitation[0] = 3.0f;
        const Json::Value r = CoW::Weather::FindRainShadowReply(fields, nb.data(), 1, 0);
        EXPECT_FALSE(r.isMember("error")) << DumpJson(r);
        EXPECT_EQ(0u, r["windward_cells"].asUInt());
        EXPECT_EQ(0u, r["leeward_cells"].asUInt());
        EXPECT_TRUE(r["windward_mean"].isNull());
        EXPECT_TRUE(r["leeward_mean"].isNull());
        EXPECT_TRUE(CoW::Weather::FindRainShadowReply(fields, nb.data(), 1, 1)["error"].isString());   // cellCount: off by one
    }
    {
        WeatherFields fields;
        fields.Resize(0);
        uint32_t dummy = 0;
        EXPECT_TRUE(CoW::Weather::FindRainShadowReply(fields, &dummy, 0, 0)["error"].isString());
    }
}

// ---- AC 12-15, 19 edges over the real stage ------------------------------------------------------------------------------------

class WeatherDebugEdgesCommandsTest : public ParamStageTest
{
protected:
    void SetUp() override
    {
        ParamStageTest::SetUp();
        ASSERT_TRUE(Load()) << err.key << ": " << err.reason;
        SpinUp(1);
        ASSERT_TRUE(stage.IsReadyForRevision(1));
        cmds.reset(new WeatherCommands(stage));
    }
    void TearDown() override
    {
        cmds.reset();
        ParamStageTest::TearDown();
    }
    Json::Value Args(const char* json) { return ParseJson(json); }
    void ExpectRefused(const Json::Value& reply, const char* what)
    {
        ASSERT_TRUE(reply.isObject()) << what;
        EXPECT_FALSE(reply["success"].asBool()) << what << " " << DumpJson(reply);
        EXPECT_FALSE(reply["error"].asString().empty()) << what << " " << DumpJson(reply);
    }
    std::unique_ptr<WeatherCommands> cmds;
    static constexpr uint32_t kCells = 48;   // the FakeWorldSource grid, 8 x 6
};

// The off-by-one cell: cellCount is out of range, cellCount - 1 is the last valid cell. Every cell-taking command.
TEST_F(WeatherDebugEdgesCommandsTest, ACellEqualToTheCellCountIsRefusedForEveryCellCommandAndTheLastCellIsAccepted)
{
    ExpectRefused(cmds->Force(Args(R"({"action":"rain","cell":48,"amount":0.5})")), "rain 48");
    ExpectRefused(cmds->Force(Args(R"({"action":"high_pressure","cell":48,"intensity":0.5,"weeks":3})")), "high_pressure 48");
    ExpectRefused(cmds->Force(Args(R"({"action":"storm","cell":48,"intensity":0.5,"weeks":3})")), "storm 48");
    ExpectRefused(cmds->Wind(Args(R"({"action":"set","cell":48,"degrees":10,"speed":0.5})")), "wind set 48");
    ExpectRefused(cmds->Find(Args(R"({"what":"rain_shadow","cell":48})")), "rain_shadow 48");
    EXPECT_EQ(0u, stage.QueueCount());

    EXPECT_TRUE(cmds->Force(Args(R"({"action":"rain","cell":47,"amount":0.5})"))["success"].asBool());
    EXPECT_TRUE(cmds->Force(Args(R"({"action":"high_pressure","cell":47,"intensity":0.5,"weeks":3})"))["success"].asBool());
    // Storm is an influence now (weather-influence Task 22a). This fixture loads no kinds, so the book refuses it with BadKind:
    // the last cell passed the cell check, the refusal is about the kind and not the cell.
    const Json::Value storm = cmds->Force(Args(R"({"action":"storm","cell":47,"intensity":0.5,"weeks":3})"));
    EXPECT_NE(std::string::npos, storm["error"].asString().find("BadKind")) << DumpJson(storm);
    EXPECT_TRUE(cmds->Wind(Args(R"({"action":"set","cell":47,"degrees":10,"speed":0.5})"))["success"].asBool());
    Step(0);
    EXPECT_TRUE(cmds->Find(Args(R"({"what":"rain_shadow","cell":47})"))["success"].asBool());
}

// AC 19 recovery: a full queue refuses, one step drains it, and the next command is accepted.
TEST_F(WeatherDebugEdgesCommandsTest, AFullQueueRefusesUntilAStepDrainsItThenTheNextCommandIsAccepted)
{
    for (uint32_t i = 0; i < 128; ++i) { ASSERT_TRUE(stage.QueueClearWindOverrides()) << i; }
    ExpectRefused(cmds->Wind(Args(R"({"action":"set","cell":1,"degrees":10,"speed":0.5})")), "full queue");
    EXPECT_EQ(128u, stage.QueueCount());
    Step(0);
    EXPECT_EQ(0u, stage.QueueCount());
    const Json::Value ok = cmds->Wind(Args(R"({"action":"set","cell":1,"degrees":10,"speed":0.5})"));
    EXPECT_TRUE(ok["success"].asBool()) << DumpJson(ok);
    EXPECT_EQ(1u, stage.QueueCount());
}

// Commands that reach a stage with no committed world: an error reply or an empty answer, never a crash, and nothing
// queued by the commands that need a cell or a record.
TEST(WeatherDebugEdgesBeforeTheFirstWorld, EveryHandlerAnswersAnObjectAndTheCellAndStateCommandsQueueNothing)
{
    CoW::Weather::WeatherStage bare;
    WeatherCommands cmds(bare);
    const Json::Value rain = cmds.Force(ParseJson(R"({"action":"rain","cell":0,"amount":0.5})"));
    const Json::Value storm = cmds.Force(ParseJson(R"({"action":"storm","cell":0,"intensity":0.5,"weeks":3})"));
    const Json::Value high = cmds.Force(ParseJson(R"({"action":"high_pressure","cell":0,"intensity":0.5,"weeks":3})"));
    const Json::Value wind = cmds.Wind(ParseJson(R"({"action":"set","cell":0,"degrees":10,"speed":0.5})"));
    const Json::Value region = cmds.Wind(ParseJson(R"({"action":"set_region","selector":"x","degrees":10,"speed":0.5})"));
    const Json::Value xport = cmds.State(ParseJson(R"({"action":"export","file":"nothing"})"));
    const Json::Value import = cmds.State(ParseJson(R"({"action":"import","file":"nothing"})"));
    const Json::Value preset = cmds.LoadPreset(ParseJson(R"({"name":"drought"})"));
    const Json::Value storms = cmds.Find(ParseJson(R"({"what":"storms"})"));
    const Json::Value droughts = cmds.Find(ParseJson(R"({"what":"droughts","weeks":2})"));
    const Json::Value shadow = cmds.Find(ParseJson(R"({"what":"rain_shadow","cell":0})"));
    const Json::Value profile = cmds.Info(ParseJson(R"({"what":"profile"})"));
    const Json::Value memory = cmds.Info(ParseJson(R"({"what":"memory"})"));
    const Json::Value* refused[] = { &rain, &storm, &high, &wind, &region, &xport, &import, &storms, &droughts, &shadow, &profile };
    for (const Json::Value* r : refused)
    {
        ASSERT_TRUE(r->isObject()) << DumpJson(*r);
        EXPECT_FALSE((*r)["success"].asBool()) << DumpJson(*r);
        EXPECT_FALSE((*r)["error"].asString().empty()) << DumpJson(*r);
    }
    EXPECT_TRUE(preset.isObject()) << DumpJson(preset);
    EXPECT_TRUE(memory.isObject());
    EXPECT_TRUE(memory["success"].asBool());
    EXPECT_EQ(0u, memory["cell_count"].asUInt());
    // The cell, selector, state and query commands queued nothing. (The preset may legitimately queue: it needs no cell.)
    const uint32_t afterPreset = bare.QueueCount();
    EXPECT_EQ(preset["success"].asBool() ? 1u : 0u, afterPreset);
    const Json::Value clear = cmds.Wind(ParseJson(R"({"action":"clear"})"));
    const Json::Value set = cmds.Params(ParseJson(R"({"action":"set","key":"solar.cloud_albedo","value":0.5})"));
    EXPECT_TRUE(clear.isObject());
    EXPECT_TRUE(set.isObject());
    EXPECT_TRUE(cmds.Params(ParseJson(R"({"action":"list"})")).isObject());
    EXPECT_TRUE(cmds.Params(ParseJson(R"({"action":"bogus"})")).isObject());
}

// AC 17, wider: the same equivalence over every forcing command kind and more steps than the single existing test.
TEST_F(WeatherDebugEdgesCommandsTest, DirectAndQueuedSinksStayIdenticalOverHighPressureRainWindAndFiveSteps)
{
    using CoW::Weather::DirectSink;
    using CoW::Weather::QueuedSink;
    RefSim ref(Snapshot());
    ASSERT_TRUE(Matches(ref));

    WeatherCommand high;
    high.kind = WeatherCommandKind::ForceHighPressure;
    high.cell = 9;
    high.intensity = 0.9f;
    high.weeks = 4;

    WeatherCommand rain;
    rain.kind = WeatherCommandKind::ForceRain;
    rain.cell = 30;
    rain.amount = 0.7f;
    rain.weeks = 3;

    WeatherCommand wind;
    wind.kind = WeatherCommandKind::WindSet;
    wind.cell = 20;
    wind.radians = 4.0f;
    wind.speed = 0.9f;

    WeatherCommand storm;
    storm.kind = WeatherCommandKind::ForceStorm;
    storm.cell = 40;
    storm.intensity = 0.6f;
    storm.weeks = 6;

    WeatherCommand clear;
    clear.kind = WeatherCommandKind::WindClear;

    DirectSink direct(ref.sim);
    QueuedSink queued(stage);
    auto both = [&](const WeatherCommand& c) {
        ASSERT_TRUE(direct.Apply(c).success);
        ASSERT_TRUE(queued.Apply(c).success);
    };
    both(high);
    both(rain);
    ref.Live(0);
    Step(0);
    EXPECT_TRUE(Matches(ref)) << "week 0";
    both(wind);
    both(storm);
    ref.Live(7);
    Step(7);
    EXPECT_TRUE(Matches(ref)) << "week 1";
    ref.Live(14);
    Step(14);
    EXPECT_TRUE(Matches(ref)) << "week 2";
    both(clear);
    ref.Live(21);
    Step(21);
    EXPECT_TRUE(Matches(ref)) << "week 3";
    ref.Live(28);
    Step(28);
    EXPECT_TRUE(Matches(ref)) << "week 4";
}

// AC 25: step_ms comes from the stage base: it is written by an applied step (bounded by that step's Run wall time) and a
// discarded step leaves it alone.
TEST_F(WeatherDebugEdgesCommandsTest, StepMsIsWrittenByAnAppliedStepAndLeftAloneByADiscardedOne)
{
    namespace Metric = Dia::Observation::Metric;
    Metric::Gauge* gauge = Metric::MetricRegistry::Instance().FindGauge(
        Dia::Core::StringCRC(CoW::World::MetricName(CoW::World::kWeather, "step_ms").c_str()));
    ASSERT_NE(nullptr, gauge);

    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(0));
    const auto begin = std::chrono::steady_clock::now();
    stage.Run(exec);
    const double wallMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    stage.Commit();
    const double applied = gauge->Value();
    EXPECT_GE(applied, 0.0);
    EXPECT_LE(applied, wallMs + 0.001);

    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(7));
    stage.Run(exec);
    stage.OnWorldComplete(2);   // the world changes mid-step: the step is discarded at Commit
    stage.Commit();
    EXPECT_DOUBLE_EQ(applied, gauge->Value());
}

// ---- AC 16 edge: state import with unknown keys ------------------------------------------------------------------------------

std::string ReadLayersSidecarText()
{
    std::error_code ec;
    fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const fs::path candidate = dir / "Cluiche/Assets/CoW/Global/Weather/weather_layers.schema.json";
        if (fs::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
        const fs::path parent = dir.parent_path();
        if (parent == dir) { break; }
        dir = parent;
    }
    ADD_FAILURE() << "layers sidecar not found";
    return std::string();
}

class WeatherDebugEdgesStateTest : public ParamStageTest
{
protected:
    void SetUp() override
    {
        ParamStageTest::SetUp();
        ASSERT_TRUE(Load()) << err.key << ": " << err.reason;
        Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(ReadLayersSidecarText().c_str(), "layers.json");
        ASSERT_TRUE(r.mOk);
        for (unsigned i = 0; i < r.mEntries.Size(); ++i) { ASSERT_EQ(Dia::ValueSchema::RegisterResult::Ok, layers.Register(r.mEntries[i])); }
        layers.Publish();
        Draoi::HexWorld::SaveError serr;
        ASSERT_TRUE(CoW::Weather::ResolveWeatherSaveFields(layers, fields, serr)) << serr.field.AsCStr();
        spec = CoW::Weather::WeatherSaveRecordSpec(fields);
        static int counter = 0;
        dir = fs::temp_directory_path() / ("cow_weather_edges_state_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" + std::to_string(counter++));
        fs::remove_all(dir);
        SpinUp(1);
        ASSERT_TRUE(stage.IsReadyForRevision(1));
    }
    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(dir, ec);
        ParamStageTest::TearDown();
    }
    fs::path PathOf(const std::string& file) const { return dir / (file + ".json"); }

    Dia::ValueSchema::ValueSchemaRegistry layers;
    Draoi::HexWorld::SavedField fields[CoW::Weather::kWeatherSaveFieldCount];
    CoW::WorldStep::RecordSpec spec;
    fs::path dir;
};

// Decision documented by this test: the codec reads the keys it knows and ignores the rest, so a file with extra
// unknown keys (top level, and inside the field block) imports cleanly and queues one replacement.
TEST_F(WeatherDebugEdgesStateTest, AnImportedFileWithExtraUnknownKeysIsAcceptedAndTheUnknownKeysAreIgnored)
{
    Step(0);
    ASSERT_TRUE(CoW::Weather::ExportWeatherState(stage, dir.string(), "extra").ok);
    std::ifstream in(PathOf("extra"), std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    in.close();
    Json::Value doc = ParseJson(ss.str());
    ASSERT_TRUE(doc.isObject());
    doc["unexpected_top_level_key"] = "ignored";
    doc["another_unknown"] = Json::Value(Json::arrayValue);
    {
        std::ofstream out(PathOf("extra"), std::ios::binary | std::ios::trunc);
        out << Draoi::HexWorld::Serialize(doc);
    }
    const uint32_t before = stage.QueueCount();
    const CoW::Weather::WeatherStateResult r = CoW::Weather::ImportWeatherState(stage, spec, dir.string(), "extra");
    EXPECT_TRUE(r.ok) << r.message;
    EXPECT_EQ(before + 1, stage.QueueCount());
}
}  // namespace

// ---- A zero-cell grid: the drought read loop must not index an empty array (was an assert, found by the gap audit) -----

namespace
{
class EmptyGridHistory : public CoW::Weather::IPrecipitationHistory
{
public:
    bool IsTracked() const override { return true; }
    uint32_t RetainedWeeks() const override { return 4; }
    uint32_t CellCount() const override { return 0; }
    bool ReadWeek(uint32_t weeksAgo, float*, uint32_t n) const override { return weeksAgo < 4 && n == 0; }
};
}  // namespace

TEST(WeatherDebugEdgesDrought, AnEmptyGridHasNoDroughtAndDoesNotAssert)
{
    EmptyGridHistory history;
    CoW::Weather::DroughtDetector detector(0);
    const Draoi::HexWorld::RegionId noCells = Draoi::HexWorld::kNoRegion;   // a non-null pointer to a zero-length region map
    EXPECT_EQ(CoW::Weather::DroughtError::None, detector.Detect(history, &noCells, 2));
    EXPECT_EQ(0u, detector.RegionCount());
    EXPECT_EQ(0u, detector.DryCellCount());
    const Json::Value r = CoW::Weather::FindDroughtsReply(history, &noCells, 2);
    EXPECT_FALSE(r.isMember("error"));
    EXPECT_EQ(0u, r["regions"].size());
    // A null region map is still the explicit "region ids unavailable" error, never a silent empty answer.
    EXPECT_TRUE(CoW::Weather::FindDroughtsReply(history, nullptr, 2).isMember("error"));
}
