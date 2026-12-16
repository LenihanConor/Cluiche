// A5 Hydrology-Debug task 28: the debug card's stats value (AC 28 data half, AC 42 data half). Suite HydrologyDebugStats.
// Task 29 (the DIA_DEBUG domain and card rendering) appends its suites to this file.
#include "HydrologyStageTestFixture.h"

#include <World/Hydrology/Debug/HydrologyDebugStats.h>
#ifdef DIA_DEBUG
#include <DiaCellLayers/Testing/LogCapture.h>
#include <DiaCore/DebugDomain/DebugGroupAccents.h>
#include <World/Hydrology/Debug/HydrologyDebugDomain.h>
#endif
#include <World/Hydrology/HydrologyParameterRules.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <type_traits>

namespace
{
using Dia::Core::StringCRC;
using CoW::Hydrology::BuildHydrologyDebugStats;
using CoW::Hydrology::HydrologyDebugStats;
using CoW::Hydrology::HydrologyEventCounts;
using CoW::Hydrology::HydrologyParamRow;
using CoW::Hydrology::InitOnlyValueOf;
using CoW::Hydrology::MakeParamRow;
using CoW::Hydrology::WaterByStore;

constexpr const char* kShippedSidecar = "Cluiche/Assets/CoW/Global/Hydrology/hydro_parameters.schema.json";

std::string ReadShippedSidecar()
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / kShippedSidecar;
        if (std::filesystem::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) { break; }
        dir = parent;
    }
    ADD_FAILURE() << "hydrology sidecar not found";
    return std::string();
}

class TextSource : public CoW::Hydrology::IHydrologySidecarSource
{
public:
    bool Read(std::string& out, std::string&) override { out = ReadShippedSidecar(); return true; }
};

// Compile-time absence of fields (AC 28): detection idiom for a named member.
template <typename T, typename = void> struct HasStepMs : std::false_type {};
template <typename T> struct HasStepMs<T, std::void_t<decltype(std::declval<T>().stepMs)>> : std::true_type {};
template <typename T, typename = void> struct HasLastStepMs : std::false_type {};
template <typename T> struct HasLastStepMs<T, std::void_t<decltype(std::declval<T>().lastStepMs)>> : std::true_type {};
template <typename T, typename = void> struct HasOverlayEnabled : std::false_type {};
template <typename T> struct HasOverlayEnabled<T, std::void_t<decltype(std::declval<T>().overlayEnabled)>> : std::true_type {};
template <typename T, typename = void> struct HasOverlay : std::false_type {};
template <typename T> struct HasOverlay<T, std::void_t<decltype(std::declval<T>().overlay)>> : std::true_type {};

class HydrologyDebugStatsTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        stage.SetWorldSource(&source);
        stage.SetRegistry(&T::ShippedBiomeRegistry());
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(HydrologyStage::LaunchMode::kSynchronous);
        stage.SetWeatherView(&view);
        stage.SetSidecarSource(&sidecar);
        stage.Start();
    }
    void TearDown() override { stage.Stop(); }
    void LoadAndSpinUp()
    {
        CoW::Hydrology::ParamError err;
        ASSERT_TRUE(stage.LoadParameters(err));
        stage.OnWorldComplete(1);
        stage.Update();
    }
    void Step(uint32_t week)
    {
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(static_cast<uint64_t>(week) * CoW::kDaysPerWeek));
        stage.Run(exec);
        stage.Commit();
    }
    HydrologyDebugStats Build(const HydrologySimulation* sim, uint64_t week = 0)
    {
        return BuildHydrologyDebugStats(stage, sim, week, HydrologyEventCounts(), false);
    }
    static const HydrologyParamRow* Find(const HydrologyDebugStats& s, const char* key)
    {
        for (const HydrologyParamRow& r : s.params) { if (r.key == key) { return &r; } }
        return nullptr;
    }

    FakeWorldSource source;
    FakeHold hold;
    FakeView view;
    TextSource sidecar;
    HydrologyStage stage;
    Dia::ParallelExecutor::SerialExecutor exec;
};

// ---- AC 28 data half: no overlay toggle, no step_ms ------------------------------------------------------------------------

TEST(HydrologyDebugStats, TheStructHasNoStepMsAndNoOverlayField)
{
    static_assert(!HasStepMs<HydrologyDebugStats>::value, "AC 28: no step_ms row");
    static_assert(!HasLastStepMs<HydrologyDebugStats>::value, "AC 28: no step_ms row");
    static_assert(!HasOverlayEnabled<HydrologyDebugStats>::value, "AC 28: no overlay toggle");
    static_assert(!HasOverlay<HydrologyDebugStats>::value, "AC 28: no overlay toggle");
    // And the detection idiom is live: it sees a field that does exist.
    struct WithStepMs { double stepMs; };
    static_assert(HasStepMs<WithStepMs>::value, "the detection idiom works");
    EXPECT_TRUE(HasStepMs<WithStepMs>::value);
    EXPECT_FALSE(HasStepMs<HydrologyDebugStats>::value);
}

TEST(HydrologyDebugStats, DefaultsOmitSuccessionAndPresetsUntilTheyExist)
{
    const HydrologyDebugStats s;
    EXPECT_FALSE(s.committed);
    EXPECT_FALSE(s.successionKnown);
    EXPECT_FALSE(s.forcedYearPresetsAvailable);
    EXPECT_TRUE(s.presetName.empty());
    EXPECT_TRUE(s.presetNames.empty());
    EXPECT_TRUE(s.params.empty());
    EXPECT_TRUE(s.healthText.empty());
    EXPECT_FALSE(s.water.largestTreeNodesKnown);
}

// ---- AC 42 data half: the pending flag -------------------------------------------------------------------------------------

TEST(HydrologyDebugStats, AnInitOnlyRowIsPendingOnlyWhenStoredDiffersFromInUse)
{
    const HydrologyParamRow same = MakeParamRow("basin.depth_scale", 0.5f, 0.0f, 1.0f, true, true, 0.5f);
    EXPECT_TRUE(same.initOnly);
    EXPECT_FALSE(same.pendingUntilNextWorld);
    EXPECT_FLOAT_EQ(0.5f, same.stored);
    EXPECT_FLOAT_EQ(0.5f, same.inUse);

    const HydrologyParamRow differs = MakeParamRow("basin.depth_scale", 0.8f, 0.0f, 1.0f, true, true, 0.5f);
    EXPECT_TRUE(differs.pendingUntilNextWorld);
    EXPECT_FLOAT_EQ(0.8f, differs.stored);
    EXPECT_FLOAT_EQ(0.5f, differs.inUse);
    EXPECT_FLOAT_EQ(0.0f, differs.minimum);
    EXPECT_FLOAT_EQ(1.0f, differs.maximum);
}

TEST(HydrologyDebugStats, ANonInitOnlyRowIsNeverPendingEvenWhenTheValuesDiffer)
{
    const HydrologyParamRow row = MakeParamRow("freeze.rate", 0.8f, 0.0f, 1.0f, false, true, 0.5f);
    EXPECT_FALSE(row.initOnly);
    EXPECT_FALSE(row.pendingUntilNextWorld);
}

TEST(HydrologyDebugStats, AnInitOnlyRowWithNoRunningSimIsNotPendingAndInUseEqualsStored)
{
    const HydrologyParamRow row = MakeParamRow("basin.depth_scale", 0.8f, 0.0f, 1.0f, true, false, 99.0f);
    EXPECT_FALSE(row.inUseKnown);
    EXPECT_FALSE(row.pendingUntilNextWorld);
    EXPECT_FLOAT_EQ(0.8f, row.inUse);
}

TEST(HydrologyDebugStats, InitOnlyValueOfReadsEachInitOnlyMemberAndRefusesOtherKeys)
{
    Draoi::HexWorld::Hydrology::HydrologyParameters p;
    p.basinDepthScale = 1.0f; p.basinMinCells = 7; p.basinMinCapacity = 3.0f;
    p.initSoilFraction = 0.1f; p.initGroundFraction = 0.2f; p.initRiverBaseline = 0.3f;
    p.spinupLakeSeedCold = 0.4f; p.spinupGlacierSeedMax = 0.5f;
    p.freezeRate = 9.0f;
    const struct { const char* key; float value; } expected[] = {
        { "basin.depth_scale", 1.0f }, { "basin.min_cells", 7.0f }, { "basin.min_capacity", 3.0f },
        { "init.soil_fraction", 0.1f }, { "init.ground_fraction", 0.2f }, { "init.river_baseline", 0.3f },
        { "spinup.lake_seed_cold", 0.4f }, { "spinup.glacier_seed_max", 0.5f } };
    for (const auto& e : expected)
    {
        float v = -1.0f;
        EXPECT_TRUE(InitOnlyValueOf(e.key, p, v)) << e.key;
        EXPECT_FLOAT_EQ(e.value, v) << e.key;
    }
    // Every key the rules call init-only is covered by the mapping.
    uint32_t n = 0;
    const char* const* exact = CoW::Hydrology::ParameterRules::InitOnlyKeys(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        float v;
        EXPECT_TRUE(InitOnlyValueOf(exact[i], p, v)) << exact[i];
    }
    float v = -1.0f;
    EXPECT_FALSE(InitOnlyValueOf("freeze.rate", p, v));
    EXPECT_FALSE(InitOnlyValueOf(nullptr, p, v));
}

// ---- builder over a real stage ---------------------------------------------------------------------------------------------

TEST_F(HydrologyDebugStatsTest, BeforeAnyCommitTheStatsAreNotCommittedButTheParametersAreListed)
{
    LoadAndSpinUp();
    const HydrologyDebugStats s = Build(nullptr);
    EXPECT_FALSE(s.committed);
    EXPECT_TRUE(s.paramsLoaded);
    EXPECT_EQ("file", s.parameterSource);
    ASSERT_FALSE(s.params.empty());
    const HydrologyParamRow* row = Find(s, "freeze.rate");
    ASSERT_NE(nullptr, row);
    EXPECT_FALSE(row->initOnly);
    EXPECT_LT(row->minimum, row->maximum);
    EXPECT_GE(row->stored, row->minimum);
    EXPECT_LE(row->stored, row->maximum);
    // No per-biome table columns on the card.
    for (const HydrologyParamRow& r : s.params) { EXPECT_EQ(std::string::npos, r.key.find("Biome.")) << r.key; }
    EXPECT_EQ(0u, s.pendingInitOnlyCount);
}

TEST_F(HydrologyDebugStatsTest, WaterByStoreAndWeekMatchTheCommittedTotalsAfterNWeeks)
{
    LoadAndSpinUp();
    for (uint32_t w = 1; w <= 5; ++w) { Step(w); }
    const HydrologySimulation* sim = stage.CommittedSim();
    ASSERT_NE(nullptr, sim);
    const HydrologyDebugStats s = Build(sim, 5);
    EXPECT_TRUE(s.committed);
    EXPECT_EQ(5u, s.week);
    const WaterByStore expected = WaterByStore::FromTotals(sim->LastTotals());
    EXPECT_DOUBLE_EQ(expected.surface, s.water.surface);
    EXPECT_DOUBLE_EQ(expected.soil, s.water.soil);
    EXPECT_DOUBLE_EQ(expected.ground, s.water.ground);
    EXPECT_DOUBLE_EQ(expected.riverStore, s.water.riverStore);
    EXPECT_DOUBLE_EQ(expected.ice, s.water.ice);
    EXPECT_DOUBLE_EQ(expected.glacier, s.water.glacier);
    EXPECT_DOUBLE_EQ(expected.basins, s.water.basins);
    EXPECT_DOUBLE_EQ(expected.in, s.water.in);
    EXPECT_DOUBLE_EQ(expected.error, s.water.error);
    EXPECT_EQ(expected.largestTreeNodes, s.water.largestTreeNodes);
    EXPECT_TRUE(s.water.largestTreeNodesKnown);
    EXPECT_GT(s.water.in, 0.0);
    EXPECT_FALSE(s.successionKnown);
}

TEST_F(HydrologyDebugStatsTest, InputSourceHealthAndCountsComeFromTheStage)
{
    LoadAndSpinUp();
    Step(1);
    HydrologyEventCounts counts;
    counts.floodStart = 2; counts.riverDry = 1;
    const HydrologyDebugStats s = BuildHydrologyDebugStats(stage, stage.CommittedSim(), 1, counts, true);
    EXPECT_EQ("weather", s.inputSource);
    EXPECT_TRUE(s.inputKnown);
    EXPECT_NEAR(0.3f, s.meanWater, 1e-5f);
    EXPECT_TRUE(s.commandsRegistered);
    EXPECT_EQ(3u, s.events.Total());
    EXPECT_FALSE(s.degraded);
    EXPECT_FALSE(s.failing);
    EXPECT_TRUE(s.healthText.empty());

    stage.FailStage("test_fault", 1);
    const HydrologyDebugStats failing = Build(stage.CommittedSim(), 1);
    EXPECT_TRUE(failing.failing);
    EXPECT_EQ("test_fault", failing.healthText);
}

TEST_F(HydrologyDebugStatsTest, AStoredInitOnlyChangeIsPendingUntilTheNextWorldAndALiveOneIsNot)
{
    LoadAndSpinUp();
    Step(1);
    Dia::Attribute::ParameterFile* file = stage.ParameterFile();
    ASSERT_NE(nullptr, file);
    const HydrologyDebugStats before = Build(stage.CommittedSim(), 1);
    for (const HydrologyParamRow& r : before.params)
    {
        if (r.initOnly) { EXPECT_TRUE(r.inUseKnown) << r.key; EXPECT_FALSE(r.pendingUntilNextWorld) << r.key; EXPECT_FLOAT_EQ(r.stored, r.inUse) << r.key; }
    }
    const HydrologyParamRow* depth = Find(before, "basin.depth_scale");
    const HydrologyParamRow* rate = Find(before, "freeze.rate");
    ASSERT_NE(nullptr, depth);
    ASSERT_NE(nullptr, rate);
    ASSERT_TRUE(depth->initOnly);
    ASSERT_NE(depth->stored, depth->maximum) << "the test needs headroom in the range";

    // A pack stores the init-only value (deferred) and changes a live one in the same call.
    std::ostringstream pack;
    pack << "{\"format\":\"draoi.hydro_params\",\"version\":1,\"basin.depth_scale\":" << depth->maximum
         << ",\"freeze.rate\":" << rate->maximum << "}";
    Json::Value packJson;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(pack.str(), packJson));
    CoW::Hydrology::ParamError err;
    ASSERT_TRUE(stage.ApplyPack(packJson, nullptr, err));

    const HydrologyDebugStats after = Build(stage.CommittedSim(), 1);
    const HydrologyParamRow* depthAfter = Find(after, "basin.depth_scale");
    const HydrologyParamRow* rateAfter = Find(after, "freeze.rate");
    ASSERT_NE(nullptr, depthAfter);
    ASSERT_NE(nullptr, rateAfter);
    EXPECT_TRUE(depthAfter->pendingUntilNextWorld);
    EXPECT_FLOAT_EQ(depth->maximum, depthAfter->stored);
    EXPECT_FLOAT_EQ(depth->stored, depthAfter->inUse);   // the running sim still lives with the old value
    EXPECT_FALSE(rateAfter->pendingUntilNextWorld);
    EXPECT_FLOAT_EQ(rate->maximum, rateAfter->stored);
    EXPECT_EQ(1u, after.pendingInitOnlyCount);

    // The next world: the sim is initialised with the stored value, so nothing is pending.
    stage.OnWorldComplete(2);
    stage.Update();
    Step(1);
    const HydrologyDebugStats next = Build(stage.CommittedSim(), 1);
    ASSERT_NE(nullptr, Find(next, "basin.depth_scale"));
    EXPECT_FALSE(Find(next, "basin.depth_scale")->pendingUntilNextWorld);
    EXPECT_EQ(0u, next.pendingInitOnlyCount);
}
}

// ---- Task 29: the DIA_DEBUG domain and card (AC 28, AC 42). Suite HydrologyDebugDomain ----------------------------------------
#ifdef DIA_DEBUG
namespace
{
using CoW::Hydrology::HydrologyDebugDomain;
using Dia::CellLayers::Testing::LogCapture;

HydrologyDebugStats ReadyStats()
{
    HydrologyDebugStats s;
    s.committed = true;
    s.week = 22;
    s.inputKnown = true;
    s.paramsLoaded = true;
    s.parameterSource = "file";
    s.water.soil = 4210; s.water.ground = 6880; s.water.surface = 640; s.water.riverStore = 910;
    s.water.basins = 3120; s.water.ice = 980; s.water.glacier = 1680;
    s.water.in = 1240; s.water.seaOut = 610; s.water.etOut = 530; s.water.error = 0.0003;
    s.water.largestTreeNodes = 212; s.water.largestTreeNodesKnown = true;
    s.presetNames = { "temperate", "monsoon" };
    s.presetName = "temperate";
    s.params.push_back(MakeParamRow("soil.field_capacity", 0.62f, 0.2f, 1.0f, false, false, 0.0f));
    s.params.push_back(MakeParamRow("basin.depth_scale", 1.5f, 0.5f, 2.5f, true, true, 1.2f));
    s.params.push_back(MakeParamRow("basin.min_cells", 6.0f, 2.0f, 14.0f, true, true, 6.0f));
    s.pendingInitOnlyCount = 1;
    return s;
}

Json::Value Render(HydrologyDebugDomain& d)
{
    Json::Value out;
    d.GetJSONState(out);
    return out;
}

std::string Text(const Json::Value& v) { return Json::FastWriter().write(v); }

const Json::Value* Section(const Json::Value& card, const char* title)
{
    for (const Json::Value& s : card["sections"]) { if (s["title"].asString() == title) { return &s; } }
    return nullptr;
}

const Json::Value* RowOf(const Json::Value& sec, const char* label)
{
    for (const Json::Value& r : sec["rows"]) { if (r["label"].asString() == label) { return &r; } }
    return nullptr;
}
}

TEST(HydrologyDebugDomainIdentity, DescriptionAtMostEightyCharsAccentIsAGroupConstantAndIdsAreStable)   // AC 28
{
    HydrologyDebugDomain d;
    ASSERT_NE(nullptr, d.GetDescription());
    EXPECT_GT(std::strlen(d.GetDescription()), 0u);
    EXPECT_LE(std::strlen(d.GetDescription()), 80u);
    EXPECT_TRUE(d.GetAccentColour() == Dia::VisualDebugger::DebugGroupAccents::kSpatial);
    EXPECT_EQ(StringCRC("Hydrology"), d.GetDomainId());
    EXPECT_STREQ("Hydrology", d.GetDisplayName());
    EXPECT_EQ(StringCRC("Systems"), d.GetGroup());
    EXPECT_FALSE(d.HasWorldDrawers());
}

TEST(HydrologyDebugDomainIdentity, TheDescriptorUsesExactlyWorldClockHealthViewer)
{
    const Dia::VisualDebugger::CardDescriptor desc = CoW::Hydrology::MakeHydrologyCardDescriptor();
    ASSERT_EQ(4u, desc.uses.size());
    EXPECT_EQ(StringCRC("world"), desc.uses[0]);
    EXPECT_EQ(StringCRC("clock"), desc.uses[1]);
    EXPECT_EQ(StringCRC("health"), desc.uses[2]);
    EXPECT_EQ(StringCRC("viewer"), desc.uses[3]);
}

TEST(HydrologyDebugDomainHeadline, WaitingSpinningReadyAndFailingPrecedence)
{
    HydrologyDebugDomain d;
    HydrologyDebugStats s;
    d.SetStats(s);
    EXPECT_NE(std::string::npos, Render(d)["headline"].asString().find("waiting for world"));

    s = ReadyStats();
    s.inputKnown = false;
    d.SetStats(s);
    EXPECT_NE(std::string::npos, Render(d)["headline"].asString().find("spinning up"));

    s = ReadyStats();
    d.SetStats(s);
    const std::string ready = Render(d)["headline"].asString();
    EXPECT_NE(std::string::npos, ready.find("wk 22"));
    EXPECT_EQ(std::string::npos, ready.find("degraded"));

    s.degraded = true;
    s.healthText = "balance out of tolerance";
    d.SetStats(s);
    EXPECT_NE(std::string::npos, Render(d)["headline"].asString().find("degraded"));

    s.failing = true;
    s.healthText = "non-finite water total";
    s.committed = false;   // failing wins over waiting
    d.SetStats(s);
    const std::string failing = Render(d)["headline"].asString();
    EXPECT_NE(std::string::npos, failing.find("failing: non-finite water total"));
}

TEST(HydrologyDebugDomainStatus, DegradedIsAWarnChipWithTheCauseAndFailingIsABadBanner)
{
    HydrologyDebugDomain d;
    HydrologyDebugStats s = ReadyStats();
    d.SetStats(s);
    Json::Value card = Render(d);
    EXPECT_EQ("ok", card["status"]["chips"][0]["tone"].asString());
    EXPECT_TRUE(card["status"]["banner"].isNull());

    s.degraded = true;
    s.healthText = "water balance out of tolerance";
    d.SetStats(s);
    card = Render(d);
    EXPECT_EQ("warn", card["status"]["chips"][0]["tone"].asString());
    EXPECT_NE(std::string::npos, card["status"]["chips"][0]["text"].asString().find("water balance out of tolerance"));

    s.failing = true;
    d.SetStats(s);
    card = Render(d);
    EXPECT_EQ("bad", card["status"]["chips"][0]["tone"].asString());
    EXPECT_EQ("bad", card["status"]["banner"]["tone"].asString());
    EXPECT_EQ("water balance out of tolerance", card["status"]["banner"]["why"].asString());
}

TEST(HydrologyDebugDomainCard, SectionsAreInMockupOrderAndSuccessionIsNotAvailable)   // AC 28
{
    HydrologyDebugDomain d;
    d.SetStats(ReadyStats());
    const Json::Value card = Render(d);
    const char* expected[] = { "Water input", "Parameters", "Water by store", "Balance & flows", "Succession" };
    ASSERT_EQ(5u, card["sections"].size());
    for (Json::ArrayIndex i = 0; i < 5; ++i) { EXPECT_EQ(expected[i], card["sections"][i]["title"].asString()); }
    const Json::Value* succ = Section(card, "Succession");
    ASSERT_NE(nullptr, succ);
    ASSERT_NE(nullptr, RowOf(*succ, "Counters"));
    EXPECT_EQ("not available", (*RowOf(*succ, "Counters"))["value"].asString());
}

TEST(HydrologyDebugDomainCard, ReadoutsShowWaterByStoreBalanceErrorAsPlainNumberAndFlows)
{
    HydrologyDebugDomain d;
    d.SetStats(ReadyStats());
    const Json::Value card = Render(d);
    const Json::Value* stores = Section(card, "Water by store");
    ASSERT_NE(nullptr, stores);
    for (const char* name : { "Soil", "Ground", "Surface", "River", "Basin", "Ice", "Glacier" })
    {
        const Json::Value* r = RowOf(*stores, name);
        ASSERT_NE(nullptr, r) << name;
        EXPECT_TRUE((*r)["bar"].isObject()) << name;
    }
    EXPECT_EQ("4210", (*RowOf(*stores, "Soil"))["value"].asString());
    const Json::Value* flows = Section(card, "Balance & flows");
    ASSERT_NE(nullptr, flows);
    const Json::Value* err = RowOf(*flows, "Balance error");
    ASSERT_NE(nullptr, err);
    EXPECT_EQ("0.0003", (*err)["value"].asString());
    EXPECT_TRUE((*err)["bar"].isNull());   // a plain number, not a gauge
    EXPECT_EQ("1240", (*RowOf(*flows, "In (rain, melt)"))["value"].asString());
    EXPECT_EQ("610", (*RowOf(*flows, "To sea"))["value"].asString());
    EXPECT_EQ("530", (*RowOf(*flows, "Evaporation"))["value"].asString());
    EXPECT_EQ("212", (*RowOf(*flows, "Largest river tree"))["value"].asString());
}

TEST(HydrologyDebugDomainPending, TheMarkerAppearsOnlyForADifferingInitOnlyRow)   // AC 42
{
    HydrologyDebugDomain d;
    HydrologyDebugStats s = ReadyStats();
    d.SetStats(s);
    Json::Value card = Render(d);
    const Json::Value* params = Section(card, "Parameters");
    ASSERT_NE(nullptr, params);
    size_t pendingRows = 0;
    for (const Json::Value& r : (*params)["rows"])
    {
        if (r["value"].asString() == "pending until next world") { ++pendingRows; }
    }
    EXPECT_EQ(1u, pendingRows);
    EXPECT_EQ(1u, Text(card).find("pending until next world") == std::string::npos ? 0u : 1u);
    // The row right after basin.depth_scale carries it; the matching init-only row and the live row do not.
    const Json::Value& rows = (*params)["rows"];
    ASSERT_EQ(4u, rows.size());
    EXPECT_EQ("basin.depth_scale", rows[1]["label"].asString());
    EXPECT_EQ("pending until next world", rows[2]["value"].asString());
    EXPECT_EQ("basin.min_cells", rows[3]["label"].asString());

    s.params[1] = MakeParamRow("basin.depth_scale", 1.2f, 0.5f, 2.5f, true, true, 1.2f);   // now matches
    s.pendingInitOnlyCount = 0;
    d.SetStats(s);
    EXPECT_EQ(std::string::npos, Text(Render(d)).find("pending until"));
}

TEST(HydrologyDebugDomainParams, RowsCarryTheStoredValueAndTheSidecarRangeAsABar)
{
    HydrologyDebugDomain d;
    d.SetStats(ReadyStats());
    const Json::Value card = Render(d);
    const Json::Value* params = Section(card, "Parameters");
    ASSERT_NE(nullptr, params);
    const Json::Value* r = RowOf(*params, "soil.field_capacity");
    ASSERT_NE(nullptr, r);
    EXPECT_EQ("0.62", (*r)["value"].asString());
    EXPECT_NEAR(0.2, (*r)["bar"]["min"].asDouble(), 1e-6);
    EXPECT_DOUBLE_EQ(1.0, (*r)["bar"]["max"].asDouble());
    EXPECT_NEAR(0.62, (*r)["bar"]["value"].asDouble(), 1e-6);
}

TEST(HydrologyDebugDomainPresets, ListNamesAnEmptyListShowsEmptyTextAndForcedYearsDisableWithAReason)
{
    HydrologyDebugDomain d;
    HydrologyDebugStats s = ReadyStats();
    d.SetStats(s);
    Json::Value card = Render(d);
    const Json::Value* in = Section(card, "Water input");
    ASSERT_NE(nullptr, in);
    ASSERT_NE(nullptr, RowOf(*in, "temperate"));
    ASSERT_NE(nullptr, RowOf(*in, "monsoon"));
    const Json::Value* wet = RowOf(*in, "Force wet year");
    ASSERT_NE(nullptr, wet);
    EXPECT_TRUE((*wet)["disabled"].asBool());
    EXPECT_FALSE((*wet)["reason"].asString().empty());
    EXPECT_TRUE((*wet)["command"].isNull());

    s.forcedYearPresetsAvailable = true;
    s.presetNames.clear();
    d.SetStats(s);
    card = Render(d);
    in = Section(card, "Water input");
    ASSERT_NE(nullptr, in);
    EXPECT_FALSE((*in)["empty"].asString().empty());
    wet = RowOf(*in, "Force wet year");
    ASSERT_NE(nullptr, wet);
    EXPECT_TRUE((*wet)["disabled"].isNull() || !(*wet)["disabled"].asBool());
    EXPECT_EQ("force_year", (*wet)["command"]["name"].asString());
}

TEST(HydrologyDebugDomainJson, NoOverlayToggleOrStepMsAnywhereInTheCard)   // AC 28
{
    HydrologyDebugDomain d;
    HydrologyDebugStats s = ReadyStats();
    s.forcedYearPresetsAvailable = true;
    s.degraded = true;
    s.healthText = "balance";
    d.SetStats(s);
    const std::string text = Text(Render(d));
    EXPECT_EQ(std::string::npos, text.find("step_ms"));
    EXPECT_EQ(std::string::npos, text.find("overlay"));
    EXPECT_EQ(std::string::npos, text.find("toggle"));
    EXPECT_EQ(std::string::npos, std::string(d.GetDescription()).find("overlay"));
}

TEST(HydrologyDebugDomainJson, RendersFromTheStoredCopyOnly)   // AC 28
{
    HydrologyDebugDomain d;
    HydrologyDebugStats s = ReadyStats();
    d.SetStats(s);
    const std::string before = Text(Render(d));
    s.week = 99;
    s.water.soil = 1;
    s.degraded = true;
    s.params.clear();
    s.presetNames.clear();
    EXPECT_EQ(before, Text(Render(d)));
    d.SetStats(s);
    EXPECT_NE(before, Text(Render(d)));
}

TEST(HydrologyDebugDomainFooter, ParamsAndCmdsItemsFollowTheStats)
{
    HydrologyDebugDomain d;
    HydrologyDebugStats s = ReadyStats();
    s.commandsRegistered = true;
    d.SetStats(s);
    const Json::Value card = Render(d);
    ASSERT_EQ(2u, card["footer"].size());
    EXPECT_EQ("params", card["footer"][0]["label"].asString());
    EXPECT_EQ("file", card["footer"][0]["value"].asString());
    EXPECT_EQ("cmds", card["footer"][1]["label"].asString());
    EXPECT_EQ("registered", card["footer"][1]["value"].asString());
}

TEST(HydrologyDebugDomainCommands, ActionsArePostedAsHydroRequestsAndUnknownCommandsWarnOnce)
{
    LogCapture log("HYD");
    HydrologyDebugDomain d;
    std::vector<std::pair<std::string, Json::Value>> posted;
    d.SetCommandPoster([&posted](const char* c, const Json::Value& a) { posted.emplace_back(c, a); });

    Json::Value args(Json::objectValue);
    args["name"] = "monsoon";
    d.OnCommand(StringCRC("preset"), args);
    Json::Value year(Json::objectValue);
    year["kind"] = "dry";
    d.OnCommand(StringCRC("force_year"), year);
    Json::Value set(Json::objectValue);
    set["action"] = "set";
    set["key"] = "river.min_flow";
    set["value"] = 0.5;
    d.OnCommand(StringCRC("params"), set);
    ASSERT_EQ(3u, posted.size());
    EXPECT_EQ("cow.hydro.preset", posted[0].first);
    EXPECT_EQ("monsoon", posted[0].second["name"].asString());
    EXPECT_EQ("cow.hydro.preset", posted[1].first);
    EXPECT_EQ("forced_dry_year", posted[1].second["name"].asString());
    EXPECT_EQ("cow.hydro.params", posted[2].first);
    EXPECT_EQ("river.min_flow", posted[2].second["key"].asString());
    EXPECT_EQ(0u, log.Count(Dia::Observation::Log::LogLevel::kWarning, "unknown command"));

    d.OnCommand(StringCRC("toggle_overlay"), Json::Value(Json::objectValue));
    d.OnCommand(StringCRC("force_year"), Json::Value(Json::objectValue));   // malformed: ignored, not posted
    EXPECT_EQ(3u, posted.size());
    EXPECT_EQ(1u, log.Count(Dia::Observation::Log::LogLevel::kWarning, "unknown command"));
}
#endif // DIA_DEBUG
