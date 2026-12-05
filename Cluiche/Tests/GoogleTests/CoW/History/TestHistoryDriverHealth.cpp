// HistoryDriverModule health reporter: Degraded while samples drop for lack of a recorder (after the startup grace),
// Degraded for the session when the world-step listener was refused. Plan: fullworldtestbed/history-driver.plan.md row 8.
#include <gtest/gtest.h>

#include <Modules/History/HistoryDriverModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include "../WorldStep/WorldStepTestRig.h"
#include <DiaCellHistory/CellHistoryRecorder.h>
#include <DiaCellHistory/Testing/StubGrid.h>
#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaMessageBus/Bus.h>
#include <DiaObservation/Health/HealthRegistry.h>

#include <memory>

using namespace CoW;
using namespace CoW::History;
using Dia::CellHistory::CellHistoryRecorder;
using Dia::CellHistory::HistoryConfig;
using Dia::Core::StringCRC;
using Dia::Observation::Health::HealthStatus;

namespace
{
    struct RecorderRig
    {
        Dia::CellHistory::Testing::StubGrid grid{ 4, 3 };
        Dia::CellLayers::CellLayerRegistry registry;
        HistoryConfig cfg;
        std::unique_ptr<CellHistoryRecorder> rec;

        RecorderRig()
        {
            grid.AddCategoryLayer("biome");
            Dia::CellLayers::CellLayerDesc d;
            grid.Describe(0, d);
            d.schemaKey = StringCRC("cells/biome");
            registry.Register(d);
            cfg.mBands[0] = "Week"; cfg.mBands[1] = "Season"; cfg.mBands[2] = "Year"; cfg.mBandCount = 3;
            rec = std::make_unique<CellHistoryRecorder>(registry, nullptr, cfg, 1234);
        }
    };

    class DriverProbe : public HistoryDriverModule
    {
    public:
        explicit DriverProbe(const StringCRC& id) : HistoryDriverModule(id) {}
        Dia::ApplicationFlow::StartResult CallStart() { return DoStart(); }
        Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
        void CallUpdate()
        {
            Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false };
            DoUpdate(ctx);
        }
    };

    struct BusRig
    {
        Dia::MessageBus::Bus bus;
        BusRig()
        {
            bus.Initialize();
            bus.RegisterType<SimulationTick, 8>();
            bus.RegisterType<WorldGenerationComplete, 4>();
        }
        void Tick(uint64_t day)
        {
            SimulationTick t; t.day = day; t.band = ResolveBand(day);
            ASSERT_TRUE(bus.Broadcast(t));
            bus.Update();
        }
    };

    class DummyListener : public Dia::DeferredStep::IStepChainListener
    {
    public:
        void OnStepChainApplied(const Dia::DeferredStep::StepChainApplied&) override {}
    };

    unsigned int CountNamed(const char* name)
    {
        Dia::Observation::Health::HealthRegistry::ReporterSnapshot snaps[Dia::Observation::Health::HealthRegistry::kMaxReporters];
        unsigned int n = 0;
        Dia::Observation::Health::HealthRegistry::Instance().Snapshot(snaps, Dia::Observation::Health::HealthRegistry::kMaxReporters, n);
        unsigned int c = 0;
        for (unsigned int i = 0; i < n; ++i)
            if (snaps[i].name == StringCRC(name)) ++c;
        return c;
    }

    HealthStatus StatusOf(const DriverProbe& m) { return m.GetHealthReporter().Report().status; }
    StringCRC ReasonOf(const DriverProbe& m) { return m.GetHealthReporter().Report().reason; }
}

TEST(HistoryDriverHealth, OkWhenSamplingNormally)
{
    RecorderRig r;
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &b.bus; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    EXPECT_EQ(HealthStatus::kOK, StatusOf(m));
    for (uint64_t day : { 7u, 14u, 21u })
    {
        b.Tick(day);
        m.CallUpdate();
    }
    EXPECT_EQ(HealthStatus::kOK, StatusOf(m));
    m.CallStop();
}

TEST(HistoryDriverHealth, DropsDuringStartupGraceStayOk)
{
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &b.bus;   // no recorder yet
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    b.Tick(7);
    m.CallUpdate();   // update 1: flushes nothing (request is made by the tick, flushed next update)
    b.Tick(14);
    m.CallUpdate();   // update 2: the day-7 sample is dropped
    ASSERT_GE(m.GetSink().DroppedNoRecorder(), 1u);
    EXPECT_EQ(HealthStatus::kOK, StatusOf(m));
    m.CallStop();
}

TEST(HistoryDriverHealth, DropsAfterGraceDegradeAndRecoverWhenRecorderAppears)
{
    RecorderRig r;
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &b.bus;   // no recorder
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    for (uint32_t i = 0; i < HistoryDriverModule::kHealthGraceUpdates + 1; ++i)
        m.CallUpdate();
    EXPECT_EQ(HealthStatus::kOK, StatusOf(m));

    b.Tick(7);
    m.CallUpdate();   // flush request... tick arrives after the flush; drop happens on the next update
    b.Tick(14);
    m.CallUpdate();
    ASSERT_GE(m.GetSink().DroppedNoRecorder(), 1u);
    EXPECT_EQ(HealthStatus::kDegraded, StatusOf(m));
    EXPECT_EQ(StringCRC("samples_dropped_no_recorder"), ReasonOf(m));

    hosts.recorder = r.rec.get();
    hosts.world = []() -> const Draoi::HexWorld::WorldStructure* { return nullptr; };
    m.UseTestHosts(hosts);
    b.Tick(21);
    m.CallUpdate();   // flushes the day-14... pending request into the now-present recorder
    EXPECT_GE(r.rec->SampleCount(), 1u);
    EXPECT_EQ(HealthStatus::kOK, StatusOf(m));
    m.CallStop();
}

TEST(HistoryDriverHealth, ListenerRefusedIsDegradedForTheSession)
{
    WsTest::Harness h(WsTest::Config("weather", 7, true));
    DummyListener dummies[WorldStepModule::kMaxListeners];
    for (DummyListener& d : dummies)
        ASSERT_TRUE(h.module.RegisterListener(d));

    RecorderRig r;
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.worldStep = &h.module; hosts.bus = &b.bus; hosts.recorder = r.rec.get();
    m.UseTestHosts(hosts);
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    EXPECT_EQ(HealthStatus::kDegraded, StatusOf(m));
    EXPECT_EQ(StringCRC("listener_refused"), ReasonOf(m));

    // Successful clock-mode sampling does not clear it.
    b.Tick(7);
    m.CallUpdate();
    b.Tick(14);
    m.CallUpdate();
    ASSERT_GE(r.rec->SampleCount(), 1u);
    EXPECT_EQ(HealthStatus::kDegraded, StatusOf(m));
    EXPECT_EQ(StringCRC("listener_refused"), ReasonOf(m));
    m.CallStop();
}

TEST(HistoryDriverHealth, ReporterIsRegisteredOnStart)
{
    // Unregister retires the reporter's last snapshot, so only registration is observable here.
    Dia::Observation::Health::HealthRegistry::Instance().Reset();
    BusRig b;
    DriverProbe m(StringCRC("HistoryDriverModule"));
    HistoryDriverModule::TestHosts hosts;
    hosts.bus = &b.bus;
    m.UseTestHosts(hosts);
    EXPECT_EQ(0u, CountNamed("HistoryDriverModule"));
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, m.CallStart());
    EXPECT_EQ(1u, CountNamed("HistoryDriverModule"));
    m.CallStop();
}
