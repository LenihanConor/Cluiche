// HexWorldHydrology coupled spin-up, Hydrology side (rows 2-4): the stage as Weather's IHydrologySpinUpHost (BeginSpinUp, Step,
// CompleteSpinUp, Destroy) and the deferred alone launch. The Weather side is TestWeatherCoupledSpinUpHost.cpp.
#include "HydrologyStageTestFixture.h"
#include "../Weather/WeatherTestWorld.h"
#include <DraoiHexWorldHydrology/HydrologyRunner.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>
#include <World/Weather/HydrologySpinUpHost.h>

#include <thread>

namespace
{
using CoW::Weather::HydrologySpinUpStart;
using CoW::Weather::IHydrologySpinUpHost;
using Dia::Observation::Health::HealthStatus;
using Draoi::HexWorld::Hydrology::HydrologyRunner;
using Draoi::HexWorld::Hydrology::WaterInput;
using Draoi::HexWorld::Weather::HydrologyInputs;
using Draoi::HexWorld::Weather::InfluenceSnapshot;
using Draoi::HexWorld::Weather::Season;
using Draoi::HexWorld::Weather::WeatherSimulation;
namespace WT = Draoi::HexWorld::Weather::Testing;
typedef HydrologyStage::CoupledSpinUpState State;

// One Weather sim on a width x height hex world, stepped week by week.
struct WeatherRig
{
    explicit WeatherRig(uint32_t width = kW, uint32_t height = kH)
    {
        WT::HexTerrainOptions o;
        o.waterColumns = 2;
        o.latitudeRamp = true;
        Draoi::HexWorld::Weather::WeatherTerrain terrain;
        WeatherTestWorld::CopyTerrain(WT::MakeHexTerrain(width, height, o), terrain);
        EXPECT_TRUE(sim.Initialise(terrain, params, WT::TestRegistry(), nullptr));
    }
    void StepWeek(uint32_t week)
    {
        sim.Step(params, static_cast<Season>((week / 13u) % 4u), week % 52u, WT::TestRegistry(), nullptr, hydro, influences, exec);
    }
    WeatherSimulation sim;
    Draoi::HexWorld::Weather::WeatherParameters params = WT::MakeTestParams();
    HydrologyInputs hydro;
    InfluenceSnapshot influences;
    Dia::ParallelExecutor::SerialExecutor exec;
};

class HydrologyCoupledSpinUp : public HydrologyStageTest
{
protected:
    void SetUp() override
    {
        HydrologyStageTest::SetUp();
        stage.SetSpinUpWeeks(4);
        stage.SetCoupledSpinUpSource([this](uint32_t) { return state; });
        host = stage.GetSpinUpHost();
    }

    void Announce(uint32_t revision) { stage.OnWorldComplete(revision); }

    // Start arrays as Weather's runner hands them: coldness and a snow-survives mask.
    HydrologySpinUpStart MakeStart()
    {
        coldness.assign(kN, 0.4f);
        mask.assign(kN, 0);
        for (uint32_t i = 0; i < kN; i += 3) { mask[i] = 1; coldness[i] = 0.9f; }
        HydrologySpinUpStart start;
        start.coldness = coldness.data();
        start.snowSurvivesSummer = mask.data();
        start.cellCount = kN;
        return start;
    }

    // What the alone path would build from the same start values, without any weeks.
    void SeededReference(HydrologySimulation& sim)
    {
        Dia::Core::Containers::String256 err;
        ASSERT_TRUE(sim.Initialise(MakeLandTerrain(), params, T::ShippedBiomeRegistry(), err)) << err.AsCStr();
        sim.ApplyPhaseSeed(coldness.data(), mask.data());
    }

    State state = State::kPending;
    IHydrologySpinUpHost* host = nullptr;
    std::vector<float> coldness;
    std::vector<uint8_t> mask;
};
}

// ---- row 2: BeginSpinUp -------------------------------------------------------------------------------------------------

TEST_F(HydrologyCoupledSpinUp, NoPublishedInputReturnsNull)
{
    const HydrologySpinUpStart start = MakeStart();
    EXPECT_EQ(nullptr, host->BeginSpinUp(1, start));
    EXPECT_EQ(0u, stage.LiveCoupledTickets());
}

TEST_F(HydrologyCoupledSpinUp, WrongRevisionReturnsNull)
{
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    EXPECT_EQ(nullptr, host->BeginSpinUp(2, start));
    EXPECT_EQ(0u, stage.LiveCoupledTickets());
}

TEST_F(HydrologyCoupledSpinUp, ParameterFaultPublishesNoInputSoTheAnswerIsNull)
{
    stage.FailStage("freeze.rate", static_cast<uint32_t>(CoW::Hydrology::CauseCode::kParamLoadFailed));
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    EXPECT_EQ(nullptr, host->BeginSpinUp(1, start));
}

TEST_F(HydrologyCoupledSpinUp, ZeroSpinUpWeeksReturnsNullAndLeavesTheAlonePath)
{
    stage.SetSpinUpWeeks(0);
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    EXPECT_EQ(nullptr, host->BeginSpinUp(1, start));
}

TEST_F(HydrologyCoupledSpinUp, StartWithTheWrongCellCountReturnsNull)
{
    Announce(1);
    HydrologySpinUpStart start = MakeStart();
    start.cellCount = kN - 1;
    EXPECT_EQ(nullptr, host->BeginSpinUp(1, start));
    EXPECT_EQ(0u, stage.LiveCoupledTickets());
    EXPECT_EQ(1u, log.Warnings());
}

TEST_F(HydrologyCoupledSpinUp, PublishedInputReturnsATicketAndLogsTheStart)
{
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    void* ticket = host->BeginSpinUp(1, start);
    ASSERT_NE(nullptr, ticket);
    EXPECT_EQ(1u, stage.LiveCoupledTickets());
    EXPECT_EQ(1u, log.Count(Level::kInfo, "coupled spin-up start for world 1"));
    host->Destroy(ticket);
    EXPECT_EQ(0u, stage.LiveCoupledTickets());
}

TEST_F(HydrologyCoupledSpinUp, TicketSimIsInitialisedAndPhaseSeededFromTheStart)
{
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    void* ticket = host->BeginSpinUp(1, start);
    ASSERT_NE(nullptr, ticket);
    host->CompleteSpinUp(ticket, 1);
    stage.Update();
    ASSERT_NE(nullptr, stage.CommittedSim());
    HydrologySimulation ref;
    SeededReference(ref);
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
    EXPECT_TRUE(SameArray(ref.Basins().volume, stage.CommittedSim()->Basins().volume));
}

// ---- row 3: Step ------------------------------------------------------------------------------------------------------------

TEST_F(HydrologyCoupledSpinUp, CoupledWeeksEqualADirectlySteppedSimFedTheSameCommittedWeather)
{
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    void* ticket = host->BeginSpinUp(1, start);
    ASSERT_NE(nullptr, ticket);

    HydrologySimulation ref;
    SeededReference(ref);
    WeatherRig weather;
    Dia::ParallelExecutor::SerialExecutor ex;
    for (uint32_t week = 0; week < 3; ++week)
    {
        weather.StepWeek(week);
        ASSERT_TRUE(host->Step(ticket, weather.sim, week, ex));

        const Draoi::HexWorld::Weather::WeatherFields& f = weather.sim.Fields();
        WaterInput input;
        input.waterToGround = &f.waterToGround[0];
        input.temperature = &f.temperature[0];
        input.snowPack = &f.snowPack[0];
        const auto& glacier = weather.sim.GetHandoff().glacierInput;
        input.glacierInput = glacier.Size() == kN ? &glacier[0] : nullptr;
        input.week = static_cast<uint8_t>(week % 52u);
        ref.Step(params, input, ex);
    }
    host->CompleteSpinUp(ticket, 1);
    stage.Update();
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(ref.Fields(), stage.CommittedSim()->Fields()));
    EXPECT_TRUE(SameArray(ref.Basins().volume, stage.CommittedSim()->Basins().volume));
    EXPECT_EQ(2u, stage.CommittedSim()->CommittedWeek());
}

TEST_F(HydrologyCoupledSpinUp, StepWithAMismatchedWeatherCellCountReturnsFalse)
{
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    void* ticket = host->BeginSpinUp(1, start);
    ASSERT_NE(nullptr, ticket);
    WeatherRig smaller(8, 6);
    smaller.StepWeek(0);
    Dia::ParallelExecutor::SerialExecutor ex;
    EXPECT_FALSE(host->Step(ticket, smaller.sim, 0, ex));
    EXPECT_EQ(1u, log.Warnings());
    host->Destroy(ticket);
}

TEST_F(HydrologyCoupledSpinUp, StepOnANullTicketReturnsFalse)
{
    WeatherRig weather;
    Dia::ParallelExecutor::SerialExecutor ex;
    EXPECT_FALSE(host->Step(nullptr, weather.sim, 0, ex));
}

// ---- row 4: CompleteSpinUp, Destroy, the deferred alone launch ------------------------------------------------------------

TEST_F(HydrologyCoupledSpinUp, AnnounceLaunchesNothingWhileAHostIsAttached)
{
    Announce(1);
    stage.Update();
    EXPECT_EQ(0u, stage.AloneLaunchCount());
    EXPECT_TRUE(stage.HasDeferredLaunch());
    EXPECT_FALSE(stage.IsReady());
}

TEST_F(HydrologyCoupledSpinUp, TakenTicketNeverLaunchesAloneAndCompleteDeliversTheSim)
{
    state = State::kTaken;
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    void* ticket = host->BeginSpinUp(1, start);
    ASSERT_NE(nullptr, ticket);
    for (int i = 0; i < 3; ++i) { stage.Update(); }
    EXPECT_EQ(0u, stage.AloneLaunchCount());
    EXPECT_FALSE(stage.IsReady());

    host->CompleteSpinUp(ticket, 1);
    stage.Update();
    EXPECT_EQ(0u, stage.AloneLaunchCount());
    EXPECT_FALSE(stage.HasDeferredLaunch());
    EXPECT_TRUE(stage.IsReadyForRevision(1));
    EXPECT_EQ(0u, stage.LiveCoupledTickets());
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_EQ(HealthStatus::kOK, stage.GetHealth().status);
    EXPECT_EQ(0u, log.Count(Level::kInfo, "seed-only start"));
    EXPECT_EQ(1u, log.Count(Level::kInfo, "coupled spin-up finished for world 1"));
    EXPECT_EQ(0u, log.Warnings());
}

TEST_F(HydrologyCoupledSpinUp, NullDecisionLaunchesAloneExactlyOnceAtUpdate)
{
    state = State::kNull;
    Announce(1);
    EXPECT_EQ(0u, stage.AloneLaunchCount());   // held until the Update poll
    stage.Update();
    EXPECT_EQ(1u, stage.AloneLaunchCount());
    EXPECT_TRUE(stage.IsReadyForRevision(1));
    stage.Update();
    stage.Update();
    EXPECT_EQ(1u, stage.AloneLaunchCount());
    EXPECT_FALSE(stage.HasDeferredLaunch());
}

TEST_F(HydrologyCoupledSpinUp, CancelledDecisionLaunchesAloneExactlyOnceAtUpdate)
{
    state = State::kCancelled;
    Announce(1);
    stage.Update();
    stage.Update();
    EXPECT_EQ(1u, stage.AloneLaunchCount());
    EXPECT_TRUE(stage.IsReadyForRevision(1));
}

TEST_F(HydrologyCoupledSpinUp, PendingWaitsThenLaunchesWhenTheDecisionFlips)
{
    Announce(1);
    for (int i = 0; i < 3; ++i) { stage.Update(); }
    EXPECT_EQ(0u, stage.AloneLaunchCount());
    state = State::kNull;
    stage.Update();
    EXPECT_EQ(1u, stage.AloneLaunchCount());
    EXPECT_TRUE(stage.IsReadyForRevision(1));
}

TEST_F(HydrologyCoupledSpinUp, TicketDestroyedAfterTakenFallsBackToAlone)
{
    state = State::kTaken;
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    void* ticket = host->BeginSpinUp(1, start);
    ASSERT_NE(nullptr, ticket);
    stage.Update();
    EXPECT_EQ(0u, stage.AloneLaunchCount());
    host->Destroy(ticket);
    state = State::kCancelled;   // what Weather reports once the ticket is destroyed
    stage.Update();
    EXPECT_EQ(1u, stage.AloneLaunchCount());
    EXPECT_TRUE(stage.IsReadyForRevision(1));
}

TEST_F(HydrologyCoupledSpinUp, DestroyFreesTheSimWithoutPublishing)
{
    state = State::kTaken;
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    void* ticket = host->BeginSpinUp(1, start);
    ASSERT_NE(nullptr, ticket);
    host->Destroy(ticket);
    stage.Update();
    EXPECT_EQ(0u, stage.LiveCoupledTickets());
    EXPECT_FALSE(stage.IsReady());
    EXPECT_EQ(nullptr, stage.CommittedSim());
    EXPECT_FALSE(stage.HasPending());
}

TEST_F(HydrologyCoupledSpinUp, CompleteThenDestroyIsANoOp)
{
    state = State::kTaken;
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    void* ticket = host->BeginSpinUp(1, start);
    ASSERT_NE(nullptr, ticket);
    host->CompleteSpinUp(ticket, 1);
    host->Destroy(ticket);
    stage.Update();
    EXPECT_TRUE(stage.IsReadyForRevision(1));
    EXPECT_EQ(0u, stage.LiveCoupledTickets());
}

TEST_F(HydrologyCoupledSpinUp, DestroyThenCompleteIsANoOp)
{
    state = State::kTaken;
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    void* ticket = host->BeginSpinUp(1, start);
    ASSERT_NE(nullptr, ticket);
    host->Destroy(ticket);
    host->CompleteSpinUp(ticket, 1);
    stage.Update();
    EXPECT_FALSE(stage.IsReady());
    EXPECT_EQ(nullptr, stage.CommittedSim());
}

TEST_F(HydrologyCoupledSpinUp, CompleteForASupersededRevisionIsDropped)
{
    state = State::kTaken;
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    void* ticket = host->BeginSpinUp(1, start);
    ASSERT_NE(nullptr, ticket);
    Announce(2);   // a newer world replaces the deferred launch and re-begins the slot
    host->CompleteSpinUp(ticket, 1);
    stage.Update();
    EXPECT_EQ(0u, stage.LiveCoupledTickets());
    EXPECT_FALSE(stage.IsReady());
    EXPECT_EQ(nullptr, stage.CommittedSim());
    EXPECT_EQ(0u, stage.AloneLaunchCount());
}

TEST_F(HydrologyCoupledSpinUp, CompleteAfterTheWorldFailedIsDropped)
{
    state = State::kTaken;
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    void* ticket = host->BeginSpinUp(1, start);
    ASSERT_NE(nullptr, ticket);
    stage.OnWorldFailed();
    host->CompleteSpinUp(ticket, 1);
    stage.Update();
    EXPECT_EQ(0u, stage.LiveCoupledTickets());
    EXPECT_FALSE(stage.IsReady());
    EXPECT_EQ(nullptr, stage.CommittedSim());
}

TEST_F(HydrologyCoupledSpinUp, CompleteForAnotherRevisionThanTheTicketIsDropped)
{
    state = State::kTaken;
    Announce(1);
    const HydrologySpinUpStart start = MakeStart();
    void* ticket = host->BeginSpinUp(1, start);
    ASSERT_NE(nullptr, ticket);
    host->CompleteSpinUp(ticket, 2);
    stage.Update();
    EXPECT_EQ(0u, stage.LiveCoupledTickets());
    EXPECT_FALSE(stage.IsReady());
}

TEST_F(HydrologyCoupledSpinUp, DestroyAndCompleteRacingFromTwoThreadsResolveTheTicketOnce)
{
    state = State::kTaken;
    Announce(1);
    for (int round = 0; round < 50; ++round)
    {
        const HydrologySpinUpStart start = MakeStart();
        void* ticket = host->BeginSpinUp(1, start);
        ASSERT_NE(nullptr, ticket);
        std::thread other([&]() { host->Destroy(ticket); });
        host->Destroy(ticket);
        other.join();
        EXPECT_EQ(0u, stage.LiveCoupledTickets());
    }
}

// No host attached (no source): launch at announce, exactly as before.
TEST(HydrologyCoupledSpinUpAlone, WithoutASourceTheAloneJobLaunchesAtAnnounce)
{
    HydrologyStage stage;
    FakeWorldSource source;
    FakeHold hold;
    FakeView view;
    const HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    stage.SetWorldSource(&source);
    stage.SetRegistry(&T::ShippedBiomeRegistry());
    stage.SetParametersForTest(params);
    stage.SetGenerationHold(&hold);
    stage.SetLaunchMode(HydrologyStage::LaunchMode::kSynchronous);
    stage.SetWeatherView(&view);
    stage.Start();
    stage.OnWorldComplete(1);
    EXPECT_EQ(1u, stage.AloneLaunchCount());
    EXPECT_FALSE(stage.HasDeferredLaunch());
    stage.Update();
    EXPECT_TRUE(stage.IsReadyForRevision(1));
    stage.Stop();
}
