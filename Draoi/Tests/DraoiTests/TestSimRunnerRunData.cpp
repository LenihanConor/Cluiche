// SimRunner trace run-data hook: opaque per-sim read-only data an adapter supplies when the runner builds a trace, read by
// checks through IWorldSimTrace::RunData(simKind) instead of casting the trace.
#include <gtest/gtest.h>

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherAdapter.h>
#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherRunData.h>
#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherWorldView.h>
#include <DraoiHexWorldSimRunner/RecordingTrace.h>
#include <DraoiHexWorldSimRunner/SimRunner.h>
#include <DraoiHexWorldSimRunner/Testing/InMemoryWorldView.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedAdapter.h>
#include <DraoiHexWorldSimRunner/Testing/StubWorldSource.h>
#include <DraoiHexWorldSimRunner/Testing/WeatherStubWorldSource.h>

#include <DraoiHexWorldWeather/Testing/WeatherTestExecutors.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestTerrains.h>

#include <limits>
#include <memory>
#include <vector>

using namespace Draoi::HexWorld::SimRunner;
using namespace Draoi::HexWorld::SimRunner::Weather;
namespace HW = Draoi::HexWorld::Weather;
namespace WT = Draoi::HexWorld::Weather::Testing;
namespace SWT = Draoi::HexWorld::SimRunner::Weather::Testing;

namespace
{
    constexpr uint32_t kW = 16, kH = 12;

    HW::WeatherTerrain MakeTerrain()
    {
        WT::HexTerrainOptions o;
        o.latitudeRamp = true;
        o.waterColumns = 2;
        return WT::MakeHexTerrain(kW, kH, o);
    }

    // What a check saw through the hook during one evaluation.
    struct Seen
    {
        bool        called = false;
        bool        hasPrimary = false;
        bool        hasComparison = false;
        const void* terrainViaHook = nullptr;
        const void* terrainViaWorld = nullptr;
        float       precipRatePrimary = -1.0f;
        float       precipRateComparison = -1.0f;
        uint32_t    holdPrimary = 0;
        uint32_t    holdComparison = 0;
        const void* scriptedKindData = reinterpret_cast<const void*>(1);
    };

    class ProbeCheck final : public ICheck
    {
    public:
        explicit ProbeCheck(Seen& seen, bool comparison) : mSeen(seen), mComparison(comparison) {}
        Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("chk.probe"); }
        uint8_t              Test() const override { return 1; }
        CheckKind            Kind() const override { return CheckKind::Hard; }
        CheckRequirements    Requirements() const override
        {
            CheckRequirements r;
            r.minWeeks = 1;
            r.needsComparison = mComparison;
            return r;
        }
        CheckResult Evaluate(const CheckInputs& in) const override
        {
            mSeen.called = true;
            const auto* p = static_cast<const WeatherRunData*>(in.primary.RunData(WeatherSimKind()));
            mSeen.hasPrimary = p != nullptr;
            mSeen.scriptedKindData = in.primary.RunData(Dia::Core::StringCRC("sim.other"));
            if (p != nullptr)
            {
                mSeen.terrainViaHook = p->terrain;
                mSeen.terrainViaWorld = in.primary.World().SimData(WeatherSimKind());
                mSeen.precipRatePrimary = p->params->precipRate;
                mSeen.holdPrimary = p->setup->holdWeeks;
            }
            if (in.comparison != nullptr)
            {
                const auto* c = static_cast<const WeatherRunData*>(in.comparison->RunData(WeatherSimKind()));
                mSeen.hasComparison = c != nullptr;
                if (c != nullptr)
                {
                    mSeen.precipRateComparison = c->params->precipRate;
                    mSeen.holdComparison = c->setup->holdWeeks;
                }
            }
            CheckResult r;
            r.id = Id();
            r.test = 1;
            r.kind = CheckKind::Hard;
            r.state = CheckState::Pass;
            r.measured = std::numeric_limits<double>::quiet_NaN();
            return r;
        }

    private:
        Seen& mSeen;
        bool  mComparison;
    };

    struct Rig
    {
        WT::FixedRangeExecutor capped{4};
        SWT::WeatherStubWorldSource source;
        WeatherAdapter adapter{WT::MakeTestParams(), WT::TestRegistry(), capped};
        CheckRegistry registry;
        BaselineStore baseline;
        RunPlan plan;
        Rig() { source.AddWorld("w.coast", MakeTerrain()); }

        RunSpec Spec(const char* id)
        {
            RunSpec r;
            r.id.SetText(id);
            r.world = Dia::Core::StringCRC("w.coast");
            r.weeks = 3;
            r.spinUpWeeks = 2;
            return r;
        }
        RunOutcome Execute()
        {
            RunOptions options;
            options.source = &source;
            options.adapter = &adapter;
            RunReport report;
            return SimRunner::Run(plan, registry, baseline, options, report);
        }
    };
}

TEST(SimRunnerRunData, RecordingTraceHasNoRunDataByDefault)
{
    Draoi::HexWorld::SimRunner::Testing::InMemoryWorldView view(4);
    RecordingTrace trace(WeatherSimKind(), view);
    EXPECT_EQ(trace.RunData(WeatherSimKind()), nullptr);
}

TEST(SimRunnerRunData, SuppliedDataIsReturnedOnlyForTheTracesSimKind)
{
    Draoi::HexWorld::SimRunner::Testing::InMemoryWorldView view(4);
    RecordingTrace trace(WeatherSimKind(), view);
    auto payload = std::make_shared<int>(7);
    trace.SetRunData(payload);
    EXPECT_EQ(trace.RunData(WeatherSimKind()), payload.get());
    EXPECT_EQ(trace.RunData(Dia::Core::StringCRC("sim.other")), nullptr);
    trace.SetRunData(nullptr);
    EXPECT_EQ(trace.RunData(WeatherSimKind()), nullptr);
}

TEST(SimRunnerRunData, TraceKeepsItsDataAliveAfterTheSupplierLetsGo)
{
    Draoi::HexWorld::SimRunner::Testing::InMemoryWorldView view(4);
    RecordingTrace trace(WeatherSimKind(), view);
    std::weak_ptr<int> weak;
    {
        auto payload = std::make_shared<int>(7);
        weak = payload;
        trace.SetRunData(payload);
    }
    EXPECT_FALSE(weak.expired());
    EXPECT_EQ(*static_cast<const int*>(trace.RunData(WeatherSimKind())), 7);
}

TEST(SimRunnerRunData, AdaptersWithoutRunDataSupplyNone)
{
    Draoi::HexWorld::SimRunner::Testing::ScriptedAdapter scripted;
    EXPECT_EQ(scripted.RunData(), nullptr);
}

TEST(SimRunnerRunData, WeatherCheckSeesTerrainParametersAndSetupThroughTheRunnersTrace)
{
    Rig rig;
    Seen seen;
    ProbeCheck probe(seen, false);
    rig.registry.Add(probe);
    RunSpec r = rig.Spec("a");
    r.setup.Add(MakeSetParameter("precipitation.precip_rate", 0.9));
    r.setup.Add(MakeStormForcing(6 * kW, 0.2, 3));
    RunFeed f;
    f.check = Dia::Core::StringCRC("chk.probe");
    r.feeds.Add(f);
    rig.plan.AddRun(r);
    const RunOutcome outcome = rig.Execute();
    ASSERT_TRUE(outcome.executed) << outcome.error.AsCStr();
    ASSERT_TRUE(seen.called);
    EXPECT_TRUE(seen.hasPrimary);
    EXPECT_NE(seen.terrainViaHook, nullptr);
    EXPECT_EQ(seen.terrainViaHook, seen.terrainViaWorld);
    EXPECT_FLOAT_EQ(seen.precipRatePrimary, 0.9f);
    EXPECT_EQ(seen.holdPrimary, 3u);
    EXPECT_EQ(seen.scriptedKindData, nullptr);
}

TEST(SimRunnerRunData, ComparisonRunKeepsItsOwnDataAfterTheAdapterMovedOn)
{
    Rig rig;
    Seen seen;
    ProbeCheck probe(seen, true);
    rig.registry.Add(probe);
    RunSpec a = rig.Spec("a");
    a.setup.Add(MakeSetParameter("precipitation.precip_rate", 0.9));
    a.setup.Add(MakeStormForcing(6 * kW, 0.2, 3));
    RunFeed f;
    f.check = Dia::Core::StringCRC("chk.probe");
    f.hasComparison = true;
    f.comparisonOf.SetText("b");
    a.feeds.Add(f);
    RunSpec b = rig.Spec("b");
    b.setup.Add(MakeSetParameter("precipitation.precip_rate", 0.3));
    rig.plan.AddRun(a);
    rig.plan.AddRun(b);
    const RunOutcome outcome = rig.Execute();
    ASSERT_TRUE(outcome.executed) << outcome.error.AsCStr();
    ASSERT_TRUE(seen.called);
    EXPECT_TRUE(seen.hasPrimary);
    EXPECT_TRUE(seen.hasComparison);
    EXPECT_FLOAT_EQ(seen.precipRatePrimary, 0.9f);
    EXPECT_FLOAT_EQ(seen.precipRateComparison, 0.3f);
    EXPECT_EQ(seen.holdPrimary, 3u);
    EXPECT_EQ(seen.holdComparison, 0u);
}

TEST(SimRunnerRunData, RunnerWithAdapterThatSuppliesNothingGivesChecksNull)
{
    Draoi::HexWorld::SimRunner::Testing::StubWorldSource source;
    source.AddWorld("w.one", 4);
    Draoi::HexWorld::SimRunner::Testing::ScriptedAdapter adapter;
    CheckRegistry registry;
    BaselineStore baseline;
    Seen seen;
    ProbeCheck probe(seen, false);
    registry.Add(probe);
    RunPlan plan;
    RunSpec r;
    r.id.SetText("a");
    r.world = Dia::Core::StringCRC("w.one");
    r.weeks = 2;
    RunFeed f;
    f.check = Dia::Core::StringCRC("chk.probe");
    r.feeds.Add(f);
    plan.AddRun(r);
    RunOptions options;
    options.source = &source;
    options.adapter = &adapter;
    RunReport report;
    SimRunner::Run(plan, registry, baseline, options, report);
    EXPECT_TRUE(seen.called);
    EXPECT_FALSE(seen.hasPrimary);
}
