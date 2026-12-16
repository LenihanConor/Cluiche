// Coupled spin-up, Weather side (HexWorldHydrology coupled spin-up spec, tasks 1: the IHydrologySpinUpHost seam). A recording
// fake host stands in for the Hydrology stage. Terrain comes from a fake world source; the launch mode makes job timing
// deterministic.
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include <DiaThreading/JobSystem.h>
#include <DiaDeferredStep/CapConfig.h>
#include <DiaDeferredStep/JobStepLauncher.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/WeatherRunner.h>
#include <World/Weather/HydrologySpinUpHost.h>
#include <World/Weather/WeatherCause.h>
#include <World/Weather/WeatherStage.h>

#include "WeatherTestWorld.h"

namespace
{
using CoW::Weather::CoupledDecision;
using CoW::Weather::HydrologySpinUpStart;
using CoW::Weather::IHydrologySpinUpHost;
using CoW::Weather::IWeatherWorldSource;
using CoW::Weather::WeatherStage;
using Draoi::HexWorld::Weather::HydrologyInputs;
using Draoi::HexWorld::Weather::InfluenceSnapshot;
using Draoi::HexWorld::Weather::Season;
using Draoi::HexWorld::Weather::WeatherRunner;
using Draoi::HexWorld::Weather::WeatherSimulation;
using Draoi::HexWorld::Weather::WeatherTerrain;
namespace WT = Draoi::HexWorld::Weather::Testing;

class FakeWorldSource : public IWeatherWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, WeatherTerrain& terrain) override
    {
        if (!hasWorld) { return false; }
        WT::HexTerrainOptions o;
        o.waterColumns = waterColumns;
        o.latitudeRamp = true;
        WeatherTestWorld::CopyTerrain(WT::MakeHexTerrain(width, height, o), terrain);
        view.present = true;
        view.width = width;
        view.height = height;
        return true;
    }
    uint32_t width = 8, height = 6, waterColumns = 2;
    bool hasWorld = true;
};

struct FakeHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override {}
    void Release() override {}
};

// Records every call. Each BeginSpinUp hands out a distinct non-null ticket (an address inside mTickets) unless
// returnNull. Step callbacks run on whichever thread the job runs on.
class FakeHost : public IHydrologySpinUpHost
{
public:
    struct Begin { uint32_t revision; uint32_t cellCount; std::vector<float> coldness; std::vector<uint8_t> mask; void* ticket; };
    struct StepCall { void* ticket; uint32_t week; uint64_t committedWeek; };

    void* BeginSpinUp(uint32_t revision, const HydrologySpinUpStart& start) override
    {
        std::lock_guard<std::mutex> g(lock);
        Begin b;
        b.revision = revision;
        b.cellCount = start.cellCount;
        for (uint32_t i = 0; i < start.cellCount; ++i)
        {
            b.coldness.push_back(start.coldness != nullptr ? start.coldness[i] : -1.0f);
            b.mask.push_back(start.snowSurvivesSummer != nullptr ? start.snowSurvivesSummer[i] : uint8_t(255));
        }
        b.ticket = returnNull ? nullptr : &tickets[nextTicket++ % kMaxTickets];
        begins.push_back(b);
        return b.ticket;
    }
    bool Step(void* ticket, const WeatherSimulation& weather, uint32_t weekIndex, Dia::ParallelExecutor::IParallelExecutor& executor) override
    {
        std::function<void(uint32_t, const WeatherSimulation&)> cb;
        bool keep = true;
        {
            std::lock_guard<std::mutex> g(lock);
            steps.push_back({ ticket, weekIndex, weather.GetCommittedWeek() });
            lastExecutor = &executor;
            keep = !(stepFalseAt >= 0 && weekIndex == static_cast<uint32_t>(stepFalseAt));
            cb = onStep;
        }
        if (cb) { cb(weekIndex, weather); }
        return keep;
    }
    void CompleteSpinUp(void* ticket, uint32_t revision) override
    {
        std::lock_guard<std::mutex> g(lock);
        completes.push_back({ ticket, revision });
    }
    void Destroy(void* ticket) override
    {
        std::lock_guard<std::mutex> g(lock);
        destroys.push_back(ticket);
    }
    size_t Steps() { std::lock_guard<std::mutex> g(lock); return steps.size(); }
    size_t Completes() { std::lock_guard<std::mutex> g(lock); return completes.size(); }
    size_t Destroys() { std::lock_guard<std::mutex> g(lock); return destroys.size(); }

    static const uint32_t kMaxTickets = 16;
    char tickets[kMaxTickets];
    uint32_t nextTicket = 0;
    bool returnNull = false;
    int stepFalseAt = -1;
    std::function<void(uint32_t, const WeatherSimulation&)> onStep;
    Dia::ParallelExecutor::IParallelExecutor* lastExecutor = nullptr;

    std::mutex lock;
    std::vector<Begin> begins;
    std::vector<StepCall> steps;
    std::vector<std::pair<void*, uint32_t>> completes;
    std::vector<void*> destroys;
};

void ReferenceSpinUp(const WeatherTerrain& terrain, uint32_t weeks, WeatherSimulation& out)
{
    Dia::ParallelExecutor::SerialExecutor exec;
    const HydrologyInputs hydro;
    const InfluenceSnapshot influences;
    const auto params = WT::MakeTestParams();
    ASSERT_TRUE(out.Initialise(terrain, params, WT::TestRegistry(), nullptr));
    for (uint32_t i = 0; i < weeks; ++i)
    {
        out.Step(params, static_cast<Season>((i / 13u) % 4u), i % 52u, WT::TestRegistry(), nullptr, hydro, influences, exec);
    }
}

class WeatherCoupledSpinUpHost : public ::testing::Test
{
protected:
    void SetUp() override
    {
        stage.SetWorldSource(&source);
        stage.SetRegistry(&WT::TestRegistry());
        stage.SetParameters(WT::MakeTestParams());
        stage.SetSpinupWeeks(6);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(WeatherStage::LaunchMode::kManual);
        stage.SetHydrologySpinUpHost(&host);
        stage.Start();
    }
    void TearDown() override { stage.Stop(); }

    void ExpectResultEqualsReference(uint32_t weeks)
    {
        WeatherTerrain terrain;
        CoW::WorldStep::WorldView view;
        ASSERT_TRUE(source.GetWorld(view, terrain));
        WeatherSimulation reference;
        ReferenceSpinUp(terrain, weeks, reference);
        const CoW::Weather::WeatherSnapshot snap = stage.GetSnapshot();
        ASSERT_NE(nullptr, snap.fields);
        EXPECT_TRUE(WT::SameFields(reference.Fields(), *snap.fields));
        EXPECT_EQ(reference.GetCommittedWeek(), snap.week);
    }

    FakeWorldSource source;
    FakeHold hold;
    FakeHost host;
    WeatherStage stage;
};

bool WaitReady(WeatherStage& stage, uint32_t revision)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < deadline)
    {
        stage.Update();
        if (stage.IsReadyForRevision(revision)) { return true; }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

class FakeLauncherSource : public CoW::Weather::ILauncherSource
{
public:
    Dia::DeferredStep::IStepLauncher* Get() override { return launcher; }
    Dia::DeferredStep::IStepLauncher* launcher = nullptr;
};
}

// AC 1: one Begin with the runner's start arrays; one Step per week in order seeing that week's committed sim; Complete
// exactly once, at the Update poll that accepts the result.
TEST_F(WeatherCoupledSpinUpHost, BeginOnceStepPerWeekAndCompleteAtTheAcceptingPoll)
{
    // The start arrays a runner reports for the same terrain and parameters (no climate cycles).
    WeatherTerrain terrain;
    CoW::WorldStep::WorldView view;
    ASSERT_TRUE(source.GetWorld(view, terrain));
    WeatherSimulation runnerSim;
    WeatherRunner runner(WT::TestRegistry(), runnerSim);
    Dia::ParallelExecutor::SerialExecutor serial;
    ASSERT_TRUE(runner.Start(terrain, WT::MakeTestParams(), nullptr, 0, serial));

    // Each Step sees that week's committed sim: compare with a reference stepped one week at a time.
    WeatherSimulation reference;
    const auto params = WT::MakeTestParams();
    ASSERT_TRUE(reference.Initialise(terrain, params, WT::TestRegistry(), nullptr));
    uint32_t sameWeeks = 0;
    host.onStep = [&](uint32_t week, const WeatherSimulation& weather) {
        const HydrologyInputs hydro;
        const InfluenceSnapshot influences;
        reference.Step(params, static_cast<Season>((week / 13u) % 4u), week % 52u, WT::TestRegistry(), nullptr, hydro, influences, serial);
        if (WT::SameFields(reference.Fields(), weather.Fields()) && reference.GetCommittedWeek() == weather.GetCommittedWeek()) { ++sameWeeks; }
    };

    stage.OnWorldComplete(7);
    stage.Update();   // with a host the launch waits for the next poll
    ASSERT_TRUE(stage.RunNextJob());
    ASSERT_EQ(1u, host.begins.size());
    EXPECT_EQ(7u, host.begins[0].revision);
    ASSERT_EQ(runner.GetStartCellCount(), host.begins[0].cellCount);
    ASSERT_EQ(48u, host.begins[0].cellCount);
    for (uint32_t i = 0; i < 48; ++i)
    {
        EXPECT_EQ(runner.StartColdness(i), host.begins[0].coldness[i]) << i;
        EXPECT_EQ(runner.StartSnowSurvivesSummer(i), host.begins[0].mask[i]) << i;
    }
    ASSERT_EQ(6u, host.steps.size());
    for (uint32_t w = 0; w < 6; ++w)
    {
        EXPECT_EQ(w, host.steps[w].week);
        EXPECT_EQ(host.begins[0].ticket, host.steps[w].ticket);
        EXPECT_EQ(static_cast<uint64_t>(w + 1), host.steps[w].committedWeek);
    }
    EXPECT_EQ(6u, sameWeeks);
    EXPECT_EQ(0u, host.Completes());   // the job is done, but Update has not accepted the result yet
    EXPECT_EQ(0u, host.Destroys());

    stage.Update();
    ASSERT_EQ(1u, host.Completes());
    EXPECT_EQ(host.begins[0].ticket, host.completes[0].first);
    EXPECT_EQ(7u, host.completes[0].second);
    EXPECT_EQ(0u, host.Destroys());
    EXPECT_TRUE(stage.IsReadyForRevision(7));
    stage.Update();
    EXPECT_EQ(1u, host.Completes());   // never twice
    ExpectResultEqualsReference(6);
}

// AC 2: a null ticket means Weather spins up alone.
TEST_F(WeatherCoupledSpinUpHost, NullTicketMeansNoFurtherCallsAndTheSameResult)
{
    host.returnNull = true;
    stage.OnWorldComplete(1);
    stage.Update();   // with a host the launch waits for the next poll
    ASSERT_TRUE(stage.RunNextJob());
    stage.Update();
    EXPECT_EQ(1u, host.begins.size());
    EXPECT_EQ(0u, host.Steps());
    EXPECT_EQ(0u, host.Completes());
    EXPECT_EQ(0u, host.Destroys());
    EXPECT_TRUE(stage.IsReadyForRevision(1));
    ExpectResultEqualsReference(6);
}

// AC 3: a world announced mid spin-up supersedes the job: its ticket is destroyed, the new one completes.
TEST_F(WeatherCoupledSpinUpHost, SupersededMidSpinUpDestroysItsTicketOnceAndNewestCompletes)
{
    bool announced = false;
    stage.SetSpinupWeeks(40);
    stage.SetSpinUpWeekObserver([&](uint32_t) {
        if (!announced)
        {
            announced = true;
            stage.OnWorldComplete(2);
        }
    });
    stage.OnWorldComplete(1);
    stage.Update();   // with a host the launch waits for the next poll
    ASSERT_TRUE(stage.RunNextJob());
    ASSERT_EQ(1u, host.begins.size());
    EXPECT_EQ(1u, host.Steps());                  // week 0 was stepped, then the job noticed
    EXPECT_EQ(1u, host.Destroys());
    EXPECT_EQ(host.begins[0].ticket, host.destroys[0]);
    EXPECT_EQ(0u, host.Completes());

    stage.Update();                               // revision 2's launch was deferred by its announce inside the job
    ASSERT_TRUE(stage.RunNextJob());
    stage.Update();
    ASSERT_EQ(2u, host.begins.size());
    EXPECT_EQ(2u, host.begins[1].revision);
    ASSERT_EQ(1u, host.Completes());
    EXPECT_EQ(host.begins[1].ticket, host.completes[0].first);
    EXPECT_EQ(2u, host.completes[0].second);
    EXPECT_EQ(1u, host.Destroys());
}

TEST_F(WeatherCoupledSpinUpHost, FinishedResultMadeStaleBeforeThePollIsDestroyedNotCompleted)
{
    stage.OnWorldComplete(1);
    stage.Update();   // with a host the launch waits for the next poll
    ASSERT_TRUE(stage.RunNextJob());   // revision 1 finished, its result untaken
    ASSERT_EQ(1u, host.begins.size());
    EXPECT_EQ(0u, host.Destroys());
    stage.OnWorldComplete(2);          // announces a newer world: the old result is stale
    stage.Update();   // with a host the launch waits for the next poll
    ASSERT_EQ(1u, host.Destroys());
    EXPECT_EQ(host.begins[0].ticket, host.destroys[0]);
    ASSERT_TRUE(stage.RunNextJob());
    stage.Update();
    ASSERT_EQ(1u, host.Completes());
    EXPECT_EQ(2u, host.completes[0].second);
    EXPECT_EQ(1u, host.Destroys());
}

TEST_F(WeatherCoupledSpinUpHost, CancelMidRunDestroysOnceAndNeverCompletes)
{
    stage.SetSpinupWeeks(40);
    bool failed = false;
    stage.SetSpinUpWeekObserver([&](uint32_t week) {
        if (week == 1 && !failed)
        {
            failed = true;
            stage.OnWorldFailed();   // cancels the running job
        }
    });
    stage.OnWorldComplete(1);
    stage.Update();   // with a host the launch waits for the next poll
    ASSERT_TRUE(stage.RunNextJob());
    stage.Update();
    ASSERT_EQ(1u, host.begins.size());
    EXPECT_LT(host.Steps(), 40u);
    ASSERT_EQ(1u, host.Destroys());
    EXPECT_EQ(host.begins[0].ticket, host.destroys[0]);
    EXPECT_EQ(0u, host.Completes());
    EXPECT_FALSE(stage.IsReady());
}

TEST_F(WeatherCoupledSpinUpHost, StepReturningFalseAbandonsTheCouplingButWeatherStillCompletes)
{
    host.stepFalseAt = 2;
    stage.OnWorldComplete(1);
    stage.Update();   // with a host the launch waits for the next poll
    ASSERT_TRUE(stage.RunNextJob());
    EXPECT_EQ(3u, host.Steps());       // weeks 0, 1, 2; the third returned false, no further calls
    EXPECT_EQ(1u, host.Destroys());
    EXPECT_EQ(0u, host.Completes());
    EXPECT_EQ(CoupledDecision::kCancelled, stage.CoupledSpinUpDecision(1));
    stage.Update();
    EXPECT_TRUE(stage.IsReadyForRevision(1));
    EXPECT_EQ(3u, host.Steps());
    EXPECT_EQ(1u, host.Destroys());    // not destroyed twice, never completed
    EXPECT_EQ(0u, host.Completes());
    ExpectResultEqualsReference(6);    // bit-identical to a run without a host
}

TEST_F(WeatherCoupledSpinUpHost, AFailedSpinUpBeforeAnyWeekNeverBeginsTheHost)
{
    source.waterColumns = 0;   // the runner refuses the terrain before its first progress call
    stage.OnWorldComplete(1);
    stage.Update();   // with a host the launch waits for the next poll
    ASSERT_TRUE(stage.RunNextJob());
    stage.Update();
    EXPECT_FALSE(stage.IsReady());
    EXPECT_EQ(0u, host.begins.size());
    EXPECT_EQ(0u, host.Steps());
    EXPECT_EQ(0u, host.Completes());
    EXPECT_EQ(0u, host.Destroys());
}

// AC 9 (zero weeks): Begin, no Step, the ticket resolves exactly once at the accepting poll.
TEST_F(WeatherCoupledSpinUpHost, ZeroSpinUpWeeksBeginsWithoutAnyStepAndCompletesOnce)
{
    stage.SetSpinupWeeks(0);
    stage.OnWorldComplete(1);
    stage.Update();   // with a host the launch waits for the next poll
    ASSERT_TRUE(stage.RunNextJob());
    EXPECT_EQ(1u, host.begins.size());
    EXPECT_EQ(0u, host.Steps());
    EXPECT_EQ(0u, host.Completes());
    stage.Update();
    EXPECT_EQ(0u, host.Steps());
    EXPECT_EQ(1u, host.Completes());
    EXPECT_EQ(0u, host.Destroys());
    EXPECT_EQ(0u, stage.GetSnapshot().week);
}

TEST_F(WeatherCoupledSpinUpHost, DecisionGoesPendingThenTakenOrNullOrCancelled)
{
    EXPECT_EQ(CoupledDecision::kPending, stage.CoupledSpinUpDecision(1));   // unknown revision
    stage.OnWorldComplete(1);
    stage.Update();   // with a host the launch waits for the next poll
    EXPECT_EQ(CoupledDecision::kPending, stage.CoupledSpinUpDecision(1));   // announced, job not run
    ASSERT_TRUE(stage.RunNextJob());
    EXPECT_EQ(CoupledDecision::kTaken, stage.CoupledSpinUpDecision(1));
    stage.Update();
    EXPECT_EQ(CoupledDecision::kTaken, stage.CoupledSpinUpDecision(1));

    host.returnNull = true;
    stage.OnWorldComplete(2);
    stage.Update();   // with a host the launch waits for the next poll
    ASSERT_TRUE(stage.RunNextJob());
    EXPECT_EQ(CoupledDecision::kNull, stage.CoupledSpinUpDecision(2));

    host.returnNull = false;
    host.stepFalseAt = 0;
    stage.OnWorldComplete(3);
    stage.Update();   // with a host the launch waits for the next poll
    ASSERT_TRUE(stage.RunNextJob());
    EXPECT_EQ(CoupledDecision::kCancelled, stage.CoupledSpinUpDecision(3));
}

TEST_F(WeatherCoupledSpinUpHost, NoHostAttachedDecisionIsNullAndNothingIsCalled)
{
    stage.SetHydrologySpinUpHost(nullptr);
    stage.OnWorldComplete(1);
    stage.Update();   // with a host the launch waits for the next poll
    EXPECT_EQ(CoupledDecision::kNull, stage.CoupledSpinUpDecision(1));
    ASSERT_TRUE(stage.RunNextJob());
    stage.Update();
    EXPECT_EQ(0u, host.begins.size());
    EXPECT_EQ(0u, host.Steps());
    EXPECT_TRUE(stage.IsReadyForRevision(1));
    ExpectResultEqualsReference(6);
}

TEST_F(WeatherCoupledSpinUpHost, SynchronousModeCompletesAtTheFirstPoll)
{
    stage.SetLaunchMode(WeatherStage::LaunchMode::kSynchronous);
    stage.OnWorldComplete(4);
    EXPECT_EQ(0u, host.Steps());       // the launch waits for the next poll
    stage.Update();                    // runs the job inline, then accepts its result in the same poll
    EXPECT_EQ(6u, host.Steps());
    ASSERT_EQ(1u, host.Completes());
    EXPECT_EQ(4u, host.completes[0].second);
}

TEST_F(WeatherCoupledSpinUpHost, CappedLauncherSpinUpStepsOnTheCappedExecutorAndCompletes)
{
    Dia::Threading::JobSystem js;
    js.Initialize(2);
    Dia::DeferredStep::JobStepLauncher launcher(js, Dia::DeferredStep::CapConfig());
    FakeLauncherSource src;
    src.launcher = &launcher;
    stage.SetLauncherSource(&src);
    stage.SetLaunchMode(WeatherStage::LaunchMode::kCappedLauncher);
    stage.OnWorldComplete(1);
    ASSERT_TRUE(WaitReady(stage, 1));
    EXPECT_EQ(6u, host.Steps());
    EXPECT_NE(nullptr, host.lastExecutor);
    EXPECT_EQ(1u, host.Completes());
    EXPECT_EQ(0u, host.Destroys());
    ExpectResultEqualsReference(6);
    stage.Stop();
    js.Shutdown();
}

// ---- coupled spin-up row 6: the launch waits for the next Update when a host is attached ------------------------------------

// Announce order is fixed here, not by a wait: Weather's job must not run until every subscriber of the announce (Hydrology)
// has published its input, so the launch is deferred to the next SimPU poll.
TEST_F(WeatherCoupledSpinUpHost, WithAHostTheLaunchWaitsForTheNextUpdate)
{
    stage.OnWorldComplete(1);
    EXPECT_TRUE(stage.HasDeferredLaunch());
    EXPECT_EQ(0u, stage.QueuedJobCount());
    EXPECT_EQ(0u, host.begins.size());
    EXPECT_EQ(CoupledDecision::kPending, stage.CoupledSpinUpDecision(1));
    stage.Update();
    EXPECT_FALSE(stage.HasDeferredLaunch());
    EXPECT_EQ(1u, stage.QueuedJobCount());
    ASSERT_TRUE(stage.RunNextJob());
    ASSERT_EQ(1u, host.begins.size());
    EXPECT_EQ(1u, host.begins[0].revision);
    stage.Update();
    EXPECT_TRUE(stage.IsReadyForRevision(1));
    EXPECT_EQ(1u, host.Completes());
}

TEST_F(WeatherCoupledSpinUpHost, WithNoHostTheJobLaunchesAtTheAnnounceAsBefore)
{
    stage.SetHydrologySpinUpHost(nullptr);
    stage.OnWorldComplete(1);
    EXPECT_FALSE(stage.HasDeferredLaunch());
    EXPECT_EQ(1u, stage.QueuedJobCount());
}

TEST_F(WeatherCoupledSpinUpHost, ASupersededDeferredLaunchNeverRuns)
{
    stage.OnWorldComplete(1);
    stage.OnWorldComplete(2);   // supersedes before any Update
    stage.Update();
    EXPECT_EQ(1u, stage.QueuedJobCount());
    ASSERT_TRUE(stage.RunNextJob());
    ASSERT_EQ(1u, host.begins.size());
    EXPECT_EQ(2u, host.begins[0].revision);
    EXPECT_FALSE(stage.RunNextJob());
    stage.Update();
    EXPECT_TRUE(stage.IsReadyForRevision(2));
    EXPECT_EQ(1u, host.Completes());
    EXPECT_EQ(0u, host.Destroys());
}

TEST_F(WeatherCoupledSpinUpHost, AFailedWorldClearsTheDeferredLaunchAndAnswersNull)
{
    stage.OnWorldComplete(1);
    ASSERT_TRUE(stage.HasDeferredLaunch());
    stage.OnWorldFailed();
    EXPECT_FALSE(stage.HasDeferredLaunch());
    EXPECT_EQ(CoupledDecision::kNull, stage.CoupledSpinUpDecision(1));   // a waiting Hydrology launches alone
    stage.Update();
    EXPECT_EQ(0u, stage.QueuedJobCount());
    EXPECT_EQ(0u, host.begins.size());
}

TEST_F(WeatherCoupledSpinUpHost, StopClearsTheDeferredLaunch)
{
    stage.OnWorldComplete(1);
    ASSERT_TRUE(stage.HasDeferredLaunch());
    stage.Stop();
    EXPECT_FALSE(stage.HasDeferredLaunch());
    EXPECT_EQ(0u, host.begins.size());
}

// ---- a healthy Weather whose world is rejected or ignored answers Null (Hydrology must not wait forever) --------------------

TEST_F(WeatherCoupledSpinUpHost, AParameterFaultAnswersNullInsteadOfStayingPending)
{
    stage.FailStage("test_fault", static_cast<uint32_t>(CoW::Weather::CauseCode::kParameterFault));
    stage.OnWorldComplete(1);
    EXPECT_EQ(CoupledDecision::kNull, stage.CoupledSpinUpDecision(1));
    EXPECT_FALSE(stage.HasDeferredLaunch());
    EXPECT_EQ(0u, stage.QueuedJobCount());
}

TEST_F(WeatherCoupledSpinUpHost, ANoWorldFromTheSourceAnswersNull)
{
    source.hasWorld = false;
    stage.OnWorldComplete(1);
    EXPECT_EQ(CoupledDecision::kNull, stage.CoupledSpinUpDecision(1));
    EXPECT_FALSE(stage.HasDeferredLaunch());
}

TEST_F(WeatherCoupledSpinUpHost, NoWorldSourceAnswersNull)
{
    stage.SetWorldSource(nullptr);
    stage.OnWorldComplete(1);
    EXPECT_EQ(CoupledDecision::kNull, stage.CoupledSpinUpDecision(1));
}

// ---- row 8 edges: a job that ends without ever reaching BeginCoupling must still resolve the decision -----------------------

// The runner refuses the terrain before its first progress call, so no ticket is ever asked for. Hydrology waits on Pending
// for the revision, so the decision has to leave Pending when the job ends.
TEST_F(WeatherCoupledSpinUpHost, ARunnerRefusedWorldResolvesTheDecisionSoAWaitingHydrologyLaunchesAlone)
{
    source.waterColumns = 0;
    stage.OnWorldComplete(1);
    stage.Update();
    ASSERT_EQ(CoupledDecision::kPending, stage.CoupledSpinUpDecision(1));   // the job has not run yet
    ASSERT_TRUE(stage.RunNextJob());
    EXPECT_EQ(CoupledDecision::kNull, stage.CoupledSpinUpDecision(1));
    EXPECT_EQ(0u, host.begins.size());
    EXPECT_EQ(0u, host.Destroys());
}

// Stopped between the launch and the job starting: the queued job finds its input gone and ends without a ticket.
TEST_F(WeatherCoupledSpinUpHost, AStopBetweenLaunchAndJobStartResolvesTheDecisionAndNeverTouchesTheHost)
{
    stage.OnWorldComplete(1);
    stage.Update();   // the job is queued
    ASSERT_EQ(1u, stage.QueuedJobCount());
    stage.Stop();
    stage.RunNextJob();   // the stale job, if the stage kept it, must end quietly
    EXPECT_EQ(CoupledDecision::kNull, stage.CoupledSpinUpDecision(1));
    EXPECT_EQ(0u, host.begins.size());
    EXPECT_EQ(0u, host.Steps());
    EXPECT_EQ(0u, host.Destroys());
    EXPECT_EQ(0u, host.Completes());
}

// A world announced again while the first job is still queued supersedes it: the stale job never calls the host (Hydrology drops
// its own deferred launch for the stale revision, so its decision is never read) and the new revision couples.
TEST_F(WeatherCoupledSpinUpHost, ASupersededQueuedJobNeverTouchesTheHostAndTheNewRevisionCouples)
{
    stage.OnWorldComplete(1);
    stage.Update();   // revision 1's job is queued
    stage.OnWorldComplete(2);
    ASSERT_TRUE(stage.RunNextJob());   // the stale job for revision 1
    EXPECT_EQ(0u, host.begins.size());
    EXPECT_EQ(0u, host.Steps());
    EXPECT_EQ(0u, host.Destroys());
    stage.Update();
    ASSERT_TRUE(stage.RunNextJob());
    stage.Update();
    ASSERT_EQ(1u, host.begins.size());
    EXPECT_EQ(2u, host.begins[0].revision);
    EXPECT_EQ(CoupledDecision::kTaken, stage.CoupledSpinUpDecision(2));
    EXPECT_EQ(1u, host.Completes());
    EXPECT_EQ(0u, host.Destroys());
}

// Stop with a deferred launch and a host attached: the record is cleared and the decision answers Null, never Pending.
TEST_F(WeatherCoupledSpinUpHost, StopDuringADeferredLaunchAnswersNullAndNeverCallsTheHost)
{
    stage.OnWorldComplete(1);
    ASSERT_TRUE(stage.HasDeferredLaunch());
    ASSERT_EQ(CoupledDecision::kPending, stage.CoupledSpinUpDecision(1));
    stage.Stop();
    EXPECT_FALSE(stage.HasDeferredLaunch());
    EXPECT_EQ(CoupledDecision::kNull, stage.CoupledSpinUpDecision(1));
    EXPECT_EQ(0u, host.begins.size());
    EXPECT_EQ(0u, host.Destroys());
    EXPECT_EQ(0u, host.Completes());
}

// Two worlds in a row, both completing: each revision has its own decision and ticket.
TEST_F(WeatherCoupledSpinUpHost, TwoWorldsInARowEachBeginAndCompleteTheirOwnTicket)
{
    stage.OnWorldComplete(1);
    stage.Update();
    ASSERT_TRUE(stage.RunNextJob());
    stage.Update();
    ASSERT_TRUE(stage.IsReadyForRevision(1));
    stage.OnWorldComplete(2);
    EXPECT_EQ(CoupledDecision::kPending, stage.CoupledSpinUpDecision(2));   // no kTaken leaks over from revision 1
    stage.Update();
    ASSERT_TRUE(stage.RunNextJob());
    stage.Update();
    ASSERT_TRUE(stage.IsReadyForRevision(2));
    ASSERT_EQ(2u, host.begins.size());
    EXPECT_EQ(1u, host.begins[0].revision);
    EXPECT_EQ(2u, host.begins[1].revision);
    ASSERT_EQ(2u, host.Completes());
    EXPECT_EQ(1u, host.completes[0].second);
    EXPECT_EQ(2u, host.completes[1].second);
    EXPECT_EQ(host.begins[1].ticket, host.completes[1].first);
    EXPECT_EQ(0u, host.Destroys());
    EXPECT_EQ(CoupledDecision::kTaken, stage.CoupledSpinUpDecision(1));
    EXPECT_EQ(CoupledDecision::kTaken, stage.CoupledSpinUpDecision(2));
}
