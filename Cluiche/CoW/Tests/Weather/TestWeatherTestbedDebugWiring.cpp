// WeatherTestbed Feature 1, plan row 14a: the host-stage debug hand-offs WeatherModule leaves open, wired by the
// WeatherTestbed stage (WeatherTestbedDebugWiring, driven by WeatherTestbedModule). Everything is injected, so no
// ProcessingUnit is needed: the card attaches to a (fake) relay and registry, history events reach a real CellHistoryRecorder
// through RecorderEventSink, wind set_region resolves through a CellSelectorSet, and replies carry both days.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (row 14a).
#include <Modules/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <Modules/WeatherTestbed/WeatherTestbedDebugWiring.h>
#include <Modules/WeatherTestbed/WeatherTestbedModule.h>
#include <Modules/WeatherDebug/WeatherDebugDomain.h>
#include <Shared/World/WorldSimNames.h>

#include "WeatherParamTestKit.h"

#include <DiaCellHistory/CellHistoryRecorder.h>
#include <DiaCellHistory/Testing/StubGrid.h>
#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaGeometry2D/Grid/HexTopology.h>

#include <memory>
#include <string>
#include <vector>

namespace
{
using namespace WeatherParamKit;
using CoW::WeatherTestbedDebugWiring;
using Draoi::HexWorld::CellSelectorSet;

Json::Value Args(const char* json) { return ParseJson(json); }

#ifdef DIA_DEBUG
using Dia::VisualDebugger::IDebugDomain;

// A relay + registry stand-in that records the call order. `adapter` is what Attach returns (null = no free slot).
struct FakeHost
{
    IDebugDomain* adapter = nullptr;
    std::vector<std::string> calls;
    IDebugDomain* attached = nullptr;
    IDebugDomain* registered = nullptr;
    bool slotFree = true;

    void Fill(WeatherTestbedDebugWiring::Hosts& h)
    {
        h.attach = [this](IDebugDomain& d) -> IDebugDomain* { calls.push_back("attach"); if (!slotFree) { return nullptr; } attached = &d; return adapter; };
        h.detach = [this](IDebugDomain& d) { calls.push_back("detach"); if (attached == &d) { attached = nullptr; } };
        h.registerDomain = [this](IDebugDomain& d) { calls.push_back("register"); registered = &d; };
        h.unregisterDomain = [this](IDebugDomain& d) { calls.push_back("unregister"); if (registered == &d) { registered = nullptr; } };
    }
};
#endif

// A real recorder over a stub grid that tracks weather.precipitation (the drought fixture's setup).
struct RecorderRig
{
    static constexpr uint32_t kWidth = 16;
    static constexpr uint32_t kHeight = 6;
    static constexpr uint32_t kCells = kWidth * kHeight;

    RecorderRig()
        : grid(kWidth, kHeight, "hex.flat.oddq")
    {
        grid.AddCategoryLayer("weather.precipitation", 0, "weather");
        grid.AddFloatLayer("weather.pressure", 1.0f, "weather");
        grid.RegisterAll(registry);
        Dia::CellHistory::HistoryConfig config;
        config.mGrid.SetText("test.stubgrid");
        config.mMaxAggregateLayers = 64;
        config.mCellBudgetMB = 10;
        config.mAggregateBudgetMB = 10;
        config.mEventBudgetMB = 10;
        recorder.reset(new Dia::CellHistory::CellHistoryRecorder(registry, nullptr, config, 1));
        Sample();
        const Dia::Core::StringCRC id(CoW::World::LayerId("weather", "precipitation").c_str());
        Dia::CellHistory::CellHistoryRecorder::TrackResult tr;
        recorder->Track(&id, 1, tr);
        Sample();
        Dia::Geometry2D::HexTopology topo(static_cast<int>(kWidth), static_cast<int>(kHeight));
        neighbours.resize(kCells * 6);
        for (uint32_t c = 0; c < kCells; ++c) { for (uint32_t d = 0; d < 6; ++d) { neighbours[c * 6 + d] = topo.NeighbourAt(c, d); } }
        pressure.assign(kCells, 1.0f);
        precip.assign(kCells, 1.0f);
    }
    void Sample()
    {
        Dia::CellHistory::SampleInfo info;
        info.tick = tick++;
        info.label = "week";
        info.band = 0;
        recorder->Sample(info);
    }
    // A four-cell low-pressure run on row 2: one storm.
    CoW::WeatherDebug::WeatherCommitView StormView()
    {
        for (uint32_t c = 4; c <= 7; ++c) { pressure[2 * kWidth + c] = 0.1f; }
        CoW::WeatherDebug::WeatherCommitView v;
        v.source = &token;
        v.width = kWidth;
        v.height = kHeight;
        v.week = 1;
        v.pressure = pressure.data();
        v.precipitation = precip.data();
        v.neighbours = neighbours.data();
        return v;
    }

    Dia::CellHistory::Testing::StubGrid grid;
    Dia::CellLayers::CellLayerRegistry registry;
    std::unique_ptr<Dia::CellHistory::CellHistoryRecorder> recorder;
    std::vector<uint32_t> neighbours;
    std::vector<float> pressure, precip;
    int token = 0;
    uint64_t tick = 0;
};

class WeatherTestbedDebugWiringTest : public ParamStageTest
{
protected:
    void SetUp() override
    {
        ParamStageTest::SetUp();
        ASSERT_TRUE(Load()) << err.key << ": " << err.reason;
        SpinUp(1);
        ASSERT_TRUE(stage.IsReadyForRevision(1));
        cmds.reset(new CoW::WeatherDebug::WeatherCommands(stage));
        events.reset(new CoW::WeatherDebug::WeatherHistoryEvents());
#ifdef DIA_DEBUG
        domain.reset(new CoW::WeatherDebug::WeatherDebugDomain());
        adapterDomain.reset(new CoW::WeatherDebug::WeatherDebugDomain());   // stands in for the relay's adapter
        fake.adapter = adapterDomain.get();
#endif
        // `all` selects every cell of the stage's grid (the selector set of the loaded world).
        Draoi::HexWorld::WorldCellFields fields;
        Draoi::HexWorld::SelectorError serr;
        ASSERT_TRUE(selectors.Resolve(fields, 48, serr)) << serr.reason.AsCStr();
        ASSERT_GE(selectors.FindSelector(Dia::Core::StringCRC("all")), 0);
        hosts.selectors = [this]() { return &selectors; };
        hosts.day = []() { CoW::Debug::ParamDayInfo d; d.effectiveDay = 42; d.deferLag = 7; return d; };
#ifdef DIA_DEBUG
        fake.Fill(hosts);
#endif
    }
    void TearDown() override
    {
        wiring.Unwire();   // before the targets die
        events.reset();
        cmds.reset();
        ParamStageTest::TearDown();
    }
    WeatherTestbedDebugWiring::Targets MakeTargets()
    {
        WeatherTestbedDebugWiring::Targets t;
        t.commands = cmds.get();
        t.events = events.get();
#ifdef DIA_DEBUG
        t.domain = domain.get();
#endif
        return t;
    }

    std::unique_ptr<CoW::WeatherDebug::WeatherCommands> cmds;
    std::unique_ptr<CoW::WeatherDebug::WeatherHistoryEvents> events;
    CellSelectorSet selectors;
    WeatherTestbedDebugWiring::Hosts hosts;
    WeatherTestbedDebugWiring wiring;
#ifdef DIA_DEBUG
    std::unique_ptr<CoW::WeatherDebug::WeatherDebugDomain> domain;
    std::unique_ptr<CoW::WeatherDebug::WeatherDebugDomain> adapterDomain;
    FakeHost fake;
#endif
};
}

#ifdef DIA_DEBUG
// (a) the weather domain attaches to the relay and its adapter (not the domain) is registered with the registry
TEST_F(WeatherTestbedDebugWiringTest, TheWeatherDomainAttachesToTheRelayAndTheAdapterIsRegistered)
{
    RecorderRig rig;
    hosts.recorder = rig.recorder.get();
    EXPECT_TRUE(wiring.Wire(MakeTargets(), hosts));
    EXPECT_TRUE(wiring.IsDomainWired());
    EXPECT_EQ(domain.get(), fake.attached);
    EXPECT_EQ(adapterDomain.get(), fake.registered);   // the adapter, never the domain itself
    EXPECT_EQ(adapterDomain.get(), wiring.RelayAdapter());
    ASSERT_EQ(2u, fake.calls.size());
    EXPECT_EQ("attach", fake.calls[0]);
    EXPECT_EQ("register", fake.calls[1]);
}

// A refused attach (no free slot) leaves nothing registered and is retried; a later slot wires it.
TEST_F(WeatherTestbedDebugWiringTest, ANoFreeSlotAttachRegistersNothingAndRetriesLater)
{
    fake.slotFree = false;
    EXPECT_FALSE(wiring.Wire(MakeTargets(), hosts));
    EXPECT_FALSE(wiring.IsDomainWired());
    EXPECT_EQ(nullptr, fake.registered);
    fake.slotFree = true;
    wiring.Wire(MakeTargets(), hosts);
    EXPECT_TRUE(wiring.IsDomainWired());
    EXPECT_EQ(adapterDomain.get(), fake.registered);
}

// (e) unwiring unregisters the adapter BEFORE detaching the relay slot, and leaves nothing attached or registered
TEST_F(WeatherTestbedDebugWiringTest, UnwireUnregistersThenDetachesAndLeavesNothing)
{
    wiring.Wire(MakeTargets(), hosts);
    ASSERT_TRUE(wiring.IsDomainWired());
    fake.calls.clear();
    wiring.Unwire();
    ASSERT_EQ(2u, fake.calls.size());
    EXPECT_EQ("unregister", fake.calls[0]);
    EXPECT_EQ("detach", fake.calls[1]);
    EXPECT_EQ(nullptr, fake.attached);
    EXPECT_EQ(nullptr, fake.registered);
    EXPECT_FALSE(wiring.IsDomainWired());
    // Exit and re-enter: a second Wire after Unwire attaches again, a second Unwire does nothing.
    fake.calls.clear();
    wiring.Wire(MakeTargets(), hosts);
    EXPECT_TRUE(wiring.IsDomainWired());
    wiring.Unwire();
    wiring.Unwire();
    EXPECT_EQ(nullptr, fake.attached);
    EXPECT_EQ(nullptr, fake.registered);
}

// The module hands the weather module's OWN domain, commands and events to the wiring.
TEST(WeatherTestbedDebugWiring, TheModuleWiresTheWeatherModulesDomainAndUnwiresBeforeStop)
{
    CoW::WeatherModule weather{ Dia::Core::StringCRC("WeatherUnderTest") };
    CoW::WeatherTestbedModule module{ Dia::Core::StringCRC("TestbedUnderTest") };
    CoW::WeatherDebug::WeatherDebugDomain adapterDomain;
    FakeHost fake;
    fake.adapter = &adapterDomain;
    WeatherTestbedDebugWiring::Hosts hosts;
    fake.Fill(hosts);
    module.WireWeatherDebug(weather, hosts);
    EXPECT_EQ(&weather.GetDebugDomain(), fake.attached);
    EXPECT_EQ(&adapterDomain, fake.registered);
    module.UnwireWeatherDebug();
    EXPECT_EQ(nullptr, fake.attached);
    EXPECT_EQ(nullptr, fake.registered);
    ASSERT_EQ(4u, fake.calls.size());
    EXPECT_EQ("unregister", fake.calls[2]);
    EXPECT_EQ("detach", fake.calls[3]);
}
#endif

// (b) a precipitation history event emitted by WeatherHistoryEvents reaches the recorder through RecorderEventSink
TEST_F(WeatherTestbedDebugWiringTest, AHistoryEventReachesTheRecorderThroughTheEventSink)
{
    RecorderRig rig;
    hosts.recorder = rig.recorder.get();
    wiring.Wire(MakeTargets(), hosts);
    ASSERT_TRUE(wiring.IsRecorderWired());
    ASSERT_NE(nullptr, wiring.PrecipitationHistory());
    EXPECT_TRUE(wiring.PrecipitationHistory()->IsTracked());   // the adapter reads the tracked weather.precipitation layer
    events->OnCommit(rig.StormView());
    rig.Sample();
    EXPECT_GE(rig.recorder->Events(0, 100).Count(), 1u);
}

// The recorder shows up late (CellHistoryModule creates it on its first update): wiring completes on a later call.
TEST_F(WeatherTestbedDebugWiringTest, AMissingRecorderLeavesTheRestWiredAndCompletesOnALaterCall)
{
    EXPECT_FALSE(wiring.Wire(MakeTargets(), hosts));
    EXPECT_FALSE(wiring.IsRecorderWired());
    EXPECT_TRUE(wiring.IsWired());   // day provider + selectors do not wait for the recorder
    RecorderRig rig;
    hosts.recorder = rig.recorder.get();
    EXPECT_TRUE(wiring.Wire(MakeTargets(), hosts));
    EXPECT_TRUE(wiring.IsRecorderWired());
}

// (c) wind set_region with a selector resolves its cells through the CellSelectorSet
TEST_F(WeatherTestbedDebugWiringTest, WindSetRegionResolvesTheSelectorThroughTheCellSelectorSet)
{
    wiring.Wire(MakeTargets(), hosts);
    const Json::Value ok = cmds->Wind(Args(R"({"action":"set_region","selector":"all","degrees":90,"speed":0.5})"));
    EXPECT_TRUE(ok["success"].asBool()) << DumpJson(ok);
    Step(0);
    const auto* sim = stage.ReadableSim();
    ASSERT_NE(nullptr, sim);
    ASSERT_EQ(1u, sim->CellSetCount());
    EXPECT_EQ(48u, sim->LiveCellSets().counts[0]);   // every cell of the grid
    const Json::Value bad = cmds->Wind(Args(R"({"action":"set_region","selector":"no_such_selector","degrees":90,"speed":0.5})"));
    EXPECT_FALSE(bad["success"].asBool()) << DumpJson(bad);
    EXPECT_EQ("selector", bad["field"].asString()) << DumpJson(bad);
}

// (d) replies carry both days from the supplied provider
TEST_F(WeatherTestbedDebugWiringTest, ParamsSetRepliesCarryEffectiveDayAndVisibleDay)
{
    wiring.Wire(MakeTargets(), hosts);
    const Json::Value r = cmds->Params(Args(R"({"action":"set","key":"solar.cloud_albedo","value":0.5})"));
    ASSERT_TRUE(r["success"].asBool()) << DumpJson(r);
    EXPECT_EQ(42u, r["effectiveDay"].asUInt()) << DumpJson(r);
    EXPECT_EQ(49u, r["visibleDay"].asUInt()) << DumpJson(r);   // effective day + defer lag
}

// The production day source: the next weekly Capture strictly after the latest day, and the coordinator's defer lag.
TEST(WeatherTestbedDebugWiring, TheNextCaptureIsTheNextWeekBoundaryAfterTheLatestDay)
{
    EXPECT_EQ(7u, WeatherTestbedDebugWiring::NextCaptureDay(0, 0).effectiveDay);
    EXPECT_EQ(14u, WeatherTestbedDebugWiring::NextCaptureDay(7, 0).effectiveDay);
    EXPECT_EQ(14u, WeatherTestbedDebugWiring::NextCaptureDay(13, 0).effectiveDay);
    EXPECT_EQ(21u, WeatherTestbedDebugWiring::NextCaptureDay(14, 7).effectiveDay);
    EXPECT_EQ(7u, WeatherTestbedDebugWiring::NextCaptureDay(14, 7).deferLag);
}

// (e) unwiring clears the seams: set_region stops resolving and the replies drop the days
TEST_F(WeatherTestbedDebugWiringTest, UnwireClearsTheSelectorResolverAndTheDayProvider)
{
    wiring.Wire(MakeTargets(), hosts);
    RecorderRig rig;
    hosts.recorder = rig.recorder.get();
    wiring.Wire(MakeTargets(), hosts);
    ASSERT_TRUE(wiring.IsRecorderWired());
    wiring.Unwire();
    EXPECT_FALSE(wiring.IsWired());
    EXPECT_FALSE(wiring.IsRecorderWired());
    EXPECT_EQ(nullptr, wiring.PrecipitationHistory());
    const Json::Value bad = cmds->Wind(Args(R"({"action":"set_region","selector":"all","degrees":90,"speed":0.5})"));
    EXPECT_FALSE(bad["success"].asBool()) << DumpJson(bad);
    const Json::Value r = cmds->Params(Args(R"({"action":"set","key":"solar.cloud_albedo","value":0.5})"));
    EXPECT_FALSE(r.isMember("effectiveDay")) << DumpJson(r);
    // The events no longer reach the (still alive) recorder.
    events->OnCommit(rig.StormView());
    rig.Sample();
    EXPECT_EQ(0u, rig.recorder->Events(0, 100).Count());
}
