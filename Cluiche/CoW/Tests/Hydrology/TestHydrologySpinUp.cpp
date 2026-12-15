// Hydrology F3 Tasks 18-19: alone spin-up and seed-only start through the stage (ACs 10, 11, 12 smoke, Task 19 real pool: 10, 12, 25, 13a module half, 13b, 18, 67, 69).
#include "HydrologyStageTestFixture.h"
#include <DiaDeferredStep/CapConfig.h>
#include <DiaDeferredStep/JobStepLauncher.h>
#include <DiaThreading/JobSystem.h>
#include <DraoiHexWorldHydrology/HydrologyRunner.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

namespace
{
using Dia::Observation::Health::HealthStatus;
using Draoi::HexWorld::Hydrology::HydrologyRunner;

constexpr uint32_t kWeeks = 6;

// The stage with a fixed driver and no weather view (the alone path), synchronous launcher.
class HydrologySpinUpTest : public ::testing::Test
{
protected:
    HydrologySpinUpTest() : fixed(kN) {}

    void SetUp() override
    {
        ASSERT_TRUE(fixed.SetConstant(0.3f, 0.6f));
        params.spinupLakeSeedCold = 0.5f;
        stage.SetWorldSource(&source);
        stage.SetRegistry(&T::ShippedBiomeRegistry());
        stage.SetParametersForTest(params);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(HydrologyStage::LaunchMode::kSynchronous);
        stage.SetFixedInput(&fixed);
        stage.SetPublishSeam([this](uint64_t week) { published.push_back(week); });
        stage.Start();
    }
    void TearDown() override { stage.Stop(); }

    void Announce(uint32_t revision)
    {
        stage.OnWorldComplete(revision);
        stage.Update();
    }

    // Initialise + phase seed (uniform coldness, null = no seed) + `weeks` fixed weeks, run synchronously on a serial executor.
    void Reference(HydrologySimulation& sim, float coldness, bool seed, uint32_t weeks)
    {
        Dia::Core::Containers::String256 err;
        const HydrologyTerrain terrain = MakeLandTerrain();
        ASSERT_TRUE(sim.Initialise(terrain, params, T::ShippedBiomeRegistry(), err)) << err.AsCStr();
        if (seed)
        {
            std::vector<float> cold(kN, coldness);
            sim.ApplyPhaseSeed(cold.data(), nullptr);
        }
        Dia::ParallelExecutor::SerialExecutor ex;
        HydrologyRunner runner(sim);
        ASSERT_TRUE(runner.RunFixed(fixed, weeks, params, ex));
    }

    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    FakeWorldSource source;
    FakeHold hold;
    FixedWaterInput fixed;
    HydrologyStage stage;
    std::vector<uint64_t> published;
};

bool SameBasins(const HydrologySimulation& a, const HydrologySimulation& b)
{
    return SameArray(a.Basins().volume, b.Basins().volume) && SameArray(a.Basins().iceFraction, b.Basins().iceFraction);
}
}

// AC 10 module half: the spun-up state is bit-identical to RunFixed run synchronously, and nothing is published.
TEST_F(HydrologySpinUpTest, SpunUpStateIsBitIdenticalToRunFixedAndPublishesNothing)
{
    stage.SetSpinUpWeeks(kWeeks);
    Announce(1);
    ASSERT_TRUE(stage.IsReady());
    HydrologySimulation ref;
    Reference(ref, 0.0f, true, kWeeks);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
    EXPECT_TRUE(SameBasins(ref, *stage.CommittedSim()));
    EXPECT_TRUE(published.empty());
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
}

// AC 11: with the synchronous launcher the job completes before OnWorldComplete returns; Update only adopts it.
TEST_F(HydrologySpinUpTest, SynchronousLauncherCompletesInsideAnnounceAndUpdateAdoptsIt)
{
    stage.SetSpinUpWeeks(kWeeks);
    stage.OnWorldComplete(1);
    EXPECT_FALSE(stage.SpinUpRunning());
    EXPECT_FALSE(stage.IsReady());   // not yet polled: no pending sim
    stage.Update();
    EXPECT_TRUE(stage.IsReady());
    EXPECT_TRUE(stage.IsReadyForRevision(1));
}

// AC 12 smoke: a second completion during a running spin-up cancels it; its result is discarded and only the newest is ready.
TEST_F(HydrologySpinUpTest, SecondCompletionDuringSpinUpCancelsItAndOnlyNewestIsReady)
{
    stage.SetSpinUpWeeks(kWeeks);
    bool announced = false;
    stage.SetSpinUpCancelProbeForTest([&](uint32_t weeksDone) {
        if (weeksDone == 2 && !announced)
        {
            announced = true;
            stage.OnWorldComplete(2);   // the newer world; its job runs inline to completion
        }
        return false;
    });
    stage.OnWorldComplete(1);
    stage.Update();
    ASSERT_TRUE(announced);
    EXPECT_TRUE(stage.IsReadyForRevision(2));
    EXPECT_FALSE(stage.IsReadyForRevision(1));
    HydrologySimulation ref;
    Reference(ref, 0.0f, true, kWeeks);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
    EXPECT_EQ(0u, log.Warnings());
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
}

// AC 13a module half: start_coldness 0 equals the unseeded run.
TEST_F(HydrologySpinUpTest, StartColdnessZeroEqualsNoSeedRun)
{
    stage.SetStartColdness(0.0f);
    stage.SetSpinUpWeeks(kWeeks);
    Announce(1);
    HydrologySimulation noSeed;
    Reference(noSeed, 0.0f, false, kWeeks);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(noSeed.Fields(), stage.CommittedSim()->Fields()));
    EXPECT_TRUE(SameBasins(noSeed, *stage.CommittedSim()));
}

// AC 13a module half: start_coldness 1 starts lakes at capacity * lake_seed_cold and seeds no glacier.
TEST_F(HydrologySpinUpTest, StartColdnessOneStartsLakesAtSeedFractionWithNoGlacier)
{
    stage.SetStartColdness(1.0f);
    Announce(1);   // spinup_weeks 0: the seeded state itself
    ASSERT_TRUE(stage.IsReady());
    ASSERT_NE(nullptr, stage.CommittedSim());
    const HydrologySimulation& seeded = *stage.CommittedSim();
    HydrologySimulation warm;
    Reference(warm, 0.0f, false, 0);
    const auto& working = seeded.WorkingBasins();
    uint32_t lakes = 0;
    for (uint32_t i = 0; i < working.Size(); ++i)
    {
        if (seeded.Terrain().basins[working[i]].isLake == 0) { continue; }
        ++lakes;
        EXPECT_NEAR(warm.Basins().volume[i] * 0.5f, seeded.Basins().volume[i], 1e-3f * (1.0f + warm.Basins().volume[i]));
    }
    EXPECT_GT(lakes, 0u);
    for (uint32_t i = 0; i < seeded.Fields().ice.Size(); ++i) { ASSERT_EQ(0.0f, seeded.Fields().ice[i]); }
}

// AC 13b: the spin-up is exactly spinup_weeks long (committed state equals that many weeks, not more), and 0 is a no-op.
TEST_F(HydrologySpinUpTest, SpinUpLengthIsExactlySpinupWeeksAndZeroIsANoOp)
{
    stage.SetSpinUpWeeks(kWeeks);
    Announce(1);
    HydrologySimulation shorter, longer, none;
    Reference(shorter, 0.0f, true, kWeeks - 1);
    Reference(longer, 0.0f, true, kWeeks + 1);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_FALSE(SameFields(shorter.Fields(), stage.CommittedSim()->Fields()));
    EXPECT_FALSE(SameFields(longer.Fields(), stage.CommittedSim()->Fields()));

    stage.ForgetIngestedRevisionForTest();
    stage.SetSpinUpWeeks(0);
    Announce(2);
    Reference(none, 0.0f, true, 0);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(none.Fields(), stage.CommittedSim()->Fields()));
}

// The setters clamp: more than 520 weeks is 520, coldness is held in 0..1.
TEST_F(HydrologySpinUpTest, SettersClamp)
{
    stage.SetSpinUpWeeks(100000);
    EXPECT_EQ(520u, stage.SpinUpWeeks());
    stage.SetStartColdness(7.0f);
    EXPECT_EQ(1.0f, stage.StartColdness());
    stage.SetStartColdness(-1.0f);
    EXPECT_EQ(0.0f, stage.StartColdness());
}

// AC 18/69: spinup_weeks 0 is a seed-only start: fresh Initialise plus seed, healthy, one Info, no Warning, ready.
TEST_F(HydrologySpinUpTest, ZeroWeeksIsHealthySeedOnlyStartWithOneInfo)
{
    stage.SetSpinUpWeeks(0);
    Announce(1);
    HydrologySimulation ref;
    Reference(ref, 0.0f, true, 0);
    EXPECT_TRUE(stage.IsReady());
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
    EXPECT_EQ(1u, log.Count(Level::kInfo, "seed-only start; coupled spin-up not available"));
    EXPECT_EQ(0u, log.Warnings());
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
}

// AC 18/69: spinup_weeks > 0 with no fixed driver and a weather view (coupled would be needed): seed-only, healthy, one Info.
TEST_F(HydrologySpinUpTest, NoFixedInputWithWeatherPresentIsHealthySeedOnlyStart)
{
    FakeView view;
    stage.SetFixedInput(nullptr);
    stage.SetWeatherView(&view);
    stage.SetSpinUpWeeks(52);
    Announce(1);
    HydrologySimulation ref;
    Reference(ref, 0.0f, true, 0);
    EXPECT_TRUE(stage.IsReady());
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
    EXPECT_EQ(1u, log.Count(Level::kInfo, "seed-only start; coupled spin-up not available"));
    EXPECT_EQ(0u, log.Warnings());
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
}

// AC 18/69: a requested spin-up that is cut short is Degraded spinup_incomplete with one Warning; the sim is still ready.
TEST_F(HydrologySpinUpTest, SpinUpCutShortIsDegradedSpinUpIncompleteWithOneWarning)
{
    stage.SetSpinUpWeeks(kWeeks);
    stage.SetSpinUpCancelProbeForTest([](uint32_t weeksDone) { return weeksDone == 3; });
    Announce(1);
    stage.Update();   // a second poll must not report again
    EXPECT_TRUE(stage.IsReady());
    EXPECT_EQ(HealthStatus::kDegraded, stage.GetHealth().status);
    EXPECT_EQ(Dia::Core::StringCRC(kCauseSpinUpIncomplete), stage.GetHealth().reason);
    EXPECT_EQ(1u, log.Warnings());
    EXPECT_EQ(0u, log.Count(Level::kInfo, "seed-only start"));
    HydrologySimulation ref;
    Reference(ref, 0.0f, true, 3);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
    // A new world recovers.
    stage.SetSpinUpCancelProbeForTest(nullptr);
    Announce(2);
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
}

// AC 67: with a weather view set the spin-up still runs on fixed_input, and live steps read the view.
TEST_F(HydrologySpinUpTest, WithWeatherViewSpinUpRunsOnFixedInputAndLiveStepsReadTheView)
{
    FakeView view;
    stage.SetWeatherView(&view);
    stage.SetSpinUpWeeks(kWeeks);
    Announce(1);
    HydrologySimulation ref;
    Reference(ref, 0.0f, true, kWeeks);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));

    // One live step reads the view (water 0.9, not the driver's 0.3): equal to the spun-up reference stepped on the view's input.
    std::fill(view.water.begin(), view.water.end(), 0.9f);
    const uint32_t day = 7u * 3u;
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
    Dia::ParallelExecutor::SerialExecutor ex;
    stage.Run(ex);
    stage.Commit();
    ASSERT_EQ(1u, published.size());
    FixedWaterInput viewInput(kN);
    ASSERT_TRUE(viewInput.SetConstant(0.9f, 0.6f));
    HydrologySimulation viewRef, driverRef;
    Reference(viewRef, 0.0f, true, kWeeks);
    Reference(driverRef, 0.0f, true, kWeeks);
    viewRef.Step(params, viewInput.ForWeek(3), ex);
    driverRef.Step(params, fixed.ForWeek(3), ex);
    EXPECT_TRUE(SameFields(viewRef.Fields(), stage.CommittedSim()->Fields()));
    EXPECT_FALSE(SameFields(driverRef.Fields(), stage.CommittedSim()->Fields()));
}

// ---- Task 19: spin-up through the capped launcher on the real pool --------------------------------------------------

namespace
{
class FakeLauncherSource : public CoW::Hydrology::ILauncherSource
{
public:
    Dia::DeferredStep::IStepLauncher* Get() override { return launcher; }
    Dia::DeferredStep::IStepLauncher* launcher = nullptr;
};

// A view and a sink provider that record the thread of every call: AC 25 says none comes from a spin-up worker.
class ThreadRecordingView : public FakeView
{
public:
    bool GetWorkingOutput(WeatherWorkingPointers& out) const override { Note(); return FakeView::GetWorkingOutput(out); }
    bool FillGroundWaterInfluence(Dia::Core::Containers::DynamicArray<float>&) const override { Note(); return false; }
    mutable std::atomic<uint32_t> calls{ 0 };
    mutable std::atomic<uint32_t> offThread{ 0 };
    std::thread::id simThread = std::this_thread::get_id();

private:
    void Note() const
    {
        ++calls;
        if (std::this_thread::get_id() != simThread) { ++offThread; }
    }
};

struct ThreadRecordingProvider : public IWaterSinkProvider
{
    void AddSinks(uint64_t, const WaterSinkBuffers&) override
    {
        ++calls;
        if (std::this_thread::get_id() != simThread) { ++offThread; }
    }
    std::atomic<uint32_t> calls{ 0 };
    std::atomic<uint32_t> offThread{ 0 };
    std::thread::id simThread = std::this_thread::get_id();
};

class HydrologyCappedSpinUpTest : public HydrologySpinUpTest
{
protected:
    void SetUp() override
    {
        HydrologySpinUpTest::SetUp();
        js.Initialize(2);
        stage.SetLaunchMode(HydrologyStage::LaunchMode::kCappedLauncher);
        stage.SetSpinUpWeeks(kWeeks);
    }
    void TearDown() override
    {
        stage.Stop();   // cancels, waits and releases every token before the launcher goes
        stage.SetLauncherSource(nullptr);
        launcher.reset();
        js.Shutdown();
        HydrologySpinUpTest::TearDown();
    }
    void UseLauncher(uint32_t workerCap, uint32_t rangesPerWorker)
    {
        stage.Stop();
        stage.SetLauncherSource(nullptr);
        launcher.reset();
        Dia::DeferredStep::CapConfig cap;
        cap.workerCap = workerCap;
        cap.rangesPerWorker = rangesPerWorker;
        launcher = std::make_unique<Dia::DeferredStep::JobStepLauncher>(js, cap);
        src.launcher = launcher.get();
        stage.SetLauncherSource(&src);
        stage.Start();
    }
    bool WaitReady(uint32_t revision)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (std::chrono::steady_clock::now() < deadline)
        {
            stage.Update();
            if (stage.IsReadyForRevision(revision)) { return true; }
            std::this_thread::yield();
        }
        return false;
    }
    static void SpinUntil(const std::atomic<bool>& flag)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (!flag.load() && std::chrono::steady_clock::now() < deadline) { std::this_thread::yield(); }
    }

    Dia::Threading::JobSystem js;
    std::unique_ptr<Dia::DeferredStep::JobStepLauncher> launcher;
    FakeLauncherSource src;
};
}

// AC 10 on the real pool: bit-identical to the synchronous reference at 1, 2 and 7 ranges per ParallelFor.
TEST_F(HydrologyCappedSpinUpTest, PoolSpinUpIsBitIdenticalAtSeveralRangeCounts)
{
    HydrologySimulation ref;
    Reference(ref, 0.0f, true, kWeeks);
    uint32_t revision = 0;
    for (uint32_t ranges : { 1u, 2u, 7u })
    {
        UseLauncher(1, ranges);
        ++revision;
        stage.OnWorldComplete(revision);
        ASSERT_TRUE(WaitReady(revision)) << "ranges " << ranges;
        ASSERT_NE(nullptr, stage.CommittedSim());
        EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields())) << "ranges " << ranges;
        EXPECT_TRUE(SameBasins(ref, *stage.CommittedSim())) << "ranges " << ranges;
        EXPECT_GT(launcher->GetCapGate().GetStats().admitted, 0u) << "ranges " << ranges;   // it ran on the capped executor
        // The job may report ready a moment before its token is reaped: wait for the reap, then assert.
        const auto reapDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (stage.LiveLauncherTokens() != 0 && std::chrono::steady_clock::now() < reapDeadline) { stage.Update(); std::this_thread::yield(); }
        EXPECT_EQ(0u, stage.LiveLauncherTokens());
        EXPECT_TRUE(published.empty());
    }
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
    EXPECT_EQ(0u, log.Warnings());
}

// AC 12 on the real pool: revision 1's job parks mid-run, revision 2 is announced, 1 is superseded and discarded.
TEST_F(HydrologyCappedSpinUpTest, SecondCompletionDuringPoolSpinUpSupersedesAndOnlyNewestIsReady)
{
    UseLauncher(0, 4);
    std::atomic<bool> entered{ false };
    std::atomic<bool> release{ false };
    std::atomic<bool> first{ true };
    stage.SetSpinUpCancelProbeForTest([&](uint32_t weeksDone) {
        if (weeksDone == 2 && first.exchange(false))   // only revision 1's job parks
        {
            entered = true;
            SpinUntil(release);
        }
        return false;
    });
    stage.OnWorldComplete(1);
    SpinUntil(entered);
    ASSERT_TRUE(entered.load());
    stage.OnWorldComplete(2);
    release = true;
    ASSERT_TRUE(WaitReady(2));
    EXPECT_FALSE(stage.IsReadyForRevision(1));
    HydrologySimulation ref;
    Reference(ref, 0.0f, true, kWeeks);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
    // Every token comes back once both jobs have returned.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (stage.LiveLauncherTokens() != 0 && std::chrono::steady_clock::now() < deadline)
    {
        stage.Update();
        std::this_thread::yield();
    }
    EXPECT_EQ(0u, stage.LiveLauncherTokens());
    EXPECT_EQ(0u, log.Warnings());
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
}

// The job owns its driver copy: changing the live driver while the job runs changes nothing it reads.
TEST_F(HydrologyCappedSpinUpTest, JobUsesItsOwnDriverCopyNotTheLiveDriver)
{
    UseLauncher(0, 4);
    std::atomic<bool> entered{ false };
    std::atomic<bool> release{ false };
    std::atomic<bool> first{ true };
    stage.SetSpinUpCancelProbeForTest([&](uint32_t weeksDone) {
        if (weeksDone == 2 && first.exchange(false)) { entered = true; SpinUntil(release); }
        return false;
    });
    HydrologySimulation ref;
    Reference(ref, 0.0f, true, kWeeks);   // on the original driver
    stage.OnWorldComplete(1);
    SpinUntil(entered);
    ASSERT_TRUE(entered.load());
    ASSERT_TRUE(fixed.SetConstant(0.9f, 0.1f));   // SimPU edits the live driver mid-job
    fixed.ForWeek(5);                              // and exercises its mutable caches
    release = true;
    ASSERT_TRUE(WaitReady(1));
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
}

// AC 25: no weather-view or sink-provider call comes from the spin-up worker; the live step still reaches them on SimPU.
TEST_F(HydrologyCappedSpinUpTest, NoViewOrProviderCallComesFromTheWorkerThread)
{
    UseLauncher(0, 4);
    ThreadRecordingView view;
    ThreadRecordingProvider provider;
    stage.SetWeatherView(&view);
    ASSERT_TRUE(stage.RegisterSinkProvider(Dia::Core::StringCRC("test.thread"), &provider));
    std::atomic<uint32_t> workerWeeks{ 0 };
    const std::thread::id simThread = std::this_thread::get_id();
    stage.SetSpinUpCancelProbeForTest([&](uint32_t) {
        if (std::this_thread::get_id() != simThread) { ++workerWeeks; }
        return false;
    });
    stage.OnWorldComplete(1);
    ASSERT_TRUE(WaitReady(1));
    EXPECT_GT(workerWeeks.load(), 0u);   // the spin-up really ran off SimPU
    EXPECT_EQ(0u, view.calls.load());
    EXPECT_EQ(0u, provider.calls.load());

    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(7u * 3u));
    Dia::ParallelExecutor::SerialExecutor ex;
    stage.Run(ex);
    stage.Commit();
    EXPECT_GT(view.calls.load(), 0u);
    EXPECT_GT(provider.calls.load(), 0u);
    EXPECT_EQ(0u, view.offThread.load());
    EXPECT_EQ(0u, provider.offThread.load());
    stage.UnregisterSinkProvider(Dia::Core::StringCRC("test.thread"));
}

// No launcher: the job runs inline with exactly one Warning and still completes.
TEST_F(HydrologyCappedSpinUpTest, NoLauncherRunsInlineWithExactlyOneWarning)
{
    stage.Stop();
    src.launcher = nullptr;
    stage.SetLauncherSource(&src);
    stage.Start();
    stage.OnWorldComplete(1);
    stage.Update();
    EXPECT_TRUE(stage.IsReadyForRevision(1));
    EXPECT_EQ(1u, log.Warnings());
    EXPECT_EQ(1u, log.Count(Level::kWarning, "step launcher unavailable"));
    HydrologySimulation ref;
    Reference(ref, 0.0f, true, kWeeks);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
}

// Ballpark only (not gated): wall time of a 52-week spin-up on the pool, Debug.
TEST_F(HydrologyCappedSpinUpTest, FiftyTwoWeekSpinUpWallTimeIsRecordedNotGated)
{
    UseLauncher(0, 4);
    stage.SetSpinUpWeeks(52);
    const auto begin = std::chrono::steady_clock::now();
    stage.OnWorldComplete(1);
    ASSERT_TRUE(WaitReady(1));
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    printf("[hydrology spin-up] 52 weeks on the %ux%u test grid: %.1f ms\n", kW, kH, ms);
    RecordProperty("spinup_52_weeks_ms", static_cast<int>(ms));
}
