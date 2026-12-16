// A5 Hydrology-Debug task 28: the debug card's stats value (AC 28 data half, AC 42 data half). Suite HydrologyDebugStats.
// Task 29 (the DIA_DEBUG domain and card rendering) appends its suites to this file.
#include "HydrologyStageTestFixture.h"

#include <World/Hydrology/Debug/HydrologyDebugStats.h>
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
