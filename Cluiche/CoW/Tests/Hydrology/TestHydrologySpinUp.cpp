// Hydrology F3 Task 18: alone spin-up and seed-only start through the stage (ACs 10, 11, 12 smoke, 13a module half, 13b, 18, 67, 69).
#include "HydrologyStageTestFixture.h"
#include <DraoiHexWorldHydrology/HydrologyRunner.h>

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
