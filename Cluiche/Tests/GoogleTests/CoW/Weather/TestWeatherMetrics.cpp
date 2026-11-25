// A4 Weather-Debug task 20: the weather metrics and the stage's commit observer (applied steps only). ACs 25, 29.
#include <gtest/gtest.h>

#include <DiaObservation/Metric/Counter.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/WeatherForcing.h>
#include <Modules/WeatherDebug/WeatherHistoryEvents.h>
#include <Modules/WeatherDebug/WeatherMetrics.h>
#include <Shared/Weather/WeatherStage.h>
#include <Shared/World/WorldSimNames.h>

#include "WeatherTestWorld.h"

namespace
{
namespace Metric = Dia::Observation::Metric;
namespace WT = Draoi::HexWorld::Weather::Testing;
using CoW::WeatherDebug::WeatherMetrics;

Dia::Core::StringCRC Name(const char* metric) { return Dia::Core::StringCRC(CoW::World::MetricName(CoW::World::kWeather, metric).c_str()); }
double GaugeValue(const char* metric)
{
    Metric::Gauge* g = Metric::MetricRegistry::Instance().FindGauge(Name(metric));
    return g != nullptr ? g->Value() : -1.0;
}
uint64_t CounterValue(const char* metric)
{
    Metric::Counter* c = Metric::MetricRegistry::Instance().FindCounter(Name(metric));
    return c != nullptr ? c->Value() : 0;
}

// AC 25: the three metrics exist with MetricInfo
TEST(WeatherMetrics, TheThreeMetricsAreRegisteredWithInfo)
{
    WeatherMetrics metrics;
    auto& registry = Metric::MetricRegistry::Instance();
    ASSERT_NE(nullptr, registry.FindGauge(Name("raining_cells")));
    ASSERT_NE(nullptr, registry.FindGauge(Name("mean_moisture")));
    ASSERT_NE(nullptr, registry.FindCounter(Name("storm_tracks_dropped")));
    for (const char* n : { "raining_cells", "mean_moisture", "storm_tracks_dropped" })
    {
        const Metric::MetricInfo* info = registry.GetInfo(Name(n));
        ASSERT_NE(nullptr, info) << n;
        EXPECT_NE('\0', info->label[0]) << n;
        EXPECT_NE('\0', info->unit[0]) << n;
    }
}

TEST(WeatherMetrics, RecordWritesTheGaugesAndAddsTheDroppedTracksToTheCounter)
{
    WeatherMetrics metrics;
    Draoi::HexWorld::Weather::WeatherGridTotals totals;
    totals.meanMoisture = 0.42;
    totals.rainingCellCount = 7;
    const uint64_t before = CounterValue("storm_tracks_dropped");
    metrics.Record(totals, 3);
    EXPECT_DOUBLE_EQ(7.0, GaugeValue("raining_cells"));
    EXPECT_DOUBLE_EQ(0.42, GaugeValue("mean_moisture"));
    EXPECT_EQ(before + 3, CounterValue("storm_tracks_dropped"));
    metrics.Record(totals, 0);
    EXPECT_EQ(before + 3, CounterValue("storm_tracks_dropped"));
    totals.rainingCellCount = 2;
    metrics.Record(totals, 2);
    EXPECT_DOUBLE_EQ(2.0, GaugeValue("raining_cells"));
    EXPECT_EQ(before + 5, CounterValue("storm_tracks_dropped"));
}

// ---- the stage's commit observer: applied steps only -------------------------------------------------------------------

class FakeWorldSource : public CoW::Weather::IWeatherWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, Draoi::HexWorld::Weather::WeatherTerrain& terrain) override
    {
        WT::HexTerrainOptions o;
        o.waterColumns = 2;
        o.latitudeRamp = true;
        WeatherTestWorld::CopyTerrain(WT::MakeHexTerrain(8, 6, o), terrain);
        view.present = true;
        view.width = 8;
        view.height = 6;
        return true;
    }
};

struct FakeHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override {}
    void Release() override {}
};

class CountingSink : public CoW::WeatherDebug::IWeatherEventSink
{
public:
    Dia::CellHistory::EmitResult Emit(const char*, uint32_t, const char*, const char*) override { ++count; return Dia::CellHistory::EmitResult::Ok; }
    uint32_t count = 0;
};

class WeatherMetricsCommitObserverTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        stage.SetWorldSource(&source);
        stage.SetRegistry(&WT::TestRegistry());
        stage.SetParameters(WT::MakeTestParams());
        stage.SetSpinupWeeks(4);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kManual);
        events.SetEventSink(&sink);
        stage.SetCommitObserver([this](const Draoi::HexWorld::Weather::WeatherSimulation& sim, uint64_t week) {
            ++observed;
            lastWeek = week;
            events.OnCommit(CoW::WeatherDebug::WeatherCommitView::FromSim(sim, week, stage.StateReplaceCount()));
            metrics.Record(sim.GetGridTotals(), events.LastTracksDropped());
        });
        stage.Start();
        stage.OnWorldComplete(1);
        while (stage.RunNextJob()) {}
        stage.Update();
    }
    void TearDown() override { stage.Stop(); }
    void Step(uint64_t day)
    {
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
    }

    FakeWorldSource source;
    FakeHold hold;
    CountingSink sink;
    CoW::WeatherDebug::WeatherHistoryEvents events;
    WeatherMetrics metrics;
    CoW::Weather::WeatherStage stage;
    Dia::ParallelExecutor::SerialExecutor exec;
    uint32_t observed = 0;
    uint64_t lastWeek = 0;
};

// AC 25: written once per applied step from the committed totals
TEST_F(WeatherMetricsCommitObserverTest, AnAppliedStepNotifiesOnceAndWritesTheGaugesFromTheCommittedTotals)
{
    Step(7);
    ASSERT_EQ(1u, observed);
    EXPECT_EQ(1u, lastWeek);
    const Draoi::HexWorld::Weather::WeatherSimulation* sim = stage.CommittedSim();
    ASSERT_NE(nullptr, sim);
    EXPECT_DOUBLE_EQ(static_cast<double>(sim->GetGridTotals().rainingCellCount), GaugeValue("raining_cells"));
    EXPECT_DOUBLE_EQ(sim->GetGridTotals().meanMoisture, GaugeValue("mean_moisture"));
    EXPECT_EQ(1u, events.AppliedWeeks());
    Step(14);
    EXPECT_EQ(2u, observed);
    EXPECT_EQ(2u, events.AppliedWeeks());
}

// AC 25: a discarded step writes nothing and ages nothing
TEST_F(WeatherMetricsCommitObserverTest, ADiscardedStepWritesNoMetricAndDoesNotAgeTheEvents)
{
    Step(7);
    ASSERT_EQ(1u, observed);
    const double rainingBefore = GaugeValue("raining_cells");
    const double moistureBefore = GaugeValue("mean_moisture");
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(14));
    stage.Run(exec);
    stage.OnWorldComplete(2);   // the world changes mid-step: the step is discarded at Commit
    stage.Commit();
    EXPECT_EQ(1u, observed);
    EXPECT_EQ(1u, events.AppliedWeeks());
    EXPECT_DOUBLE_EQ(rainingBefore, GaugeValue("raining_cells"));
    EXPECT_DOUBLE_EQ(moistureBefore, GaugeValue("mean_moisture"));
}
}
