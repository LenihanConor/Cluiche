#include "pch.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <cstring>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>
#include <Modules/HexWorldAssetBundle/BundleHealthReporter.h>
#include <Modules/HexWorldAssetBundle/BundleBusEventSink.h>
#include <Modules/HexWorldAssetBundle/HexWorldAssetBundleMetrics.h>
#include <Modules/HexWorldAssetBundle/HexWorldAssetBundleMessages.h>
#include <DiaMessageBus/Bus.h>
#include <DiaObservation/Metric/Counter.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DiaObservation/Metric/MetricRegistry.h>

using namespace CoW;
using namespace CoW::Testing;
using Dia::Core::StringCRC;
using Dia::Observation::Health::HealthStatus;

namespace {
uint64_t CounterValue(const char* name)
{
    return Dia::Observation::Metric::MetricRegistry::Instance().RegisterCounter(StringCRC(name))->Value();
}
}

TEST(HexWorldAssetBundleHealth, OkBeforeAnyLoad)
{
    BundleLoaderFixture f;
    BundleLoader loader(f.seams);
    BundleHealthReporter health(loader);
    EXPECT_EQ(HealthStatus::kOK, health.Report().status);
    EXPECT_EQ(StringCRC("cow.worldbundle"), health.GetReporterName());
}

TEST(HexWorldAssetBundleHealth, DegradedOnPartialThenOkAfterAGoodLoad)
{
    BundleLoaderFixture f;
    f.hydro.SetNotReadyCalls(1000000);
    BundleLoader loader(f.seams);
    BundleHealthReporter health(loader);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f, 200, 1.0);
    ASSERT_EQ(BundleLoadState::Partial, loader.State());
    const auto h = health.Report();
    EXPECT_EQ(HealthStatus::kDegraded, h.status);
    EXPECT_EQ(StringCRC("partial"), h.reason);
    EXPECT_EQ(1u, h.warnings);

    f.hydro.SetNotReadyCalls(0);
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);
    ASSERT_EQ(BundleLoadState::Done, loader.State());
    EXPECT_EQ(HealthStatus::kOK, health.Report().status);
}

TEST(HexWorldAssetBundleHealth, DegradedOnFailedThenOkAfterAGoodLoad)
{
    BundleLoaderFixture f;
    BundleLoader loader(f.seams);
    BundleHealthReporter health(loader);
    std::string err;
    loader.RequestLoad("no_such_bundle", err);
    RunToEnd(loader, f);
    ASSERT_EQ(BundleLoadState::Failed, loader.State());
    const auto h = health.Report();
    EXPECT_EQ(HealthStatus::kDegraded, h.status);
    EXPECT_EQ(StringCRC("failed"), h.reason);
    EXPECT_EQ(1u, h.errors);

    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);
    ASSERT_EQ(BundleLoadState::Done, loader.State());
    EXPECT_EQ(HealthStatus::kOK, health.Report().status);
}

TEST(HexWorldAssetBundleHealth, OkWhileALoadIsInFlight)
{
    BundleLoaderFixture f;
    BundleLoader loader(f.seams);
    BundleHealthReporter health(loader);
    std::string err;
    loader.RequestLoad("isle", err);
    loader.Update();
    EXPECT_TRUE(loader.IsLoading());
    EXPECT_EQ(HealthStatus::kOK, health.Report().status);
}

TEST(HexWorldAssetBundleMetrics, PublishAdvancesCountersByTheDelta)
{
    BundleLoaderCounters c;
    HexWorldAssetBundleMetrics metrics(c);
    const uint64_t loads = CounterValue("cow.worldbundle.loads");
    const uint64_t failures = CounterValue("cow.worldbundle.failures");
    const uint64_t partials = CounterValue("cow.worldbundle.partials");
    const uint64_t packs = CounterValue("cow.worldbundle.packs_applied");

    c.loads = 2; c.failures = 1; c.partials = 3; c.packsApplied = 4; c.lastStepMs = 12.5;
    metrics.Publish();
    EXPECT_EQ(loads + 2, CounterValue("cow.worldbundle.loads"));
    EXPECT_EQ(failures + 1, CounterValue("cow.worldbundle.failures"));
    EXPECT_EQ(partials + 3, CounterValue("cow.worldbundle.partials"));
    EXPECT_EQ(packs + 4, CounterValue("cow.worldbundle.packs_applied"));
    EXPECT_DOUBLE_EQ(12.5, Dia::Observation::Metric::MetricRegistry::Instance().RegisterGauge(StringCRC("cow.worldbundle.step_ms"))->Value());

    metrics.Publish();   // no change: no double count
    EXPECT_EQ(loads + 2, CounterValue("cow.worldbundle.loads"));
    c.loads = 3;
    metrics.Publish();
    EXPECT_EQ(loads + 3, CounterValue("cow.worldbundle.loads"));
}

TEST(HexWorldAssetBundleMetrics, LoaderCountersFeedTheMetrics)
{
    BundleLoaderFixture f;
    BundleLoader loader(f.seams);
    HexWorldAssetBundleMetrics metrics(loader.Counters());
    const uint64_t loads = CounterValue("cow.worldbundle.loads");
    const uint64_t packs = CounterValue("cow.worldbundle.packs_applied");
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);
    metrics.Publish();
    EXPECT_EQ(loads + 1, CounterValue("cow.worldbundle.loads"));
    EXPECT_EQ(packs + 4, CounterValue("cow.worldbundle.packs_applied"));   // weather, ecology, hydro, start state
}

TEST(HexWorldAssetBundleMetrics, MsPerStepComesFromTheClock)
{
    BundleLoaderFixture f;
    double t = 0.0;
    f.seams.clock = [&t]() { t += 0.010; return t; };   // each clock read advances 10 ms
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    loader.Update();
    EXPECT_GT(loader.Counters().lastStepMs, 0.0);
    EXPECT_NEAR(10.0, loader.Counters().lastStepMs, 1e-6);
}

TEST(HexWorldAssetBundleEvents, BusSinkPublishesLoadedAndFailed)
{
    Dia::MessageBus::Bus bus;
    bus.Initialize();
    bus.RegisterType<WorldBundleLoaded, 4>();
    bus.RegisterType<WorldBundleFailed, 4>();
    WorldBundleLoaded loaded; bool gotLoaded = false;
    WorldBundleFailed failed; bool gotFailed = false;
    auto s1 = bus.Subscribe<WorldBundleLoaded>(StringCRC("t"), [&](const WorldBundleLoaded& m) { loaded = m; gotLoaded = true; });
    auto s2 = bus.Subscribe<WorldBundleFailed>(StringCRC("t"), [&](const WorldBundleFailed& m) { failed = m; gotFailed = true; });
    BundleBusEventSink sink([&bus]() { return &bus; });

    BundleLoaderFixture f;
    f.seams.events = &sink;
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);
    loader.RequestLoad("no_such_bundle", err);
    RunToEnd(loader, f);
    bus.Update();

    ASSERT_TRUE(gotLoaded);
    EXPECT_EQ(StringCRC("isle").Value(), loaded.bundleId);
    ASSERT_TRUE(gotFailed);
    EXPECT_EQ(StringCRC("no_such_bundle").Value(), failed.bundleId);
    EXPECT_EQ(1u, failed.step);
    EXPECT_GT(std::strlen(failed.message), 0u);
}

TEST(HexWorldAssetBundleEvents, BusSinkRegistersTheTypesItself)
{
    Dia::MessageBus::Bus bus;
    bus.Initialize();
    BundleBusEventSink sink([&bus]() { return &bus; });
    sink.OnLoaded(5u);
    EXPECT_TRUE(bus.Subscribe<WorldBundleLoaded>(StringCRC("t"), [](const WorldBundleLoaded&) {}).IsValid());
    EXPECT_TRUE(bus.Subscribe<WorldBundleFailed>(StringCRC("t"), [](const WorldBundleFailed&) {}).IsValid());
}

TEST(HexWorldAssetBundleEvents, BusSinkWithoutABusDropsEventsQuietly)
{
    BundleBusEventSink none([]() -> Dia::MessageBus::Bus* { return nullptr; });
    none.OnLoaded(1u);
    none.OnFailed(1u, 2u, "x");
    BundleBusEventSink empty{ BundleBusEventSink::BusResolver() };
    empty.OnLoaded(1u);
    EXPECT_TRUE(true);
}

TEST(HexWorldAssetBundleLogs, EachStepLogsInfoOnceEvenWhileTerrainPolls)
{
    BundleLoaderFixture f;
    f.terrainSignal = FakeTerrain(5);   // pending for 5 polls
    f.seams.terrain = &f.terrainSignal;
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);
    ASSERT_EQ(BundleLoadState::Done, loader.State());
    int stepLines = 0;
    for (const auto& l : f.logLines)
        if (l.first == BundleLogLevel::Info && l.second.rfind("step ", 0) == 0) ++stepLines;
    EXPECT_EQ(6, stepLines);   // prepare, snapshot, apply_parameters, terrain, ready, start_state
    EXPECT_EQ(1, std::count_if(f.logLines.begin(), f.logLines.end(),
        [](const auto& l) { return l.second == "step terrain"; }));
    EXPECT_EQ(0, f.CountLogs(BundleLogLevel::Error));
}

TEST(HexWorldAssetBundleLogs, ASecondLoadLogsItsStepsAgain)
{
    BundleLoaderFixture f;
    BundleLoader loader(f.seams);
    std::string err;
    for (int i = 0; i < 2; ++i) { loader.RequestLoad("isle", err); RunToEnd(loader, f); }
    int prepares = 0;
    for (const auto& l : f.logLines) if (l.second == "step prepare") ++prepares;
    EXPECT_EQ(2, prepares);
}

TEST(HexWorldAssetBundleLogs, FailureLogsOneError)
{
    BundleLoaderFixture f;
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("no_such_bundle", err);
    RunToEnd(loader, f);
    EXPECT_EQ(1, f.CountLogs(BundleLogLevel::Error));
}
