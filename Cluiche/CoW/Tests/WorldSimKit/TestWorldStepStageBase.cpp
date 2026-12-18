#include <gtest/gtest.h>

#include <string.h>

#include <chrono>
#include <thread>

#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaSaveGame/LoadContext.h>
#include <DiaObservation/Log/ISink.h>
#include <DiaObservation/Log/LogEntry.h>
#include <DiaObservation/Log/Logger.h>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <World/WorldStep/Testing/FakeWorldStage.h>

namespace CoW {
namespace WorldStep {
namespace Testing {

TEST(FakeWorldStageTest, RecordsCaptureRunCommitInOrder)
{
    FakeWorldStage stage;
    Dia::ParallelExecutor::SerialExecutor exec;
    stage.Capture(7);
    stage.Run(exec);
    stage.Commit();
    ASSERT_EQ(3u, stage.log.Count());
    EXPECT_STREQ("Capture", stage.log.At(0));
    EXPECT_STREQ("Run", stage.log.At(1));
    EXPECT_STREQ("Commit", stage.log.At(2));
}

TEST(FakeWorldStageTest, IsReadyHonoursSwitch)
{
    FakeWorldStage stage;
    EXPECT_TRUE(stage.IsReady());
    stage.readyValue = false;
    EXPECT_FALSE(stage.IsReady());
    stage.readyValue = true;
    stage.extraReady = false;
    EXPECT_FALSE(stage.IsReady());
}

TEST(FakeWorldStageTest, PlainStructsDefaultToZero)
{
    FakeSim sim;
    FakeEntry entry;
    FakeLatch latch;
    EXPECT_EQ(0, sim.value);
    EXPECT_EQ(0, entry.value);
    EXPECT_EQ(0, latch.value);
}

// ---------------------------------------------------------------------------------------------
// WorldStepStageBase
// ---------------------------------------------------------------------------------------------

namespace {

class CountingSink : public Dia::Observation::Log::ISink
{
public:
    void OnLogEntry(const Dia::Observation::Log::LogEntry& e) override
    {
        if (strstr(e.message, "FakeWorld") == nullptr) { return; }   // only this stage's channel text
        if (e.level == Dia::Observation::Log::LogLevel::kWarning) { ++warnings; }
        if (e.level == Dia::Observation::Log::LogLevel::kInfo) { ++infos; }
        if (e.level == Dia::Observation::Log::LogLevel::kError) { ++errors; }
        if (strstr(e.message, "discard") != nullptr) { ++discardLogs; }
    }
    const char* GetName() const override { return "WorldStepStageBaseSink"; }
    unsigned warnings = 0, infos = 0, errors = 0, discardLogs = 0;
};

class WorldStepStageBaseTest : public ::testing::Test
{
protected:
    WorldStepStageBaseTest() : stage(hooks, &hooks.log)
    {
        hold.log = &hooks.log;
        stage.SetGenerationHold(&hold);
    }
    void SetUp() override
    {
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.RegisterThreadBuffer();
        l.RegisterSink(&sink);
        stage.Start();
    }
    void TearDown() override
    {
        stage.Stop();
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.FlushSync();
        l.UnregisterSink(&sink);
        l.UnregisterThreadBuffer();
    }
    uint64_t Discarded()
    {
        return Dia::Observation::Metric::MetricRegistry::Instance()
            .RegisterCounter(Dia::Core::StringCRC(World::MetricName("succession", "discarded_steps").c_str()))->Value();
    }
    double StepMs()
    {
        return Dia::Observation::Metric::MetricRegistry::Instance()
            .RegisterGauge(Dia::Core::StringCRC(World::MetricName("succession", "step_ms").c_str()))->Value();
    }
    void FullStep(uint64_t key)
    {
        stage.Capture(key);
        stage.Run(exec);
        stage.Commit();
    }
    CountingSink& Sink() { Dia::Observation::Log::Logger::Instance().FlushSync(); return sink; }

    FakeHooks hooks;
    FakeGenerationHold hold;
    FakeStage stage;
    CountingSink sink;
    Dia::ParallelExecutor::SerialExecutor exec;
};

}  // namespace

TEST_F(WorldStepStageBaseTest, NotReadyBeforeAnyWorld)
{
    EXPECT_FALSE(stage.IsReady());
}

TEST_F(WorldStepStageBaseTest, NotReadyWhileSpinUpRunsAndReadyOncePendingAtTarget)
{
    WorldView w; w.revision = 1; w.present = true;
    stage.OnWorldGenerationComplete(w);
    EXPECT_FALSE(stage.IsReady());          // job launched, nothing finished
    stage.RunJobNow(1, stage.VisitGeneration(), w);
    EXPECT_FALSE(stage.IsReady());          // finished but not yet polled
    stage.Update();
    EXPECT_TRUE(stage.HasPending());
    EXPECT_TRUE(stage.IsReady());
}

TEST_F(WorldStepStageBaseTest, ReadyViaActiveAtTargetAfterPromotion)
{
    stage.SpinUpNow(1);
    stage.Capture(5);
    EXPECT_FALSE(stage.HasPending());
    EXPECT_TRUE(stage.HasActive());
    EXPECT_TRUE(stage.IsReady());
}

TEST_F(WorldStepStageBaseTest, NotReadyWhenOnlyAnOlderRevisionIsHeld)
{
    stage.SpinUpNow(1);
    stage.Capture(5);
    stage.Commit();
    WorldView w; w.revision = 2; w.present = true;
    stage.OnWorldGenerationComplete(w);     // target 2, active still rev 1
    EXPECT_FALSE(stage.IsReady());
}

TEST_F(WorldStepStageBaseTest, PromotionHappensOnlyInCapture)
{
    stage.SpinUpNow(1);
    ASSERT_TRUE(stage.HasPending());
    stage.Run(exec);
    stage.Commit();
    stage.Update();
    EXPECT_TRUE(stage.HasPending());
    EXPECT_FALSE(stage.HasActive());
    stage.Capture(5);
    EXPECT_TRUE(stage.HasActive());
    EXPECT_FALSE(stage.HasPending());
}

TEST_F(WorldStepStageBaseTest, QueueDrainsInArrivalOrderBeforeLatchInputs)
{
    stage.SpinUpNow(1);
    hooks.log.Clear();
    for (int i = 1; i <= 3; ++i) { FakeEntry e; e.value = i * 10; EXPECT_TRUE(stage.Enqueue(e)); }
    stage.Capture(5);
    ASSERT_EQ(4u, hooks.log.Count());
    EXPECT_STREQ("ApplyEntry", hooks.log.At(0));
    EXPECT_STREQ("ApplyEntry", hooks.log.At(1));
    EXPECT_STREQ("ApplyEntry", hooks.log.At(2));
    EXPECT_STREQ("LatchInputs", hooks.log.At(3));
    ASSERT_EQ(3u, hooks.appliedCount);
    EXPECT_EQ(10, hooks.applied[0]);
    EXPECT_EQ(20, hooks.applied[1]);
    EXPECT_EQ(30, hooks.applied[2]);
    EXPECT_EQ(0u, stage.QueueCount());
}

TEST_F(WorldStepStageBaseTest, The129thEnqueueIsRefusedWithOneWarningAndDegraded)
{
    FakeEntry e;
    for (int i = 0; i < 128; ++i) { EXPECT_TRUE(stage.Enqueue(e)); }
    EXPECT_EQ(0u, Sink().warnings);
    EXPECT_FALSE(stage.Enqueue(e));
    EXPECT_EQ(1u, Sink().warnings);
    EXPECT_EQ(128u, stage.QueueCount());
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kDegraded, stage.GetHealth().status);
}

TEST_F(WorldStepStageBaseTest, StageIdIsTheSystemToken)
{
    EXPECT_STREQ("succession", stage.GetStageId().c_str());
    EXPECT_STREQ("weather", World::StageId(World::kWeather).c_str());
    EXPECT_STREQ("hydro", World::StageId(World::kHydro).c_str());
    EXPECT_STREQ("ecology", World::StageId(World::kEcology).c_str());
}

TEST(WorldStepOrderTest, ConfiguredStageOrderIsWeatherHydroEcology)
{
    ASSERT_EQ(3u, World::kStageOrderCount);
    EXPECT_STREQ("weather", World::kStageOrder[0]);
    EXPECT_STREQ("hydro", World::kStageOrder[1]);
    EXPECT_STREQ("ecology", World::kStageOrder[2]);
}

TEST_F(WorldStepStageBaseTest, ValidatePendingPassesThroughTheCodecSeam)
{
    Json::Value root(Json::objectValue);
    Dia::SaveGame::LoadContext ctx(root);
    EXPECT_TRUE(stage.ValidatePending(ctx));
}

TEST_F(WorldStepStageBaseTest, NormalStepPublishesOnceWithTheStepDay)
{
    stage.SpinUpNow(1);
    const uint64_t before = Discarded();
    FullStep(42);
    EXPECT_EQ(1u, hooks.publishCount);
    EXPECT_EQ(42u, hooks.publishedDay);
    EXPECT_EQ(before, Discarded());
    EXPECT_EQ(0u, Sink().discardLogs);
}

TEST_F(WorldStepStageBaseTest, DiscardsWhenTheRevisionChangesDuringTheStep)
{
    stage.SpinUpNow(1);
    const uint64_t before = Discarded();
    stage.Capture(5);
    stage.Run(exec);
    WorldView w; w.revision = 2; w.present = true;
    stage.OnWorldGenerationComplete(w);
    stage.Commit();
    EXPECT_EQ(0u, hooks.publishCount);
    EXPECT_EQ(before + 1, Discarded());
    EXPECT_EQ(1u, Sink().discardLogs);
}

TEST_F(WorldStepStageBaseTest, DiscardsAnInvalidStepAndRunIsANoOp)
{
    stage.SpinUpNow(1);
    hooks.latchOk = false;
    const uint64_t before = Discarded();
    hooks.log.Clear();
    FullStep(5);
    for (uint32_t i = 0; i < hooks.log.Count(); ++i) { EXPECT_STRNE("RunStep", hooks.log.At(i)); }
    EXPECT_EQ(0u, hooks.publishCount);
    EXPECT_EQ(before + 1, Discarded());
    EXPECT_EQ(1u, Sink().discardLogs);
}

TEST_F(WorldStepStageBaseTest, DiscardedStepsCounterReadsThreeAfterThreeDiscards)
{
    stage.SpinUpNow(1);
    hooks.latchOk = false;
    const uint64_t before = Discarded();
    FullStep(1);
    FullStep(2);
    FullStep(3);
    EXPECT_EQ(before + 3, Discarded());
    EXPECT_EQ(0u, hooks.publishCount);
}

TEST_F(WorldStepStageBaseTest, StepMsIsRecordedOnANormalStep)
{
    stage.SpinUpNow(1);
    hooks.runSleepMs = 4;
    FullStep(1);
    EXPECT_GE(StepMs(), 3.0);
}

TEST_F(WorldStepStageBaseTest, FailedInitialiseSimReportsFailingWithTheCause)
{
    hooks.initFails = true;
    stage.SpinUpNow(1);
    const Dia::Observation::Health::Health h = stage.GetHealth();
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kFailing, h.status);
    EXPECT_TRUE(h.reason == Dia::Core::StringCRC("fake_init_failed"));
    EXPECT_EQ(1u, stage.GetCauseCode());
    EXPECT_FALSE(stage.IsReady());
    EXPECT_FALSE(stage.HasPending());
    EXPECT_EQ(1u, Sink().errors);
}

// ----- kit task 10, partial (no hold): spin-up, failure and stale-result behaviours ---------------

TEST_F(WorldStepStageBaseTest, NewRevisionCancelsTheRunningSpinUpAndTheOldCompletionIsDiscarded)
{
    const int live = FakeSim::sLive;
    WorldView w1; w1.revision = 1; w1.present = true;
    WorldView w2; w2.revision = 2; w2.present = true;
    stage.OnWorldGenerationComplete(w1);
    stage.OnWorldGenerationComplete(w2);
    stage.RunJobNow(1, stage.VisitGeneration(), w1);   // late, superseded
    stage.Update();
    EXPECT_FALSE(stage.HasPending());
    EXPECT_EQ(live, FakeSim::sLive);                   // the discarded sim was deleted
    stage.RunJobNow(2, stage.VisitGeneration(), w2);
    stage.Update();
    EXPECT_TRUE(stage.HasPending());
    EXPECT_TRUE(stage.IsReady());
}

TEST_F(WorldStepStageBaseTest, ResultFromAnOlderVisitGenerationIsDiscarded)
{
    const int live = FakeSim::sLive;
    WorldView w; w.revision = 1; w.present = true;
    stage.OnWorldGenerationComplete(w);
    stage.RunJobNow(1, stage.VisitGeneration() - 1, w);
    stage.Update();
    EXPECT_FALSE(stage.HasPending());
    EXPECT_FALSE(stage.IsReady());
    EXPECT_EQ(live, FakeSim::sLive);
}

TEST_F(WorldStepStageBaseTest, WorldGenerationFailedDropsBothSimsAndFails)
{
    stage.SpinUpNow(1);
    stage.Capture(1);
    stage.Commit();                                    // active held
    stage.SpinUpNow(1);                                // and a pending one
    ASSERT_TRUE(stage.HasActive());
    ASSERT_TRUE(stage.HasPending());
    stage.OnWorldGenerationFailed();
    EXPECT_FALSE(stage.HasActive());
    EXPECT_FALSE(stage.HasPending());
    EXPECT_FALSE(stage.IsReady());
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kFailing, stage.GetHealth().status);
}

TEST_F(WorldStepStageBaseTest, WorldGenerationFailedCancelsTheRunningJob)
{
    const int live = FakeSim::sLive;
    WorldView w; w.revision = 1; w.present = true;
    stage.OnWorldGenerationComplete(w);
    stage.OnWorldGenerationFailed();
    stage.RunJobNow(1, stage.VisitGeneration(), w);    // cancelled: the job's sim is deleted
    stage.Update();
    EXPECT_FALSE(stage.HasPending());
    EXPECT_EQ(live, FakeSim::sLive);
}

TEST_F(WorldStepStageBaseTest, WorldGenerationFailedMidStepDefersTheDropAndDiscardsTheStep)
{
    stage.SpinUpNow(1);
    stage.Capture(5);
    stage.Run(exec);
    stage.OnWorldGenerationFailed();
    EXPECT_TRUE(stage.HasActive());                    // the worker may still read it
    stage.Commit();
    EXPECT_FALSE(stage.HasActive());
    EXPECT_EQ(0u, hooks.publishCount);
}

// ----- kit task 11: Stop order -----------------------------------------------------------------------

TEST_F(WorldStepStageBaseTest, StopRunsInTheSpecOrder)
{
    stage.SpinUpNow(1);
    stage.Capture(1);
    stage.Commit();                                    // active
    stage.SpinUpNow(1);                                // and pending
    FakeEntry e;
    stage.Enqueue(e);
    FakeSim::sDestroyLog = &hooks.log;
    hooks.log.Clear();
    stage.Stop();
    FakeSim::sDestroyLog = nullptr;
    // unregister stage, (job cancelled and joined), destroy both sims, clear queue, release hold, OnStopExtra
    ASSERT_EQ(5u, hooks.log.Count());
    EXPECT_STREQ("UnregisterStage", hooks.log.At(0));
    EXPECT_STREQ("~FakeSim", hooks.log.At(1));
    EXPECT_STREQ("~FakeSim", hooks.log.At(2));
    EXPECT_STREQ("ReleaseHold", hooks.log.At(3));
    EXPECT_STREQ("OnStopExtra", hooks.log.At(4));
    EXPECT_EQ(0u, stage.QueueCount());
    EXPECT_FALSE(stage.HasActive());
    EXPECT_FALSE(stage.HasPending());
}

TEST_F(WorldStepStageBaseTest, StartTakesTheHoldAndNotifySubscribedReleasesItOnce)
{
    EXPECT_EQ(1u, hold.holds);
    EXPECT_TRUE(stage.GenerationHeld());
    stage.NotifySubscribed();
    stage.NotifySubscribed();
    EXPECT_EQ(1u, hold.releases);
    EXPECT_FALSE(stage.GenerationHeld());
    stage.Stop();
    EXPECT_EQ(1u, hold.releases);                      // Stop does not release a second time
}

TEST_F(WorldStepStageBaseTest, StopBeforeSubscribedStillReleasesOnce)
{
    stage.Stop();
    EXPECT_EQ(1u, hold.holds);
    EXPECT_EQ(1u, hold.releases);
    stage.Stop();
    EXPECT_EQ(1u, hold.releases);
}

TEST_F(WorldStepStageBaseTest, SecondStopIsANoOp)
{
    stage.SpinUpNow(1);
    stage.Stop();
    hooks.log.Clear();
    stage.Stop();
    EXPECT_EQ(0u, hooks.log.Count());
}

// ----- kit task 10: Queue clearing on world change, failure, and restore ----------------------------------

TEST_F(WorldStepStageBaseTest, NewRevisionClearsTheMutationQueueAndEntriesAreNotAppliedToTheNewWorld)
{
    stage.SpinUpNow(1);
    stage.Capture(1);
    FakeEntry e; e.value = 42;
    ASSERT_TRUE(stage.Enqueue(e));
    ASSERT_EQ(1u, stage.QueueCount());
    // New world generation with a different revision should clear the queue
    WorldView w; w.revision = 2; w.present = true;
    stage.OnWorldGenerationComplete(w);
    EXPECT_EQ(0u, stage.QueueCount());
    // Complete the spin-up for the new world
    stage.RunJobNow(2, stage.VisitGeneration(), w);
    stage.Update();
    hooks.log.Clear();
    hooks.appliedCount = 0;
    stage.Capture(10);
    // The entry should NOT have been applied (the queue was cleared)
    EXPECT_EQ(0u, hooks.appliedCount);
}

TEST_F(WorldStepStageBaseTest, WorldGenerationFailedClearsTheMutationQueue)
{
    stage.SpinUpNow(1);
    FakeEntry e; e.value = 42;
    ASSERT_TRUE(stage.Enqueue(e));
    ASSERT_EQ(1u, stage.QueueCount());
    stage.OnWorldGenerationFailed();
    EXPECT_EQ(0u, stage.QueueCount());
}

TEST_F(WorldStepStageBaseTest, RestoreWithReadyRecordClearsTheMutationQueue)
{
    stage.SpinUpNow(1);
    FakeEntry e; e.value = 42;
    ASSERT_TRUE(stage.Enqueue(e));
    ASSERT_EQ(1u, stage.QueueCount());
    // Restore a record
    Json::Value record(Json::objectValue);
    record["ready"] = true;
    record["width"] = static_cast<Json::UInt>(stage.GetWorld().width);
    record["height"] = static_cast<Json::UInt>(stage.GetWorld().height);
    record["sim_value"] = 100;
    stage.Restore(record);
    EXPECT_EQ(0u, stage.QueueCount());
}

TEST_F(WorldStepStageBaseTest, RestoreWithNotReadyRecordClearsTheMutationQueue)
{
    stage.SpinUpNow(1);
    FakeEntry e; e.value = 42;
    ASSERT_TRUE(stage.Enqueue(e));
    ASSERT_EQ(1u, stage.QueueCount());
    // Restore a not-ready record
    Json::Value record(Json::objectValue);
    record["ready"] = false;
    stage.Restore(record);
    EXPECT_EQ(0u, stage.QueueCount());
}

TEST_F(WorldStepStageBaseTest, RestoreWithNotReadyRecordOverALiveActiveSimLeavesItUntouched)
{
    stage.SpinUpNow(1);
    stage.Capture(5);
    stage.Run(exec);
    stage.Commit();
    ASSERT_TRUE(stage.HasActive());
    ASSERT_TRUE(stage.IsReady());
    hooks.log.Clear();
    Json::Value record(Json::objectValue);
    record["ready"] = false;
    EXPECT_EQ(RestoreResult::kNotReady, stage.Restore(record));
    EXPECT_FALSE(stage.SpinUpRunning()) << "no spin-up over a live sim";
    EXPECT_TRUE(stage.HasActive());
    EXPECT_TRUE(stage.IsReady());
    stage.Update();
    EXPECT_FALSE(stage.HasPending()) << "nothing to promote over the live sim";
    EXPECT_EQ(1u, stage.TargetRevision());
    EXPECT_TRUE(stage.IsReadyForRevision(1));
}

TEST_F(WorldStepStageBaseTest, RestoreWithNotReadyRecordOverALivePendingSimLeavesItUntouched)
{
    stage.SpinUpNow(1);
    ASSERT_TRUE(stage.HasPending());
    Json::Value record(Json::objectValue);
    record["ready"] = false;
    EXPECT_EQ(RestoreResult::kNotReady, stage.Restore(record));
    EXPECT_FALSE(stage.SpinUpRunning());
    EXPECT_TRUE(stage.HasPending());
    EXPECT_TRUE(stage.IsReady());
}

TEST_F(WorldStepStageBaseTest, AfterRestoreAReAnnounceOfTheSameRevisionDoesNotClearTheQueue)
{
    // Spin up revision 1
    WorldView w; w.revision = 1; w.present = true; w.width = 10; w.height = 10;
    stage.OnWorldGenerationComplete(w);
    stage.RunJobNow(1, stage.VisitGeneration(), w);
    stage.Update();
    // Restore a record for revision 1
    Json::Value record(Json::objectValue);
    record["ready"] = true;
    record["width"] = static_cast<Json::UInt>(w.width);
    record["height"] = static_cast<Json::UInt>(w.height);
    record["sim_value"] = 100;
    ASSERT_EQ(RestoreResult::kApplied, stage.Restore(record));
    // Queue an entry
    FakeEntry e; e.value = 42;
    ASSERT_TRUE(stage.Enqueue(e));
    ASSERT_EQ(1u, stage.QueueCount());
    // Re-announce the same revision (restore step 7)
    stage.OnWorldGenerationComplete(w);
    // The queue should NOT be cleared
    EXPECT_EQ(1u, stage.QueueCount());
    // And the entry should be applied at the next Capture
    hooks.log.Clear();
    hooks.appliedCount = 0;
    stage.Capture(10);
    EXPECT_EQ(1u, hooks.appliedCount);
    EXPECT_EQ(42, hooks.applied[0]);
}

TEST_F(WorldStepStageBaseTest, StopJoinsAJobInFlightBeforeTheSimIsDestroyed)
{
    const int live = FakeSim::sLive;
    stage.manualJobs = false;                          // real worker thread
    hooks.blockInit = true;
    WorldView w; w.revision = 1; w.present = true;
    stage.OnWorldGenerationComplete(w);
    for (int i = 0; i < 2000 && !hooks.initEntered; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
    ASSERT_TRUE(hooks.initEntered);
    EXPECT_FALSE(hooks.initExited);
    std::thread releaser([this]()
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        hooks.releaseInit = true;
    });
    stage.Stop();                                      // must wait for the job
    releaser.join();
    EXPECT_TRUE(hooks.initExited);
    EXPECT_EQ(live, FakeSim::sLive);                   // the job's sim did not leak or outlive Stop
    EXPECT_FALSE(stage.HasPending());
}

// ----- kit task 12: hooks, one test per difference-table row -----------------------------------------

TEST_F(WorldStepStageBaseTest, ExtraReadyFalseKeepsTheStageNotReady)
{
    stage.SpinUpNow(1);
    ASSERT_TRUE(stage.IsReady());
    hooks.extraReady = false;
    EXPECT_FALSE(stage.IsReady());
    hooks.extraReady = true;
    EXPECT_TRUE(stage.IsReady());
}

TEST_F(WorldStepStageBaseTest, LatchInputsFalseInvalidatesTheStepSoRunAndPublishAreSkipped)
{
    stage.SpinUpNow(1);
    hooks.latchOk = false;
    hooks.log.Clear();
    FullStep(9);
    EXPECT_EQ(0u, hooks.publishCount);
    for (uint32_t i = 0; i < hooks.log.Count(); ++i)
    {
        EXPECT_STRNE("RunStep", hooks.log.At(i));
        EXPECT_STRNE("PublishCommit", hooks.log.At(i));
    }
    EXPECT_EQ(1u, Sink().discardLogs);
}

TEST_F(WorldStepStageBaseTest, InitialiseSimCauseCodeAndTextComeFromTheSystem)
{
    hooks.initFails = true;
    stage.SpinUpNow(1);
    EXPECT_EQ(1u, stage.GetCauseCode());
    EXPECT_TRUE(stage.GetHealth().reason == Dia::Core::StringCRC(FakeCauseText(stage.GetCauseCode())));
    // A later good world clears the failure.
    hooks.initFails = false;
    stage.SpinUpNow(2);
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kOK, stage.GetHealth().status);
    EXPECT_TRUE(stage.IsReady());
}

TEST_F(WorldStepStageBaseTest, StartExtraAndStopExtraAreEachCalledOnce)
{
    unsigned starts = 0;
    for (uint32_t i = 0; i < hooks.log.Count(); ++i) { starts += strcmp(hooks.log.At(i), "OnStartExtra") == 0 ? 1u : 0u; }
    EXPECT_EQ(1u, starts);                              // Start ran in SetUp
    stage.Start();                                      // already started: no second call
    unsigned startsAfter = 0;
    for (uint32_t i = 0; i < hooks.log.Count(); ++i) { startsAfter += strcmp(hooks.log.At(i), "OnStartExtra") == 0 ? 1u : 0u; }
    EXPECT_EQ(1u, startsAfter);
    stage.Stop();
    stage.Stop();
    unsigned stops = 0;
    for (uint32_t i = 0; i < hooks.log.Count(); ++i) { stops += strcmp(hooks.log.At(i), "OnStopExtra") == 0 ? 1u : 0u; }
    EXPECT_EQ(1u, stops);
}

// ----- kit task 13: ApplyEntry / RunStep / PublishCommit over two steps -------------------------------

TEST_F(WorldStepStageBaseTest, TwoStepsGiveTheHandComputedStateAndAnEntryEnqueuedMidRunWaitsForTheNextCapture)
{
    // Fake rules: ApplyEntry adds e.value; RunStep does value = value * 2 + latch(key); sim starts at 0.
    stage.SpinUpNow(1);
    FakeEntry first; first.value = 3;
    stage.Enqueue(first);
    hooks.onRun = [this]() { FakeEntry mid; mid.value = 100; stage.Enqueue(mid); };

    FullStep(10);                                       // (0 + 3) * 2 + 10 = 16
    EXPECT_EQ(16, hooks.publishedValue);
    EXPECT_EQ(10u, hooks.publishedDay);
    EXPECT_EQ(1u, hooks.appliedCount);                  // the mid-Run entry is not applied yet
    EXPECT_EQ(1u, stage.QueueCount());

    hooks.onRun = nullptr;
    FullStep(20);                                       // (16 + 100) * 2 + 20 = 252
    EXPECT_EQ(2u, hooks.appliedCount);
    EXPECT_EQ(100, hooks.applied[1]);
    EXPECT_EQ(252, hooks.publishedValue);
    EXPECT_EQ(20u, hooks.publishedDay);
    EXPECT_EQ(2u, hooks.publishCount);
}

// ----- kit task 10: HoldGenerationToken --------------------------------------------------------------

TEST(HoldGenerationTokenTest, TakeThenDoubleReleaseReleasesOnce)
{
    FakeGenerationHold hold;
    HoldGenerationToken token(&hold);
    token.Take();
    token.Take();
    EXPECT_EQ(1u, hold.holds);
    EXPECT_TRUE(token.IsHeld());
    token.Release();
    token.Release();
    EXPECT_EQ(1u, hold.releases);
    EXPECT_FALSE(token.IsHeld());
}

TEST(HoldGenerationTokenTest, DestructorReleasesIfHeldAndNotIfReleased)
{
    FakeGenerationHold hold;
    { HoldGenerationToken token(&hold); token.Take(); }
    EXPECT_EQ(1u, hold.releases);
    { HoldGenerationToken token(&hold); token.Take(); token.Release(); }
    EXPECT_EQ(2u, hold.holds);
    EXPECT_EQ(2u, hold.releases);
}

TEST(HoldGenerationTokenTest, NeverTakenNeverReleases)
{
    FakeGenerationHold hold;
    { HoldGenerationToken token(&hold); token.Release(); }
    EXPECT_EQ(0u, hold.releases);
    HoldGenerationToken noHost;
    noHost.Take();
    EXPECT_FALSE(noHost.IsHeld());
}

TEST(HoldGenerationTokenTest, MoveTransfersOwnershipSoReleaseHappensOnce)
{
    FakeGenerationHold hold;
    {
        HoldGenerationToken a(&hold);
        a.Take();
        HoldGenerationToken b(static_cast<HoldGenerationToken&&>(a));
        EXPECT_FALSE(a.IsHeld());
        EXPECT_TRUE(b.IsHeld());
        a.Release();
        EXPECT_EQ(0u, hold.releases);
        HoldGenerationToken c;
        c = static_cast<HoldGenerationToken&&>(b);
        EXPECT_TRUE(c.IsHeld());
    }
    EXPECT_EQ(1u, hold.holds);
    EXPECT_EQ(1u, hold.releases);
}

}  // namespace Testing
}  // namespace WorldStep
}  // namespace CoW
