// Hydrology F3 Task 11: the HydrologyStage skeleton on WorldStepStageBase (ACs 20, 21, 22 smoke, 31 stage half, 33 stage half,
// 50 smoke, 53). Smoke only for base behaviour: promotion, discard and queue rules are proved in the kit suite.
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

#include <DiaCellLayers/Testing/LogCapture.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>
#include <Shared/CoWCalendar.h>
#include <World/Hydrology/HydrologyStage.h>

namespace
{
using namespace CoW::Hydrology;
using Draoi::HexWorld::Hydrology::FixedWaterInput;
using Draoi::HexWorld::Hydrology::HydrologyParameters;
using Draoi::HexWorld::Hydrology::HydrologySimulation;
using Draoi::HexWorld::Hydrology::HydrologyTerrain;
namespace T = Draoi::HexWorld::Testing;
typedef Dia::Observation::Log::LogLevel Level;

constexpr uint32_t kW = 10;
constexpr uint32_t kH = 8;
constexpr uint32_t kN = kW * kH;

// The two-lakes grid with every non-lake cell set to a land biome (biome 0 is not land, so water would not stay in the soil).
HydrologyTerrain MakeLandTerrain()
{
    HydrologyTerrain t = Draoi::HexWorld::Hydrology::MakeTwoLakesDryBasinRiver();
    const Draoi::HexWorld::BiomeIndex land = T::B("Biome.Grassland");
    for (uint32_t i = 0; i < t.biome.Size(); ++i) { t.biome[i] = land; }
    return t;
}

class FakeWorldSource : public IHydrologyWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, HydrologyTerrain& terrain, Dia::Core::Containers::String256&) override
    {
        terrain = MakeLandTerrain();
        view.present = true;
        view.width = kW;
        view.height = kH;
        return true;
    }
};

struct FakeHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override {}
    void Release() override {}
};

class FakeView : public IWeatherWorkingView
{
public:
    FakeView() : water(kN, 0.3f), temp(kN, 0.6f), snow(kN, 0.0f), glacier(kN, 0.0f) {}
    bool GetWorkingOutput(WeatherWorkingPointers& out) const override
    {
        if (!available) return false;
        out.waterToGround = water.data();
        out.temperature = temp.data();
        out.snowPack = snow.data();
        out.glacierInput = glacier.data();
        out.cellCount = kN;
        return true;
    }
    bool FillGroundWaterInfluence(Dia::Core::Containers::DynamicArray<float>&) const override { return false; }
    std::vector<float> water, temp, snow, glacier;
    bool available = true;
};

// A serial executor that burns wall time inside ParallelFor, so the step has a measurable duration.
class SlowExecutor : public Dia::ParallelExecutor::IParallelExecutor
{
public:
    explicit SlowExecutor(double ms) : mMs(ms) {}
    void ParallelFor(uint32_t count, uint32_t minRange, const Dia::ParallelExecutor::RangeFn& fn) override
    {
        const auto begin = std::chrono::steady_clock::now();
        while (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count() < mMs) {}
        mInner.ParallelFor(count, minRange, fn);
    }
    uint32_t GetLastRangeCount() const override { return mInner.GetLastRangeCount(); }
private:
    Dia::ParallelExecutor::SerialExecutor mInner;
    double mMs;
};

struct NanProvider : public IWaterSinkProvider
{
    void AddSinks(uint64_t, const WaterSinkBuffers& b) override { b.draw[0] = std::numeric_limits<float>::quiet_NaN(); }
};

struct Published
{
    uint64_t week;
    uint64_t committedWeekSeen;
};

template <class A>
bool SameArray(const A& a, const A& b)
{
    if (a.Size() != b.Size()) return false;
    return a.Size() == 0 || std::memcmp(&a[0], &b[0], a.Size() * sizeof(a[0])) == 0;
}

bool SameFields(const Draoi::HexWorld::Hydrology::HydrologyFields& a, const Draoi::HexWorld::Hydrology::HydrologyFields& b)
{
    return SameArray(a.surfaceWater, b.surfaceWater) && SameArray(a.soilMoisture, b.soilMoisture) &&
           SameArray(a.groundWater, b.groundWater) && SameArray(a.riverStore, b.riverStore) &&
           SameArray(a.riverFlow, b.riverFlow) && SameArray(a.ice, b.ice) && SameArray(a.openWater, b.openWater);
}

double StepMs()
{
    auto* g = Dia::Observation::Metric::MetricRegistry::Instance().FindGauge(
        Dia::Core::StringCRC(CoW::World::MetricName(CoW::World::kHydro, "step_ms").c_str()));
    return g != nullptr ? g->Value() : -1.0;
}

uint64_t DiscardedCount()
{
    auto* c = Dia::Observation::Metric::MetricRegistry::Instance().FindCounter(
        Dia::Core::StringCRC(CoW::World::MetricName(CoW::World::kHydro, "discarded_steps").c_str()));
    return c != nullptr ? c->Value() : 0;
}

class HydrologyStageTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        stage.SetWorldSource(&source);
        stage.SetRegistry(&T::ShippedBiomeRegistry());
        stage.SetParametersForTest(params);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(HydrologyStage::LaunchMode::kSynchronous);
        stage.SetWeatherView(&view);
        stage.SetPublishSeam([this](uint64_t week) {
            Published p;
            p.week = week;
            p.committedWeekSeen = stage.CommittedSim() != nullptr ? stage.CommittedSim()->CommittedWeek() : ~0ull;
            published.push_back(p);
        });
        stage.Start();
    }
    void TearDown() override { stage.Stop(); }
    void SpinUp(uint32_t revision)
    {
        stage.OnWorldComplete(revision);
        stage.Update();
    }
    void Step(uint64_t day)
    {
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
    }
    // Initialise + one Step from the same terrain and parameters, driven by `driver` at `week`.
    static void Reference(HydrologySimulation& sim, const HydrologyParameters& p, const FixedWaterInput& driver, uint32_t week)
    {
        Dia::Core::Containers::String256 err;
        const HydrologyTerrain terrain = MakeLandTerrain();
        ASSERT_TRUE(sim.Initialise(terrain, p, T::ShippedBiomeRegistry(), err)) << err.AsCStr();
        Dia::ParallelExecutor::SerialExecutor ex;
        sim.Step(p, driver.ForWeek(week), ex);
    }

    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    FakeWorldSource source;
    FakeHold hold;
    FakeView view;
    HydrologyStage stage;
    Dia::ParallelExecutor::SerialExecutor exec;
    std::vector<Published> published;
};
}

// AC 20: the committed week is WeekOf(stepDay); the input week is WeekOf % (weeks per season * seasons per year), never a literal.
TEST_F(HydrologyStageTest, WeekOfYearComesFromTheRealCalendarConstants)
{
    constexpr uint64_t kWeeksPerYear = CoW::kWeeksPerSeason * CoW::kSeasonsPerYear;
    FixedWaterInput driver(kN);
    Dia::Core::Containers::DynamicArray<float> w, t;
    w.Reserve(60);
    t.Reserve(60);
    for (uint32_t i = 0; i < 60; ++i) { w.Add(i < 52 ? 0.0f : 5.0f); t.Add(0.6f); }   // longer than a year: week 57 is wet, week 5 is dry
    ASSERT_TRUE(driver.SetScript(w, t));
    stage.SetWeatherView(nullptr);
    stage.SetFixedInput(&driver);
    SpinUp(1);

    const uint64_t day = 400;   // WeekOf = 57, week of year = 5
    ASSERT_EQ(57u, CoW::WeekOf(day));
    ASSERT_EQ(5u, CoW::WeekOf(day) % kWeeksPerYear);
    Step(day);

    HydrologySimulation expected, wrong;
    Reference(expected, params, driver, static_cast<uint32_t>(CoW::WeekOf(day) % kWeeksPerYear));
    Reference(wrong, params, driver, static_cast<uint32_t>(CoW::WeekOf(day)));
    ASSERT_FALSE(SameFields(expected.Fields(), wrong.Fields())) << "the script must tell week 5 from week 57";
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_TRUE(SameFields(expected.Fields(), stage.CommittedSim()->Fields()));
    ASSERT_EQ(1u, published.size());
    EXPECT_EQ(CoW::WeekOf(day), published[0].week);
}

TEST_F(HydrologyStageTest, RetriedStepPublishesTheWeekOfTheRepresentedDay)
{
    SpinUp(1);
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(300));   // captured, then retried with an earlier represented day
    const uint64_t earlier = 100;
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(earlier));
    stage.Run(exec);
    stage.Commit();
    ASSERT_EQ(1u, published.size());
    EXPECT_EQ(CoW::WeekOf(earlier), published[0].week);
}

// AC 21
TEST_F(HydrologyStageTest, OneMessagePerAppliedStepAfterCommitWithCommittedWeekSet)
{
    SpinUp(1);
    for (uint32_t i = 0; i < 3; ++i)
    {
        Step(i * CoW::kDaysPerWeek);
        ASSERT_EQ(i + 1u, published.size());
        EXPECT_EQ(CoW::WeekOf(i * CoW::kDaysPerWeek), published[i].week);
        EXPECT_EQ(published[i].week, published[i].committedWeekSeen);   // the week was already set when the message went out
    }
}

TEST_F(HydrologyStageTest, NoMessageDuringSpinUp)
{
    SpinUp(1);
    EXPECT_TRUE(published.empty());
}

// AC 22 smoke
TEST_F(HydrologyStageTest, StepCapturedUnderOneRevisionAndCommittedAfterTheNextIsDiscarded)
{
    SpinUp(1);
    const HydrologySimulation* oldSim = stage.CommittedSim();
    ASSERT_NE(nullptr, oldSim);
    const uint64_t weekBefore = oldSim->CommittedWeek();
    const uint64_t discardedBefore = DiscardedCount();
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(50));
    stage.Run(exec);
    stage.OnWorldComplete(2);   // revision r+1 arrives mid-step
    stage.Commit();
    EXPECT_TRUE(published.empty());
    EXPECT_EQ(weekBefore, oldSim->CommittedWeek());
    EXPECT_EQ(discardedBefore + 1, DiscardedCount());
    stage.Update();
    EXPECT_TRUE(stage.IsReadyForRevision(2));
}

// AC 31 stage half
TEST_F(HydrologyStageTest, NoWaterInputIsNotReadyAndFailingWithOneError)
{
    stage.SetWeatherView(nullptr);
    SpinUp(1);
    EXPECT_FALSE(stage.IsReady());
    stage.Update();   // a second poll must not log again
    EXPECT_FALSE(stage.IsReady());
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kFailing, stage.GetHealth().status);
    EXPECT_EQ(Dia::Core::StringCRC("no_water_input"), stage.GetHealth().reason);
    EXPECT_EQ(static_cast<uint32_t>(CauseCode::kNoWaterInput), stage.GetCauseCode());
    EXPECT_EQ(1u, log.Count(Level::kError));

    stage.SetWeatherView(&view);   // an input appears: the fault clears and the stage becomes ready
    stage.Update();
    EXPECT_TRUE(stage.IsReady());
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kOK, stage.GetHealth().status);
}

TEST_F(HydrologyStageTest, FixedDriverAloneIsEnoughInput)
{
    FixedWaterInput driver(kN);
    ASSERT_TRUE(driver.SetConstant(0.2f, 0.5f));
    stage.SetWeatherView(nullptr);
    stage.SetFixedInput(&driver);
    SpinUp(1);
    EXPECT_TRUE(stage.IsReady());
    Step(0);
    EXPECT_EQ(1u, published.size());
}

// AC 33 stage half
TEST_F(HydrologyStageTest, InvalidViewMakesRunANoOpCommitDiscardsAndTheNextStepWorks)
{
    SpinUp(1);
    Step(0);   // one good step so the committed state is not the initial one
    ASSERT_EQ(1u, published.size());
    const HydrologySimulation* sim = stage.CommittedSim();
    ASSERT_NE(nullptr, sim);
    std::vector<float> soilBefore;
    for (uint32_t i = 0; i < sim->Fields().soilMoisture.Size(); ++i) { soilBefore.push_back(sim->Fields().soilMoisture[i]); }
    const uint64_t weekBefore = sim->CommittedWeek();
    const uint64_t discardedBefore = DiscardedCount();
    log.Clear();

    view.available = false;
    Step(7);
    EXPECT_EQ(1u, published.size());   // nothing published
    EXPECT_EQ(discardedBefore + 1, DiscardedCount());
    EXPECT_EQ(weekBefore, sim->CommittedWeek());
    ASSERT_EQ(soilBefore.size(), sim->Fields().soilMoisture.Size());
    EXPECT_EQ(0, std::memcmp(soilBefore.data(), &sim->Fields().soilMoisture[0], soilBefore.size() * sizeof(float)));
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kDegraded, stage.GetHealth().status);
    EXPECT_EQ(Dia::Core::StringCRC(kCauseInvalidOrDiscardedStep), stage.GetHealth().reason);
    EXPECT_EQ(1u, log.Count(Level::kError));

    view.available = true;
    Step(14);
    EXPECT_EQ(2u, published.size());
    EXPECT_EQ(CoW::WeekOf(14), published[1].week);
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kOK, stage.GetHealth().status);
}

TEST_F(HydrologyStageTest, BadSinkProviderOutputIsDegradedAndRecovers)
{
    NanProvider provider;
    ASSERT_TRUE(stage.RegisterSinkProvider(Dia::Core::StringCRC("test.nan"), &provider));
    SpinUp(1);
    Step(0);
    EXPECT_EQ(1u, published.size());   // the bad cell is replaced by neutral, the step still applies
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kDegraded, stage.GetHealth().status);
    EXPECT_EQ(Dia::Core::StringCRC(kCauseBadProviderOutput), stage.GetHealth().reason);
    ASSERT_TRUE(stage.UnregisterSinkProvider(Dia::Core::StringCRC("test.nan")));
    Step(7);
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kOK, stage.GetHealth().status);
}

// AC 50 smoke
TEST_F(HydrologyStageTest, QueuedMutationsDrainInArrivalOrderAndThe129thIsRefused)
{
    SpinUp(1);
    const uint32_t cell = 5;
    for (uint32_t i = 0; i < CoW::WorldStep::WorldStepStageBase<HydrologySimulation, HydrologyEntry, HydrologyStepLatch>::kQueueCapacity; ++i)
    {
        ASSERT_TRUE(stage.QueueBiomeChange(cell, static_cast<Draoi::HexWorld::BiomeIndex>(i % 3)));
    }
    log.Clear();
    EXPECT_FALSE(stage.QueueBiomeChange(cell, 2));
    EXPECT_EQ(1u, log.Count(Level::kWarning));
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kDegraded, stage.GetHealth().status);
    EXPECT_EQ(Dia::Core::StringCRC(kCauseQueueFull), stage.GetHealth().reason);

    Step(0);
    ASSERT_NE(nullptr, stage.CommittedSim());
    EXPECT_EQ(static_cast<Draoi::HexWorld::BiomeIndex>(127 % 3), stage.CommittedSim()->Terrain().biome[cell]);   // the last entry won
    EXPECT_EQ(0u, stage.QueueCount());
}

// AC 53: the step-time gauge moves only on an applied step
TEST_F(HydrologyStageTest, LastStepMsUpdatesOnlyOnAnAppliedStep)
{
    SpinUp(1);
    SlowExecutor slow(1.0);
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(0));
    stage.Run(slow);
    stage.Commit();
    const double applied = StepMs();
    EXPECT_GE(applied, 1.0);

    SlowExecutor slower(8.0);
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(7));
    stage.Run(slower);
    stage.OnWorldComplete(2);   // discarded
    stage.Commit();
    EXPECT_EQ(applied, StepMs());

    stage.Update();
    SlowExecutor slowest(4.0);
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(14));
    stage.Run(slowest);
    stage.Commit();
    EXPECT_GE(StepMs(), 4.0);
}
