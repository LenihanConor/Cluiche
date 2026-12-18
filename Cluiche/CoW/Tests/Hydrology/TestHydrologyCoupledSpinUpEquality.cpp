// HexWorldHydrology coupled spin-up row 6: the coupled result equals a synchronous coupled run (AC 4), in either announce order,
// on the real job system, with no stall on the shared capped executor. Stage level: a WeatherStage and a HydrologyStage joined
// through IHydrologySpinUpHost exactly as HydrologyModule::WireWeather joins them.
#include "HydrologyStageTestFixture.h"
#include "../Weather/WeatherTestWorld.h"

#include <chrono>
#include <memory>
#include <string>
#include <thread>

#include <DiaDeferredStep/CapConfig.h>
#include <DiaDeferredStep/IDeferredStep.h>
#include <DiaDeferredStep/IStepLauncher.h>
#include <DiaDeferredStep/JobStepLauncher.h>
#include <DiaThreading/JobSystem.h>
#include <DraoiHexWorldHydrology/HydrologyRunner.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestExecutors.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/WeatherRunner.h>
#include <World/Weather/WeatherStage.h>

namespace
{
using Dia::Observation::Health::HealthStatus;
using Draoi::HexWorld::Hydrology::HydrologyRunner;
using Draoi::HexWorld::Hydrology::WaterInput;
using Draoi::HexWorld::Weather::WeatherRunner;
using Draoi::HexWorld::Weather::WeatherSimulation;
namespace WT = Draoi::HexWorld::Weather::Testing;
typedef HydrologyStage::CoupledSpinUpState HState;
typedef CoW::Weather::CoupledDecision WDecision;

constexpr uint32_t kSpinUpWeeks = 6;

// A Weather world the size of Hydrology's fake world (the coupled start must match its cell count).
class HexWeatherSource : public CoW::Weather::IWeatherWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, Draoi::HexWorld::Weather::WeatherTerrain& terrain) override
    {
        if (!hasWorld) { return false; }
        Build(terrain);
        view.present = true;
        view.width = kW;
        view.height = kH;
        return true;
    }
    static void Build(Draoi::HexWorld::Weather::WeatherTerrain& terrain)
    {
        WT::HexTerrainOptions o;
        o.waterColumns = 2;
        o.latitudeRamp = true;
        WeatherTestWorld::CopyTerrain(WT::MakeHexTerrain(kW, kH, o), terrain);
    }
    bool hasWorld = true;
};

// Runs the step inline on the calling thread with exactly `ranges` ranges: the capped executor, deterministic.
class InlineRangeLauncher : public Dia::DeferredStep::IStepLauncher
{
public:
    explicit InlineRangeLauncher(uint32_t ranges) : mRanges(ranges) {}
    Dia::DeferredStep::LaunchToken Launch(Dia::DeferredStep::IDeferredStep& step, const Dia::DeferredStep::LaunchInfo&) override
    {
        WT::FixedRangeExecutor executor(mRanges);
        step.Run(executor);
        Dia::DeferredStep::LaunchToken token;
        token.value = ++mNext;
        return token;
    }
    bool IsComplete(Dia::DeferredStep::LaunchToken) const override { return true; }
    void Wait(Dia::DeferredStep::LaunchToken) override {}
    void Release(Dia::DeferredStep::LaunchToken) override {}
private:
    uint32_t mRanges;
    uint32_t mNext = 0;
};

class WeatherLauncherSource : public CoW::Weather::ILauncherSource
{
public:
    Dia::DeferredStep::IStepLauncher* Get() override { return launcher; }
    Dia::DeferredStep::IStepLauncher* launcher = nullptr;
};

class HydrologyLauncherSource : public CoW::Hydrology::ILauncherSource
{
public:
    Dia::DeferredStep::IStepLauncher* Get() override { return launcher; }
    Dia::DeferredStep::IStepLauncher* launcher = nullptr;
};

// Weather + Hydrology stages joined as the module joins them.
struct CoupledWorld
{
    CoupledWorld()
    {
        hydro.SetWorldSource(&hydroSource);
        hydro.SetRegistry(&T::ShippedBiomeRegistry());
        hydro.SetParametersForTest(hparams);
        hydro.SetGenerationHold(&hydroHold);
        hydro.SetLaunchMode(HydrologyStage::LaunchMode::kSynchronous);
        hydro.SetWeatherView(&view);
        hydro.SetSpinUpWeeks(kSpinUpWeeks);
        hydro.SetCoupledSpinUpSource([this](uint32_t revision) -> HState {
            switch (weather.CoupledSpinUpDecision(revision))
            {
            case WDecision::kTaken: return HState::kTaken;
            case WDecision::kNull: return HState::kNull;
            case WDecision::kCancelled: return HState::kCancelled;
            default: return HState::kPending;
            }
        });
        weather.SetWorldSource(&weatherSource);
        weather.SetRegistry(&WT::TestRegistry());
        weather.SetParameters(WT::MakeTestParams());
        weather.SetSpinupWeeks(kSpinUpWeeks);
        weather.SetGenerationHold(&weatherHold);
        weather.SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kSynchronous);
        weather.SetHydrologySpinUpHost(hydro.GetSpinUpHost());
        hydro.Start();
        weather.Start();
    }
    ~CoupledWorld()
    {
        weather.Stop();
        hydro.Stop();
    }
    void Poll()
    {
        weather.Update();   // Weather first: its accepted result hands Hydrology its sim, which this frame's Hydrology poll takes
        hydro.Update();
    }
    bool BothReady(uint32_t revision) { return weather.IsReadyForRevision(revision) && hydro.IsReadyForRevision(revision); }
    // Polls until both stages are ready for the revision; false after a generous finite timeout (never hangs).
    bool PumpUntilReady(uint32_t revision)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (std::chrono::steady_clock::now() < deadline)
        {
            Poll();
            if (BothReady(revision)) { return true; }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    }

    HydrologyParameters hparams = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    FakeWorldSource hydroSource;
    HexWeatherSource weatherSource;
    FakeHold hydroHold;
    FakeHold weatherHold;
    FakeView view;
    HydrologyStage hydro;
    CoW::Weather::WeatherStage weather;
};

// The oracle: Weather's spin-up weeks and, after each, Hydrology's week fed that week's COMMITTED weather fields plus the
// handoff glacier input, all synchronous on a SerialExecutor, no stage, host or launcher involved.
struct Reference
{
    struct Context
    {
        WeatherRunner* weather = nullptr;
        HydrologySimulation* hydro = nullptr;
        const HydrologyParameters* params = nullptr;
        Dia::ParallelExecutor::SerialExecutor* executor = nullptr;
        bool ok = true;
    };

    static bool OnProgress(void* raw, uint32_t weeksDone)
    {
        Context& c = *static_cast<Context*>(raw);
        if (weeksDone == 0)
        {
            Dia::Core::Containers::String256 err;
            c.ok = c.hydro->Initialise(MakeLandTerrain(), *c.params, T::ShippedBiomeRegistry(), err);
            if (c.ok) { c.hydro->ApplyPhaseSeed(c.weather->StartColdnessArray(), c.weather->StartSnowSurvivesSummerArray()); }
            return c.ok;
        }
        const uint32_t week = weeksDone - 1;
        const Draoi::HexWorld::Weather::WeatherFields& f = c.weather->Sim().Fields();
        const auto& glacier = c.weather->Sim().GetHandoff().glacierInput;
        WaterInput input;
        input.waterToGround = &f.waterToGround[0];
        input.temperature = &f.temperature[0];
        input.snowPack = &f.snowPack[0];
        input.glacierInput = glacier.Size() == kN ? &glacier[0] : nullptr;
        input.week = static_cast<uint8_t>(week % 52u);
        HydrologyRunner runner(*c.hydro);
        c.ok = c.ok && runner.StepWeek(week, *c.params, input, *c.executor);
        return c.ok;
    }

    Reference()
    {
        Draoi::HexWorld::Weather::WeatherTerrain terrain;
        HexWeatherSource::Build(terrain);
        WeatherRunner runner(WT::TestRegistry(), weather);
        Context ctx;
        ctx.weather = &runner;
        ctx.hydro = &hydro;
        ctx.params = &hparams;
        ctx.executor = &serial;
        ok = runner.Start(terrain, WT::MakeTestParams(), nullptr, kSpinUpWeeks, serial, 0, nullptr, 0, &OnProgress, &ctx) && ctx.ok;
    }

    HydrologyParameters hparams = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    Dia::ParallelExecutor::SerialExecutor serial;
    WeatherSimulation weather;
    HydrologySimulation hydro;
    bool ok = false;
};

// Bit-for-bit comparison of every committed field of both stages with the oracle.
void ExpectEqualsReference(const Reference& ref, CoupledWorld& c, const char* what)
{
    SCOPED_TRACE(what);
    const CoW::Weather::WeatherSnapshot snap = c.weather.GetSnapshot();
    ASSERT_NE(nullptr, snap.fields);
    EXPECT_TRUE(WT::SameFields(ref.weather.Fields(), *snap.fields));
    EXPECT_EQ(ref.weather.GetCommittedWeek(), snap.week);

    const HydrologySimulation* sim = c.hydro.CommittedSim();
    ASSERT_NE(nullptr, sim);
    EXPECT_TRUE(SameFields(ref.hydro.Fields(), sim->Fields()));
    EXPECT_TRUE(SameArray(ref.hydro.Basins().volume, sim->Basins().volume));
    EXPECT_EQ(ref.hydro.CommittedWeek(), sim->CommittedWeek());
}

void ExpectCoupledPathTaken(CoupledWorld& c, uint32_t revision)
{
    EXPECT_EQ(0u, c.hydro.AloneLaunchCount());
    EXPECT_EQ(WDecision::kTaken, c.weather.CoupledSpinUpDecision(revision));
    EXPECT_TRUE(c.hydro.IsReadyForRevision(revision));
    EXPECT_FALSE(c.hydro.HasDeferredLaunch());
    EXPECT_EQ(0u, c.hydro.LiveCoupledTickets());
    EXPECT_EQ(HealthStatus::kOK, c.hydro.GetHealth().status);
    EXPECT_EQ(HealthStatus::kOK, c.weather.GetHealth().status);
}

enum class Order { kWeatherFirst, kHydrologyFirst };

void Announce(CoupledWorld& c, uint32_t revision, Order order)
{
    if (order == Order::kWeatherFirst)
    {
        c.weather.OnWorldComplete(revision);
        c.hydro.OnWorldComplete(revision);
    }
    else
    {
        c.hydro.OnWorldComplete(revision);
        c.weather.OnWorldComplete(revision);
    }
}

// One real-pool environment: a job system and the shared capped launcher, both stages launching through it.
struct PoolEnv
{
    PoolEnv() : launcher(js, Dia::DeferredStep::CapConfig())
    {
        js.Initialize(2);
        weatherSource.launcher = &launcher;
        hydroSource.launcher = &launcher;
    }
    ~PoolEnv()
    {
        world.reset();   // stops both stages (waits their jobs) before the job system goes
        js.Shutdown();
    }
    void Build()
    {
        world.reset(new CoupledWorld());
        world->weather.SetLauncherSource(&weatherSource);
        world->weather.SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kCappedLauncher);
        world->hydro.SetLauncherSource(&hydroSource);
        world->hydro.SetLaunchMode(HydrologyStage::LaunchMode::kCappedLauncher);
    }
    Dia::Threading::JobSystem js;
    Dia::DeferredStep::JobStepLauncher launcher;
    WeatherLauncherSource weatherSource;
    HydrologyLauncherSource hydroSource;
    std::unique_ptr<CoupledWorld> world;
};
}

// ---- AC 4: the coupled result equals the synchronous coupled run -----------------------------------------------------------

TEST(HydrologyCoupledSpinUpEquality, TheOracleItselfRuns)
{
    Reference ref;
    ASSERT_TRUE(ref.ok);
    EXPECT_EQ(kSpinUpWeeks, ref.hydro.CommittedWeek() + 1u);
}

TEST(HydrologyCoupledSpinUpEquality, CoupledEqualsSynchronousAtSerialAndOneThreeSeventeenRangesTwice)
{
    Reference ref;
    ASSERT_TRUE(ref.ok);
    const uint32_t rangeCounts[] = { 0, 1, 3, 17 };   // 0 = Weather's SerialExecutor path (synchronous launch mode)
    for (uint32_t ranges : rangeCounts)
    {
        for (int run = 0; run < 2; ++run)
        {
            const std::string label = "ranges " + std::to_string(ranges) + " run " + std::to_string(run);
            SCOPED_TRACE(label);
            InlineRangeLauncher launcher(ranges == 0 ? 1u : ranges);
            WeatherLauncherSource source;
            source.launcher = &launcher;
            CoupledWorld c;
            if (ranges != 0)
            {
                c.weather.SetLauncherSource(&source);
                c.weather.SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kCappedLauncher);
            }
            Announce(c, 3, Order::kWeatherFirst);
            ASSERT_TRUE(c.PumpUntilReady(3));
            ExpectCoupledPathTaken(c, 3);
            ExpectEqualsReference(ref, c, label.c_str());
        }
    }
}

TEST(HydrologyCoupledSpinUpEquality, TheOtherAnnounceOrderGivesTheSameBits)
{
    Reference ref;
    ASSERT_TRUE(ref.ok);
    CoupledWorld c;
    Announce(c, 3, Order::kHydrologyFirst);
    ASSERT_TRUE(c.PumpUntilReady(3));
    ExpectCoupledPathTaken(c, 3);
    ExpectEqualsReference(ref, c, "hydrology first");
}

// ---- publish order: Hydrology announced after Weather still couples ------------------------------------------------------------

// Weather's job is released as early as the old code allowed (right after its announce), before Hydrology has announced and
// published its input. Weather must not have started it: the launch waits for the next Update.
TEST(HydrologyCoupledSpinUpEquality, HydrologyAnnouncedAfterWeatherStillCouples)
{
    Reference ref;
    ASSERT_TRUE(ref.ok);
    CoupledWorld c;
    c.weather.SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kManual);
    c.weather.OnWorldComplete(3);
    c.weather.RunNextJob();   // an early release; with the launch deferred there is nothing to run yet
    c.hydro.OnWorldComplete(3);
    c.weather.Update();       // the deferred launch queues its job now that Hydrology has published
    ASSERT_TRUE(c.weather.RunNextJob());
    c.Poll();
    ASSERT_TRUE(c.BothReady(3));
    ExpectCoupledPathTaken(c, 3);
    ExpectEqualsReference(ref, c, "weather first, job released early");
}

// ---- Weather healthy but its world rejected or ignored: Hydrology launches alone, it does not wait forever ------------------

TEST(HydrologyCoupledSpinUpEquality, AWeatherWorldTheSourceHasNoneForLetsHydrologyLaunchAlone)
{
    CoupledWorld c;
    c.weatherSource.hasWorld = false;
    Announce(c, 3, Order::kHydrologyFirst);
    EXPECT_EQ(WDecision::kNull, c.weather.CoupledSpinUpDecision(3));
    c.Poll();
    c.Poll();
    EXPECT_EQ(1u, c.hydro.AloneLaunchCount());
    EXPECT_TRUE(c.hydro.IsReadyForRevision(3));
    EXPECT_FALSE(c.weather.IsReady());
}

TEST(HydrologyCoupledSpinUpEquality, AParameterFaultedWeatherLetsHydrologyLaunchAlone)
{
    CoupledWorld c;
    c.weather.FailStage("test_fault", static_cast<uint32_t>(CoW::Weather::CauseCode::kParameterFault));
    Announce(c, 3, Order::kHydrologyFirst);
    c.Poll();
    c.Poll();
    EXPECT_EQ(1u, c.hydro.AloneLaunchCount());
    EXPECT_TRUE(c.hydro.IsReadyForRevision(3));
}

// ---- the real job system, both orders ---------------------------------------------------------------------------------------------

TEST(HydrologyCoupledSpinUpPool, WeatherAnnouncedFirstCouplesOnTheSharedCappedExecutor)
{
    Reference ref;
    ASSERT_TRUE(ref.ok);
    PoolEnv env;
    env.Build();
    Announce(*env.world, 3, Order::kWeatherFirst);
    ASSERT_TRUE(env.world->PumpUntilReady(3)) << "timed out: stall on the shared capped executor";
    ExpectCoupledPathTaken(*env.world, 3);
    ExpectEqualsReference(ref, *env.world, "pool, weather first");
}

TEST(HydrologyCoupledSpinUpPool, HydrologyAnnouncedFirstCouplesOnTheSharedCappedExecutor)
{
    Reference ref;
    ASSERT_TRUE(ref.ok);
    PoolEnv env;
    env.Build();
    Announce(*env.world, 3, Order::kHydrologyFirst);
    ASSERT_TRUE(env.world->PumpUntilReady(3)) << "timed out: stall on the shared capped executor";
    ExpectCoupledPathTaken(*env.world, 3);
    ExpectEqualsReference(ref, *env.world, "pool, hydrology first");
}

TEST(HydrologyCoupledSpinUpPool, ARejectedWeatherWorldFallsBackToTheAloneJobOnTheSameLauncherWithoutStalling)
{
    PoolEnv env;
    env.Build();
    env.world->weatherSource.hasWorld = false;
    Announce(*env.world, 3, Order::kWeatherFirst);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (std::chrono::steady_clock::now() < deadline && !env.world->hydro.IsReadyForRevision(3))
    {
        env.world->Poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_TRUE(env.world->hydro.IsReadyForRevision(3));
    EXPECT_EQ(1u, env.world->hydro.AloneLaunchCount());
    EXPECT_EQ(WDecision::kNull, env.world->weather.CoupledSpinUpDecision(3));
}

// ---- row 8 edges: lifecycle and ordering through the real Hydrology host ---------------------------------------------------------

namespace
{
// A Weather source whose world has no water: the runner refuses it before its first progress call, so no ticket is ever asked for.
class WaterlessWeatherSource : public CoW::Weather::IWeatherWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, Draoi::HexWorld::Weather::WeatherTerrain& terrain) override
    {
        WT::HexTerrainOptions o;
        o.waterColumns = 0;
        o.latitudeRamp = true;
        WeatherTestWorld::CopyTerrain(WT::MakeHexTerrain(kW, kH, o), terrain);
        view.present = true;
        view.width = kW;
        view.height = kH;
        return true;
    }
};
}

// AC 5 end to end: after a real coupled spin-up the log has no seed-only Info and Hydrology never launched alone.
TEST(HydrologyCoupledSpinUpEdges, ACoupledSpinUpLogsNoSeedOnlyStartAndLaunchesNothingAlone)
{
    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    CoupledWorld c;
    Announce(c, 3, Order::kWeatherFirst);
    ASSERT_TRUE(c.PumpUntilReady(3));
    ExpectCoupledPathTaken(c, 3);
    EXPECT_EQ(0u, log.Count(Dia::Observation::Log::LogLevel::kInfo, "seed-only start"));
}

// A Weather job that never reaches BeginCoupling (the runner refuses the terrain): Hydrology must not stay Pending forever.
TEST(HydrologyCoupledSpinUpEdges, AWeatherJobThatEndsBeforeBeginningLetsAWaitingHydrologyLaunchAlone)
{
    WaterlessWeatherSource waterless;
    CoupledWorld c;
    c.weather.SetWorldSource(&waterless);
    Announce(c, 3, Order::kHydrologyFirst);
    for (int i = 0; i < 6; ++i) { c.Poll(); }
    EXPECT_NE(WDecision::kPending, c.weather.CoupledSpinUpDecision(3));
    EXPECT_EQ(1u, c.hydro.AloneLaunchCount());
    EXPECT_TRUE(c.hydro.IsReadyForRevision(3));
    EXPECT_FALSE(c.weather.IsReady());
    EXPECT_EQ(0u, c.hydro.LiveCoupledTickets());
    EXPECT_FALSE(c.hydro.HasDeferredLaunch());
}

// Two worlds in a row, both coupled: each equals the oracle, each takes its own ticket, no kTaken leaks across.
TEST(HydrologyCoupledSpinUpEdges, TwoWorldsInARowBothCoupleAndTheSecondDoesNotInheritTheFirstsDecision)
{
    Reference ref;
    ASSERT_TRUE(ref.ok);
    CoupledWorld c;
    Announce(c, 3, Order::kHydrologyFirst);
    ASSERT_TRUE(c.PumpUntilReady(3));
    ExpectCoupledPathTaken(c, 3);
    ExpectEqualsReference(ref, c, "first world");

    Announce(c, 4, Order::kHydrologyFirst);
    EXPECT_EQ(WDecision::kPending, c.weather.CoupledSpinUpDecision(4));   // nothing inherited from revision 3
    EXPECT_TRUE(c.hydro.HasDeferredLaunch());
    ASSERT_TRUE(c.PumpUntilReady(4));
    ExpectCoupledPathTaken(c, 4);
    ExpectEqualsReference(ref, c, "second world");
    EXPECT_EQ(WDecision::kTaken, c.weather.CoupledSpinUpDecision(3));   // decisions are per revision
}

// A coupled first world, then a second whose Weather world is rejected: the stale kTaken of the first must not hold Hydrology.
TEST(HydrologyCoupledSpinUpEdges, ARejectedSecondWorldLaunchesAloneDespiteTheFirstWorldsTakenDecision)
{
    CoupledWorld c;
    Announce(c, 3, Order::kHydrologyFirst);
    ASSERT_TRUE(c.PumpUntilReady(3));
    ASSERT_EQ(0u, c.hydro.AloneLaunchCount());

    c.weatherSource.hasWorld = false;
    Announce(c, 4, Order::kHydrologyFirst);
    for (int i = 0; i < 6; ++i) { c.Poll(); }
    EXPECT_EQ(WDecision::kNull, c.weather.CoupledSpinUpDecision(4));
    EXPECT_EQ(1u, c.hydro.AloneLaunchCount());
    EXPECT_TRUE(c.hydro.IsReadyForRevision(4));
    EXPECT_EQ(0u, c.hydro.LiveCoupledTickets());
}

// A new world announced while the first one's coupled ticket is live: the old ticket is freed, no result of the old revision
// is accepted, and the new revision couples.
TEST(HydrologyCoupledSpinUpEdges, AWorldReplacedMidSpinUpFreesTheOldTicketAndTheNewRevisionCouples)
{
    Reference ref;
    ASSERT_TRUE(ref.ok);
    CoupledWorld c;
    c.weather.SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kManual);
    bool replaced = false;
    uint32_t ticketsAtReplace = 0;
    c.weather.SetSpinUpWeekObserver([&](uint32_t) {
        if (replaced) { return; }
        replaced = true;
        ticketsAtReplace = c.hydro.LiveCoupledTickets();
        Announce(c, 4, Order::kHydrologyFirst);   // the replacement world, announced from inside the running job
    });
    Announce(c, 3, Order::kHydrologyFirst);
    c.weather.Update();   // queues revision 3's job
    ASSERT_TRUE(c.weather.RunNextJob());
    ASSERT_TRUE(replaced);
    EXPECT_EQ(1u, ticketsAtReplace);                           // the old coupled ticket was live
    EXPECT_EQ(0u, c.hydro.LiveCoupledTickets());               // and the cancelled job destroyed it
    EXPECT_EQ(WDecision::kCancelled, c.weather.CoupledSpinUpDecision(3));
    c.Poll();
    EXPECT_FALSE(c.hydro.IsReadyForRevision(3));
    EXPECT_FALSE(c.weather.IsReadyForRevision(3));

    c.weather.Update();   // revision 4's deferred launch
    ASSERT_TRUE(c.weather.RunNextJob());
    ASSERT_TRUE(c.PumpUntilReady(4));
    ExpectCoupledPathTaken(c, 4);
    ExpectEqualsReference(ref, c, "replacement world");
    EXPECT_FALSE(c.hydro.IsReadyForRevision(3));
}

// AC 9: zero spin-up weeks. The real host declines (seed-only is the alone path), so Weather's decision is Null, no ticket is
// ever live, and Hydrology launches its alone seed-only job: health OK with exactly one seed-only Info.
TEST(HydrologyCoupledSpinUpEdges, ZeroSpinUpWeeksStaysSeedOnlyOnTheAlonePathWithNoTicket)
{
    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    CoupledWorld c;
    c.hydro.SetSpinUpWeeks(0);
    c.weather.SetSpinupWeeks(0);
    Announce(c, 3, Order::kHydrologyFirst);
    for (int i = 0; i < 6; ++i)
    {
        c.Poll();
        EXPECT_EQ(0u, c.hydro.LiveCoupledTickets());
    }
    EXPECT_EQ(WDecision::kNull, c.weather.CoupledSpinUpDecision(3));
    EXPECT_EQ(1u, c.hydro.AloneLaunchCount());
    EXPECT_TRUE(c.BothReady(3));
    EXPECT_EQ(HealthStatus::kOK, c.hydro.GetHealth().status);
    EXPECT_EQ(1u, log.Count(Dia::Observation::Log::LogLevel::kInfo, "seed-only start"));
    EXPECT_EQ(0u, c.hydro.CommittedSim()->CommittedWeek());   // no weeks were run
}
