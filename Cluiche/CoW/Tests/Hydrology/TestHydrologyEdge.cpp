// Hydrology F3 Task 26: edge cases and the audit gaps (spec ACs 13, 32, 45, 50, 57 and the lifecycle corners).
//   Stage level  (HydrologyEdgeStage*)  : regeneration races, spin-up lengths, queue limit, tiny and basin-free worlds, eight sink
//                                         providers, an appended biome, an init-only key set during a spin-up, AC 32 (view wins).
//   Module level (HydrologyEdgeModule*) : the hydro.* reader never outlives a dropped sim, Commit after DoStop, a reader inside a
//                                         HydrologyUpdated handler (AC 45), WorldGenerationFailed then Complete over the bus, AC 32.
#include <World/Hydrology/HydrologyModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include "HydrologyStageTestFixture.h"
#include "../WorldStep/WorldStepTestRig.h"

#include <DiaMessageBus/Bus.h>
#include <DraoiHexWorldHydrology/HydrologyRunner.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <World/Hydrology/HydrologyMessages.h>
#include <World/WorldGen/WorldGenerationMessages.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>

namespace
{
using Dia::ApplicationFlow::StartResult;
using Dia::Core::StringCRC;
using Dia::Observation::Health::HealthStatus;
using Draoi::HexWorld::BiomeIndex;
using Draoi::HexWorld::Hydrology::HydrologyRunner;

constexpr uint32_t kSpin = 6;   // spin-up weeks the stage-level tests use

// A world of any size: the two-lakes grid at 10x8, or a flat basin-free grid ("blank"), every cell a land biome. `appended`
// (>= 0) sets cells 0..9 (or all of a smaller world) to that biome index.
class SizedSource : public IHydrologyWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, HydrologyTerrain& terrain, Dia::Core::Containers::String256&) override
    {
        if (blank || width != kW || height != kH)
        {
            terrain = Draoi::HexWorld::Hydrology::TestGridDetail::BlankSized(width, height);
            const BiomeIndex land = T::B("Biome.Grassland");
            for (uint32_t i = 0; i < terrain.biome.Size(); ++i) { terrain.biome[i] = land; }
        }
        else { terrain = MakeLandTerrain(); }
        if (appended >= 0)
        {
            for (uint32_t i = 0; i < terrain.biome.Size() && i < 10; ++i) { terrain.biome[i] = static_cast<BiomeIndex>(appended); }
        }
        view.present = true;
        view.width = width;
        view.height = height;
        return true;
    }
    uint32_t width = kW;
    uint32_t height = kH;
    bool blank = false;
    int appended = -1;
};

template <class A>
void AppendBytes(std::vector<uint8_t>& out, const A& a)
{
    const uint32_t n = static_cast<uint32_t>(a.Size());
    if (n == 0) { return; }
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&a[0]);
    out.insert(out.end(), p, p + n * sizeof(a[0]));
}

std::vector<uint8_t> FieldBytes(const HydrologySimulation& sim)
{
    std::vector<uint8_t> out;
    const auto& f = sim.Fields();
    AppendBytes(out, f.surfaceWater);
    AppendBytes(out, f.soilMoisture);
    AppendBytes(out, f.groundWater);
    AppendBytes(out, f.riverStore);
    AppendBytes(out, f.riverFlow);
    AppendBytes(out, f.ice);
    AppendBytes(out, f.openWater);
    AppendBytes(out, f.glacier);
    AppendBytes(out, sim.Basins().volume);
    return out;
}

template <class A>
bool AllFinite(const A& a)
{
    for (uint32_t i = 0; i < a.Size(); ++i) { if (!std::isfinite(a[i])) { return false; } }
    return true;
}

bool AllFieldsFinite(const HydrologySimulation& sim)
{
    const auto& f = sim.Fields();
    return AllFinite(f.surfaceWater) && AllFinite(f.soilMoisture) && AllFinite(f.groundWater) && AllFinite(f.riverStore) &&
           AllFinite(f.riverFlow) && AllFinite(f.ice) && AllFinite(f.openWater);
}

// The stage with a fixed driver and no weather view (the alone path), synchronous launcher. Boot() re-creates the world setup so a
// test can change the size or the registry.
class HydrologyEdgeStageTest : public ::testing::Test
{
protected:
    void SetUp() override { Boot(kW, kH, false); }
    void TearDown() override { stage.Stop(); }

    void Boot(uint32_t width, uint32_t height, bool blank)
    {
        stage.Stop();
        source.width = width;
        source.height = height;
        source.blank = blank;
        cells = width * height;
        fixed = std::make_unique<FixedWaterInput>(cells);
        ASSERT_TRUE(fixed->SetConstant(0.3f, 0.6f));
        stage.SetWorldSource(&source);
        stage.SetRegistry(&T::ShippedBiomeRegistry());
        stage.SetParametersForTest(params);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(HydrologyStage::LaunchMode::kSynchronous);
        stage.SetFixedInput(fixed.get());
        stage.SetSpinUpWeeks(kSpin);
        stage.SetPublishSeam([this](uint64_t week) { published.push_back(week); });
        stage.Start();
    }
    void Announce(uint32_t revision)
    {
        stage.OnWorldComplete(revision);
        stage.Update();
    }
    void Step(uint64_t day)
    {
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
    }
    // Initialise + phase seed (coldness 0) + `weeks` fixed weeks + optionally one live step of week `stepWeek`, all serial.
    void Reference(HydrologySimulation& sim, uint32_t weeks, int stepWeek = -1)
    {
        CoW::WorldStep::WorldView view;
        HydrologyTerrain terrain;
        Dia::Core::Containers::String256 err;
        ASSERT_TRUE(source.GetWorld(view, terrain, err));
        ASSERT_TRUE(sim.Initialise(terrain, params, T::ShippedBiomeRegistry(), err)) << err.AsCStr();
        std::vector<float> cold(cells, 0.0f);
        sim.ApplyPhaseSeed(cold.data(), nullptr);
        HydrologyRunner runner(sim);
        ASSERT_TRUE(runner.RunFixed(*fixed, weeks, params, exec));
        if (stepWeek >= 0) { sim.Step(params, fixed->ForWeek(static_cast<uint32_t>(stepWeek)), exec); }
    }

    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    SizedSource source;
    FakeHold hold;
    std::unique_ptr<FixedWaterInput> fixed;
    HydrologyStage stage;
    Dia::ParallelExecutor::SerialExecutor exec;
    std::vector<uint64_t> published;
    uint32_t cells = kN;
};

// A sink provider with order-sensitive float maths and a call counter.
struct OrderSensitiveSink : public IWaterSinkProvider
{
    OrderSensitiveSink(float et, float d) : mEt(et), mDraw(d) {}
    void AddSinks(uint64_t, const WaterSinkBuffers& b) override
    {
        ++calls;
        for (uint32_t i = 0; i < b.cellCount; ++i)
        {
            b.etMultiplier[i] = b.etMultiplier[i] * mEt + 0.001f;
            b.draw[i] = b.draw[i] * 1.01f + mDraw + 1e-6f * static_cast<float>(i);
        }
    }
    float mEt, mDraw;
    uint32_t calls = 0;
};
}

namespace
{
constexpr const char* kShippedSidecar = "Cluiche/Assets/CoW/Global/Hydrology/hydro_parameters.schema.json";

std::string ReadShippedSidecarText()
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

class TextSidecar : public CoW::Hydrology::IHydrologySidecarSource
{
public:
    bool Read(std::string& out, std::string&) override { out = ReadShippedSidecarText(); return true; }
};
}


// ---- Regeneration races ---------------------------------------------------------------------------------------------

// A finished spin-up result is still in the slot (not yet polled) when the next world is announced: the old result is dropped,
// the new one wins, and nothing is reported as a problem.
TEST_F(HydrologyEdgeStageTest, SpinUpFinishedInTheSameTickAsARegenerationIsReplacedByTheNewWorld)
{
    stage.OnWorldComplete(1);   // synchronous launcher: the result for revision 1 is in the slot now
    stage.OnWorldComplete(2);   // regeneration before anything polled it
    stage.Update();
    EXPECT_TRUE(stage.IsReadyForRevision(2));
    EXPECT_FALSE(stage.IsReadyForRevision(1));
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
    EXPECT_EQ(0u, log.Warnings());
    EXPECT_EQ(0u, log.Errors());
    HydrologySimulation ref;
    Reference(ref, kSpin);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
    EXPECT_FALSE(stage.HasPending() && stage.HasActive());   // exactly one sim is held
}

// A regeneration arrives between Capture and Run and its spin-up is adopted before Commit: the step is discarded, the new
// world's state is untouched by it, and the next Capture promotes the new sim and steps it normally.
TEST_F(HydrologyEdgeStageTest, RegenerationDuringCaptureDiscardsTheStepAndLeavesTheNewWorldUntouched)
{
    Announce(1);
    ASSERT_TRUE(stage.IsReadyForRevision(1));
    const uint64_t discardedBefore = DiscardedCount();
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(21));
    stage.OnWorldComplete(2);
    stage.Update();   // the new world's sim is pending while the step is in flight
    stage.Run(exec);
    stage.Commit();
    EXPECT_TRUE(published.empty());
    EXPECT_EQ(discardedBefore + 1, DiscardedCount());
    EXPECT_TRUE(stage.IsReadyForRevision(2));
    ASSERT_NE(nullptr, stage.CommittedSim());
    HydrologySimulation spunUp;
    Reference(spunUp, kSpin);
    EXPECT_TRUE(SameFields(spunUp.Fields(), stage.CommittedSim()->Fields()));   // the discarded step never touched it

    Step(28);   // week 4 of the new world
    ASSERT_EQ(1u, published.size());
    EXPECT_EQ(CoW::WeekOf(28), published[0]);
    HydrologySimulation stepped;
    Reference(stepped, kSpin, 4);
    EXPECT_TRUE(SameFields(stepped.Fields(), stage.CommittedSim()->Fields()));
}

// Three worlds announced back to back, each from inside the previous one's running spin-up: only the last becomes ready.
TEST_F(HydrologyEdgeStageTest, ThreeRapidRegenerationsLeaveOnlyTheLastWorldReady)
{
    uint32_t nested = 0;
    stage.SetSpinUpCancelProbeForTest([&](uint32_t weeksDone) {
        if (weeksDone == 2 && nested < 2)
        {
            ++nested;
            stage.OnWorldComplete(nested + 1);   // revisions 2, then 3
        }
        return false;
    });
    stage.OnWorldComplete(1);
    stage.Update();
    ASSERT_EQ(2u, nested);
    EXPECT_TRUE(stage.IsReadyForRevision(3));
    EXPECT_FALSE(stage.IsReadyForRevision(1));
    EXPECT_FALSE(stage.IsReadyForRevision(2));
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
    EXPECT_EQ(0u, log.Warnings());
    HydrologySimulation ref;
    Reference(ref, kSpin);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
    stage.Update();   // nothing else is waiting in the slot
    EXPECT_TRUE(stage.IsReadyForRevision(3));
}

// AC 13: WorldGenerationFailed while the own job runs cancels it (its result never becomes a sim); the next Complete recovers.
TEST_F(HydrologyEdgeStageTest, WorldGenerationFailedCancelsTheRunningJobAndTheNextCompleteRecovers)
{
    bool failed = false;
    stage.SetSpinUpCancelProbeForTest([&](uint32_t weeksDone) {
        if (weeksDone == 2 && !failed)
        {
            failed = true;
            stage.OnWorldFailed();
        }
        return false;
    });
    stage.OnWorldComplete(1);
    stage.Update();
    ASSERT_TRUE(failed);
    EXPECT_FALSE(stage.IsReady());
    EXPECT_EQ(nullptr, stage.CommittedSim());
    EXPECT_FALSE(stage.HasPending());
    EXPECT_EQ(HealthStatus::kFailing, stage.GetHealth().status);
    EXPECT_EQ(Dia::Core::StringCRC("world_generation_failed"), stage.GetHealth().reason);
    EXPECT_EQ(static_cast<uint32_t>(CauseCode::kGenerationFailed), stage.GetCauseCode());

    stage.SetSpinUpCancelProbeForTest(nullptr);
    Announce(2);
    EXPECT_TRUE(stage.IsReadyForRevision(2));
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
    EXPECT_EQ(0u, stage.GetCauseCode());
    HydrologySimulation ref;
    Reference(ref, kSpin);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
}

// The same through a ready world: Failed drops it, Complete brings a new one, and a step on it publishes.
TEST_F(HydrologyEdgeStageTest, WorldGenerationFailedThenCompleteGivesAWorkingStage)
{
    Announce(1);
    Step(7);
    ASSERT_EQ(1u, published.size());
    stage.OnWorldFailed();
    EXPECT_FALSE(stage.IsReady());
    EXPECT_EQ(nullptr, stage.CommittedSim());
    EXPECT_EQ(HealthStatus::kFailing, stage.GetHealth().status);
    Step(14);   // a step with no world: nothing captured, nothing published
    EXPECT_EQ(1u, published.size());

    Announce(2);
    EXPECT_TRUE(stage.IsReadyForRevision(2));
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
    Step(21);
    EXPECT_EQ(2u, published.size());
    EXPECT_EQ(CoW::WeekOf(21), published[1]);
}

// ---- Spin-up lengths ------------------------------------------------------------------------------------------------

// spinup_weeks 0 is covered by HydrologySpinUp.ZeroWeeksIsHealthySeedOnlyStartWithOneInfo; the other end is 520.
TEST_F(HydrologyEdgeStageTest, SpinUpOf520WeeksIsTheMaximumAndMatchesTheSerialRun)
{
    stage.SetSpinUpWeeks(520);
    ASSERT_EQ(520u, stage.SpinUpWeeks());
    Announce(1);
    ASSERT_TRUE(stage.IsReadyForRevision(1));
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
    EXPECT_EQ(0u, log.Warnings());
    HydrologySimulation ref;
    Reference(ref, 520);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
    EXPECT_TRUE(AllFieldsFinite(*stage.CommittedSim()));
    HydrologySimulation seedOnly;
    Reference(seedOnly, 0);
    EXPECT_FALSE(SameFields(seedOnly.Fields(), stage.CommittedSim()->Fields()));   // control: the 520 weeks really ran
}

// ---- Queue limit ----------------------------------------------------------------------------------------------------

// Exactly 128 entries fit: no Warning, no Degraded, all drain at the next Capture, and the queue takes 128 again.
TEST_F(HydrologyEdgeStageTest, ExactlyOneHundredTwentyEightQueuedEntriesAreAcceptedWithoutAWarning)
{
    Announce(1);
    constexpr uint32_t kCap = 128;
    log.Clear();
    for (uint32_t i = 0; i < kCap; ++i) { ASSERT_TRUE(stage.QueueBiomeChange(i % kN, static_cast<BiomeIndex>(i % 3))) << i; }
    EXPECT_EQ(kCap, stage.QueueCount());
    EXPECT_EQ(0u, log.Warnings());
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
    Step(7);
    EXPECT_EQ(0u, stage.QueueCount());
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
    for (uint32_t i = 0; i < kCap; ++i) { ASSERT_TRUE(stage.QueueBiomeChange(i % kN, static_cast<BiomeIndex>(i % 3))) << i; }
    EXPECT_FALSE(stage.QueueBiomeChange(0, 1));   // control: the 129th is refused
    EXPECT_EQ(1u, log.Warnings());
}

// ---- World shapes ---------------------------------------------------------------------------------------------------

TEST_F(HydrologyEdgeStageTest, OneCellAndTwoCellWorldsSpinUpAndStep)
{
    const struct { uint32_t w, h; } shapes[] = { { 1, 1 }, { 2, 1 }, { 1, 2 } };
    for (const auto& s : shapes)
    {
        Boot(s.w, s.h, true);
        published.clear();
        log.Clear();
        Announce(1);
        ASSERT_TRUE(stage.IsReadyForRevision(1)) << s.w << "x" << s.h;
        EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status) << s.w << "x" << s.h;
        ASSERT_NE(nullptr, stage.CommittedSim());
        EXPECT_EQ(s.w * s.h, stage.CommittedSim()->Fields().soilMoisture.Size());
        Step(7);
        Step(14);
        EXPECT_EQ(2u, published.size()) << s.w << "x" << s.h;
        EXPECT_TRUE(AllFieldsFinite(*stage.CommittedSim())) << s.w << "x" << s.h;
        EXPECT_EQ(0u, log.Errors()) << s.w << "x" << s.h;
        HydrologySimulation twice;
        Reference(twice, kSpin);
        twice.Step(params, fixed->ForWeek(1), exec);
        twice.Step(params, fixed->ForWeek(2), exec);
        EXPECT_TRUE(SameFields(twice.Fields(), stage.CommittedSim()->Fields())) << s.w << "x" << s.h;
    }
}

TEST_F(HydrologyEdgeStageTest, AWorldWithZeroBasinsSpinsUpStepsAndReadsNoBasinKind)
{
    Boot(kW, kH, true);
    Announce(1);
    ASSERT_TRUE(stage.IsReadyForRevision(1));
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
    const HydrologySimulation* sim = stage.CommittedSim();
    ASSERT_NE(nullptr, sim);
    EXPECT_EQ(0u, sim->WorkingBasins().Size());
    EXPECT_EQ(0u, sim->Basins().volume.Size());
    for (uint32_t c = 0; c < kN; ++c) { ASSERT_EQ(Draoi::HexWorld::Hydrology::BasinKind::None, sim->BasinKindOf(c)) << c; }
    Step(7);
    EXPECT_EQ(1u, published.size());
    EXPECT_TRUE(AllFieldsFinite(*stage.CommittedSim()));
    HydrologySimulation ref;
    Reference(ref, kSpin, 1);
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
}

// ---- Eight sink providers -------------------------------------------------------------------------------------------

// Eight providers (the maximum) are all called once per step, a ninth is refused, and registering them in the opposite order
// gives bit-identical committed fields (control: leaving one out changes them).
TEST_F(HydrologyEdgeStageTest, EightSinkProvidersAreAllCalledAndRegistrationOrderChangesNothing)
{
    OrderSensitiveSink sinks[] = { { 0.97f, 0.0010f }, { 0.95f, 0.0020f }, { 0.99f, 0.0005f }, { 0.93f, 0.0030f },
                                   { 0.96f, 0.0015f }, { 0.98f, 0.0008f }, { 0.94f, 0.0025f }, { 0.92f, 0.0012f } };
    constexpr uint32_t kCount = 8;
    const char* const names[kCount] = { "sink.a", "sink.b", "sink.c", "sink.d", "sink.e", "sink.f", "sink.g", "sink.h" };

    auto run = [&](bool reverse, uint32_t skip) -> std::vector<uint8_t> {
        stage.Stop();
        for (OrderSensitiveSink& s : sinks) { s.calls = 0; }
        for (uint32_t k = 0; k < kCount; ++k)
        {
            const uint32_t i = reverse ? kCount - 1 - k : k;
            if (i == skip) { continue; }
            EXPECT_TRUE(stage.RegisterSinkProvider(StringCRC(names[i]), &sinks[i])) << i;
        }
        stage.Start();
        Announce(1);
        Step(7);
        Step(14);
        std::vector<uint8_t> bytes;
        if (stage.CommittedSim() != nullptr) { bytes = FieldBytes(*stage.CommittedSim()); }
        for (uint32_t i = 0; i < kCount; ++i)
        {
            if (i != skip) { EXPECT_EQ(2u, sinks[i].calls) << "provider " << i << " reverse " << reverse; }
            stage.UnregisterSinkProvider(StringCRC(names[i]));
        }
        return bytes;
    };

    const std::vector<uint8_t> forward = run(false, kCount);
    const std::vector<uint8_t> reverse = run(true, kCount);
    ASSERT_FALSE(forward.empty());
    EXPECT_TRUE(forward == reverse);
    const std::vector<uint8_t> fewer = run(false, 3);
    EXPECT_FALSE(forward == fewer);

    // A ninth is refused with all eight in place.
    OrderSensitiveSink ninth(1.0f, 0.0f);
    for (uint32_t i = 0; i < kCount; ++i) { ASSERT_TRUE(stage.RegisterSinkProvider(StringCRC(names[i]), &sinks[i])); }
    EXPECT_FALSE(stage.RegisterSinkProvider(StringCRC("sink.ninth"), &ninth));
    EXPECT_EQ(kCount, stage.Sinks().ProviderCount());
    for (uint32_t i = 0; i < kCount; ++i) { stage.UnregisterSinkProvider(StringCRC(names[i])); }
}

// ---- Biome registry with an appended biome ---------------------------------------------------------------------------

// The strict sidecar load names a biome the registry appended but the sidecar does not cover (no fallback, never ready).
TEST_F(HydrologyEdgeStageTest, ARegistryWithAnAppendedBiomeTheSidecarLacksFailsTheLoadNamingIt)
{
    TextSidecar sidecar;
    const Draoi::HexWorld::BiomeRegistry& extra = Draoi::HexWorld::Testing::ExtraBiomeRegistry();
    ASSERT_GT(extra.Count(), T::ShippedBiomeRegistry().Count());
    stage.Stop();
    stage.SetRegistry(&extra);
    stage.SetSidecarSource(&sidecar);
    stage.Start();
    CoW::Hydrology::ParamError err;
    EXPECT_FALSE(stage.LoadParameters(err));
    EXPECT_NE(nullptr, std::strstr(err.key, "Savanna")) << err.key;
    EXPECT_EQ(HealthStatus::kFailing, stage.GetHealth().status);
    EXPECT_EQ(static_cast<uint32_t>(CauseCode::kParamLoadFailed), stage.GetCauseCode());
    Announce(1);
    EXPECT_FALSE(stage.IsReady());
    Step(7);
    EXPECT_TRUE(published.empty());
}

// A world whose biome map holds an index the registry does not have (a biome appended later) falls back to the registry's
// fallback biome: ready, no failure, finite fields.
TEST_F(HydrologyEdgeStageTest, AWorldUsingABiomeIndexTheRegistryLacksFallsBackAndRuns)
{
    const Draoi::HexWorld::BiomeRegistry& extra = Draoi::HexWorld::Testing::ExtraBiomeRegistry();
    const BiomeIndex savanna = T::B(extra, "Biome.Savanna");
    ASSERT_GE(savanna, T::ShippedBiomeRegistry().Count());
    source.appended = static_cast<int>(savanna);
    stage.Stop();
    stage.Start();
    Announce(1);
    ASSERT_TRUE(stage.IsReadyForRevision(1));
    EXPECT_NE(HealthStatus::kFailing, stage.GetHealth().status);
    Step(7);
    EXPECT_EQ(1u, published.size());
    EXPECT_TRUE(AllFieldsFinite(*stage.CommittedSim()));
}

// ---- An init-only key set during a spin-up ---------------------------------------------------------------------------

// The spin-up job works on the parameters copied when its world was announced. An init-only key stored while it runs does not
// reach it, raises no Warning (no sim exists to defer anything for), and is what the next world's spin-up uses.
TEST_F(HydrologyEdgeStageTest, AnInitOnlyKeyStoredDuringASpinUpDoesNotReachItAndIsUsedByTheNextWorld)
{
    TextSidecar sidecar;
    stage.Stop();
    stage.SetSidecarSource(&sidecar);
    stage.Start();
    CoW::Hydrology::ParamError err;
    ASSERT_TRUE(stage.LoadParameters(err)) << err.key << ": " << err.reason;
    HydrologyParameters before;
    stage.Parameters().Snapshot(before);
    ASSERT_FLOAT_EQ(0.5f, before.initSoilFraction);

    Json::Value pack(Json::objectValue);
    pack["format"] = "draoi.hydro_params";
    pack["version"] = 1;
    pack["init.soil_fraction"] = 0.9;
    bool applied = false;
    stage.SetSpinUpCancelProbeForTest([&](uint32_t weeksDone) {
        if (weeksDone == 2 && !applied)
        {
            applied = true;
            CoW::Hydrology::ParamError packErr;
            EXPECT_TRUE(stage.ApplyPack(pack, nullptr, packErr)) << packErr.key << ": " << packErr.reason;
        }
        return false;
    });
    log.Clear();
    Announce(1);
    ASSERT_TRUE(applied);
    ASSERT_TRUE(stage.IsReadyForRevision(1));
    EXPECT_FLOAT_EQ(0.5f, stage.LastInitialiseParameters().initSoilFraction);   // the running job kept its own copy
    EXPECT_EQ(0u, log.Warnings("init-only"));
    EXPECT_NE(HealthStatus::kFailing, stage.GetHealth().status);
    HydrologyParameters live;
    stage.Parameters().Snapshot(live);
    EXPECT_FLOAT_EQ(0.9f, live.initSoilFraction);   // stored

    // The spun-up state equals a serial run on the parameters as they were when the world was announced.
    HydrologySimulation ref;
    {
        CoW::WorldStep::WorldView view;
        HydrologyTerrain terrain;
        Dia::Core::Containers::String256 e;
        ASSERT_TRUE(source.GetWorld(view, terrain, e));
        ASSERT_TRUE(ref.Initialise(terrain, before, T::ShippedBiomeRegistry(), e)) << e.AsCStr();
        std::vector<float> cold(kN, 0.0f);
        ref.ApplyPhaseSeed(cold.data(), nullptr);
        HydrologyRunner runner(ref);
        ASSERT_TRUE(runner.RunFixed(*fixed, kSpin, before, exec));
    }
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));

    stage.SetSpinUpCancelProbeForTest(nullptr);
    Announce(2);
    EXPECT_FLOAT_EQ(0.9f, stage.LastInitialiseParameters().initSoilFraction);   // the next world uses the stored value
}

// ---- AC 32: the weather view wins over a configured fixed driver, with exactly one Info --------------------------------

class HydrologyEdgeViewTest : public HydrologyStageTest {};

TEST_F(HydrologyEdgeViewTest, ViewAndDriverTogetherUseTheViewAndLogExactlyOneInfo)
{
    FixedWaterInput driver(kN);
    ASSERT_TRUE(driver.SetConstant(0.9f, 0.1f));   // visibly different from the view's 0.3 / 0.6
    stage.SetFixedInput(&driver);
    SpinUp(1);
    log.Clear();
    Step(7);
    Step(14);
    Step(21);
    EXPECT_EQ(3u, published.size());
    EXPECT_EQ(1u, log.Count(Level::kInfo, "using the view"));
    EXPECT_EQ(0u, log.Warnings());

    // The step really read the view: it equals a reference stepped on the view's input, not the driver's.
    Dia::ParallelExecutor::SerialExecutor ex;
    HydrologySimulation viewRef, driverRef;
    FixedWaterInput viewInput(kN);
    ASSERT_TRUE(viewInput.SetConstant(0.3f, 0.6f));
    // (both start from the same seed-only state: spinup_weeks 0, so the committed state before the first step is a fresh Initialise)
    Dia::Core::Containers::String256 err;
    const HydrologyTerrain terrain = MakeLandTerrain();
    ASSERT_TRUE(viewRef.Initialise(terrain, params, T::ShippedBiomeRegistry(), err));
    ASSERT_TRUE(driverRef.Initialise(terrain, params, T::ShippedBiomeRegistry(), err));
    std::vector<float> cold(kN, 0.0f);
    viewRef.ApplyPhaseSeed(cold.data(), nullptr);
    driverRef.ApplyPhaseSeed(cold.data(), nullptr);
    for (uint32_t w : { 1u, 2u, 3u })
    {
        viewRef.Step(params, viewInput.ForWeek(w), ex);
        driverRef.Step(params, driver.ForWeek(w), ex);
    }
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(viewRef.Fields(), stage.CommittedSim()->Fields()));
    EXPECT_FALSE(SameFields(driverRef.Fields(), stage.CommittedSim()->Fields()));
}

// Controls: a view alone and a driver alone log no such Info.
TEST_F(HydrologyEdgeViewTest, AViewAloneOrADriverAloneLogsNoViewOverDriverInfo)
{
    SpinUp(1);
    log.Clear();
    Step(7);
    EXPECT_EQ(0u, log.Count(Level::kInfo, "using the view"));

    FixedWaterInput driver(kN);
    ASSERT_TRUE(driver.SetConstant(0.2f, 0.5f));
    stage.SetWeatherView(nullptr);
    stage.SetFixedInput(&driver);
    log.Clear();
    Step(14);
    EXPECT_EQ(0u, log.Count(Level::kInfo, "using the view"));
}

// ---- Module level ---------------------------------------------------------------------------------------------------

namespace
{
class EdgeProbe : public CoW::HydrologyModule
{
public:
    explicit EdgeProbe(const StringCRC& id) : CoW::HydrologyModule(id) {}
    StartResult CallStart() { return DoStart(); }
    void CallConfigure(const char* json) { OnConfigure(json); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
    void CallUpdate()
    {
        Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false };
        DoUpdate(ctx);
    }
};

struct ModuleRig
{
    ModuleRig()
        : harness(WsTest::Config("hydro", 7, true))
        , module(StringCRC("HydrologyModule"))
        , fixed(kN)
    {
        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        bus.RegisterType<CoW::WorldGenerationFailed, 4>();
        bus.RegisterType<CoW::HydrologyUpdated, 4>();
        updates = bus.Subscribe<CoW::HydrologyUpdated>(StringCRC("HydrologyEdgeWatcher"), [this](const CoW::HydrologyUpdated& m) {
            ++updated;
            lastWeek = m.week;
            if (onUpdated) { onUpdated(m); }
        });
        CoW::HydrologyModule::TestHosts hosts;
        hosts.worldStep = &harness.module;
        hosts.bus = &bus;
        hosts.worldSource = &source;
        hosts.generationHold = &hold;
        module.UseTestHosts(hosts);
        module.SetBiomeRegistry(&T::ShippedBiomeRegistry());
        module.GetStage().SetParametersForTest(params);
        module.GetStage().SetLaunchMode(CoW::Hydrology::HydrologyStage::LaunchMode::kSynchronous);
        fixed.SetConstant(0.2f, 0.5f);
    }
    ~ModuleRig() { module.CallStop(); }

    void Announce(uint32_t revision)
    {
        CoW::WorldGenerationComplete msg;
        msg.worldRevision = revision;
        ASSERT_TRUE(bus.Broadcast(msg));
        bus.Update();
        module.CallUpdate();
    }
    void Fail()
    {
        CoW::WorldGenerationFailed failed;
        ASSERT_TRUE(bus.Broadcast(failed));
        bus.Update();
    }
    void Capture(uint64_t day) { module.GetStage().Capture(static_cast<Dia::DeferredStep::StepKey>(day)); }
    void Run() { module.GetStage().Run(exec); }
    void Commit() { module.GetStage().Commit(); bus.Update(); }
    void Step(uint64_t day) { Capture(day); Run(); Commit(); }
    float Read(const char* field, uint32_t cell)
    {
        Draoi::HexWorld::WorldCellFields& f = module.GetCellFields();
        f.SetCell(cell);
        return f.GetFloat(StringCRC("hydro"), StringCRC(field));
    }

    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    WsTest::Harness harness;
    EdgeProbe module;
    Dia::MessageBus::Bus bus;
    FakeWorldSource source;
    FakeHold hold;
    FixedWaterInput fixed;
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    Dia::ParallelExecutor::SerialExecutor exec;
    Dia::MessageBus::BusSubscriptionHandle updates;
    std::function<void(const CoW::HydrologyUpdated&)> onUpdated;
    unsigned updated = 0;
    uint64_t lastWeek = 0;
};
}

// Known gap from Task 20: the hydro.* reader holds a raw sim pointer. A world that fails while a step is in flight keeps its sim
// until Commit drops it; DoUpdate in between re-points the reader at that sim, so Commit must re-point it again before anything
// reads, not wait for the next DoUpdate.
TEST(HydrologyEdgeModule, TheCellFieldReaderNeverPointsAtASimTheStageDroppedAtCommit)
{
    ModuleRig rig;
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(CoW::kDaysPerWeek * 3);
    const HydrologySimulation* live = rig.module.GetStage().CommittedSim();
    ASSERT_NE(nullptr, live);
    EXPECT_EQ(live, rig.module.FieldSourceSimulationForTest());

    rig.Capture(CoW::kDaysPerWeek * 4);
    rig.Fail();                  // the world fails mid-step: the stage keeps the sim for the step in flight
    rig.module.CallUpdate();     // and the reader points at it again
    EXPECT_EQ(live, rig.module.FieldSourceSimulationForTest());
    rig.Run();
    rig.module.GetStage().Commit();   // drops the sim; no DoUpdate has run since
    EXPECT_EQ(nullptr, rig.module.GetStage().CommittedSim());
    EXPECT_EQ(nullptr, rig.module.FieldSourceSimulationForTest());
    for (uint32_t c = 0; c < kN; ++c) { EXPECT_EQ(0.0f, rig.Read("soil_moisture", c)) << c; }
    EXPECT_EQ(1u, rig.updated);   // only the step before the failure published
}

// The reader follows the stage through Capture's promotion of a freshly spun-up sim too: it always equals CommittedSim().
TEST(HydrologyEdgeModule, TheCellFieldReaderTracksTheCommittedSimThroughPromotionAndCommit)
{
    ModuleRig rig;
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    EXPECT_EQ(rig.module.GetStage().CommittedSim(), rig.module.FieldSourceSimulationForTest());
    rig.Capture(CoW::kDaysPerWeek * 3);   // promotes the pending sim
    EXPECT_NE(nullptr, rig.module.GetStage().CommittedSim());
    EXPECT_EQ(rig.module.GetStage().CommittedSim(), rig.module.FieldSourceSimulationForTest());
    rig.Run();
    rig.Commit();
    EXPECT_EQ(rig.module.GetStage().CommittedSim(), rig.module.FieldSourceSimulationForTest());
    EXPECT_EQ(1u, rig.updated);
}

// Commit arriving after DoStop (a deferred step that finished after the module stopped): a logged no-op, no message, no crash.
TEST(HydrologyEdgeModule, CommitAfterDoStopIsADiscardedNoOp)
{
    ModuleRig rig;
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(CoW::kDaysPerWeek * 3);
    ASSERT_EQ(1u, rig.updated);
    rig.Capture(CoW::kDaysPerWeek * 4);
    rig.Run();
    rig.module.CallStop();
    const uint64_t discardedBefore = DiscardedCount();
    rig.module.GetStage().Commit();
    rig.bus.Update();
    EXPECT_EQ(1u, rig.updated);   // nothing published after the stop
    EXPECT_EQ(discardedBefore + 1, DiscardedCount());
    EXPECT_EQ(nullptr, rig.module.GetStage().CommittedSim());
    EXPECT_EQ(nullptr, rig.module.FieldSourceSimulationForTest());
    EXPECT_FALSE(rig.module.IsReady(5));
}

// AC 45: a reader inside the HydrologyUpdated handler sees the committed state of that step (snapshot week, cell fields).
TEST(HydrologyEdgeModule, AReaderInsideTheUpdatedHandlerSeesTheCommittedStateOfThatStep)
{
    ModuleRig rig;
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    std::vector<uint64_t> weeksSeen;
    std::vector<float> soilSeen, soilCommitted;
    rig.onUpdated = [&](const CoW::HydrologyUpdated& m) {
        const Draoi::HexWorld::Hydrology::HydrologySnapshot snap = rig.module.GetSnapshot();
        weeksSeen.push_back(snap.GetWeek() * 1000 + m.week);   // both must be the step's week
        const HydrologySimulation* sim = rig.module.GetStage().CommittedSim();
        float seen = 0.0f, committed = 0.0f;
        for (uint32_t c = 0; c < kN; ++c)
        {
            seen += rig.Read("soil_moisture", c) + rig.Read("river_flow", c) + rig.Read("surface_water", c) +
                    rig.Read("ground_water", c) + rig.Read("open_water", c);
            if (sim != nullptr)
            {
                const auto& f = sim->Fields();
                committed += f.soilMoisture[c] + f.riverFlow[c] + f.surfaceWater[c] + f.groundWater[c] + f.openWater[c];
            }
        }
        soilSeen.push_back(seen);
        soilCommitted.push_back(committed);
    };
    rig.Step(CoW::kDaysPerWeek * 3);
    rig.Step(CoW::kDaysPerWeek * 4);
    ASSERT_EQ(2u, weeksSeen.size());
    EXPECT_EQ(3u * 1000 + 3u, weeksSeen[0]);
    EXPECT_EQ(4u * 1000 + 4u, weeksSeen[1]);
    EXPECT_EQ(soilCommitted, soilSeen);
    EXPECT_NE(soilSeen[0], soilSeen[1]);   // the two steps really differ, so the check is not two equal constants
}

// WorldGenerationFailed then WorldGenerationComplete over the bus: the fields read zero while failed and the new world's after.
TEST(HydrologyEdgeModule, WorldGenerationFailedThenCompleteOverTheBusRecoversTheCellFields)
{
    ModuleRig rig;
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(CoW::kDaysPerWeek * 3);
    rig.Fail();
    EXPECT_FALSE(rig.module.IsReady(5));
    EXPECT_EQ(HealthStatus::kFailing, rig.module.GetStage().GetHealth().status);
    for (uint32_t c = 0; c < kN; ++c) { EXPECT_EQ(0.0f, rig.Read("soil_moisture", c)) << c; }
    rig.module.CallUpdate();
    EXPECT_EQ(nullptr, rig.module.FieldSourceSimulationForTest());

    rig.Announce(6);
    ASSERT_TRUE(rig.module.IsReady(6));
    EXPECT_EQ(HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
    const HydrologySimulation* sim = rig.module.GetStage().CommittedSim();
    ASSERT_NE(nullptr, sim);
    float sum = 0.0f;
    for (uint32_t c = 0; c < kN; ++c)
    {
        EXPECT_EQ(sim->Fields().soilMoisture[c], rig.Read("soil_moisture", c)) << c;
        sum += rig.Read("soil_moisture", c);
    }
    EXPECT_GT(sum, 0.0f);
    rig.Step(CoW::kDaysPerWeek * 3);
    EXPECT_EQ(2u, rig.updated);
}

// AC 32 at module level: a configured fixed_input and an explicit weather view together use the view and log one Info.
TEST(HydrologyEdgeModule, AConfiguredDriverAndAViewTogetherUseTheViewAndLogOneInfo)
{
    ModuleRig rig;
    rig.module.CallConfigure(R"({"spinup_weeks":2,"fixed_input":{"mode":"constant","water_to_ground":0.9,"temperature":0.1}})");
    ASSERT_TRUE(rig.module.ConfigOk());
    FakeView view;   // 0.3 / 0.6
    rig.module.SetWeatherView(&view);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    ASSERT_TRUE(rig.module.IsReady(5));
    rig.log.Clear();
    rig.Step(CoW::kDaysPerWeek * 1);
    rig.Step(CoW::kDaysPerWeek * 2);
    EXPECT_EQ(2u, rig.updated);
    EXPECT_EQ(1u, rig.log.Count(Level::kInfo, "using the view"));
    EXPECT_EQ(0u, rig.log.Warnings());
    EXPECT_NE(HealthStatus::kFailing, rig.module.GetStage().GetHealth().status);
}
