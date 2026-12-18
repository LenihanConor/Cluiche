// Hydrology F3 Task 16: HydrologyModule wiring (ACs 3, 4 wiring half, 19, 56, 57). The module is driven headless through its
// test seam (no ProcessingUnit), as WeatherModule's tests do.
#include <World/Hydrology/HydrologyModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <World/Weather/WeatherModule.h>
#include "HydrologyStageTestFixture.h"
#include "../WorldStep/WorldStepTestRig.h"
#include <DiaMessageBus/Bus.h>
#include <DiaObservation/Metric/Counter.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <Shared/Debug/Testing/FakeSimCommandHost.h>
#include <Shared/WorldSimNames.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <World/Hydrology/HydrologyMessages.h>
#include <World/Weather/WeatherMessages.h>
#include <World/WorldGen/WorldGenerationMessages.h>
#include "../Weather/WeatherTestWorld.h"

namespace
{
using Dia::ApplicationFlow::StartResult;
using Dia::Core::StringCRC;
using Dia::Observation::Health::HealthStatus;

class HydrologyProbe : public CoW::HydrologyModule
{
public:
    explicit HydrologyProbe(const StringCRC& id) : CoW::HydrologyModule(id) {}
    StartResult CallStart() { return DoStart(); }
    void CallConfigure(const char* json) { OnConfigure(json); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
    void CallUpdate()
    {
        Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false };
        DoUpdate(ctx);
    }
};

class WeatherProbe : public CoW::WeatherModule
{
public:
    explicit WeatherProbe(const StringCRC& id) : CoW::WeatherModule(id) {}
    StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
};

// Counts holds and releases; records how many bus handlers existed at the moment of the first release (AC 19).
struct CountingHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override { ++holds; }
    void Release() override
    {
        ++releases;
        if (bus != nullptr && handlersAtRelease == ~0u) { handlersAtRelease = bus->GetHandlerCount(); }
    }
    uint32_t holds = 0, releases = 0;
    uint32_t handlersAtRelease = ~0u;
    Dia::MessageBus::Bus* bus = nullptr;
};

class OneWeatherWorld : public CoW::Weather::IWeatherWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, Draoi::HexWorld::Weather::WeatherTerrain& terrain) override
    {
        Draoi::HexWorld::Weather::Testing::HexTerrainOptions o;
        o.waterColumns = 1;
        WeatherTestWorld::CopyTerrain(Draoi::HexWorld::Weather::Testing::MakeHexTerrain(6, 5, o), terrain);
        view.present = true;
        view.width = 6;
        view.height = 5;
        return true;
    }
};

struct WeatherHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override {}
    void Release() override {}
};

struct Rig
{
    explicit Rig(const char* order = "weather,hydro")
        : harness(WsTest::Config(order, 7, true))
        , module(StringCRC("HydrologyModule"))
        , fixed(kN)
    {
        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        bus.RegisterType<CoW::WorldGenerationFailed, 4>();
        bus.RegisterType<CoW::HydrologyUpdated, 4>();
        updates = bus.Subscribe<CoW::HydrologyUpdated>(StringCRC("HydrologyModuleTestWatcher"),
                                                       [this](const CoW::HydrologyUpdated& m) { ++updated; lastWeek = m.week; });
        hold.bus = &bus;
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
    ~Rig() { module.CallStop(); }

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
        auto& stage = module.GetStage();
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
        bus.Update();
    }

    WsTest::Harness harness;
    HydrologyProbe module;
    Dia::MessageBus::Bus bus;
    FakeWorldSource source;
    CountingHold hold;
    FixedWaterInput fixed;
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    Dia::ParallelExecutor::SerialExecutor exec;
    Dia::MessageBus::BusSubscriptionHandle updates;
    unsigned updated = 0;
    uint64_t lastWeek = 0;
};

struct FakeSink : public CoW::Hydrology::IWaterSinkProvider
{
    void AddSinks(uint64_t, const CoW::Hydrology::WaterSinkBuffers&) override {}
};
}

// AC 3
TEST(HydrologyModule, RegistersStageIdHydroInDoStartAndUnregistersInDoStop)
{
    Rig rig;
    WsTest::FakeStepStage probeStage{ StringCRC("hydro"), *new WsTest::CallLog() };   // leaked log is test-local
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_FALSE(rig.harness.module.RegisterStage(StringCRC("hydro"), probeStage));   // a duplicate proves the module owns the id

    rig.module.CallStop();
    EXPECT_TRUE(rig.harness.module.RegisterStage(StringCRC("hydro"), probeStage));
    rig.harness.module.UnregisterStage(StringCRC("hydro"));
}

// AC 3: no timer, no SimulationTick subscription: the only bus handlers are WorldGenerationComplete and Failed.
TEST(HydrologyModule, SubscribesToTheTwoWorldEventsOnlyNeverSimulationTick)
{
    Rig rig;
    const uint32_t before = rig.bus.GetHandlerCount();
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(before + 2u, rig.bus.GetHandlerCount());
    rig.module.CallStop();
    EXPECT_EQ(before, rig.bus.GetHandlerCount());
}

TEST(HydrologyModule, StartWithoutWorldStepHostIsLoadingNotCrash)
{
    HydrologyProbe module(StringCRC("HydrologyModule"));
    CoW::HydrologyModule::TestHosts hosts;   // worldStep null
    module.UseTestHosts(hosts);
    EXPECT_EQ(StartResult::kLoading, module.CallStart());
}

// AC 19 smoke
TEST(HydrologyModule, HoldsGenerationInDoStartAndReleasesOnlyAfterTheSubscriptionsExist)
{
    Rig rig;
    const uint32_t before = rig.bus.GetHandlerCount();
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(1u, rig.hold.holds);
    EXPECT_EQ(1u, rig.hold.releases);
    EXPECT_EQ(before + 2u, rig.hold.handlersAtRelease);   // released after both subscriptions were in place
    rig.module.CallStop();
    EXPECT_EQ(1u, rig.hold.releases);                    // Stop does not release a second time
}

TEST(HydrologyModule, WorldGenerationCompleteOnTheBusSpinsUpTheStageAndIsReadyForwards)
{
    Rig rig;
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_FALSE(rig.module.IsReady(5));
    rig.Announce(5);
    EXPECT_TRUE(rig.module.IsReady(5));
    EXPECT_FALSE(rig.module.IsReady(6));
    EXPECT_EQ(0u, rig.updated);   // spin-up never publishes HydrologyUpdated
}

// Task 21: a config fixed_input is built once the world size is known, with no explicit SetFixedInput call, and again on a re-visit.
TEST(HydrologyModule, ConfigFixedInputIsBuiltAtWorldIngestAndRebuiltEachVisit)
{
    Rig rig;
    rig.module.CallConfigure(R"({"spinup_weeks":2,"fixed_input":{"mode":"script","water_to_ground":[0.2,0.4],"temperature":[0.5,0.5]}})");
    ASSERT_TRUE(rig.module.ConfigOk());
    for (int visit = 0; visit < 2; ++visit)
    {
        rig.module.SetBiomeRegistry(&T::ShippedBiomeRegistry());   // a stop drops the borrowed registry
        ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
        const uint32_t revision = 5 + static_cast<uint32_t>(visit);
        rig.Announce(revision);
        EXPECT_TRUE(rig.module.IsReady(revision)) << "visit " << visit;
        rig.module.CallUpdate();
        EXPECT_EQ(HealthStatus::kOK, rig.module.GetStage().GetHealth().status) << "visit " << visit;
        rig.module.CallStop();
    }
}

TEST(HydrologyModule, WorldGenerationFailedOnTheBusMakesTheStageFailing)
{
    Rig rig;
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    ASSERT_TRUE(rig.module.IsReady(5));
    CoW::WorldGenerationFailed failed;
    ASSERT_TRUE(rig.bus.Broadcast(failed));
    rig.bus.Update();
    EXPECT_FALSE(rig.module.IsReady(5));
    EXPECT_EQ(HealthStatus::kFailing, rig.module.GetStage().GetHealth().status);
}

TEST(HydrologyModule, AnAppliedStepPublishesHydrologyUpdatedWithTheCommittedWeek)
{
    Rig rig;
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    ASSERT_TRUE(rig.module.IsReady(5));
    rig.Step(CoW::kDaysPerWeek * 3);
    EXPECT_EQ(1u, rig.updated);
    EXPECT_EQ(3u, rig.lastWeek);
}

TEST(HydrologyModule, DoUpdatePollsTheStageSoANoWaterInputFaultAppearsAndRecovers)
{
    Rig rig;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.module.CallUpdate();
    EXPECT_EQ(HealthStatus::kFailing, rig.module.GetStage().GetHealth().status);   // no view, no driver
    rig.module.SetFixedInput(rig.fixed);
    rig.module.CallUpdate();
    EXPECT_EQ(HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
}

TEST(HydrologyModule, ASidecarThatCannotBeReadFailsTheStageLoudlyAtStart)
{
    struct BadSource : public CoW::Hydrology::IHydrologySidecarSource
    {
        bool Read(std::string&, std::string& error) override { error = "cannot read (test)"; return false; }
    } bad;
    Rig rig;
    rig.module.SetFixedInput(rig.fixed);
    rig.module.SetSidecarSource(&bad);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(HealthStatus::kFailing, rig.module.GetStage().GetHealth().status);
    EXPECT_EQ(static_cast<uint32_t>(CoW::Hydrology::CauseCode::kParamLoadFailed), rig.module.GetStage().GetCauseCode());
    rig.Announce(5);
    EXPECT_FALSE(rig.module.IsReady(5));
}

TEST(HydrologyModule, SinkProvidersForwardToTheStageAndDoNotSurviveStop)
{
    Rig rig;
    FakeSink sink;
    ASSERT_TRUE(rig.module.RegisterSinkProvider(StringCRC("farm"), &sink));
    EXPECT_FALSE(rig.module.RegisterSinkProvider(StringCRC("farm"), &sink));
    EXPECT_EQ(1u, rig.module.GetStage().Sinks().ProviderCount());
    ASSERT_TRUE(rig.module.UnregisterSinkProvider(StringCRC("farm")));
    ASSERT_TRUE(rig.module.RegisterSinkProvider(StringCRC("farm"), &sink));
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.module.CallStop();
    EXPECT_EQ(0u, rig.module.GetStage().Sinks().ProviderCount());
}

// ---- AC 4 wiring half: with and without a WeatherModule ------------------------------------------------------------

namespace
{
struct WeatherRig
{
    WeatherRig() : weather(StringCRC("WeatherModule"))
    {
        CoW::WeatherModule::TestHosts hosts;
        hosts.worldStep = &rig.harness.module;
        hosts.worldSource = &source;
        hosts.generationHold = &hold;
        weather.UseTestHosts(hosts);
        weather.GetStage().SetRegistry(&Draoi::HexWorld::Weather::Testing::TestRegistry());
        weather.GetStage().SetParameters(Draoi::HexWorld::Weather::Testing::MakeTestParams());
        weather.GetStage().SetSpinupWeeks(4);
        weather.GetStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kSynchronous);
    }
    Rig rig;
    WeatherProbe weather;
    OneWeatherWorld source;
    WeatherHold hold;
};
}

TEST(HydrologyModule, WithAWeatherModuleTheProviderAndTheWeatherViewAreWiredAndClearedOnStop)
{
    WeatherRig w;
    CoW::HydrologyModule::TestHosts hosts;
    hosts.worldStep = &w.rig.harness.module;
    hosts.bus = &w.rig.bus;
    hosts.worldSource = &w.rig.source;
    hosts.generationHold = &w.rig.hold;
    hosts.weather = &w.weather;
    w.rig.module.UseTestHosts(hosts);
    ASSERT_EQ(StartResult::kReady, w.weather.CallStart());
    ASSERT_EQ(StartResult::kReady, w.rig.module.CallStart());

    EXPECT_NE(nullptr, w.weather.GetStage().GetHydrologyProvider());
    ASSERT_NE(nullptr, w.rig.module.GetWeatherView());
    w.rig.module.CallUpdate();
    EXPECT_EQ(HealthStatus::kOK, w.rig.module.GetStage().GetHealth().status);   // a view is a water input; not Degraded

    // The view reads the weather stage's working copy once a sim exists.
    CoW::Hydrology::WeatherWorkingPointers ptrs;
    EXPECT_FALSE(w.rig.module.GetWeatherView()->GetWorkingOutput(ptrs));   // no world announced yet
    CoW::WorldGenerationComplete msg;
    msg.worldRevision = 5;
    ASSERT_TRUE(w.rig.bus.Broadcast(msg));
    w.rig.bus.Update();
    w.weather.GetStage().OnWorldComplete(5);
    w.weather.GetStage().Update();
    ASSERT_TRUE(w.weather.GetStage().IsReadyForRevision(5));
    ASSERT_TRUE(w.rig.module.GetWeatherView()->GetWorkingOutput(ptrs));
    EXPECT_EQ(30u, ptrs.cellCount);
    EXPECT_NE(nullptr, ptrs.waterToGround);
    EXPECT_NE(nullptr, ptrs.temperature);
    EXPECT_NE(nullptr, ptrs.snowPack);
    EXPECT_NE(nullptr, ptrs.glacierInput);

    w.rig.module.CallStop();
    EXPECT_EQ(nullptr, w.weather.GetStage().GetHydrologyProvider());
    EXPECT_EQ(nullptr, w.rig.module.GetWeatherView());
    w.weather.CallStop();
}

// ---- coupled spin-up wiring (HexWorldHydrology coupled-spinup row 5) -------------------------------------------------------

namespace
{
// A Weather world the size of Hydrology's fake world (the coupled start must match its cell count).
class MatchingWeatherWorld : public CoW::Weather::IWeatherWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, Draoi::HexWorld::Weather::WeatherTerrain& terrain) override
    {
        Draoi::HexWorld::Weather::Testing::HexTerrainOptions o;
        o.waterColumns = 1;
        WeatherTestWorld::CopyTerrain(Draoi::HexWorld::Weather::Testing::MakeHexTerrain(kW, kH, o), terrain);
        view.present = true;
        view.width = kW;
        view.height = kH;
        return true;
    }
};

// Weather + Hydrology on one world-step harness. Hydrology is announced first by default (the bus order is not fixed; the
// other order is covered by the decision accessor, which is Pending until Weather announces).
struct CoupledRig
{
    CoupledRig()
    {
        CoW::HydrologyModule::TestHosts hosts;
        hosts.worldStep = &w.rig.harness.module;
        hosts.bus = &w.rig.bus;
        hosts.worldSource = &w.rig.source;
        hosts.generationHold = &w.rig.hold;
        hosts.weather = &w.weather;
        w.rig.module.UseTestHosts(hosts);
        w.rig.module.GetStage().SetSpinUpWeeks(4);
        CoW::WeatherModule::TestHosts weatherHosts;
        weatherHosts.worldStep = &w.rig.harness.module;
        weatherHosts.worldSource = &matching;
        weatherHosts.generationHold = &w.hold;
        w.weather.UseTestHosts(weatherHosts);
    }
    ~CoupledRig() { w.rig.module.CallStop(); w.weather.CallStop(); }
    HydrologyProbe& Hydro() { return w.rig.module; }
    CoW::Hydrology::HydrologyStage& HStage() { return w.rig.module.GetStage(); }
    CoW::Weather::WeatherStage& WStage() { return w.weather.GetStage(); }
    void UseSmallerWeatherWorld()
    {
        CoW::WeatherModule::TestHosts weatherHosts;
        weatherHosts.worldStep = &w.rig.harness.module;
        weatherHosts.worldSource = &w.source;   // 6x5, Hydrology's world is 10x8
        weatherHosts.generationHold = &w.hold;
        w.weather.UseTestHosts(weatherHosts);
    }
    void StartBoth()
    {
        ASSERT_EQ(StartResult::kReady, w.weather.CallStart());
        ASSERT_EQ(StartResult::kReady, w.rig.module.CallStart());
    }
    // Hydrology's announce (bus), then Weather's (its job runs inline and leaves its result in the slot).
    void AnnounceHydrology(uint32_t revision)
    {
        CoW::WorldGenerationComplete msg;
        msg.worldRevision = revision;
        ASSERT_TRUE(w.rig.bus.Broadcast(msg));
        w.rig.bus.Update();
    }
    WeatherRig w;
    MatchingWeatherWorld matching;
};
}

TEST(HydrologyModule, StartAttachesTheSpinUpHostToWeatherAndStopDetachesIt)
{
    CoupledRig c;
    EXPECT_EQ(nullptr, c.WStage().GetHydrologySpinUpHost());
    c.StartBoth();
    EXPECT_NE(nullptr, c.WStage().GetHydrologySpinUpHost());
    EXPECT_EQ(c.HStage().GetSpinUpHost(), c.WStage().GetHydrologySpinUpHost());
    c.Hydro().CallStop();
    EXPECT_EQ(nullptr, c.WStage().GetHydrologySpinUpHost());
}

TEST(HydrologyModule, EnterExitEnterReattachesTheHostAndLeavesNoTicketBehind)
{
    CoupledRig c;
    for (int visit = 0; visit < 2; ++visit)
    {
        c.Hydro().SetBiomeRegistry(&T::ShippedBiomeRegistry());
        if (visit == 0) { c.StartBoth(); }
        else { ASSERT_EQ(StartResult::kReady, c.Hydro().CallStart()); }
        EXPECT_EQ(c.HStage().GetSpinUpHost(), c.WStage().GetHydrologySpinUpHost()) << "visit " << visit;
        c.AnnounceHydrology(5 + static_cast<uint32_t>(visit));
        EXPECT_TRUE(c.HStage().HasDeferredLaunch()) << "visit " << visit;
        c.Hydro().CallStop();
        EXPECT_EQ(nullptr, c.WStage().GetHydrologySpinUpHost()) << "visit " << visit;
        EXPECT_FALSE(c.HStage().HasDeferredLaunch()) << "visit " << visit;
        EXPECT_EQ(0u, c.HStage().LiveCoupledTickets()) << "visit " << visit;
    }
}

TEST(HydrologyModule, WithoutAWeatherModuleNothingIsAttachedAndTheAloneJobLaunchesAtAnnounce)
{
    Rig rig;
    rig.module.GetStage().SetSpinUpWeeks(4);
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    EXPECT_EQ(1u, rig.module.GetStage().AloneLaunchCount());
    EXPECT_FALSE(rig.module.GetStage().HasDeferredLaunch());
    EXPECT_TRUE(rig.module.IsReady(5));
}

TEST(HydrologyModule, WithWeatherPresentTheAloneJobWaitsAndThePendingStateHasNoTimeout)
{
    CoupledRig c;
    c.StartBoth();
    c.AnnounceHydrology(5);   // Weather not announced yet: Pending, not a fallback case
    for (int i = 0; i < 5; ++i) { c.HStage().Update(); }
    EXPECT_EQ(0u, c.HStage().AloneLaunchCount());
    EXPECT_TRUE(c.HStage().HasDeferredLaunch());
    EXPECT_FALSE(c.Hydro().IsReady(5));
}

TEST(HydrologyModule, TheCoupledResultLandsWithoutAnAloneJobAndHydrologyIsHealthy)
{
    CoupledRig c;
    c.StartBoth();
    c.AnnounceHydrology(5);
    c.WStage().OnWorldComplete(5);   // with a host attached Weather's launch waits for its next Update
    EXPECT_TRUE(c.WStage().HasDeferredLaunch());
    EXPECT_EQ(CoW::Weather::CoupledDecision::kPending, c.WStage().CoupledSpinUpDecision(5));
    c.WStage().Update();   // the job runs inline: it asks Hydrology's host for a ticket, and its result is accepted in this poll
    EXPECT_EQ(CoW::Weather::CoupledDecision::kTaken, c.WStage().CoupledSpinUpDecision(5));
    c.HStage().Update();   // Taken: never launches alone
    ASSERT_TRUE(c.WStage().IsReadyForRevision(5));
    EXPECT_TRUE(c.Hydro().IsReady(5));
    EXPECT_EQ(0u, c.HStage().AloneLaunchCount());
    EXPECT_FALSE(c.HStage().HasDeferredLaunch());
    EXPECT_EQ(0u, c.HStage().LiveCoupledTickets());
    EXPECT_EQ(HealthStatus::kOK, c.HStage().GetHealth().status);
}

TEST(HydrologyModule, ANullDecisionFromWeatherLaunchesHydrologyAloneOnce)
{
    CoupledRig c;
    c.UseSmallerWeatherWorld();   // a cell-count mismatch: the host declines, so Weather's decision is Null
    c.StartBoth();
    c.AnnounceHydrology(5);
    c.WStage().OnWorldComplete(5);
    c.WStage().Update();
    ASSERT_EQ(CoW::Weather::CoupledDecision::kNull, c.WStage().CoupledSpinUpDecision(5));
    c.HStage().Update();
    c.HStage().Update();
    EXPECT_EQ(1u, c.HStage().AloneLaunchCount());
    EXPECT_TRUE(c.Hydro().IsReady(5));
}

TEST(HydrologyModule, ACancelledDecisionFromWeatherLaunchesHydrologyAlone)
{
    CoupledRig c;
    c.StartBoth();
    c.AnnounceHydrology(5);
    c.WStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kManual);   // the result stays in the slot until Update
    c.WStage().OnWorldComplete(5);
    c.WStage().Update();   // the deferred launch queues its job
    ASSERT_TRUE(c.WStage().RunNextJob());
    ASSERT_EQ(CoW::Weather::CoupledDecision::kTaken, c.WStage().CoupledSpinUpDecision(5));
    c.WStage().OnWorldFailed();   // the result in the slot is dropped: the ticket is destroyed
    ASSERT_EQ(CoW::Weather::CoupledDecision::kCancelled, c.WStage().CoupledSpinUpDecision(5));
    c.HStage().Update();
    EXPECT_EQ(1u, c.HStage().AloneLaunchCount());
    EXPECT_EQ(0u, c.HStage().LiveCoupledTickets());
}

TEST(HydrologyModule, AFaultedWeatherStageFallsBackToTheAloneJob)
{
    CoupledRig c;
    c.StartBoth();
    c.AnnounceHydrology(5);
    c.HStage().Update();
    ASSERT_EQ(0u, c.HStage().AloneLaunchCount());   // Pending while Weather is healthy
    c.WStage().FailStage("test_fault", 1);
    c.HStage().Update();
    EXPECT_EQ(1u, c.HStage().AloneLaunchCount());
}

TEST(HydrologyModule, AStoppedWeatherStageFallsBackToTheAloneJob)
{
    CoupledRig c;
    c.StartBoth();
    c.AnnounceHydrology(5);
    c.HStage().Update();
    ASSERT_EQ(0u, c.HStage().AloneLaunchCount());
    c.w.weather.CallStop();
    c.HStage().Update();
    EXPECT_EQ(1u, c.HStage().AloneLaunchCount());
}

// ---- coupled spin-up row 8 edges, through the module rig -----------------------------------------------------------------------

namespace
{
// Delegates to Hydrology's real host; Step reports false from a chosen week (the host abandoning mid-run).
class AbandoningHost : public CoW::Weather::IHydrologySpinUpHost
{
public:
    void* BeginSpinUp(uint32_t revision, const CoW::Weather::HydrologySpinUpStart& start) override { return inner->BeginSpinUp(revision, start); }
    bool Step(void* ticket, const Draoi::HexWorld::Weather::WeatherSimulation& weather, uint32_t weekIndex,
              Dia::ParallelExecutor::IParallelExecutor& executor) override
    {
        ++steps;
        if (weekIndex >= abandonAtWeek) { return false; }
        return inner->Step(ticket, weather, weekIndex, executor);
    }
    void CompleteSpinUp(void* ticket, uint32_t revision) override { ++completes; inner->CompleteSpinUp(ticket, revision); }
    void Destroy(void* ticket) override { ++destroys; inner->Destroy(ticket); }
    CoW::Weather::IHydrologySpinUpHost* inner = nullptr;
    uint32_t abandonAtWeek = 2;
    uint32_t steps = 0, completes = 0, destroys = 0;
};
}

// Weather vanishes (the module reference resolves to null) while Hydrology waits on Pending: the coupling source answers Null
// and the alone job launches. Previously only a stopped or faulted Weather stage was covered.
TEST(HydrologyModule, AWeatherModuleThatVanishesWhileHydrologyWaitsFallsBackToTheAloneJob)
{
    CoupledRig c;
    c.StartBoth();
    c.AnnounceHydrology(5);
    c.HStage().Update();
    ASSERT_EQ(0u, c.HStage().AloneLaunchCount());   // Pending while Weather is there
    ASSERT_TRUE(c.HStage().HasDeferredLaunch());

    CoW::HydrologyModule::TestHosts gone;
    gone.worldStep = &c.w.rig.harness.module;
    gone.bus = &c.w.rig.bus;
    gone.worldSource = &c.w.rig.source;
    gone.generationHold = &c.w.rig.hold;
    gone.weather = nullptr;   // ResolveWeather() now returns null inside the coupling lambda
    c.Hydro().UseTestHosts(gone);
    c.HStage().Update();
    EXPECT_EQ(1u, c.HStage().AloneLaunchCount());
    EXPECT_FALSE(c.HStage().HasDeferredLaunch());
    EXPECT_TRUE(c.Hydro().IsReady(5));
    c.HStage().Update();
    EXPECT_EQ(1u, c.HStage().AloneLaunchCount());   // exactly once

    CoW::HydrologyModule::TestHosts back = gone;    // so the teardown can detach the host from the Weather stage
    back.weather = &c.w.weather;
    c.Hydro().UseTestHosts(back);
}

// Hydrology stops after Weather's job finished but before its result was accepted: the ticket is freed exactly once, the later
// CompleteSpinUp is dropped, nothing launches alone.
TEST(HydrologyModule, HydrologyStopWithATicketOutstandingFreesItAndTheLateCompletionIsDropped)
{
    CoupledRig c;
    c.StartBoth();
    c.AnnounceHydrology(5);
    c.WStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kManual);   // the result stays in the slot until Update
    c.WStage().OnWorldComplete(5);
    c.WStage().Update();
    ASSERT_TRUE(c.WStage().RunNextJob());
    ASSERT_EQ(CoW::Weather::CoupledDecision::kTaken, c.WStage().CoupledSpinUpDecision(5));
    ASSERT_EQ(1u, c.HStage().LiveCoupledTickets());

    c.Hydro().CallStop();
    EXPECT_EQ(nullptr, c.WStage().GetHydrologySpinUpHost());
    EXPECT_FALSE(c.HStage().HasDeferredLaunch());

    c.WStage().Update();   // accepts Weather's result: CompleteSpinUp reaches the stopped host
    EXPECT_EQ(0u, c.HStage().LiveCoupledTickets());
    EXPECT_EQ(0u, c.HStage().AloneLaunchCount());
    EXPECT_FALSE(c.HStage().HasDeferredLaunch());
    EXPECT_FALSE(c.HStage().IsReady());
    EXPECT_TRUE(c.WStage().IsReadyForRevision(5));   // Weather is unaffected
}

// Hydrology stops while Weather's job is mid-run (from inside its week callback): the job keeps stepping the live ticket, the
// host pointer it snapshotted stays valid, and the result is dropped at the accepting poll.
TEST(HydrologyModule, HydrologyStopWhileWeatherSpinsUpLeavesNoTicketAndNoDeferredLaunch)
{
    CoupledRig c;
    c.StartBoth();
    c.AnnounceHydrology(5);
    c.WStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kManual);
    bool stopped = false;
    uint32_t ticketsAtStop = 0;
    c.WStage().SetSpinUpWeekObserver([&](uint32_t) {
        if (stopped) { return; }
        stopped = true;
        ticketsAtStop = c.HStage().LiveCoupledTickets();
        c.Hydro().CallStop();
    });
    c.WStage().OnWorldComplete(5);
    c.WStage().Update();
    ASSERT_TRUE(c.WStage().RunNextJob());
    ASSERT_TRUE(stopped);
    EXPECT_EQ(1u, ticketsAtStop);
    EXPECT_EQ(nullptr, c.WStage().GetHydrologySpinUpHost());
    c.WStage().Update();
    EXPECT_EQ(0u, c.HStage().LiveCoupledTickets());
    EXPECT_EQ(0u, c.HStage().AloneLaunchCount());
    EXPECT_FALSE(c.HStage().HasDeferredLaunch());
    EXPECT_TRUE(c.WStage().IsReadyForRevision(5));
}

// A host that returns false from Step mid-run: Weather finishes alone, the ticket is destroyed once, and Hydrology falls back
// to its alone job for that revision and ends ready.
TEST(HydrologyModule, AHostThatAbandonsMidRunLetsHydrologyLaunchAloneAndEndReady)
{
    AbandoningHost wrapper;
    CoupledRig c;
    c.StartBoth();
    wrapper.inner = c.HStage().GetSpinUpHost();
    c.WStage().SetHydrologySpinUpHost(&wrapper);   // Weather snapshots this at the announce
    c.AnnounceHydrology(5);
    c.WStage().OnWorldComplete(5);
    c.WStage().Update();   // the job runs inline; Step is false from week 2
    EXPECT_EQ(CoW::Weather::CoupledDecision::kCancelled, c.WStage().CoupledSpinUpDecision(5));
    EXPECT_EQ(3u, wrapper.steps);          // weeks 0, 1, 2; nothing after the false
    EXPECT_EQ(1u, wrapper.destroys);
    EXPECT_EQ(0u, wrapper.completes);
    EXPECT_EQ(0u, c.HStage().LiveCoupledTickets());
    c.HStage().Update();
    c.HStage().Update();
    EXPECT_EQ(1u, c.HStage().AloneLaunchCount());
    EXPECT_TRUE(c.Hydro().IsReady(5));
    EXPECT_TRUE(c.WStage().IsReadyForRevision(5));
    EXPECT_EQ(HealthStatus::kOK, c.HStage().GetHealth().status);
    c.WStage().SetHydrologySpinUpHost(nullptr);   // before the wrapper goes
}

TEST(HydrologyModule, WithoutAWeatherModuleNeitherTheProviderNorTheViewIsSetAndTheModuleIsNotDegraded)
{
    Rig rig;
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(nullptr, rig.module.GetWeatherView());
    EXPECT_FALSE(rig.module.WeatherCoupled());
    rig.module.CallUpdate();
    EXPECT_EQ(HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
}

// ---- AC 56: enter, exit, enter ------------------------------------------------------------------------------------

TEST(HydrologyModule, EnterExitEnterLeavesNothingFromTheFirstVisit)
{
    Rig rig;
    FakeSink sink;
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_TRUE(rig.module.RegisterSinkProvider(StringCRC("farm"), &sink));
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    ASSERT_TRUE(rig.module.IsReady(5));
    ASSERT_TRUE(rig.module.GetStage().QueueBiomeChange(3, T::B("Biome.Grassland")));
    ASSERT_EQ(1u, rig.module.GetStage().QueueCount());

    rig.module.CallStop();
    // Stage registration is gone.
    WsTest::FakeStepStage probeStage{ StringCRC("hydro"), *new WsTest::CallLog() };
    EXPECT_TRUE(rig.harness.module.RegisterStage(StringCRC("hydro"), probeStage));
    rig.harness.module.UnregisterStage(StringCRC("hydro"));

    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(0u, rig.module.GetStage().QueueCount());                      // no queued mutation
    EXPECT_FALSE(rig.module.IsReady(5));                                    // no sim, no spin-up result
    EXPECT_EQ(nullptr, rig.module.GetStage().CommittedSim());
    EXPECT_FALSE(rig.module.GetStage().HasPending());                       // no pending sim
    EXPECT_FALSE(rig.module.GetStage().HasActive());
    EXPECT_EQ(0u, rig.module.GetStage().Sinks().ProviderCount());           // no sink provider
    EXPECT_EQ(nullptr, rig.module.GetWeatherView());                        // no view
    rig.module.CallUpdate();
    EXPECT_EQ(HealthStatus::kFailing, rig.module.GetStage().GetHealth().status);   // the driver did not survive either
    rig.Announce(5);
    EXPECT_FALSE(rig.module.IsReady(5));                                    // failing: no water input
}

// ---- AC 57 smoke: DoStop during a running own job ----------------------------------------------------------------

TEST(HydrologyModule, DoStopDuringARunningSpinUpJobCancelsAndJoinsWithoutACrash)
{
    Rig rig;
    rig.module.GetStage().SetLaunchMode(CoW::Hydrology::HydrologyStage::LaunchMode::kThread);
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    CoW::WorldGenerationComplete msg;
    msg.worldRevision = 5;
    ASSERT_TRUE(rig.bus.Broadcast(msg));
    rig.bus.Update();                // launches the own worker job; no Update, so its result is never consumed
    rig.module.CallStop();           // cancels and joins
    EXPECT_FALSE(rig.module.IsReady(5));
    EXPECT_FALSE(rig.module.GetStage().SpinUpRunning());
}

// ---- Task 27: observation wiring (metrics, health, commands) through the one commit observer ------------------------------
// ACs 29 to 31 at module level; the unit-level cases are in TestHydrologyObservation.cpp.

namespace
{
using CoW::Debug::Testing::FakeSimCommandHost;

void UseHosts(Rig& rig, FakeSimCommandHost* commandHost)
{
    CoW::HydrologyModule::TestHosts hosts;
    hosts.worldStep = &rig.harness.module;
    hosts.bus = &rig.bus;
    hosts.worldSource = &rig.source;
    hosts.generationHold = &rig.hold;
    hosts.commandHost = commandHost;
    rig.module.UseTestHosts(hosts);
}

Dia::Observation::Metric::Gauge* BalanceGauge()
{
    return Dia::Observation::Metric::MetricRegistry::Instance().FindGauge(
        StringCRC(CoW::World::MetricName(CoW::World::kHydro, "balance_error").c_str()));
}

struct CountingEventSink : public CoW::Hydrology::IHydrologyEventSink
{
    Dia::CellHistory::EmitResult Emit(const char*, uint32_t, const char*, const char*) override { ++count; return Dia::CellHistory::EmitResult::Ok; }
    uint32_t count = 0;
};
}

TEST(HydrologyModuleObservation, StartRegistersTheSixCommandsAndStopUnregistersThem)
{
    FakeSimCommandHost host;   // before the rig: the rig's stop unregisters through it
    Rig rig;
    UseHosts(rig, &host);
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(6u, host.regCount);
    EXPECT_TRUE(rig.module.CommandsRegistered());
    EXPECT_EQ(HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
    rig.module.CallStop();
    EXPECT_EQ(6u, host.unregCount);
    EXPECT_FALSE(rig.module.CommandsRegistered());
}

TEST(HydrologyModuleObservation, NoCommandHostMeansNoCommandsAndNoFault)
{
    Rig rig;
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_FALSE(rig.module.CommandsRegistered());
    EXPECT_EQ(HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
}

// AC 30: registration failure is Degraded naming the entry; a retry at the next world clears it
TEST(HydrologyModuleObservation, ARefusedRegistrationIsDegradedNamingTheEntryAndANewWorldRetries)
{
    FakeSimCommandHost host;   // before the rig: the rig's stop unregisters through it
    Rig rig;
    host.failOnNth = 2;
    UseHosts(rig, &host);
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_FALSE(rig.module.CommandsRegistered());
    EXPECT_EQ(HealthStatus::kDegraded, rig.module.GetStage().GetHealth().status);
    EXPECT_EQ(StringCRC("cow.hydro.basins"), rig.module.GetStage().GetHealth().reason);
    EXPECT_STREQ("cow.hydro.basins", rig.module.GetCommands().FailedEntryName());

    host.failOnNth = 0;
    rig.Announce(5);   // a new world re-attempts the registration
    EXPECT_TRUE(rig.module.CommandsRegistered());
    EXPECT_EQ(HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
}

// AC 29: written once per applied step from the committed totals; a discarded step writes nothing
TEST(HydrologyModuleObservation, TheBalanceGaugeIsWrittenOncePerAppliedStepAndNotByADiscardedOne)
{
    Rig rig;
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    ASSERT_TRUE(rig.module.IsReady(5));
    Dia::Observation::Metric::Gauge* gauge = BalanceGauge();
    ASSERT_NE(nullptr, gauge);

    gauge->Set(12345.0);
    rig.Step(CoW::kDaysPerWeek * 1);
    const double expected = std::fabs(rig.module.GetStage().CommittedSim()->LastTotals().error);
    EXPECT_DOUBLE_EQ(expected, gauge->Value());
    EXPECT_NE(12345.0, gauge->Value());

    gauge->Set(12345.0);
    auto& stage = rig.module.GetStage();
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(CoW::kDaysPerWeek * 2));
    stage.Run(rig.exec);
    stage.OnWorldComplete(6);   // the world changes mid-step: the step is discarded at Commit
    stage.Commit();
    EXPECT_DOUBLE_EQ(12345.0, gauge->Value());
}

TEST(HydrologyModuleObservation, OneAppliedStepRunsHistoryOnceAndHealthStaysOkOnACleanWeek)
{
    Rig rig;
    CountingEventSink sink;
    rig.module.GetHistoryEvents().SetEventSink(&sink);
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(CoW::kDaysPerWeek * 1);
    EXPECT_EQ(1u, rig.module.GetHistoryEvents().AppliedWeeks());
    rig.Step(CoW::kDaysPerWeek * 2);
    EXPECT_EQ(2u, rig.module.GetHistoryEvents().AppliedWeeks());
    EXPECT_EQ(HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
}

TEST(HydrologyModuleObservation, TheCommitObserverIsRemovedOnStop)
{
    Rig rig;
    CountingEventSink sink;
    rig.module.GetHistoryEvents().SetEventSink(&sink);
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(CoW::kDaysPerWeek * 1);
    ASSERT_EQ(1u, rig.module.GetHistoryEvents().AppliedWeeks());
    rig.module.CallStop();
    EXPECT_EQ(0u, rig.module.GetHistoryEvents().AppliedWeeks());   // reset on stop, not fed after it
}

// AC 30 at module level: a tolerance far below the pipeline's float noise makes the week a breach, then a generous one clears it
TEST(HydrologyModuleObservation, AnOverToleranceWeekIsDegradedAndTheConfiguredToleranceIsRead)
{
    Rig rig;
    rig.module.CallConfigure(R"({"hydro_events":{"balance_tolerance":1e-30}})");
    ASSERT_TRUE(rig.module.ConfigOk());
    EXPECT_FLOAT_EQ(1e-30f, rig.module.EventConfig().balanceTolerance);
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(CoW::kDaysPerWeek * 1);
    ASSERT_NE(0.0, rig.module.GetStage().CommittedSim()->LastTotals().error) << "the test needs a non-zero balance error";
    EXPECT_EQ(HealthStatus::kDegraded, rig.module.GetStage().GetHealth().status);
    EXPECT_EQ(StringCRC(CoW::Hydrology::kCauseBalanceOverTolerance), rig.module.GetStage().GetHealth().reason);
}

TEST(HydrologyModuleObservation, ABadHydroEventsKeyIsAConfigErrorNamingTheKey)
{
    HydrologyProbe module(StringCRC("HydrologyModule"));
    module.CallConfigure(R"({"hydro_events":{"balance_tolerance":-1}})");
    EXPECT_FALSE(module.ConfigOk());
    EXPECT_EQ("hydro_events.balance_tolerance", module.ConfigErrorKey());
}

// ---- Task 28: the debug card stats are published as a value copy through the stats sink ---------------------------------------
// Unit-level cases (the struct, the builder, AC 28 and AC 42) are the HydrologyDebugStats suite in TestHydrologyDebugDomain.cpp.

namespace
{
struct StatsRecorder
{
    void Attach(CoW::HydrologyModule& module)
    {
        module.SetStatsSink([this](const CoW::Hydrology::HydrologyDebugStats& s) { all.push_back(s); });
    }
    std::vector<CoW::Hydrology::HydrologyDebugStats> all;
};
}

TEST(HydrologyModuleStats, TheSinkGetsOneCommittedCopyPerAppliedStepMatchingTheCommittedTotals)
{
    StatsRecorder rec;   // before the rig: the rig's stop publishes once more
    Rig rig;
    rec.Attach(rig.module);
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    const size_t afterAnnounce = rec.all.size();
    ASSERT_GE(afterAnnounce, 1u);
    EXPECT_FALSE(rec.all.back().committed);   // a world was announced: nothing committed yet

    const unsigned weeks = 4;
    for (unsigned w = 1; w <= weeks; ++w)
    {
        rig.Step(CoW::kDaysPerWeek * w);
        ASSERT_EQ(afterAnnounce + w, rec.all.size()) << "exactly one publication per applied step";
        const CoW::Hydrology::HydrologyDebugStats& s = rec.all.back();
        const auto* sim = rig.module.GetStage().CommittedSim();
        ASSERT_NE(nullptr, sim);
        const CoW::Hydrology::WaterByStore expected = CoW::Hydrology::WaterByStore::FromTotals(sim->LastTotals());
        EXPECT_TRUE(s.committed);
        EXPECT_EQ(static_cast<uint64_t>(w), s.week);
        EXPECT_DOUBLE_EQ(expected.surface, s.water.surface);
        EXPECT_DOUBLE_EQ(expected.soil, s.water.soil);
        EXPECT_DOUBLE_EQ(expected.ground, s.water.ground);
        EXPECT_DOUBLE_EQ(expected.riverStore, s.water.riverStore);
        EXPECT_DOUBLE_EQ(expected.basins, s.water.basins);
        EXPECT_DOUBLE_EQ(expected.in, s.water.in);
        EXPECT_DOUBLE_EQ(expected.error, s.water.error);
        EXPECT_EQ(expected.largestTreeNodes, s.water.largestTreeNodes);
        EXPECT_EQ("fixed", s.inputSource);
        EXPECT_FALSE(s.successionKnown);
    }
}

TEST(HydrologyModuleStats, ADiscardedStepPublishesNothing)
{
    StatsRecorder rec;   // before the rig: the rig's stop publishes once more
    Rig rig;
    rec.Attach(rig.module);
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(CoW::kDaysPerWeek * 1);
    const size_t before = rec.all.size();
    auto& stage = rig.module.GetStage();
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(CoW::kDaysPerWeek * 2));
    stage.Run(rig.exec);
    stage.OnWorldComplete(6);   // the world changes mid-step: discarded at Commit
    stage.Commit();
    const size_t committedPublishes = [&]() {
        size_t n = 0;
        for (size_t i = before; i < rec.all.size(); ++i) { n += rec.all[i].committed ? 1u : 0u; }
        return n;
    }();
    EXPECT_EQ(0u, committedPublishes);
}

TEST(HydrologyModuleStats, StopPublishesAnUncommittedCopyAndNoSinkMeansNoPublication)
{
    StatsRecorder rec;   // before the rig: the rig's stop publishes once more
    Rig rig;
    rec.Attach(rig.module);
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(CoW::kDaysPerWeek * 1);
    ASSERT_TRUE(rec.all.back().committed);
    const size_t before = rec.all.size();
    rig.module.CallStop();
    ASSERT_EQ(before + 1, rec.all.size());
    EXPECT_FALSE(rec.all.back().committed);
    EXPECT_EQ(0u, rec.all.back().events.Total());

    rig.module.SetStatsSink(nullptr);
    rig.module.PublishDebugStats();   // no sink: a no-op, not a crash
    EXPECT_EQ(before + 1, rec.all.size());
}

TEST(HydrologyModuleStats, CommandRegistrationIsPublishedAndTheCardSeesIt)
{
    FakeSimCommandHost host;
    StatsRecorder rec;
    Rig rig;
    UseHosts(rig, &host);
    rec.Attach(rig.module);
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    ASSERT_FALSE(rec.all.empty());
    EXPECT_TRUE(rec.all.back().commandsRegistered);
}

TEST(HydrologyModuleStats, EventCountsThisWorldMatchTheEventsTheSinkAcceptedAndResetWithTheWorld)
{
    StatsRecorder rec;   // before the rig: the rig's stop publishes once more
    Rig rig;
    rec.Attach(rig.module);
    CountingEventSink events;
    rig.module.GetHistoryEvents().SetEventSink(&events);
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    for (unsigned w = 1; w <= 6; ++w) { rig.Step(CoW::kDaysPerWeek * w); }
    EXPECT_EQ(events.count, rec.all.back().events.Total());
    EXPECT_EQ(events.count, rig.module.GetHistoryEvents().EventCounts().Total());
    rig.Announce(6);
    EXPECT_EQ(0u, rec.all.back().events.Total());
}

// Task 32 (flagged by task 28): the equality test above can pass with 0 == 0. This one makes the pipeline really flood through
// the module's commit path, so the published count is compared with events the sink really saw, and is known to be non-zero.
namespace
{
struct TypedEventSink : public CoW::Hydrology::IHydrologyEventSink
{
    Dia::CellHistory::EmitResult Emit(const char* type, uint32_t, const char*, const char*) override
    {
        ++total;
        if (std::strcmp(type, "hydro.flood_start") == 0) { ++floodStart; }
        else if (std::strcmp(type, "hydro.flood_end") == 0) { ++floodEnd; }
        else if (std::strcmp(type, "hydro.river_dry") == 0) { ++riverDry; }
        else if (std::strcmp(type, "hydro.lake_record") == 0) { ++lakeRecord; }
        else if (std::strcmp(type, "hydro.freeze_up") == 0) { ++freezeUp; }
        return Dia::CellHistory::EmitResult::Ok;
    }
    uint32_t total = 0, floodStart = 0, floodEnd = 0, riverDry = 0, lakeRecord = 0, freezeUp = 0;
};
}

TEST(HydrologyModuleStats, ARealFloodThroughTheCommitPathIsCountedInThePublishedStatsExactly)
{
    StatsRecorder rec;   // before the rig: the rig's stop publishes once more
    Rig rig;
    rig.module.CallConfigure(R"({"hydro_events":{"flood_min_cells":1}})");
    ASSERT_TRUE(rig.module.ConfigOk());
    rig.params.floodBankfullFactor = 0.01f;   // any flowing river cell is over its bankfull flow
    rig.params.floodMinFlow = 0.0001f;
    rig.module.GetStage().SetParametersForTest(rig.params);
    rec.Attach(rig.module);
    TypedEventSink events;
    rig.module.GetHistoryEvents().SetEventSink(&events);
    rig.module.SetFixedInput(rig.fixed);
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    for (unsigned w = 1; w <= 6; ++w) { rig.Step(CoW::kDaysPerWeek * w); }

    uint32_t floodedCells = 0;
    const auto* sim = rig.module.GetStage().CommittedSim();
    ASSERT_NE(nullptr, sim);
    for (uint32_t c = 0; c < sim->Fields().CellCount(); ++c) { floodedCells += sim->Fields().flooded[c] != 0 ? 1u : 0u; }
    ASSERT_GT(floodedCells, 0u) << "the scenario must flood or this test proves nothing";
    ASSERT_GT(events.floodStart, 0u) << "a real flood must emit at least one hydro.flood_start";

    const CoW::Hydrology::HydrologyEventCounts& published = rec.all.back().events;
    EXPECT_EQ(events.floodStart, published.floodStart);
    EXPECT_EQ(events.floodEnd, published.floodEnd);
    EXPECT_EQ(events.riverDry, published.riverDry);
    EXPECT_EQ(events.lakeRecord, published.lakeRecord);
    EXPECT_EQ(events.freezeUp, published.freezeUp);
    EXPECT_EQ(events.total, published.Total());
    EXPECT_GT(published.Total(), 0u);
    EXPECT_EQ(published.floodStart, rig.module.GetHistoryEvents().EventCounts().floodStart);

    rig.Announce(6);   // a new world restarts the per-world counts
    EXPECT_EQ(0u, rec.all.back().events.Total());
}
