// Hydrology F3 Task 12: the DFS-002 capture/run/commit discipline of HydrologyStage (ACs 23-27).
//   23 promotion only in Capture      24 poison after Capture      25 no provider/view call from Run or off SimPU
//   26 three-stage chain order        27 Commit never reads the view
// Most of this behaviour lives in WorldStepStageBase and the latch; these tests pin it at the stage level.
#include "HydrologyStageTestFixture.h"

#include <atomic>
#include <functional>
#include <string>
#include <thread>

#include <DiaDeferredStep/IStepStage.h>
#include <DiaParallelExecutor/IParallelExecutor.h>

namespace
{
using Draoi::HexWorld::Hydrology::HydrologyFields;
using Draoi::HexWorld::Hydrology::WaterInput;

// A violation is a call made while Run is executing or from a thread other than the one that built the fixture (SimPU).
struct Guard
{
    std::thread::id simPu = std::this_thread::get_id();
    std::atomic<bool> inRun{ false };
    bool failOnViolation = true;
    std::atomic<int> violations{ 0 };

    void Check(const char* who)
    {
        if (inRun.load() || std::this_thread::get_id() != simPu)
        {
            ++violations;
            if (failOnViolation) { ADD_FAILURE() << who << " was called from Run or off the SimPU thread"; }
        }
    }
};

// Weather's working copy (`water` .. `glacier`, read by Run by design) plus state Run must never read: `committed`
// (weather's committed set) and the influence source (copied at Capture).
class DfsView : public CoW::Hydrology::IWeatherWorkingView
{
public:
    explicit DfsView(Guard& g)
        : guard(g), water(kN, 0.3f), temp(kN, 0.6f), snow(kN, 0.0f), glacier(kN, 0.0f), committed(kN, 0.3f), influence(kN, 0.01f)
    {
    }
    bool GetWorkingOutput(CoW::Hydrology::WeatherWorkingPointers& out) const override
    {
        guard.Check("IWeatherWorkingView::GetWorkingOutput");
        ++getCalls;
        if (!available) { return false; }
        out.waterToGround = water.data();
        out.temperature = temp.data();
        out.snowPack = snow.data();
        out.glacierInput = glacier.data();
        out.cellCount = kN;
        return true;
    }
    bool FillGroundWaterInfluence(Dia::Core::Containers::DynamicArray<float>& out) const override
    {
        guard.Check("IWeatherWorkingView::FillGroundWaterInfluence");
        ++influenceCalls;
        if (!hasInfluence) { return false; }
        out.RemoveAll();
        out.Reserve(kN);
        for (uint32_t i = 0; i < kN; ++i) { out.Add(influence[i]); }
        return true;
    }
    // Weather's own Commit: everything it owns is swapped out or poisoned.
    void PoisonEverything()
    {
        const float nan = std::numeric_limits<float>::quiet_NaN();
        std::swap(water, committed);
        water.assign(kN, nan);
        temp.assign(kN, nan);
        snow.assign(kN, nan);
        glacier.assign(kN, nan);
        committed.assign(kN, nan);
        influence.assign(kN, 99.0f);
        hasInfluence = !hasInfluence;
        available = false;
    }
    int Calls() const { return getCalls.load() + influenceCalls.load(); }

    Guard& guard;
    std::vector<float> water, temp, snow, glacier, committed, influence;
    bool available = true;
    bool hasInfluence = false;
    mutable std::atomic<int> getCalls{ 0 };
    mutable std::atomic<int> influenceCalls{ 0 };
};

class ConstProvider : public CoW::Hydrology::IWaterSinkProvider
{
public:
    explicit ConstProvider(Guard& g) : guard(g) {}
    void AddSinks(uint64_t, const CoW::Hydrology::WaterSinkBuffers& b) override
    {
        guard.Check("IWaterSinkProvider::AddSinks");
        ++calls;
        for (uint32_t i = 0; i < b.cellCount; ++i)
        {
            b.etMultiplier[i] *= etMul;
            b.draw[i] += draw;
        }
    }
    Guard& guard;
    float etMul = 0.8f;
    float draw = 0.002f;
    std::atomic<int> calls{ 0 };
};

// Records the sim pointers the stage exposes around every ParallelFor, and can run a hook inside the first one.
class ObservingExecutor : public Dia::ParallelExecutor::IParallelExecutor
{
public:
    explicit ObservingExecutor(const CoW::Hydrology::HydrologyStage& s) : stage(s) {}
    void ParallelFor(uint32_t count, uint32_t minRange, const Dia::ParallelExecutor::RangeFn& fn) override
    {
        before.push_back(stage.CommittedSim());
        inFlightBefore.push_back(stage.CommittedSim() != nullptr && stage.CommittedSim()->IsStepInFlight());
        if (before.size() == 1 && hook) { hook(); }
        after.push_back(stage.CommittedSim());
        inner.ParallelFor(count, minRange, fn);
    }
    uint32_t GetLastRangeCount() const override { return inner.GetLastRangeCount(); }

    const CoW::Hydrology::HydrologyStage& stage;
    std::function<void()> hook;
    std::vector<const Draoi::HexWorld::Hydrology::HydrologySimulation*> before, after;
    std::vector<bool> inFlightBefore;
    Dia::ParallelExecutor::SerialExecutor inner;
};

// A chain member: logs its phases, optionally forwards to a real stage and runs a per-phase body.
class ChainStage : public Dia::DeferredStep::IStepStage
{
public:
    ChainStage(const char* n, std::vector<std::string>& l, Dia::DeferredStep::IStepStage* in = nullptr)
        : name(n), log(l), inner(in)
    {
    }
    bool IsReady() const override { return inner == nullptr || inner->IsReady(); }
    void Capture(Dia::DeferredStep::StepKey key) override
    {
        log.push_back(std::string("capture:") + name);
        if (inner != nullptr) { inner->Capture(key); }
        if (onCapture) { onCapture(); }
    }
    void Run(Dia::ParallelExecutor::IParallelExecutor& ex) override
    {
        log.push_back(std::string("run:") + name);
        if (inner != nullptr) { inner->Run(ex); }
        if (onRun) { onRun(); }
    }
    void Commit() override
    {
        log.push_back(std::string("commit:") + name);
        if (onCommit) { onCommit(); }   // before the inner commit: the body observes the state the inner commit is about to change
        if (inner != nullptr) { inner->Commit(); }
        if (onAfterCommit) { onAfterCommit(); }
    }
    void SerializePending(Dia::SaveGame::SaveContext&) const override {}
    void DeserializePending(Dia::SaveGame::LoadContext&) override {}
    bool ValidatePending(Dia::SaveGame::LoadContext&) const override { return true; }

    std::function<void()> onCapture, onRun, onCommit, onAfterCommit;

private:
    const char* name;
    std::vector<std::string>& log;
    Dia::DeferredStep::IStepStage* inner;
};

// One step on a fresh sim built from the test terrain and `p`; `inputOf` fills the WaterInput (week 0..51 chosen by the caller).
struct RefSim
{
    HydrologySimulation sim;
    void Init(const HydrologyParameters& p)
    {
        Dia::Core::Containers::String256 err;
        ASSERT_TRUE(sim.Initialise(MakeLandTerrain(), p, T::ShippedBiomeRegistry(), err)) << err.AsCStr();
    }
    void Step(const HydrologyParameters& p, float water, float temp, uint32_t week, const float* influence = nullptr,
              float etMul = 1.0f, float draw = 0.0f, bool sinks = false)
    {
        FixedWaterInput driver(kN);
        ASSERT_TRUE(driver.SetConstant(water, temp));
        WaterInput in = driver.ForWeek(week);
        in.groundWaterInfluence = influence;
        const std::vector<float> et(kN, etMul), dr(kN, draw);
        if (sinks)
        {
            in.sinks.etMultiplier = et.data();
            in.sinks.draw = dr.data();
        }
        Dia::ParallelExecutor::SerialExecutor ex;
        sim.Step(p, in, ex);
    }
};

std::vector<float> Soil(const HydrologySimulation& sim)
{
    std::vector<float> v;
    for (uint32_t i = 0; i < sim.Fields().soilMoisture.Size(); ++i) { v.push_back(sim.Fields().soilMoisture[i]); }
    return v;
}

uint32_t WeekOfYear(uint64_t day) { return static_cast<uint32_t>(CoW::WeekOf(day) % (CoW::kWeeksPerSeason * CoW::kSeasonsPerYear)); }

class HydrologyStageDfsTest : public HydrologyStageTest
{
protected:
    void SetUp() override
    {
        HydrologyStageTest::SetUp();
        stage.SetWeatherView(&dview);
    }
    // Parameters that change a step's result a lot.
    HydrologyParameters BadParams() const
    {
        HydrologyParameters bad = params;
        bad.evapEtRate = bad.evapEtRate * 10.0f + 0.5f;
        bad.soilPercolationRate = 0.0f;
        bad.soilFieldCapacity *= 0.1f;
        bad.freezeThreshold = 2.0f;
        return bad;
    }

    Guard guard;
    DfsView dview{ guard };
    ConstProvider provider{ guard };
};
}

// AC 23: a spin-up that finishes while a step is in flight changes nothing for Run; promotion happens in the next Capture.
// (Passes at once: the behaviour is inherited from WorldStepStageBase.)
TEST_F(HydrologyStageDfsTest, PendingSimFinishingMidStepDoesNotChangeTheSimRunUsesAndPromotesInTheNextCapture)
{
    SpinUp(1);
    Step(0);   // promotes the first sim (A) into the active slot
    const HydrologySimulation* simA = stage.CommittedSim();
    ASSERT_NE(nullptr, simA);
    ASSERT_EQ(CoW::WeekOf(0), simA->CommittedWeek());

    ObservingExecutor observing(stage);
    observing.hook = [this]() {
        stage.ForgetIngestedRevisionForTest();   // ingest is idempotent per revision (AC 9): re-open it for this scenario
        stage.OnWorldComplete(1);   // the same revision's spin-up is run again and finishes (synchronous) in the middle of the step
        stage.Update();             // polls the slot: B becomes pending
    };
    const uint64_t day = 7 * CoW::kDaysPerWeek;
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
    stage.Run(observing);
    ASSERT_FALSE(observing.before.empty()) << "the step must call ParallelFor so it can be observed";
    ASSERT_EQ(observing.before.size(), observing.after.size());
    ASSERT_TRUE(stage.HasPending()) << "the hook must have left a finished sim waiting";

    for (size_t i = 0; i < observing.before.size(); ++i)
    {
        EXPECT_EQ(simA, observing.before[i]) << "before ParallelFor #" << i;
        EXPECT_EQ(simA, observing.after[i]) << "after ParallelFor #" << i;
        EXPECT_TRUE(observing.inFlightBefore[i]) << "Run works on the captured sim #" << i;
    }
    stage.Commit();
    EXPECT_EQ(simA, stage.CommittedSim()) << "Commit applies to the sim that was captured, not the pending one";
    EXPECT_EQ(CoW::WeekOf(day), simA->CommittedWeek());
    ASSERT_EQ(2u, published.size());
    EXPECT_EQ(CoW::WeekOf(day), published[1].week);
    EXPECT_TRUE(stage.HasPending()) << "no promotion outside Capture";

    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(14));
    EXPECT_FALSE(stage.HasPending()) << "promotion happened inside Capture";
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_NE(simA, stage.CommittedSim());
    EXPECT_EQ(0u, stage.CommittedSim()->CommittedWeek()) << "the promoted sim is the fresh one";
    stage.Run(exec);
    stage.Commit();
    EXPECT_EQ(CoW::WeekOf(14), stage.CommittedSim()->CommittedWeek());
}

// AC 24, weather-view mode: parameters, queue, sink provider, view committed state and influence source are overwritten
// after Capture; Run's result is the unpoisoned reference.
TEST_F(HydrologyStageDfsTest, OverwritingTheSourcesAfterCaptureDoesNotChangeRunWithAWeatherView)
{
    dview.hasInfluence = true;
    ASSERT_TRUE(stage.RegisterSinkProvider(Dia::Core::StringCRC("test.sink"), &provider));
    SpinUp(1);

    const uint64_t day = 3 * CoW::kDaysPerWeek;
    const uint32_t week = WeekOfYear(day);
    RefSim expected, poisonedInputs;
    expected.Init(params);
    expected.Step(params, 0.3f, 0.6f, week, dview.influence.data(), provider.etMul, provider.draw, true);
    poisonedInputs.Init(params);
    const std::vector<float> badInfluence(kN, 99.0f);
    poisonedInputs.Step(BadParams(), 0.3f, 0.6f, week, badInfluence.data(), 0.0f, 99.0f, true);
    ASSERT_FALSE(SameFields(expected.sim.Fields(), poisonedInputs.sim.Fields())) << "the poison must be able to change a result";
    {
        RefSim paramsOnly, influenceOnly, sinkOnly;
        paramsOnly.Init(params);
        paramsOnly.Step(BadParams(), 0.3f, 0.6f, week, dview.influence.data(), provider.etMul, provider.draw, true);
        influenceOnly.Init(params);
        influenceOnly.Step(params, 0.3f, 0.6f, week, badInfluence.data(), provider.etMul, provider.draw, true);
        sinkOnly.Init(params);
        sinkOnly.Step(params, 0.3f, 0.6f, week, dview.influence.data(), 0.0f, 99.0f, true);
        EXPECT_FALSE(SameFields(expected.sim.Fields(), paramsOnly.sim.Fields())) << "parameter poison has no power";
        EXPECT_FALSE(SameFields(expected.sim.Fields(), influenceOnly.sim.Fields())) << "influence poison has no power";
        EXPECT_FALSE(SameFields(expected.sim.Fields(), sinkOnly.sim.Fields())) << "sink poison has no power";
    }

    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
    const uint32_t queueBefore = stage.QueueCount();
    // ---- the poison ----
    stage.SetParametersForTest(BadParams());                    // a binding / parameter change after Capture
    ASSERT_TRUE(stage.QueueBiomeChange(5, 3));                  // lands in the next Capture, never in this Run
    provider.etMul = 0.0f;                                      // sink provider's internal state
    provider.draw = 99.0f;
    dview.committed.assign(kN, std::numeric_limits<float>::quiet_NaN());   // weather's committed state
    dview.influence.assign(kN, 99.0f);                                      // and the influence source
    // ---- /poison ----
    stage.Run(exec);
    stage.Commit();

    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(expected.sim.Fields(), stage.CommittedSim()->Fields()));
    EXPECT_EQ(queueBefore + 1, stage.QueueCount()) << "the queued edit waits for the next Capture";
    EXPECT_NE(static_cast<Draoi::HexWorld::BiomeIndex>(3), stage.CommittedSim()->Terrain().biome[5]);
    EXPECT_EQ(1, provider.calls.load()) << "the provider ran once, at Capture";
}

// AC 24, fixed-driver mode (no view): the driver's script and the parameters are overwritten after Capture.
TEST_F(HydrologyStageDfsTest, OverwritingTheSourcesAfterCaptureDoesNotChangeRunWithAFixedDriver)
{
    FixedWaterInput driver(kN);
    ASSERT_TRUE(driver.SetConstant(0.25f, 0.55f));
    stage.SetWeatherView(nullptr);
    stage.SetFixedInput(&driver);
    ASSERT_TRUE(stage.RegisterSinkProvider(Dia::Core::StringCRC("test.sink"), &provider));
    SpinUp(1);

    const uint64_t day = 5 * CoW::kDaysPerWeek;
    RefSim expected, wrongDriver;
    expected.Init(params);
    expected.Step(params, 0.25f, 0.55f, WeekOfYear(day), nullptr, provider.etMul, provider.draw, true);
    wrongDriver.Init(params);
    wrongDriver.Step(params, 0.9f, 0.1f, WeekOfYear(day), nullptr, provider.etMul, provider.draw, true);
    ASSERT_FALSE(SameFields(expected.sim.Fields(), wrongDriver.sim.Fields())) << "the driver poison must be able to change a result";

    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
    ASSERT_TRUE(driver.SetConstant(0.9f, 0.1f));   // the script is replaced (the per-cell arrays only refresh on ForWeek, which Capture already did)
    stage.SetParametersForTest(BadParams());
    ASSERT_TRUE(stage.QueueBiomeChange(5, 3));
    provider.etMul = std::numeric_limits<float>::quiet_NaN();
    provider.draw = -5.0f;
    stage.Run(exec);
    stage.Commit();

    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(expected.sim.Fields(), stage.CommittedSim()->Fields()));
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kOK, stage.GetHealth().status);
}

// AC 24: a parameter change between Capture and Run is picked up by the NEXT step, not this one.
TEST_F(HydrologyStageDfsTest, ParameterChangeAfterCaptureAppliesToTheNextStepOnly)
{
    SpinUp(1);
    RefSim step1, step2;
    step1.Init(params);
    step1.Step(params, 0.3f, 0.6f, WeekOfYear(0));
    step2.Init(params);
    step2.Step(params, 0.3f, 0.6f, WeekOfYear(0));
    step2.Step(BadParams(), 0.3f, 0.6f, WeekOfYear(7));
    ASSERT_FALSE(SameFields(step1.sim.Fields(), step2.sim.Fields()));

    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(0));
    stage.SetParametersForTest(BadParams());
    stage.Run(exec);
    stage.Commit();
    EXPECT_TRUE(SameFields(step1.sim.Fields(), stage.CommittedSim()->Fields()));

    Step(7);
    EXPECT_TRUE(SameFields(step2.sim.Fields(), stage.CommittedSim()->Fields()));
}

// AC 25: Run (on a worker thread, with the in-Run flag raised) calls no sink provider and no weather view method.
TEST_F(HydrologyStageDfsTest, RunNeverCallsAProviderOrTheViewAndTheCapturePhaseDoesOnSimPU)
{
    dview.hasInfluence = true;
    ASSERT_TRUE(stage.RegisterSinkProvider(Dia::Core::StringCRC("test.sink"), &provider));
    SpinUp(1);

    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(0));
    EXPECT_EQ(1, provider.calls.load());
    EXPECT_EQ(1, dview.getCalls.load());
    EXPECT_EQ(1, dview.influenceCalls.load());

    guard.inRun = true;
    std::thread worker([this]() { stage.Run(exec); });
    worker.join();
    guard.inRun = false;
    EXPECT_EQ(1, provider.calls.load()) << "Run called a sink provider";
    EXPECT_EQ(1, dview.getCalls.load()) << "Run called GetWorkingOutput";
    EXPECT_EQ(1, dview.influenceCalls.load()) << "Run called FillGroundWaterInfluence";

    stage.Commit();
    EXPECT_EQ(1, provider.calls.load()) << "Commit called a sink provider";
    EXPECT_EQ(2, dview.Calls());
    EXPECT_EQ(0, guard.violations.load());
    ASSERT_EQ(1u, published.size());
}

// The guard itself: a call from another thread or with the in-Run flag raised is counted, so AC 25 would notice.
TEST_F(HydrologyStageDfsTest, TheGuardDetectsAnOffThreadCallAndAnInRunCall)
{
    guard.failOnViolation = false;
    CoW::Hydrology::WeatherWorkingPointers ptrs;
    std::thread other([&]() { dview.GetWorkingOutput(ptrs); });
    other.join();
    EXPECT_EQ(1, guard.violations.load());
    guard.inRun = true;
    dview.GetWorkingOutput(ptrs);
    guard.inRun = false;
    EXPECT_EQ(2, guard.violations.load());
    dview.GetWorkingOutput(ptrs);
    EXPECT_EQ(2, guard.violations.load()) << "a SimPU call outside Run is fine";
    guard.failOnViolation = true;
}

// AC 26: fake chain ["weather", "hydro", "ecology"]; Capture(all) -> Run(all) -> Commit(all).
TEST_F(HydrologyStageDfsTest, ChainRunSeesWeathersWorkingCopyAndWeathersNextCaptureSeesHydrologysCommit)
{
    SpinUp(1);
    std::vector<std::string> log;
    ChainStage weather("weather", log), hydro("hydro", log, &stage), ecology("ecology", log);
    const float written[2] = { 0.5f, 0.2f };
    uint32_t step = 0;
    std::vector<std::vector<float>> weatherSaw;       // hydrology's committed soil as weather's Capture sees it
    std::vector<uint64_t> ecologySawWeek;             // hydrology's committed week as ecology's Commit sees it
    weather.onCapture = [&]() {
        ASSERT_NE(nullptr, stage.CommittedSim());
        weatherSaw.push_back(Soil(*stage.CommittedSim()));
        dview.water.assign(kN, 0.0f);   // the working copy is stale until weather's Run writes it
    };
    weather.onRun = [&]() { dview.water.assign(kN, written[step]); };
    ecology.onCommit = [&]() { ecologySawWeek.push_back(stage.CommittedSim()->CommittedWeek()); };

    RefSim ref;
    ref.Init(params);
    const std::vector<float> initialSoil = Soil(ref.sim);
    std::vector<float> afterStep0;
    Dia::DeferredStep::IStepStage* chain[3] = { &weather, &hydro, &ecology };
    for (step = 0; step < 2; ++step)
    {
        const uint64_t day = step * CoW::kDaysPerWeek;
        log.clear();
        for (auto* s : chain) { s->Capture(static_cast<Dia::DeferredStep::StepKey>(day)); }
        for (auto* s : chain) { s->Run(exec); }
        for (auto* s : chain) { s->Commit(); }
        const std::vector<std::string> expectedOrder = {
            "capture:weather", "capture:hydro", "capture:ecology", "run:weather", "run:hydro", "run:ecology",
            "commit:weather", "commit:hydro", "commit:ecology" };
        EXPECT_EQ(expectedOrder, log);
        ref.Step(params, written[step], 0.6f, WeekOfYear(day));
        EXPECT_TRUE(SameFields(ref.sim.Fields(), stage.CommittedSim()->Fields()))
            << "hydrology ran on the value weather wrote in the same Run (step " << step << ")";
        if (step == 0) { afterStep0 = Soil(ref.sim); }
    }
    ASSERT_EQ(2u, weatherSaw.size());
    EXPECT_EQ(initialSoil, weatherSaw[0]);
    EXPECT_EQ(afterStep0, weatherSaw[1]) << "weather's second Capture sees hydrology's committed state from step 1";
    EXPECT_NE(weatherSaw[0], weatherSaw[1]);
    ASSERT_EQ(2u, ecologySawWeek.size());
    EXPECT_EQ(CoW::WeekOf(0), ecologySawWeek[0]);
    EXPECT_EQ(CoW::WeekOf(CoW::kDaysPerWeek), ecologySawWeek[1]);
    EXPECT_EQ(0, guard.violations.load());
}

// AC 27: weather's Commit (which runs first) swaps and poisons its buffers; hydrology's Commit never reads the view.
TEST_F(HydrologyStageDfsTest, ViewBuffersPoisonedAtWeathersCommitDoNotChangeHydrologysCommittedResult)
{
    SpinUp(1);
    std::vector<std::string> log;
    ChainStage weather("weather", log), hydro("hydro", log, &stage);
    int callsAfterWeatherCommit = -1;
    weather.onAfterCommit = [&]() {
        dview.PoisonEverything();
        callsAfterWeatherCommit = dview.Calls();
    };
    weather.onRun = [&]() { dview.water.assign(kN, 0.4f); };

    RefSim expected;
    expected.Init(params);
    expected.Step(params, 0.4f, 0.6f, WeekOfYear(0));

    Dia::DeferredStep::IStepStage* chain[2] = { &weather, &hydro };
    for (auto* s : chain) { s->Capture(static_cast<Dia::DeferredStep::StepKey>(0)); }
    ASSERT_EQ(2, dview.Calls()) << "hydrology reads the view once, at Capture";
    for (auto* s : chain) { s->Run(exec); }
    for (auto* s : chain) { s->Commit(); }

    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(expected.sim.Fields(), stage.CommittedSim()->Fields()));
    EXPECT_EQ(callsAfterWeatherCommit, dview.Calls()) << "hydrology's Commit called the view";
    ASSERT_EQ(1u, published.size());
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kOK, stage.GetHealth().status);
    EXPECT_EQ(0, guard.violations.load());
}
