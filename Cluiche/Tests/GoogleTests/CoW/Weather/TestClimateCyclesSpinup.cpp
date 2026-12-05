// A4 Climate Cycles Feature 8, plan row 12a: the stage and module own the ClimateCycles (load, init at the Capture that
// first sees a sim, latch at Capture, module `climate` config). ACs 21, 26 (stage level) and 41.
// NOTE: the file name is a misnomer (it was registered empty for a spin-up row that moved to the headless runner plan); it
// holds the stage/module wiring half of Feature 8. Suites are named ClimateCyclesStage* so `ClimateCycles*` picks them up.
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include <Modules/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <Modules/Weather/WeatherMessages.h>
#include "../WorldStep/WorldStepTestRig.h"
#include <DiaMessageBus/Bus.h>
#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <Modules/WorldGen/WorldGenerationMessages.h>
#include <Shared/Weather/WeatherCause.h>
#include <Shared/Weather/WeatherStage.h>

#include "WeatherParamTestKit.h"
#include "WeatherTestWorld.h"

namespace
{
using namespace Draoi::HexWorld::Weather;
namespace WT = Draoi::HexWorld::Weather::Testing;
using CoW::Weather::WeatherStage;
using Dia::Core::StringCRC;
using Dia::Observation::Health::HealthStatus;
using Dia::Observation::Log::LogLevel;
using WeatherParamKit::CountingSource;
using WeatherParamKit::DumpJson;
using WeatherParamKit::ParseJson;

constexpr uint32_t kSpinUp = 3;
constexpr uint64_t kSeed = 42;
constexpr uint32_t kFault = static_cast<uint32_t>(CoW::Weather::CauseCode::kClimateCyclesFault);

std::string ReadShippedFile(const char* rel)
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / rel;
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
    ADD_FAILURE() << "not found: " << rel;
    return std::string();
}

const std::string& ClimateData()
{
    static const std::string text = ReadShippedFile("Cluiche/Assets/CoW/Global/Weather/climate_cycles.json");
    return text;
}
const std::string& ClimateSidecar()
{
    static const std::string text = ReadShippedFile("Cluiche/Assets/CoW/Global/Weather/climate_cycles.schema.json");
    return text;
}

std::string Mutated(const std::function<void(Json::Value&)>& edit)
{
    Json::Value d = ParseJson(ClimateData());
    edit(d);
    return DumpJson(d);
}
std::string BadData() { return Mutated([](Json::Value& d) { d["climate_cycles"][0]["period_days"] = 3; }); }   // below the sidecar min of 7
std::string TweakedData() { return Mutated([](Json::Value& d) { d["climate_cycles"][0]["amplitude"]["temperature"] = 0.05; }); }
std::string RegionsData()
{
    return Mutated([](Json::Value& d) {
        Json::Value pat(Json::objectValue);
        pat["type"] = "REGIONS";
        pat["weight"] = 0.75;
        pat["ids"] = Json::Value(Json::arrayValue);
        pat["ids"].append(3);
        d["climate_cycles"][0]["pattern"] = pat;
    });
}

// The shared 8 x 6 world with a seed, so the seeded start is testable.
class SeededWorld : public WeatherParamKit::FakeWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, WeatherTerrain& terrain) override
    {
        const bool ok = FakeWorldSource::GetWorld(view, terrain);
        view.seed = seed;
        return ok;
    }
    uint64_t seed = kSeed;
};

ClimateStartSpec SeededSpec()
{
    ClimateStartSpec s;
    s.mode = ClimateStartMode::Seeded;
    return s;
}

// What a direct ClimateCycles over the same shipped file, terrain and start spec latches for `day`.
std::vector<float> ExpectedTemp(const ClimateStartSpec& spec, uint64_t seed, uint64_t day, bool* active = nullptr)
{
    ClimateCycleSet set;
    ClimateCycleError err;
    EXPECT_TRUE(LoadClimateCycles(ParseJson(ClimateData()), ParseJson(ClimateSidecar()), "climate_cycles.json", set, err));
    WeatherTerrain terrain;
    CoW::WorldStep::WorldView view;
    SeededWorld().GetWorld(view, terrain);
    ClimateCycles cycles;
    EXPECT_TRUE(cycles.Initialise(set, terrain, spec, seed, nullptr));
    ClimateOffsets out;
    out.Resize(cycles.GetCellCount());
    cycles.Evaluate(day, out);
    if (active != nullptr) { *active = out.active; }
    std::vector<float> v;
    for (uint32_t i = 0; i < out.tempOffset.Size(); ++i) { v.push_back(out.tempOffset[i]); }
    return v;
}

std::vector<float> CommittedTemp(const WeatherStage& stage)
{
    std::vector<float> v;
    const WeatherSimulation* sim = stage.CommittedSim();
    if (sim == nullptr) { return v; }
    const auto& off = sim->GetCommittedClimateTemperatureOffset();
    for (uint32_t i = 0; i < off.Size(); ++i) { v.push_back(off[i]); }
    return v;
}

bool AllZero(const std::vector<float>& v)
{
    for (float f : v) { if (f != 0.0f) { return false; } }
    return true;
}

// A stage over the shared fake world with the climate files served by counting sources (`fail` = the file is missing).
struct Rig
{
    explicit Rig(const std::string& dataText = ClimateData(), bool loadNow = true)
        : data(dataText), sidecar(ClimateSidecar())
    {
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.RegisterThreadBuffer();
        l.RegisterSink(&log);
        stage.SetWorldSource(&world);
        stage.SetRegistry(&WT::TestRegistry());
        stage.SetParameters(WT::MakeTestParams());
        stage.SetSpinupWeeks(kSpinUp);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(WeatherStage::LaunchMode::kManual);
        if (loadNow) { status = Load(); }
        stage.Start();
    }
    ~Rig()
    {
        stage.Stop();
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.FlushSync();
        l.UnregisterSink(&log);
        l.UnregisterThreadBuffer();
    }
    ClimateCycleLoadStatus Load() { return stage.LoadClimateCycles(data, sidecar, "climate_cycles.json"); }
    void SpinUp(uint32_t revision = 1)
    {
        stage.OnWorldComplete(revision);
        while (stage.RunNextJob()) {}
        stage.Update();
    }
    void Step(uint64_t day)
    {
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
    }
    const WeatherParamKit::WthLog& Log()
    {
        Dia::Observation::Log::Logger::Instance().FlushSync();
        return log;
    }
    bool Failing() const { return stage.GetHealth().status == HealthStatus::kFailing; }

    CountingSource data;
    CountingSource sidecar;
    SeededWorld world;
    WeatherParamKit::FakeHold hold;
    WeatherParamKit::WthLog log;
    WeatherStage stage;
    Dia::ParallelExecutor::SerialExecutor exec;
    ClimateCycleLoadStatus status = ClimateCycleLoadStatus::Missing;
};

void ExpectSame(const std::vector<float>& expected, const std::vector<float>& actual, const char* what)
{
    ASSERT_EQ(expected.size(), actual.size()) << what;
    for (size_t i = 0; i < expected.size(); ++i) { EXPECT_EQ(expected[i], actual[i]) << what << " cell " << i; }
}
}  // namespace

// ---- load and latch -----------------------------------------------------------------------------------------------

TEST(ClimateCyclesStageLoad, ShippedFileLoadsTwoCyclesAndBindsAtTheFirstCapture)
{
    Rig rig;
    EXPECT_EQ(ClimateCycleLoadStatus::Loaded, rig.status);
    EXPECT_EQ(2u, rig.stage.ClimateCycleCount());
    EXPECT_STREQ("", rig.stage.LastClimateCyclesError().c_str());
    EXPECT_FALSE(rig.Failing());
    rig.SpinUp();
    ASSERT_TRUE(rig.stage.IsReadyForRevision(1));
    EXPECT_EQ(0u, rig.stage.GetClimate().GetCycleCount()) << "bound at a Capture, never from the spin-up thread";
    rig.Step(0);
    EXPECT_EQ(2u, rig.stage.GetClimate().GetCycleCount());
    EXPECT_EQ(48u, rig.stage.GetClimate().GetCellCount());
}

TEST(ClimateCyclesStageLatch, AStepLatchesEvaluateAtTheCaptureDayOfThatStep)
{
    Rig rig;
    rig.SpinUp();
    ClimateStartSpec warm;
    for (uint64_t day : { 0u, 7u, 728u, 1456u, 3000u })
    {
        rig.Step(day);
        bool active = false;
        const std::vector<float> expected = ExpectedTemp(warm, kSeed, day, &active);
        ASSERT_TRUE(active) << day;
        ExpectSame(expected, CommittedTemp(rig.stage), "latched offsets");
    }
    // The wave differs across days, so the equality above is not vacuous.
    EXPECT_NE(ExpectedTemp(warm, kSeed, 0), ExpectedTemp(warm, kSeed, 728));
    EXPECT_FALSE(AllZero(CommittedTemp(rig.stage)));
}

TEST(ClimateCyclesStageLatch, ConfigSeededStartIsUsedWhenNoPresetSpecAndTheWorldSeedIsRead)
{
    Rig rig;
    ClimateConfig config;
    ClimateCycleError err;
    ASSERT_TRUE(ParseClimateConfig(ParseJson("{\"file\":\"c.json\",\"start\":\"seeded\"}"), config, err));
    ASSERT_TRUE(config.hasStart);
    rig.stage.SetClimateConfig(config);
    rig.SpinUp();
    rig.Step(0);
    const std::vector<float> seeded = ExpectedTemp(SeededSpec(), kSeed, 0);
    ExpectSame(seeded, CommittedTemp(rig.stage), "seeded start");
    EXPECT_NE(ExpectedTemp(ClimateStartSpec(), kSeed, 0), seeded) << "the seeded phase differs from the warm one";
    EXPECT_NE(ExpectedTemp(SeededSpec(), kSeed + 1, 0), seeded) << "the seed is the world's";
}

TEST(ClimateCyclesStageLatch, ANewWorldRebindsWithItsOwnSeed)
{
    Rig rig;
    ClimateConfig config;
    ClimateCycleError err;
    ASSERT_TRUE(ParseClimateConfig(ParseJson("{\"file\":\"c.json\",\"start\":\"seeded\"}"), config, err));
    rig.stage.SetClimateConfig(config);
    rig.SpinUp(1);
    rig.Step(0);
    rig.world.seed = 7;
    rig.SpinUp(2);
    rig.Step(7);   // promotes the revision 2 sim, which binds with seed 7
    ExpectSame(ExpectedTemp(SeededSpec(), 7, 7), CommittedTemp(rig.stage), "second world");
}

// ---- AC 41 ---------------------------------------------------------------------------------------------------------

TEST(ClimateCyclesStageFault, AMalformedFileFailsTheStageNamingFileAndPathWithNoActiveCycles)
{
    Rig rig(BadData());
    EXPECT_EQ(ClimateCycleLoadStatus::Invalid, rig.status);
    EXPECT_TRUE(rig.Failing());
    EXPECT_EQ(kFault, rig.stage.GetCauseCode());
    EXPECT_STREQ("climate_cycles_fault", CoW::Weather::CauseText(CoW::Weather::CauseCode::kClimateCyclesFault));
    const std::string text = rig.stage.LastClimateCyclesError();
    EXPECT_NE(std::string::npos, text.find("climate_cycles.json")) << text;
    EXPECT_NE(std::string::npos, text.find("climate_cycles[0].period_days")) << text;
    EXPECT_EQ(0u, rig.stage.ClimateCycleCount());
    EXPECT_EQ(0u, rig.stage.GetClimate().GetCycleCount());
    EXPECT_FALSE(rig.stage.IsReady());
    EXPECT_GE(rig.Log().Count(LogLevel::kError, "climate_cycles[0].period_days"), 1u);
}

TEST(ClimateCyclesStageFault, ABadSidecarOrUnparsableDataFailsToo)
{
    {
        Rig rig(std::string("{ not json"));
        EXPECT_EQ(ClimateCycleLoadStatus::Invalid, rig.status);
        EXPECT_TRUE(rig.Failing());
        EXPECT_EQ(0u, rig.stage.ClimateCycleCount());
    }
    {
        Rig rig(ClimateData(), false);
        rig.sidecar.fail = true;
        EXPECT_EQ(ClimateCycleLoadStatus::Invalid, rig.Load());
        EXPECT_TRUE(rig.Failing());
        EXPECT_EQ(kFault, rig.stage.GetCauseCode());
    }
}

TEST(ClimateCyclesStageFault, AMissingFileMeansNoCyclesAndExactlyOneInfo)
{
    Rig rig(ClimateData(), false);
    rig.data.fail = true;
    EXPECT_EQ(ClimateCycleLoadStatus::Missing, rig.Load());
    EXPECT_FALSE(rig.Failing());
    EXPECT_EQ(0u, rig.stage.ClimateCycleCount());
    rig.SpinUp();
    ASSERT_TRUE(rig.stage.IsReadyForRevision(1));
    rig.Step(0);
    rig.Step(7);
    EXPECT_EQ(0u, rig.stage.GetClimate().GetCycleCount());
    EXPECT_TRUE(AllZero(CommittedTemp(rig.stage)));
    EXPECT_EQ(1u, rig.Log().Count(LogLevel::kInfo, "climate cycles file"));
    EXPECT_EQ(0u, rig.Log().Count(LogLevel::kError, "climate cycles"));
}

TEST(ClimateCyclesStageFault, AFileThatAppearsLaterLoadsOnAReload)
{
    Rig rig(ClimateData(), false);
    rig.data.fail = true;
    ASSERT_EQ(ClimateCycleLoadStatus::Missing, rig.Load());
    rig.SpinUp();
    rig.Step(0);
    EXPECT_TRUE(AllZero(CommittedTemp(rig.stage)));
    rig.data.fail = false;
    ASSERT_TRUE(rig.stage.QueueReloadClimateCycles());
    EXPECT_EQ(0u, rig.stage.ClimateCycleCount()) << "applied at Capture, not at the call";
    rig.Step(728);
    EXPECT_EQ(2u, rig.stage.ClimateCycleCount());
    EXPECT_FALSE(rig.Failing());
    ExpectSame(ExpectedTemp(ClimateStartSpec(), kSeed, 728), CommittedTemp(rig.stage), "after the late load");
}

TEST(ClimateCyclesStageFault, AFailedReloadKeepsThePreviousSetAndAGoodReloadRecovers)
{
    Rig rig;
    rig.SpinUp();
    rig.Step(0);
    const uint64_t original = rig.stage.ClimateCyclesHash();
    ASSERT_EQ(2u, rig.stage.ClimateCycleCount());

    rig.data.text = BadData();
    ASSERT_TRUE(rig.stage.QueueReloadClimateCycles());
    EXPECT_EQ(original, rig.stage.ClimateCyclesHash()) << "nothing changes before the Capture";
    EXPECT_FALSE(rig.Failing());
    rig.Step(7);
    EXPECT_EQ(original, rig.stage.ClimateCyclesHash()) << "the previous set is byte-identical";
    EXPECT_EQ(2u, rig.stage.ClimateCycleCount());
    EXPECT_TRUE(rig.Failing());
    EXPECT_EQ(kFault, rig.stage.GetCauseCode());
    EXPECT_FALSE(rig.stage.IsReady());
    const std::string text = rig.stage.LastClimateCyclesError();
    EXPECT_NE(std::string::npos, text.find("climate_cycles.json")) << text;
    EXPECT_NE(std::string::npos, text.find("climate_cycles[0].period_days")) << text;
    EXPECT_GE(rig.Log().Count(LogLevel::kError, "reload failed"), 1u);

    rig.data.text = TweakedData();   // a good, different file recovers and is adopted
    ASSERT_TRUE(rig.stage.QueueReloadClimateCycles());
    rig.Step(14);
    EXPECT_FALSE(rig.Failing());
    EXPECT_TRUE(rig.stage.IsReady());
    EXPECT_STREQ("", rig.stage.LastClimateCyclesError().c_str());
    EXPECT_NE(original, rig.stage.ClimateCyclesHash());
    EXPECT_EQ(2u, rig.stage.ClimateCycleCount());

    rig.data.text = ClimateData();   // and the original again restores the original hash
    ASSERT_TRUE(rig.stage.QueueReloadClimateCycles());
    rig.Step(21);
    EXPECT_EQ(original, rig.stage.ClimateCyclesHash());
    ExpectSame(ExpectedTemp(ClimateStartSpec(), kSeed, 21), CommittedTemp(rig.stage), "latched after the reload");
}

TEST(ClimateCyclesStageFault, AReloadIsAppliedAtCaptureNeverMidRun)
{
    Rig rig;
    rig.SpinUp();
    rig.stage.Capture(static_cast<Dia::DeferredStep::StepKey>(0));
    rig.data.text = TweakedData();
    ASSERT_TRUE(rig.stage.QueueReloadClimateCycles());
    const uint64_t before = rig.stage.ClimateCyclesHash();
    rig.stage.Run(rig.exec);   // the queued reload is not drained by Run
    EXPECT_EQ(before, rig.stage.ClimateCyclesHash());
    rig.stage.Commit();
    EXPECT_EQ(before, rig.stage.ClimateCyclesHash());
    rig.Step(7);               // the next Capture applies it
    EXPECT_NE(before, rig.stage.ClimateCyclesHash());
}

TEST(ClimateCyclesStageFault, ARegionsCycleWithNoRegionsFailsTheStageAtInitButTheStepStillCompletes)
{
    Rig rig(RegionsData());
    ASSERT_EQ(ClimateCycleLoadStatus::Loaded, rig.status) << rig.stage.LastClimateCyclesError();
    rig.SpinUp();
    ASSERT_TRUE(rig.stage.IsReadyForRevision(1));
    const uint64_t commitsBefore = rig.stage.CommitCount();
    rig.Step(0);
    EXPECT_EQ(commitsBefore + 1, rig.stage.CommitCount()) << "the step in progress completes with neutral climate";
    EXPECT_TRUE(AllZero(CommittedTemp(rig.stage)));
    EXPECT_EQ(0u, rig.stage.GetClimate().GetCycleCount());
    EXPECT_TRUE(rig.Failing());
    EXPECT_EQ(kFault, rig.stage.GetCauseCode());
    EXPECT_GE(rig.Log().Count(LogLevel::kWarning, "not initialised"), 1u);
    EXPECT_FALSE(rig.stage.IsReady());

    rig.data.text = ClimateData();   // fixing the file recovers, and the step latches again
    ASSERT_TRUE(rig.stage.QueueReloadClimateCycles());
    rig.Step(7);
    EXPECT_FALSE(rig.Failing());
    ExpectSame(ExpectedTemp(ClimateStartSpec(), kSeed, 7), CommittedTemp(rig.stage), "after recovery");
}

// ---- F8 row 24b: the world view carries the region map ----------------------------------------------------------------

namespace
{
// Cell c is in region (c % 4) + 1 (ids 1..4) over the shared 48-cell world.
class RegionWorld : public SeededWorld
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, WeatherTerrain& terrain) override
    {
        const bool ok = SeededWorld::GetWorld(view, terrain);
        if (ok)
        {
            view.regionOfCell.clear();
            for (uint32_t c = 0; c < terrain.width * terrain.height; ++c) { view.regionOfCell.push_back(static_cast<uint16_t>(c % 4 + 1)); }
        }
        return ok;
    }
};

struct RegionRig
{
    explicit RegionRig(const std::string& dataText) : data(dataText), sidecar(ClimateSidecar())
    {
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.RegisterThreadBuffer();
        l.RegisterSink(&log);
        stage.SetWorldSource(&world);
        stage.SetRegistry(&WT::TestRegistry());
        stage.SetParameters(WT::MakeTestParams());
        stage.SetSpinupWeeks(kSpinUp);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(WeatherStage::LaunchMode::kManual);
        status = stage.LoadClimateCycles(data, sidecar, "climate_cycles.json");
        stage.Start();
    }
    ~RegionRig()
    {
        stage.Stop();
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.FlushSync();
        l.UnregisterSink(&log);
        l.UnregisterThreadBuffer();
    }
    void SpinUp()
    {
        stage.OnWorldComplete(1);
        while (stage.RunNextJob()) {}
        stage.Update();
    }
    void Step(uint64_t day)
    {
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
    }
    CountingSource data;
    CountingSource sidecar;
    RegionWorld world;
    WeatherParamKit::FakeHold hold;
    WeatherParamKit::WthLog log;
    WeatherStage stage;
    Dia::ParallelExecutor::SerialExecutor exec;
    ClimateCycleLoadStatus status = ClimateCycleLoadStatus::Missing;
};

std::string RegionsDataWithIds(const std::vector<int>& ids)
{
    return Mutated([&](Json::Value& d) {
        Json::Value pat(Json::objectValue);
        pat["type"] = "REGIONS";
        pat["weight"] = 0.75;
        pat["ids"] = Json::Value(Json::arrayValue);
        for (int id : ids) { pat["ids"].append(id); }
        d["climate_cycles"][0]["pattern"] = pat;
    });
}
}  // namespace

TEST(ClimateCyclesStageRegions, ARegionsCycleOnAWorldWithRegionsInitialisesAndWeightsCellsByRegion)
{
    RegionRig rig(RegionsDataWithIds({ 3 }));
    ASSERT_EQ(ClimateCycleLoadStatus::Loaded, rig.status) << rig.stage.LastClimateCyclesError();
    rig.SpinUp();
    ASSERT_TRUE(rig.stage.IsReadyForRevision(1));
    rig.Step(0);
    EXPECT_FALSE(rig.stage.GetHealth().status == HealthStatus::kFailing);
    ASSERT_EQ(2u, rig.stage.GetClimate().GetCycleCount());
    const float* w = rig.stage.GetClimate().CellWeights(0);
    ASSERT_NE(nullptr, w);
    for (uint32_t c = 0; c < 48; ++c)
    {
        const float expected = (c % 4 + 1 == 3) ? 0.75f : 0.0f;
        EXPECT_EQ(expected, w[c]) << "cell " << c;
    }
}

TEST(ClimateCyclesStageRegions, ARegionsCycleNamingAnAbsentRegionFailsTheStageNamingTheId)
{
    RegionRig rig(RegionsDataWithIds({ 9 }));
    ASSERT_EQ(ClimateCycleLoadStatus::Loaded, rig.status) << rig.stage.LastClimateCyclesError();
    rig.SpinUp();
    rig.Step(0);
    EXPECT_TRUE(rig.stage.GetHealth().status == HealthStatus::kFailing);
    EXPECT_EQ(0u, rig.stage.GetClimate().GetCycleCount());
    Dia::Observation::Log::Logger::Instance().FlushSync();
    EXPECT_GE(rig.log.Count(LogLevel::kWarning, "region id 9"), 1u);
}

TEST(ClimateCyclesStageRegions, AWorldWithRegionsAndNoRegionsCycleLatchesLikeAWorldWithout)
{
    RegionRig withRegions(ClimateData());
    Rig without;
    withRegions.SpinUp();
    without.SpinUp();
    for (uint64_t day : { 0u, 7u, 728u })
    {
        withRegions.Step(day);
        without.Step(day);
        ExpectSame(CommittedTemp(without.stage), CommittedTemp(withRegions.stage), "regions present, no REGIONS cycle");
    }
}

// ---- no-cycle regression --------------------------------------------------------------------------------------------

TEST(ClimateCyclesStageRegression, NoClimateAndAMissingFileAreBitIdenticalToTheUnwiredReferenceRun)
{
    Rig never(ClimateData(), false);   // the climate wiring is never configured: BindClimate runs with an empty set
    Rig missing(ClimateData(), false);
    missing.data.fail = true;
    ASSERT_EQ(ClimateCycleLoadStatus::Missing, missing.Load());
    never.SpinUp();
    missing.SpinUp();
    WeatherParamKit::RefSim ref(WT::MakeTestParams(), kSpinUp);   // direct Initialise + Step loop: no climate anywhere
    for (uint64_t week = 0; week < 6; ++week)
    {
        const uint64_t day = week * 7;
        never.Step(day);
        missing.Step(day);
        ref.Live(day);
        const CoW::Weather::WeatherSnapshot a = never.stage.GetSnapshot();
        const CoW::Weather::WeatherSnapshot b = missing.stage.GetSnapshot();
        ASSERT_NE(nullptr, a.fields);
        ASSERT_NE(nullptr, b.fields);
        EXPECT_TRUE(WT::SameFields(ref.sim.Fields(), *a.fields)) << "never wired, day " << day;
        EXPECT_TRUE(WT::SameFields(ref.sim.Fields(), *b.fields)) << "missing file, day " << day;
        EXPECT_TRUE(AllZero(CommittedTemp(never.stage)));
        EXPECT_TRUE(AllZero(CommittedTemp(missing.stage)));
    }
}

// ---- AC 27 (WeatherRunner does not exist yet: the twin is a plain WeatherSimulation Step loop) -------------------------

namespace
{
// A direct Initialise + Step loop with the shipped cycles bound and `day` as the evaluation day, the stage's calendar.
struct ClimateTwin
{
    explicit ClimateTwin(const ClimateStartSpec& start = ClimateStartSpec()) : ref(WT::MakeTestParams(), 0)
    {
        ClimateCycleError err;
        EXPECT_TRUE(LoadClimateCycles(ParseJson(ClimateData()), ParseJson(ClimateSidecar()), "climate_cycles.json", set, err));
        EXPECT_TRUE(cycles.Initialise(set, ref.terrain, start, kSeed, nullptr));
        ref.sim.SetClimate(&cycles);
        // The spin-up evaluates the cycles frozen at day 0 (AC 37-38), as the stage's spin-up copy does.
        for (uint32_t i = 0; i < kSpinUp; ++i)
        {
            ref.sim.Step(ref.params, static_cast<Season>((i / 13u) % 4u), i % 52u, WT::TestRegistry(), nullptr, ref.noHydro, ref.noInfl,
                         ref.exec, 0);
        }
    }
    void Live(uint64_t day)
    {
        ref.sim.Step(ref.params, static_cast<Season>((day / (7u * 13u)) % 4u), static_cast<uint32_t>((day / 7u) % 52u),
                     WT::TestRegistry(), nullptr, ref.noHydro, ref.noInfl, ref.exec, day);
    }
    WeatherParamKit::RefSim ref;
    ClimateCycleSet         set;
    ClimateCycles           cycles;
};
}  // namespace

TEST(ClimateCyclesStageSync, Ac27StageThroughTheManualExecutorMatchesAPlainStepLoopBitForBitOver104WeeksWithCyclesOn)
{
    Rig rig;
    rig.SpinUp();
    ClimateTwin twin;
    WeatherParamKit::RefSim noClimate(WT::MakeTestParams(), kSpinUp);

    for (uint64_t week = 0; week < 104; ++week)
    {
        const uint64_t day = week * 7;
        rig.Step(day);
        twin.Live(day);
        noClimate.Live(day);
        const CoW::Weather::WeatherSnapshot snap = rig.stage.GetSnapshot();
        ASSERT_NE(nullptr, snap.fields) << "week " << week;
        ASSERT_TRUE(WT::SameFields(twin.ref.sim.Fields(), *snap.fields)) << "stage differs from the Step twin at day " << day;
        ASSERT_TRUE(WT::SameFloats(twin.ref.sim.GetCommittedClimateTemperatureOffset(), rig.stage.CommittedSim()->GetCommittedClimateTemperatureOffset()))
            << "latched climate offset differs at day " << day;
    }
    // Not vacuous: the cycles changed the weather relative to a run with none.
    EXPECT_FALSE(WT::SameFields(noClimate.sim.Fields(), *rig.stage.GetSnapshot().fields));
}

TEST(ClimateCyclesStageSync, Ac27SeededStartMatchesTheSeededTwinOver104Weeks)
{
    Rig rig;
    ClimateConfig config;
    ClimateCycleError err;
    ASSERT_TRUE(ParseClimateConfig(ParseJson("{\"file\":\"c.json\",\"start\":\"seeded\"}"), config, err));
    rig.stage.SetClimateConfig(config);
    rig.SpinUp();
    ClimateTwin twin(SeededSpec());
    for (uint64_t week = 0; week < 104; ++week)
    {
        const uint64_t day = week * 7;
        rig.Step(day);
        twin.Live(day);
        const CoW::Weather::WeatherSnapshot snap = rig.stage.GetSnapshot();
        ASSERT_NE(nullptr, snap.fields) << "week " << week;
        ASSERT_TRUE(WT::SameFields(twin.ref.sim.Fields(), *snap.fields)) << "stage differs from the seeded Step twin at day " << day;
    }
}

// ---- module: config block, injected sources ---------------------------------------------------------------------------

namespace
{
class ClimateProbe : public CoW::WeatherModule
{
public:
    explicit ClimateProbe(const StringCRC& id) : CoW::WeatherModule(id) {}
    Dia::ApplicationFlow::StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
    void CallConfigure(const char* json) { OnConfigure(json); }
};

struct ModuleRig
{
    ModuleRig()
        : harness(WsTest::Config("weather", 7, true))
        , module(StringCRC("WeatherModule"))
        , data(ClimateData())
        , sidecar(ClimateSidecar())
    {
        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        bus.RegisterType<CoW::WorldGenerationFailed, 4>();
        bus.RegisterType<CoW::WeatherUpdated, 4>();
        CoW::WeatherModule::TestHosts hosts;
        hosts.worldStep = &harness.module;
        hosts.bus = &bus;
        hosts.worldSource = &world;
        hosts.generationHold = &hold;
        module.UseTestHosts(hosts);
        module.GetStage().SetRegistry(&WT::TestRegistry());
        module.GetStage().SetParameters(WT::MakeTestParams());
        module.GetStage().SetLaunchMode(WeatherStage::LaunchMode::kSynchronous);
    }
    void Announce(uint32_t revision)
    {
        CoW::WorldGenerationComplete msg;
        msg.worldRevision = revision;
        ASSERT_TRUE(bus.Broadcast(msg));
        bus.Update();
        module.GetStage().Update();
    }
    void Step(uint64_t day)
    {
        WeatherStage& stage = module.GetStage();
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
    }
    WsTest::Harness harness;
    ClimateProbe module;
    Dia::MessageBus::Bus bus;
    SeededWorld world;
    WeatherParamKit::FakeHold hold;
    CountingSource data;
    CountingSource sidecar;
    Dia::ParallelExecutor::SerialExecutor exec;
};
}  // namespace

TEST(ClimateCyclesStageModule, ConfigSeededStartAndInjectedSourcesDriveTheStageThroughTheModule)
{
    ModuleRig rig;
    rig.module.SetClimateCycleSources(&rig.data, &rig.sidecar);
    rig.module.CallConfigure("{\"spinup_weeks\":4,\"climate\":{\"file\":\"c.json\",\"start\":\"seeded\"}}");
    ASSERT_TRUE(rig.module.ConfigOk()) << rig.module.ConfigErrorKey();
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(2u, rig.module.GetStage().ClimateCycleCount());
    EXPECT_TRUE(rig.module.GetStage().GetClimateConfig().hasStart);
    EXPECT_EQ(ClimateStartMode::Seeded, rig.module.GetStage().GetClimateConfig().start.mode);
    rig.Announce(1);
    ASSERT_TRUE(rig.module.GetStage().IsReadyForRevision(1));
    rig.Step(0);
    ExpectSame(ExpectedTemp(SeededSpec(), kSeed, 0), CommittedTemp(rig.module.GetStage()), "module seeded start");
    rig.Step(728);
    ExpectSame(ExpectedTemp(SeededSpec(), kSeed, 728), CommittedTemp(rig.module.GetStage()), "module seeded start, later day");
    rig.module.CallStop();
}

TEST(ClimateCyclesStageModule, NoSourcesInATestHostsRunLoadsNothingAndNeedsNoConfig)
{
    ModuleRig rig;
    rig.module.CallConfigure("{\"spinup_weeks\":4}");
    EXPECT_FALSE(rig.module.GetClimateConfig().present);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(0u, rig.module.GetStage().ClimateCycleCount());
    rig.Announce(1);
    rig.Step(0);
    EXPECT_TRUE(AllZero(CommittedTemp(rig.module.GetStage())));
    EXPECT_NE(HealthStatus::kFailing, rig.module.GetStage().GetHealth().status);
    rig.module.CallStop();
}

TEST(ClimateCyclesStageModule, ABadInjectedFileFailsTheStageButTheModuleStarts)
{
    ModuleRig rig;
    rig.data.text = BadData();
    rig.module.SetClimateCycleSources(&rig.data, &rig.sidecar);
    rig.module.CallConfigure("{\"spinup_weeks\":4}");
    EXPECT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(HealthStatus::kFailing, rig.module.GetStage().GetHealth().status);
    EXPECT_EQ(kFault, rig.module.GetStage().GetCauseCode());
    EXPECT_EQ(0u, rig.module.GetStage().ClimateCycleCount());
    rig.module.CallStop();
}

TEST(ClimateCyclesStageConfig, AValidClimateBlockParsesAndIsHandedToTheStage)
{
    ClimateProbe module(StringCRC("WeatherModule"));
    module.CallConfigure("{\"climate\":{\"file\":\"mine.json\",\"start\":{\"oscillation_4y\":0.5}}}");
    ASSERT_TRUE(module.ConfigOk()) << module.ConfigErrorKey();
    const ClimateConfig& c = module.GetClimateConfig();
    EXPECT_TRUE(c.present);
    EXPECT_STREQ("mine.json", c.file.AsCStr());
    ASSERT_TRUE(c.hasStart);
    EXPECT_EQ(ClimateStartMode::Fraction, c.start.mode);
    ASSERT_EQ(1u, c.start.ids.Size());
    EXPECT_EQ(StringCRC("oscillation_4y"), c.start.ids[0]);
    EXPECT_FLOAT_EQ(0.5f, c.start.fractions[0]);
    EXPECT_TRUE(module.GetStage().GetClimateConfig().present);
    EXPECT_STREQ("mine.json", module.GetStage().GetClimateConfig().file.AsCStr());
}

TEST(ClimateCyclesStageConfig, AnInvalidFractionFailsTheConfigNamingTheKeyAndStopsTheModule)
{
    ModuleRig rig;
    rig.module.CallConfigure("{\"climate\":{\"file\":\"c.json\",\"start\":{\"oscillation_4y\":1.5}}}");
    EXPECT_FALSE(rig.module.ConfigOk());
    EXPECT_EQ("climate.start.oscillation_4y", rig.module.ConfigErrorKey());
    EXPECT_FALSE(rig.module.ConfigErrorReason().empty());
    EXPECT_EQ(Dia::ApplicationFlow::StartResult::kFailed, rig.module.CallStart());
}

TEST(ClimateCyclesStageConfig, AnUnknownKeyOrWrongTypeFailsTheConfigAndAnAbsentBlockIsFine)
{
    {
        ClimateProbe module(StringCRC("WeatherModule"));
        module.CallConfigure("{\"climate\":{\"file\":\"c.json\",\"bogus\":1}}");
        EXPECT_FALSE(module.ConfigOk());
        EXPECT_EQ(0u, module.ConfigErrorKey().find("climate")) << module.ConfigErrorKey();
    }
    {
        ClimateProbe module(StringCRC("WeatherModule"));
        module.CallConfigure("{\"climate\":{\"file\":\"c.json\",\"start\":7}}");
        EXPECT_FALSE(module.ConfigOk());
        EXPECT_EQ(0u, module.ConfigErrorKey().find("climate")) << module.ConfigErrorKey();
    }
    {
        ClimateProbe module(StringCRC("WeatherModule"));
        module.CallConfigure("{\"spinup_weeks\":5}");
        EXPECT_TRUE(module.ConfigOk());
        EXPECT_FALSE(module.GetClimateConfig().present);
    }
}

// ---- AC 38 (F3 spec-up frozen phase): the spin-up evaluates the cycles once, at the freeze day ----------------------------

namespace
{
constexpr uint32_t kFullSpinUp = 52;

struct SpinOffsets
{
    std::vector<std::vector<float>> perWeek;
    std::vector<std::vector<float>> evapPerWeek;
};

// Runs a full spin-up and records the sim's latched climate offsets after each spin-up week.
template <typename TRig>
SpinOffsets RecordSpinUp(TRig& rig)
{
    SpinOffsets rec;
    rig.stage.SetSpinUpWeekSimObserver([&rec](uint32_t, const WeatherSimulation& sim) {
        std::vector<float> v;
        const auto& off = sim.GetCommittedClimateTemperatureOffset();
        for (uint32_t i = 0; i < off.Size(); ++i) { v.push_back(off[i]); }
        rec.perWeek.push_back(v);
    });
    rig.SpinUp();
    return rec;
}
}  // namespace

TEST(ClimateCyclesStageSpinUp, Ac38TheFiftyTwoSpinUpWeeksAllLatchTheOffsetsOfTheFreezeDay)
{
    Rig rig;
    rig.stage.SetSpinupWeeks(kFullSpinUp);
    const SpinOffsets rec = RecordSpinUp(rig);
    ASSERT_EQ(kFullSpinUp, rec.perWeek.size());
    const std::vector<float> expected = ExpectedTemp(ClimateStartSpec(), kSeed, 0);
    EXPECT_FALSE(AllZero(expected));
    for (uint32_t w = 0; w < kFullSpinUp; ++w) { ExpectSame(expected, rec.perWeek[w], "spin-up week offsets"); }
    // Not vacuous: the cycles would have given other offsets at a later day.
    EXPECT_NE(expected, ExpectedTemp(ClimateStartSpec(), kSeed, 7 * 26));
}

TEST(ClimateCyclesStageSpinUp, Ac38SpinUpLengthStaysTheSameWithCyclesOnOrOff)
{
    Rig on;
    Rig off(ClimateData(), false);
    on.stage.SetSpinupWeeks(kFullSpinUp);
    off.stage.SetSpinupWeeks(kFullSpinUp);
    uint32_t onWeeks = 0, offWeeks = 0;
    on.stage.SetSpinUpWeekObserver([&](uint32_t) { ++onWeeks; });
    off.stage.SetSpinUpWeekObserver([&](uint32_t) { ++offWeeks; });
    on.SpinUp();
    off.SpinUp();
    EXPECT_EQ(kFullSpinUp, onWeeks);
    EXPECT_EQ(kFullSpinUp, offWeeks);
}

TEST(ClimateCyclesStageSpinUp, Ac29TheFirstLiveWeekLatchesTheLastSpinUpWeeksOffsetsForWarmFractionAndSeededStarts)
{
    const char* const starts[] = { nullptr, "{\"file\":\"c.json\",\"start\":\"seeded\"}", "{\"file\":\"c.json\",\"start\":{\"ice_age_40y\":0.5,\"oscillation_4y\":0.25}}" };
    for (const char* spec : starts)
    {
        Rig rig;
        ClimateStartSpec chosen;
        if (spec != nullptr)
        {
            ClimateConfig config;
            ClimateCycleError err;
            ASSERT_TRUE(ParseClimateConfig(ParseJson(spec), config, err)) << spec << ": " << err.Message().AsCStr();
            rig.stage.SetClimateConfig(config);
            chosen = config.start;
        }
        const SpinOffsets rec = RecordSpinUp(rig);
        ASSERT_EQ(kSpinUp, rec.perWeek.size());
        // The live (BindClimate) instance and the spin-up instance agree at the freeze day.
        rig.Step(0);
        ExpectSame(rec.perWeek.back(), CommittedTemp(rig.stage), "first live week vs last spin-up week");
        ExpectSame(ExpectedTemp(chosen, kSeed, 0), rec.perWeek.back(), "spin-up copy vs a direct Evaluate(0)");
    }
}

TEST(ClimateCyclesStageSpinUp, TheSpinUpOfACyclesStageMatchesTheFrozenTwinBitForBit)
{
    Rig rig;
    rig.SpinUp();
    ClimateTwin twin;
    ASSERT_TRUE(WT::SameFields(twin.ref.sim.Fields(), *rig.stage.GetSnapshot().fields)) << "after spin-up, before any live week";
}

TEST(ClimateCyclesStageSpinUp, ARegionsCycleInitialisesInTheSpinUpCopyBecauseRegionsAreInTheWorldView)
{
    RegionRig rig(RegionsDataWithIds({ 3 }));
    ASSERT_EQ(ClimateCycleLoadStatus::Loaded, rig.status) << rig.stage.LastClimateCyclesError();
    std::vector<float> last;
    rig.stage.SetSpinUpWeekSimObserver([&last](uint32_t, const WeatherSimulation& sim) {
        last.clear();
        const auto& off = sim.GetCommittedClimateTemperatureOffset();
        for (uint32_t i = 0; i < off.Size(); ++i) { last.push_back(off[i]); }
    });
    rig.SpinUp();
    ASSERT_EQ(48u, last.size());
    EXPECT_FALSE(AllZero(last)) << "the REGIONS cycle was active in the spin-up";
    bool differs = false;
    for (uint32_t c = 1; c < 48; ++c) { if (last[c] != last[0]) { differs = true; } }
    EXPECT_TRUE(differs) << "region weights differ per cell";
    rig.Step(0);
    ExpectSame(last, CommittedTemp(rig.stage), "live instance agrees with the spin-up copy");
}

TEST(ClimateCyclesStageSpinUp, AWorldChangeMidSpinUpLeavesNoStaleInstanceAndTheNewWorldUsesItsOwnSeed)
{
    Rig rig;
    ClimateConfig config;
    ClimateCycleError err;
    ASSERT_TRUE(ParseClimateConfig(ParseJson("{\"file\":\"c.json\",\"start\":\"seeded\"}"), config, err));
    rig.stage.SetClimateConfig(config);
    std::vector<float> last;
    rig.stage.SetSpinUpWeekSimObserver([&last](uint32_t, const WeatherSimulation& sim) {
        last.clear();
        const auto& off = sim.GetCommittedClimateTemperatureOffset();
        for (uint32_t i = 0; i < off.Size(); ++i) { last.push_back(off[i]); }
    });
    rig.stage.OnWorldComplete(1);   // announced (job queued, not yet run)
    rig.world.seed = 7;
    rig.stage.OnWorldComplete(2);   // supersedes it before the first job starts
    while (rig.stage.RunNextJob()) {}
    rig.stage.Update();
    ASSERT_TRUE(rig.stage.IsReadyForRevision(2));
    ExpectSame(ExpectedTemp(SeededSpec(), 7, 0), last, "revision 2 spin-up uses its own seed, not the superseded one");
    rig.Step(0);
    ExpectSame(last, CommittedTemp(rig.stage), "live bind agrees");
}
