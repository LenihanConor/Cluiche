// A5 Hydrology-Debug task 27: metrics, health mapping and the once-per-year Warning throttle. ACs 29, 30, 31.
// Suite prefix HydrologyObservation (unit level, over a bare HydrologyStage); the module wiring is covered by the
// HydrologyModuleObservation tests in TestHydrologyModule.cpp.
#include <gtest/gtest.h>

#include <Shared/WorldSimNames.h>
#include <World/Hydrology/Debug/HydroEventConfig.h>
#include <World/Hydrology/Debug/HydrologyMetrics.h>
#include <World/Hydrology/Debug/HydrologyObservation.h>
#include <World/Hydrology/HydrologyCause.h>
#include <World/Hydrology/HydrologyStage.h>

#include <DiaCellLayers/Testing/LogCapture.h>
#include <DiaObservation/Metric/Counter.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DiaObservation/Metric/MetricRegistry.h>

#include <cmath>
#include <limits>

namespace
{
namespace Metric = Dia::Observation::Metric;
using CoW::Hydrology::HydrologyMetrics;
using CoW::Hydrology::HydrologyObservation;
using CoW::Hydrology::HydrologyStage;
using CoW::Hydrology::WeekVerdict;
using CoW::Hydrology::YearWarnThrottle;
using Dia::Core::StringCRC;
using Dia::Observation::Health::HealthStatus;
using Draoi::HexWorld::Hydrology::WaterTotals;

StringCRC Name(const char* metric) { return StringCRC(CoW::World::MetricName(CoW::World::kHydro, metric).c_str()); }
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

WaterTotals CleanTotals()
{
    WaterTotals t;
    t.in = 100.0;
    t.seaOut = 10.0;
    t.etOut = 20.0;
    t.storage = 500.0;
    t.error = 0.0;
    return t;
}

// ---- AC 29: metrics ---------------------------------------------------------------------------------------------------

TEST(HydrologyObservationMetrics, BothMetricsAreRegisteredWithInfo)
{
    HydrologyMetrics metrics;
    auto& registry = Metric::MetricRegistry::Instance();
    ASSERT_NE(nullptr, registry.FindGauge(Name("balance_error")));
    ASSERT_NE(nullptr, registry.FindCounter(Name("events_dropped")));
    for (const char* n : { "balance_error", "events_dropped" })
    {
        const Metric::MetricInfo* info = registry.GetInfo(Name(n));
        ASSERT_NE(nullptr, info) << n;
        EXPECT_NE('\0', info->label[0]) << n;
        EXPECT_NE('\0', info->unit[0]) << n;
    }
}

TEST(HydrologyObservationMetrics, ConstructingRegistersNoStepMsDiscardedStepsOrLargestTreeNodes)
{
    auto& registry = Metric::MetricRegistry::Instance();
    const bool stepMsBefore = registry.FindGauge(Name("step_ms")) != nullptr;
    const bool discardedBefore = registry.FindCounter(Name("discarded_steps")) != nullptr;
    HydrologyMetrics metrics;
    EXPECT_EQ(stepMsBefore, registry.FindGauge(Name("step_ms")) != nullptr);
    EXPECT_EQ(discardedBefore, registry.FindCounter(Name("discarded_steps")) != nullptr);
    EXPECT_EQ(nullptr, registry.FindGauge(Name("largest_tree_nodes")));
    EXPECT_EQ(nullptr, registry.FindCounter(Name("largest_tree_nodes")));
}

TEST(HydrologyObservationMetrics, RecordBalanceWritesTheAbsoluteError)
{
    HydrologyMetrics metrics;
    metrics.RecordBalance(-0.25);
    EXPECT_DOUBLE_EQ(0.25, GaugeValue("balance_error"));
    metrics.RecordBalance(0.5);
    EXPECT_DOUBLE_EQ(0.5, GaugeValue("balance_error"));
    metrics.RecordBalance(0.0);
    EXPECT_DOUBLE_EQ(0.0, GaugeValue("balance_error"));
}

TEST(HydrologyObservationMetrics, EventsDroppedAdvancesByTheDeltaOfTheRunningTotal)
{
    HydrologyMetrics metrics;
    const uint64_t before = CounterValue("events_dropped");
    metrics.RecordEventsDropped(0);
    EXPECT_EQ(before, CounterValue("events_dropped"));
    metrics.RecordEventsDropped(3);
    EXPECT_EQ(before + 3, CounterValue("events_dropped"));
    metrics.RecordEventsDropped(3);   // same total: nothing new
    EXPECT_EQ(before + 3, CounterValue("events_dropped"));
    metrics.RecordEventsDropped(8);
    EXPECT_EQ(before + 8, CounterValue("events_dropped"));
}

// ---- tolerance --------------------------------------------------------------------------------------------------------

TEST(HydrologyObservationTolerance, TheBreachLimitScalesWithTheLargerOfInOutAndOne)
{
    WaterTotals t = CleanTotals();
    t.in = 1000.0;
    t.error = 0.05;   // limit 1e-4 * 1000 = 0.1
    EXPECT_FALSE(HydrologyObservation::OverTolerance(t, 1e-4));
    t.error = -0.2;
    EXPECT_TRUE(HydrologyObservation::OverTolerance(t, 1e-4));
    WaterTotals small;   // everything zero: the floor of 1 applies
    small.error = 5e-5;
    EXPECT_FALSE(HydrologyObservation::OverTolerance(small, 1e-4));
    small.error = 2e-4;
    EXPECT_TRUE(HydrologyObservation::OverTolerance(small, 1e-4));
    WaterTotals out = CleanTotals();
    out.in = 1.0;
    out.etOut = 2000.0;
    out.error = 0.15;   // limit 1e-4 * 2000 = 0.2 (out wins over in)
    EXPECT_FALSE(HydrologyObservation::OverTolerance(out, 1e-4));
}

TEST(HydrologyObservationTolerance, AllFiniteSeesEveryField)
{
    EXPECT_TRUE(HydrologyObservation::AllFinite(CleanTotals()));
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    { WaterTotals t = CleanTotals(); t.error = nan; EXPECT_FALSE(HydrologyObservation::AllFinite(t)); }
    { WaterTotals t = CleanTotals(); t.storage = inf; EXPECT_FALSE(HydrologyObservation::AllFinite(t)); }
    { WaterTotals t = CleanTotals(); t.in = nan; EXPECT_FALSE(HydrologyObservation::AllFinite(t)); }
    { WaterTotals t = CleanTotals(); t.glacierStore = -inf; EXPECT_FALSE(HydrologyObservation::AllFinite(t)); }
}

TEST(HydrologyObservationTolerance, TheConfiguredToleranceIsReadFromTheEventsBlockAndValidated)
{
    CoW::Hydrology::HydroEventConfig cfg;
    EXPECT_FLOAT_EQ(1e-4f, cfg.balanceTolerance);
    Json::Value block;
    block["balance_tolerance"] = 0.01;
    CoW::Hydrology::HydroConfigError err;
    ASSERT_TRUE(CoW::Hydrology::ValidateHydroEventConfig(block, cfg, err));
    EXPECT_FLOAT_EQ(0.01f, cfg.balanceTolerance);
    block["balance_tolerance"] = 0.0;
    EXPECT_FALSE(CoW::Hydrology::ValidateHydroEventConfig(block, cfg, err));
    EXPECT_STREQ("balance_tolerance", err.key.AsCStr());
    EXPECT_FLOAT_EQ(1e-4f, cfg.balanceTolerance);   // defaults on rejection
}

// ---- AC 30: health ----------------------------------------------------------------------------------------------------

class HydrologyObservationHealth : public ::testing::Test
{
protected:
    HydrologyStage stage;
    HydrologyObservation obs{ stage };
    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    HealthStatus Status() const { return stage.GetHealth().status; }
};

TEST_F(HydrologyObservationHealth, ACleanWeekLeavesTheStageOk)
{
    ASSERT_EQ(HealthStatus::kOK, Status());
    EXPECT_EQ(WeekVerdict::kClean, obs.OnCommit(CleanTotals(), 1));
    EXPECT_EQ(HealthStatus::kOK, Status());
}

TEST_F(HydrologyObservationHealth, AnOverToleranceWeekIsDegradedWithTheCauseAndACleanWeekClearsIt)
{
    WaterTotals bad = CleanTotals();
    bad.error = 5.0;   // limit 1e-4 * 100 = 0.01
    EXPECT_EQ(WeekVerdict::kOverTolerance, obs.OnCommit(bad, 1));
    EXPECT_EQ(HealthStatus::kDegraded, Status());
    EXPECT_EQ(StringCRC(CoW::Hydrology::kCauseBalanceOverTolerance), stage.GetHealth().reason);
    EXPECT_EQ(HealthStatus::kDegraded, Status());   // still breaching: still degraded
    obs.OnCommit(bad, 2);
    EXPECT_EQ(HealthStatus::kDegraded, Status());
    EXPECT_EQ(WeekVerdict::kClean, obs.OnCommit(CleanTotals(), 3));
    EXPECT_EQ(HealthStatus::kOK, Status());
}

TEST_F(HydrologyObservationHealth, ANonFiniteTotalIsFailingAndACleanWeekRecovers)
{
    WaterTotals nan = CleanTotals();
    nan.storage = std::numeric_limits<double>::quiet_NaN();
    EXPECT_EQ(WeekVerdict::kNonFinite, obs.OnCommit(nan, 1));
    EXPECT_EQ(HealthStatus::kFailing, Status());
    EXPECT_EQ(static_cast<uint32_t>(CoW::Hydrology::CauseCode::kNonFiniteTotal), stage.GetCauseCode());
    EXPECT_EQ(1u, log.Errors("non-finite"));
    obs.OnCommit(nan, 2);   // still non-finite: one Error only
    EXPECT_EQ(1u, log.Errors("non-finite"));
    EXPECT_EQ(WeekVerdict::kClean, obs.OnCommit(CleanTotals(), 3));
    EXPECT_EQ(HealthStatus::kOK, Status());
}

TEST_F(HydrologyObservationHealth, AnInfiniteErrorIsFailingNotJustDegraded)
{
    WaterTotals t = CleanTotals();
    t.error = std::numeric_limits<double>::infinity();
    EXPECT_EQ(WeekVerdict::kNonFinite, obs.OnCommit(t, 1));
    EXPECT_EQ(HealthStatus::kFailing, Status());
}

TEST_F(HydrologyObservationHealth, ANonFiniteWeekNeverClearsAnotherFaultTheStageAlreadyHas)
{
    stage.FailStage("packs", static_cast<uint32_t>(CoW::Hydrology::CauseCode::kParamLoadFailed));
    WaterTotals nan = CleanTotals();
    nan.error = std::numeric_limits<double>::quiet_NaN();
    obs.OnCommit(nan, 1);
    EXPECT_EQ(static_cast<uint32_t>(CoW::Hydrology::CauseCode::kParamLoadFailed), stage.GetCauseCode());
    obs.OnCommit(CleanTotals(), 2);
    EXPECT_EQ(HealthStatus::kFailing, Status());   // the parameter fault stays
}

TEST_F(HydrologyObservationHealth, ARegistrationFailureIsDegradedNamingTheEntry)
{
    obs.ReportCommandRegistrationFailure("cow.hydro.basins");
    EXPECT_EQ(HealthStatus::kDegraded, Status());
    EXPECT_EQ(StringCRC("cow.hydro.basins"), stage.GetHealth().reason);
    EXPECT_TRUE(obs.CommandRegistrationFailed());
    obs.ClearCommandRegistrationFailure();
    EXPECT_EQ(HealthStatus::kOK, Status());
    EXPECT_FALSE(obs.CommandRegistrationFailed());
}

TEST_F(HydrologyObservationHealth, ACleanWeekDoesNotClearARegistrationFailure)
{
    obs.ReportCommandRegistrationFailure("cow.hydro.find");
    obs.OnCommit(CleanTotals(), 1);
    EXPECT_EQ(HealthStatus::kDegraded, Status());
    EXPECT_EQ(StringCRC("cow.hydro.find"), stage.GetHealth().reason);
}

TEST_F(HydrologyObservationHealth, ClearingTheRegistrationFailureKeepsABalanceBreachDegraded)
{
    WaterTotals bad = CleanTotals();
    bad.error = 5.0;
    obs.ReportCommandRegistrationFailure("cow.hydro.find");
    obs.OnCommit(bad, 1);
    obs.ClearCommandRegistrationFailure();
    EXPECT_EQ(HealthStatus::kDegraded, Status());
    EXPECT_EQ(StringCRC(CoW::Hydrology::kCauseBalanceOverTolerance), stage.GetHealth().reason);
    obs.OnCommit(CleanTotals(), 2);
    EXPECT_EQ(HealthStatus::kOK, Status());
}

TEST_F(HydrologyObservationHealth, ACleanWeekLeavesADegradedCauseTheObservationDidNotSet)
{
    stage.ReportDegradedCause("something_else");
    obs.OnCommit(CleanTotals(), 1);
    EXPECT_EQ(HealthStatus::kDegraded, Status());
    EXPECT_EQ(StringCRC("something_else"), stage.GetHealth().reason);
}

TEST_F(HydrologyObservationHealth, ASetToleranceChangesWhatIsABreach)
{
    WaterTotals t = CleanTotals();
    t.error = 0.5;   // 0.5 > 1e-4 * 100
    obs.SetBalanceTolerance(0.1f);   // 0.1 * 100 = 10
    EXPECT_EQ(WeekVerdict::kClean, obs.OnCommit(t, 1));
    obs.SetBalanceTolerance(-1.0f);  // ignored
    EXPECT_FLOAT_EQ(0.1f, obs.BalanceTolerance());
    obs.SetBalanceTolerance(std::numeric_limits<float>::quiet_NaN());
    EXPECT_FLOAT_EQ(0.1f, obs.BalanceTolerance());
}

// ---- AC 31: Warning throttle ------------------------------------------------------------------------------------------

TEST(HydrologyObservationThrottle, AdmitsOnePerSimulatedYearAndCountsTheSuppressed)
{
    YearWarnThrottle t;
    uint32_t suppressed = 99;
    EXPECT_TRUE(t.Admit(10, suppressed));
    EXPECT_EQ(0u, suppressed);
    for (uint64_t w = 11; w < 62; ++w) { EXPECT_FALSE(t.Admit(w, suppressed)) << w; }   // 51 swallowed
    EXPECT_TRUE(t.Admit(62, suppressed));   // 10 + 52
    EXPECT_EQ(51u, suppressed);
    EXPECT_FALSE(t.Admit(63, suppressed));
    EXPECT_TRUE(t.Admit(114, suppressed));
    EXPECT_EQ(1u, suppressed);
}

TEST(HydrologyObservationThrottle, AWeekBeforeTheLastEmissionStartsOver)
{
    YearWarnThrottle t;
    uint32_t suppressed = 0;
    EXPECT_TRUE(t.Admit(500, suppressed));
    EXPECT_FALSE(t.Admit(501, suppressed));
    EXPECT_TRUE(t.Admit(3, suppressed));   // a load rewound the clock
    EXPECT_EQ(0u, suppressed);
}

TEST(HydrologyObservationThrottle, ResetStartsOver)
{
    YearWarnThrottle t;
    uint32_t suppressed = 0;
    EXPECT_TRUE(t.Admit(1, suppressed));
    EXPECT_FALSE(t.Admit(2, suppressed));
    t.Reset();
    EXPECT_TRUE(t.Admit(3, suppressed));
    EXPECT_EQ(0u, suppressed);
}

TEST_F(HydrologyObservationHealth, BreachWarningsAreOncePerSimulatedYearWithASuppressedCountOnTheNextOne)
{
    WaterTotals bad = CleanTotals();
    bad.error = 5.0;
    for (uint64_t w = 1; w <= 52; ++w) { obs.OnCommit(bad, w); }
    EXPECT_EQ(1u, log.Warnings("balance"));
    EXPECT_EQ(1u, log.Warnings("(0 suppressed"));
    obs.OnCommit(bad, 53);   // 1 + 52: the next year's warning, 51 swallowed in between
    EXPECT_EQ(2u, log.Warnings("balance"));
    EXPECT_EQ(1u, log.Warnings("(51 suppressed"));
}

TEST_F(HydrologyObservationHealth, UnmetDrawsWarnOnTheirOwnThrottle)
{
    WaterTotals bad = CleanTotals();
    bad.error = 5.0;
    bad.drawUnmet = 3.0;
    obs.OnCommit(bad, 1);
    obs.OnCommit(bad, 2);
    EXPECT_EQ(1u, log.Warnings("balance"));
    EXPECT_EQ(1u, log.Warnings("unmet"));
    WaterTotals draws = CleanTotals();
    draws.drawUnmet = 1.0;
    obs.OnCommit(draws, 3);
    EXPECT_EQ(1u, log.Warnings("unmet"));   // inside the year
    obs.OnCommit(draws, 53);
    EXPECT_EQ(2u, log.Warnings("unmet"));
    EXPECT_EQ(1u, log.Warnings("(2 suppressed"));
}

TEST_F(HydrologyObservationHealth, ACleanWeekEmitsNoWarning)
{
    obs.OnCommit(CleanTotals(), 1);
    EXPECT_EQ(0u, log.Warnings());
}

TEST_F(HydrologyObservationHealth, ResetWorldStartsTheThrottleOverAndForgetsTheBreach)
{
    WaterTotals bad = CleanTotals();
    bad.error = 5.0;
    obs.OnCommit(bad, 1);
    obs.OnCommit(bad, 2);
    EXPECT_EQ(1u, log.Warnings("balance"));
    obs.ResetWorld();
    obs.OnCommit(bad, 3);   // the new world warns at once
    EXPECT_EQ(2u, log.Warnings("balance"));
}
}
