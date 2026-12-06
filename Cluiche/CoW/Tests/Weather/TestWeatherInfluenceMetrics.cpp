// A4 weather-influence Task 19: the influence metrics and logs (ACs 52, 53). Metrics are written once per applied step
// from the stage's commit observer; each rejection logs one Warning naming the reason and the source.
#include <gtest/gtest.h>

#include <string.h>
#include <string>
#include <vector>

#include <DiaObservation/Log/ISink.h>
#include <DiaObservation/Log/LogEntry.h>
#include <DiaObservation/Log/Logger.h>
#include <DiaObservation/Metric/Counter.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <Modules/WeatherDebug/WeatherMetrics.h>
#include <Shared/Weather/WeatherStage.h>
#include <Shared/World/WorldSimNames.h>

#include "WeatherTestWorld.h"

namespace
{
namespace Metric = Dia::Observation::Metric;
namespace Log = Dia::Observation::Log;
namespace WT = Draoi::HexWorld::Weather::Testing;
using CoW::Weather::WeatherStage;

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

class TextSource : public CoW::Weather::IWeatherSidecarSource
{
public:
    explicit TextSource(const std::string& t) : text(t) {}
    bool Read(std::string& out, std::string&) override { out = text; return true; }
    std::string text;
};

const char* kKindsData =
    "{\"format\":\"draoi.weather_influence_kinds\",\"version\":1,\"kinds\":["
    "{\"id\":\"warmer\",\"name\":\"Warmer\",\"mode\":\"sustained\",\"temperature\":0.1}]}";
const char* kKindsSidecar =
    "{\"format\":\"dia.value_schema\",\"version\":1,\"for\":\"draoi.weather_influence_kinds\",\"entries\":["
    "{\"key\":\"kinds[].pressure\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].temperature\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].moisture\",\"min\":-0.5,\"max\":0.5,\"default\":0.0},"
    "{\"key\":\"kinds[].water\",\"min\":-1.0,\"max\":1.0,\"default\":0.0}]}";

class CaptureSink : public Log::ISink
{
public:
    struct Line { Log::LogLevel level; std::string text; };
    void OnLogEntry(const Log::LogEntry& e) override
    {
        if (strstr(e.message, "WTH: influence") != nullptr || strstr(e.message, "influences removed") != nullptr)
        {
            lines.push_back({ e.level, e.message });
        }
    }
    const char* GetName() const override { return "InfluenceMetricsSink"; }
    unsigned Count(Log::LogLevel level, const char* needle) const
    {
        unsigned n = 0;
        for (const Line& l : lines) { if (l.level == level && l.text.find(needle) != std::string::npos) { ++n; } }
        return n;
    }
    std::vector<Line> lines;
};

class WeatherInfluenceMetricsTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        auto& l = Log::Logger::Instance();
        l.RegisterThreadBuffer();
        l.RegisterSink(&sink);
        stage.SetWorldSource(&source);
        stage.SetRegistry(&WT::TestRegistry());
        stage.SetParameters(WT::MakeTestParams());
        stage.SetSpinupWeeks(4);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(WeatherStage::LaunchMode::kManual);
        TextSource data(kKindsData), side(kKindsSidecar);
        ASSERT_TRUE(stage.LoadInfluenceKinds(data, side, "influence_kinds.json"));
        stage.SetCommitObserver([this](const Draoi::HexWorld::Weather::WeatherSimulation& sim, uint64_t) {
            ++observed;
            lastPassMs = static_cast<double>(sim.GetLastProfile().wallMicros[Draoi::HexWorld::Weather::kProfileIndex(Draoi::HexWorld::Weather::PassId::Influence)]) / 1000.0;
            metrics.RecordInfluences(stage.InfluenceCount(), stage.InfluencesRejectedCount(), lastPassMs);
        });
        stage.Start();
        stage.OnWorldComplete(1);
        while (stage.RunNextJob()) {}
        stage.Update();
        ASSERT_TRUE(stage.IsReadyForRevision(1));
        sink.lines.clear();
        observed = 0;
    }
    void TearDown() override
    {
        stage.Stop();
        auto& l = Log::Logger::Instance();
        l.FlushSync();
        l.UnregisterSink(&sink);
        l.UnregisterThreadBuffer();
    }
    void Step(uint64_t day)
    {
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
    }
    const CaptureSink& Sink()
    {
        Log::Logger::Instance().FlushSync();
        return sink;
    }

    CaptureSink sink;
    FakeWorldSource source;
    FakeHold hold;
    CoW::WeatherDebug::WeatherMetrics metrics;
    WeatherStage stage;
    Dia::ParallelExecutor::SerialExecutor exec;
    uint32_t observed = 0;
    double lastPassMs = -1.0;
};
}

// AC 52: both metrics exist with MetricInfo
TEST(WeatherInfluenceMetrics, BothMetricsRegisterWithInfo)
{
    CoW::WeatherDebug::WeatherMetrics metrics;
    auto& registry = Metric::MetricRegistry::Instance();
    ASSERT_NE(nullptr, registry.FindGauge(Name("influences_active")));
    ASSERT_NE(nullptr, registry.FindCounter(Name("influences_rejected")));
    for (const char* n : { "influences_active", "influences_rejected" })
    {
        const Metric::MetricInfo* info = registry.GetInfo(Name(n));
        ASSERT_NE(nullptr, info) << n;
        EXPECT_NE('\0', info->label[0]) << n;
        EXPECT_NE('\0', info->unit[0]) << n;
    }
}

// AC 52: written once per applied step, not on add or reject
TEST_F(WeatherInfluenceMetricsTest, ValuesUpdateOnlyAtAppliedSteps)
{
    const uint64_t rejectedBefore = CounterValue("influences_rejected");
    ASSERT_TRUE(stage.AddInfluence(WT::MakeCircleDesc("warmer", 20, 3, 0.9f, 4)).Ok());
    EXPECT_FALSE(stage.AddInfluence(WT::MakeCircleDesc("nokind", 20, 3, 0.9f, 4)).Ok());
    EXPECT_DOUBLE_EQ(0.0, GaugeValue("influences_active")) << "nothing written before an applied step";
    EXPECT_EQ(rejectedBefore, CounterValue("influences_rejected"));

    Step(0);
    ASSERT_EQ(1u, observed);
    EXPECT_DOUBLE_EQ(1.0, GaugeValue("influences_active"));
    EXPECT_EQ(rejectedBefore + 1, CounterValue("influences_rejected"));

    Step(7);
    EXPECT_EQ(rejectedBefore + 1, CounterValue("influences_rejected")) << "the counter adds only new rejections";

    EXPECT_FALSE(stage.AddInfluence(WT::MakeCircleDesc("nokind", 20, 3, 0.9f, 4)).Ok());
    EXPECT_FALSE(stage.AddInfluence(WT::MakeCircleDesc("warmer", 20, 3, 0.9f, 0)).Ok());
    Step(14);
    EXPECT_EQ(rejectedBefore + 3, CounterValue("influences_rejected"));
}

// AC 52: a discarded step writes nothing
TEST_F(WeatherInfluenceMetricsTest, ADiscardedStepWritesNothing)
{
    ASSERT_TRUE(stage.AddInfluence(WT::MakeCircleDesc("warmer", 20, 3, 0.9f, 4)).Ok());
    Step(0);
    ASSERT_EQ(1u, observed);
    const double activeBefore = GaugeValue("influences_active");
    EXPECT_FALSE(stage.AddInfluence(WT::MakeCircleDesc("nokind", 20, 3, 0.9f, 4)).Ok());
    const uint64_t rejectedBefore = CounterValue("influences_rejected");
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(7));
    stage.Run(exec);
    stage.OnWorldComplete(2);   // the world changes mid-step: the step is discarded
    stage.Commit();
    EXPECT_EQ(1u, observed);
    EXPECT_DOUBLE_EQ(activeBefore, GaugeValue("influences_active"));
    EXPECT_EQ(rejectedBefore, CounterValue("influences_rejected"));
}

// AC 53: one Warning per rejection naming the reason and the source
TEST_F(WeatherInfluenceMetricsTest, EachRejectionLogsOneWarningNamingTheReasonAndTheSource)
{
    const auto result = stage.AddInfluence(WT::MakeCircleDesc("nokind", 20, 3, 0.9f, 4, Draoi::HexWorld::Weather::InfluenceFalloff::Smooth, "stormcaller", 7));
    ASSERT_FALSE(result.Ok());
    const CaptureSink& s = Sink();
    EXPECT_EQ(1u, s.Count(Log::LogLevel::kWarning, "influence refused"));
    EXPECT_EQ(1u, s.Count(Log::LogLevel::kWarning, Draoi::HexWorld::Weather::InfluenceRejectReasonName(result.reason)));
    EXPECT_EQ(1u, s.Count(Log::LogLevel::kWarning, "stormcaller/7"));
    EXPECT_EQ(0u, s.Count(Log::LogLevel::kInfo, "added"));
}

// AC 53: add, remove and expiry log Info
TEST_F(WeatherInfluenceMetricsTest, AddRemoveAndExpiryLogInfo)
{
    const auto a = stage.AddInfluence(WT::MakeCircleDesc("warmer", 20, 3, 0.9f, 4, Draoi::HexWorld::Weather::InfluenceFalloff::Smooth, "stormcaller", 7));
    const auto b = stage.AddInfluence(WT::MakeCircleDesc("warmer", 21, 3, 0.9f, 1, Draoi::HexWorld::Weather::InfluenceFalloff::Smooth, "tide", 2));
    ASSERT_TRUE(a.Ok());
    ASSERT_TRUE(b.Ok());
    EXPECT_EQ(2u, Sink().Count(Log::LogLevel::kInfo, "added"));
    EXPECT_EQ(1u, Sink().Count(Log::LogLevel::kInfo, "stormcaller/7"));

    Step(0);   // b has a one-week lifetime: it expires at this commit
    EXPECT_EQ(1u, Sink().Count(Log::LogLevel::kInfo, "expired"));
    EXPECT_EQ(2u, Sink().Count(Log::LogLevel::kInfo, "tide/2")) << "the add line and the expiry line";

    EXPECT_TRUE(stage.RemoveInfluence(a.id));
    EXPECT_EQ(1u, Sink().Count(Log::LogLevel::kInfo, "removed (kind"));
    EXPECT_FALSE(stage.RemoveInfluence(a.id));
    EXPECT_EQ(1u, Sink().Count(Log::LogLevel::kInfo, "removed (kind")) << "a missing id logs nothing";
}

// AC 53: exactly one Info when the book is cleared (and none when it was empty)
TEST_F(WeatherInfluenceMetricsTest, ClearingTheBookLogsOneInfoAndAnEmptyBookLogsNone)
{
    EXPECT_EQ(0u, stage.ClearInfluences());
    EXPECT_EQ(0u, Sink().Count(Log::LogLevel::kInfo, "influence book cleared"));
    ASSERT_TRUE(stage.AddInfluence(WT::MakeCircleDesc("warmer", 20, 3, 0.9f, 4)).Ok());
    ASSERT_TRUE(stage.AddInfluence(WT::MakeCircleDesc("warmer", 22, 3, 0.9f, 4)).Ok());
    EXPECT_EQ(2u, stage.ClearInfluences());
    EXPECT_EQ(1u, Sink().Count(Log::LogLevel::kInfo, "influence book cleared"));
}

// influence_pass_ms: registered with info, 0 when pass 0 was skipped, the profile's wall time otherwise
TEST_F(WeatherInfluenceMetricsTest, PassMsGaugeIsRegisteredZeroWhenSkippedAndTheProfileWallTimeOtherwise)
{
    const Metric::MetricInfo* info = Metric::MetricRegistry::Instance().GetInfo(Name("influence_pass_ms"));
    ASSERT_NE(nullptr, info);
    EXPECT_STREQ("ms", info->unit);
    Step(0);   // empty book: pass 0 is skipped
    EXPECT_DOUBLE_EQ(0.0, GaugeValue("influence_pass_ms"));
    ASSERT_TRUE(stage.AddInfluence(WT::MakeCircleDesc("warmer", 20, 3, 0.9f, 4)).Ok());
    Step(7);
    EXPECT_GE(lastPassMs, 0.0);
    EXPECT_DOUBLE_EQ(lastPassMs, GaugeValue("influence_pass_ms"));
    metrics.RecordInfluences(1, 0, 2.5);
    EXPECT_DOUBLE_EQ(2.5, GaugeValue("influence_pass_ms"));
}

// Per-source reject counts: fixed table, 16 sources then 'other'; the total counter is unchanged
TEST_F(WeatherInfluenceMetricsTest, RejectsAreCountedPerSourceWithAnOtherBucketPastSixteen)
{
    using Draoi::HexWorld::Weather::InfluenceFalloff;
    EXPECT_EQ(0u, stage.RejectedSourceCount());
    EXPECT_FALSE(stage.AddInfluence(WT::MakeCircleDesc("nokind", 20, 3, 0.9f, 4, InfluenceFalloff::Smooth, "stormcaller", 7)).Ok());
    EXPECT_FALSE(stage.AddInfluence(WT::MakeCircleDesc("nokind", 20, 3, 0.9f, 4, InfluenceFalloff::Smooth, "stormcaller", 8)).Ok());
    EXPECT_FALSE(stage.AddInfluence(WT::MakeCircleDesc("nokind", 20, 3, 0.9f, 4, InfluenceFalloff::Smooth, "tide", 1)).Ok());
    ASSERT_TRUE(stage.AddInfluence(WT::MakeCircleDesc("warmer", 20, 3, 0.9f, 4, InfluenceFalloff::Smooth, "tide", 1)).Ok());
    ASSERT_EQ(2u, stage.RejectedSourceCount());
    EXPECT_STREQ("stormcaller", stage.RejectedSource(0).AsChar());
    EXPECT_EQ(2u, stage.RejectedBySource(0));
    EXPECT_STREQ("tide", stage.RejectedSource(1).AsChar());
    EXPECT_EQ(1u, stage.RejectedBySource(1));
    EXPECT_EQ(0u, stage.RejectedOther());
    for (int i = 0; i < 14; ++i)
    {
        const std::string name = "src" + std::to_string(i);
        EXPECT_FALSE(stage.AddInfluence(WT::MakeCircleDesc("nokind", 20, 3, 0.9f, 4, InfluenceFalloff::Smooth, name.c_str(), 1)).Ok());
    }
    EXPECT_EQ(16u, stage.RejectedSourceCount());
    EXPECT_FALSE(stage.AddInfluence(WT::MakeCircleDesc("nokind", 20, 3, 0.9f, 4, InfluenceFalloff::Smooth, "late", 1)).Ok());
    EXPECT_FALSE(stage.AddInfluence(WT::MakeCircleDesc("nokind", 20, 3, 0.9f, 4, InfluenceFalloff::Smooth, "stormcaller", 1)).Ok());
    EXPECT_EQ(16u, stage.RejectedSourceCount());
    EXPECT_EQ(1u, stage.RejectedOther());
    EXPECT_EQ(3u, stage.RejectedBySource(0)) << "a known source keeps counting after the table is full";
    EXPECT_EQ(19u, stage.InfluencesRejectedCount());
}
