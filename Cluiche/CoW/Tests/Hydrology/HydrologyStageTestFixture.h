// Shared fixture for the HydrologyStage suites (TestHydrologyStage.cpp, TestHydrologyStageDfs.cpp). Header-only; every
// definition lives in an unnamed namespace so each test TU gets its own copy.
#pragma once

#include <gtest/gtest.h>

#include <chrono>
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
inline HydrologyTerrain MakeLandTerrain()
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
        view.contentHash = contentHash;
        return true;
    }
    uint64_t contentHash = 0;   // the world content hash the source reports (0 = absent)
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
inline bool SameArray(const A& a, const A& b)
{
    if (a.Size() != b.Size()) return false;
    return a.Size() == 0 || std::memcmp(&a[0], &b[0], a.Size() * sizeof(a[0])) == 0;
}

inline bool SameFields(const Draoi::HexWorld::Hydrology::HydrologyFields& a, const Draoi::HexWorld::Hydrology::HydrologyFields& b)
{
    return SameArray(a.surfaceWater, b.surfaceWater) && SameArray(a.soilMoisture, b.soilMoisture) &&
           SameArray(a.groundWater, b.groundWater) && SameArray(a.riverStore, b.riverStore) &&
           SameArray(a.riverFlow, b.riverFlow) && SameArray(a.ice, b.ice) && SameArray(a.openWater, b.openWater);
}

inline double StepMs()
{
    auto* g = Dia::Observation::Metric::MetricRegistry::Instance().FindGauge(
        Dia::Core::StringCRC(CoW::World::MetricName(CoW::World::kHydro, "step_ms").c_str()));
    return g != nullptr ? g->Value() : -1.0;
}

inline uint64_t DiscardedCount()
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
