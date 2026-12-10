// WeatherTestbed Feature 1, plan row 12 (AC 15): Sync and Deferred world-step modes commit identical weather.
// The real WorldStepModule and the real WeatherModule run over the same hand-built terrain, once in each mode, with a
// thread-free launcher (WsTest::Harness autoComplete) and a SerialExecutor inside the stage. Sync applies week n on the
// kick day 7n; Deferred applies it apply_after_steps (7, the stage manifest's value) days later. The equivalence point is
// therefore the same NUMBER OF APPLIED WEEKS: Sync is stepped to day 7*52, Deferred to day 7*52 + 7. Both then hold 52
// applied weeks and every committed weather field must match cell by cell.
#include <gtest/gtest.h>

#include <World/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <World/Weather/WeatherMessages.h>
#include "../WorldStep/WorldStepTestRig.h"
#include <DiaMessageBus/Bus.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include "WeatherTestWorld.h"

#include <sstream>
#include <string>

namespace
{
using Dia::Core::StringCRC;
namespace WT = Draoi::HexWorld::Weather::Testing;
using Draoi::HexWorld::Weather::WeatherFields;

constexpr uint32_t kWeeks = 52;
constexpr uint32_t kApplyAfter = 7;

class HandWorld : public CoW::Weather::IWeatherWorldSource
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

struct NoHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override {}
    void Release() override {}
};

class Probe : public CoW::WeatherModule
{
public:
    explicit Probe(const StringCRC& id) : CoW::WeatherModule(id) {}
    Dia::ApplicationFlow::StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
};

struct ModeRig
{
    explicit ModeRig(bool deferred)
        : harness(WsTest::Config("weather", kApplyAfter, deferred))
        , module(StringCRC("WeatherModule"))
    {
        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        bus.RegisterType<CoW::WorldGenerationFailed, 4>();
        bus.RegisterType<CoW::WeatherUpdated, 4>();
        CoW::WeatherModule::TestHosts hosts;
        hosts.worldStep = &harness.module;
        hosts.bus = &bus;
        hosts.worldSource = &world;
        hosts.generationHold = &hold;
        module.UseTestHosts(hosts);
        module.GetStage().SetRegistry(&WT::TestRegistry());
        module.GetStage().SetParameters(WT::MakeTestParams());
        module.GetStage().SetSpinupWeeks(4);
        module.GetStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kSynchronous);
        started = (module.CallStart() == Dia::ApplicationFlow::StartResult::kReady);
        if (started)
        {
            CoW::WorldGenerationComplete msg;
            msg.worldRevision = 1;
            bus.Broadcast(msg);
            bus.Update();
            module.GetStage().Update();
        }
    }
    ~ModeRig() { if (started) module.CallStop(); }

    // Production order per sim day; the stage's own Update runs after the world step (job hand-off).
    void StepToDay(uint64_t lastDay)
    {
        for (uint64_t d = 1; d <= lastDay; ++d)
        {
            harness.StepDay(d);
            module.GetStage().Update();
        }
    }
    uint64_t Applied() const { return harness.module.IsDeferred() ? harness.module.ApplyCount() : harness.module.SyncStepCount(); }

    WsTest::Harness harness;
    Probe module;
    Dia::MessageBus::Bus bus;
    HandWorld world;
    NoHold hold;
    bool started = false;
};

// Empty string when equal; otherwise "<field>[cell] a vs b" for the first difference.
std::string FirstDifference(const WeatherFields& a, const WeatherFields& b)
{
    struct Named { const char* name; const Dia::Core::Containers::DynamicArray<float>& x; const Dia::Core::Containers::DynamicArray<float>& y; };
    const Named fields[] = {
        { "moisture", a.moisture, b.moisture }, { "temperature", a.temperature, b.temperature },
        { "pressure", a.pressure, b.pressure }, { "windDirection", a.windDirection, b.windDirection },
        { "windSpeed", a.windSpeed, b.windSpeed }, { "precipitation", a.precipitation, b.precipitation },
        { "cloudCover", a.cloudCover, b.cloudCover }, { "waterToGround", a.waterToGround, b.waterToGround },
        { "snowPack", a.snowPack, b.snowPack }, { "pressureAnomaly", a.pressureAnomaly, b.pressureAnomaly },
    };
    for (const Named& f : fields)
    {
        if (f.x.Size() != f.y.Size())
        {
            std::ostringstream s; s << f.name << " size " << f.x.Size() << " vs " << f.y.Size();
            return s.str();
        }
        for (uint32_t i = 0; i < f.x.Size(); ++i)
        {
            if (f.x[i] != f.y[i])
            {
                std::ostringstream s; s.precision(9); s << f.name << "[" << i << "] " << f.x[i] << " vs " << f.y[i];
                return s.str();
            }
        }
    }
    return std::string();
}
}

TEST(WeatherTestbedModeEquivalence, FiftyTwoAppliedWeeksCommitIdenticalFieldsInSyncAndDeferred)
{
    ModeRig sync(false);
    ModeRig deferred(true);
    ASSERT_TRUE(sync.started);
    ASSERT_TRUE(deferred.started);
    ASSERT_FALSE(sync.harness.module.IsDeferred());
    ASSERT_TRUE(deferred.harness.module.IsDeferred());

    sync.StepToDay(7u * kWeeks);                         // week n applies on its kick day 7n
    deferred.StepToDay(7u * kWeeks + kApplyAfter);       // week n applies on day 7n + 7

    ASSERT_EQ(kWeeks, sync.Applied());
    ASSERT_EQ(kWeeks, deferred.Applied());

    const auto* a = sync.module.GetStage().CommittedSim();
    const auto* b = deferred.module.GetStage().CommittedSim();
    ASSERT_NE(nullptr, a);
    ASSERT_NE(nullptr, b);
    EXPECT_EQ(a->GetCommittedWeek(), b->GetCommittedWeek());
    EXPECT_EQ(a->GetCommittedDay(), b->GetCommittedDay());
    ASSERT_EQ(48u, a->Fields().CellCount());
    ASSERT_EQ(48u, b->Fields().CellCount());
    EXPECT_EQ(std::string(), FirstDifference(a->Fields(), b->Fields()));

    // The fields moved: a run that never changed anything would make the comparison vacuous.
    const auto seeded = a->GetPreviousSnapshot();
    EXPECT_NE(std::string(), FirstDifference(a->Fields(), seeded));
}
