// HexWorldHydrology coupled spin-up, plan row 7: the mixed save/restore cases (hydrology-save.md AC 18, 19). Weather and
// Hydrology are driven headless through their test seams; saved records are made by a donor world of each kind and restored
// with the stage's own Restore (the participants only forward to it).
#include <World/Hydrology/HydrologyModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <World/Weather/WeatherModule.h>
#include "HydrologyStageTestFixture.h"
#include "../WorldStep/WorldStepSaveRig.h"
#include <DiaMessageBus/Bus.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <World/Hydrology/HydrologyMessages.h>
#include <World/Hydrology/HydrologySaveParticipant.h>
#include <World/Weather/HydrologySpinUpHost.h>
#include <World/Weather/WeatherMessages.h>
#include <World/Weather/WeatherSaveParticipant.h>
#include <World/WorldGen/WorldGenerationMessages.h>
#include "../Weather/WeatherTestWorld.h"

#include <filesystem>
#include <fstream>
#include <sstream>

namespace
{
using Dia::ApplicationFlow::StartResult;
using Dia::Core::StringCRC;
using Dia::Observation::Health::HealthStatus;
using CoW::WorldStep::RestoreResult;

const char* kWeatherSidecar = "Cluiche/Assets/CoW/Global/Weather/weather_layers.schema.json";
const char* kHydroSidecar = "Cluiche/Assets/CoW/Global/Hydrology/hydro_state.schema.json";

std::string ReadSidecar(const char* relative)
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / relative;
        if (std::filesystem::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }
    ADD_FAILURE() << "sidecar not found: " << relative;
    return std::string();
}

bool PublishSidecar(Dia::ValueSchema::ValueSchemaRegistry& reg, const std::string& text)
{
    Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(text.c_str(), "fixture.json");
    if (!r.mOk) { return false; }
    for (unsigned i = 0; i < r.mEntries.Size(); ++i)
    {
        if (reg.Register(r.mEntries[i]) != Dia::ValueSchema::RegisterResult::Ok) { return false; }
    }
    reg.Publish();
    return true;
}

class HydrologyProbe : public CoW::HydrologyModule
{
public:
    explicit HydrologyProbe(const StringCRC& id) : CoW::HydrologyModule(id) {}
    StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
};

class WeatherProbe : public CoW::WeatherModule
{
public:
    explicit WeatherProbe(const StringCRC& id) : CoW::WeatherModule(id) {}
    StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
};

// A Weather world the size of Hydrology's fake world (the coupled start must match its cell count).
class MatchingWeatherWorld : public CoW::Weather::IWeatherWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, Draoi::HexWorld::Weather::WeatherTerrain& terrain) override
    {
        Draoi::HexWorld::Weather::Testing::HexTerrainOptions o;
        o.waterColumns = 1;
        WeatherTestWorld::CopyTerrain(Draoi::HexWorld::Weather::Testing::MakeHexTerrain(kW, kH, o), terrain);
        view.present = true;
        view.width = kW;
        view.height = kH;
        return true;
    }
};

struct NullHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override {}
    void Release() override {}
};

std::string RecordText(Dia::SaveGame::ISaveable& participant)
{
    Dia::SaveGame::SaveContext ctx;
    participant.Serialize(ctx);
    return Draoi::HexWorld::Serialize(ctx.Root());
}

Json::Value Parse(const std::string& text)
{
    Json::Value parsed;
    Json::Reader reader;
    EXPECT_TRUE(reader.parse(text, parsed));
    return parsed;
}

// ---- donors: one world of each kind, stepped a few weeks, whose record the recipient restores ---------------------------

Json::Value DonorHydrologyRecord()
{
    WsTest::Harness harness(WsTest::Config("hydro", 7, true));
    HydrologyProbe module(StringCRC("HydrologyModule"));
    Dia::MessageBus::Bus bus;
    FakeWorldSource source;
    NullHold hold;
    Draoi::HexWorld::Hydrology::FixedWaterInput fixed(kN);
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    Dia::ValueSchema::ValueSchemaRegistry schema;
    bus.Initialize();
    bus.RegisterType<CoW::WorldGenerationComplete, 4>();
    bus.RegisterType<CoW::WorldGenerationFailed, 4>();
    bus.RegisterType<CoW::HydrologyUpdated, 4>();
    CoW::HydrologyModule::TestHosts hosts;
    hosts.worldStep = &harness.module;
    hosts.bus = &bus;
    hosts.worldSource = &source;
    hosts.generationHold = &hold;
    module.UseTestHosts(hosts);
    module.SetBiomeRegistry(&T::ShippedBiomeRegistry());
    module.GetStage().SetParametersForTest(params);
    module.GetStage().SetLaunchMode(CoW::Hydrology::HydrologyStage::LaunchMode::kSynchronous);
    fixed.SetConstant(0.2f, 0.5f);
    module.SetFixedInput(fixed);
    EXPECT_TRUE(PublishSidecar(schema, ReadSidecar(kHydroSidecar)));
    Draoi::HexWorld::SaveError err;
    EXPECT_TRUE(module.GetSaveParticipant().ConfigureSchema(schema, err)) << err.reason.AsCStr();
    EXPECT_EQ(StartResult::kReady, module.CallStart());
    CoW::WorldGenerationComplete msg;
    msg.worldRevision = 5;
    EXPECT_TRUE(bus.Broadcast(msg));
    bus.Update();
    module.GetStage().Update();
    Dia::ParallelExecutor::SerialExecutor executor;
    for (uint32_t week = 1; week <= 3; ++week)
    {
        module.GetStage().Capture(static_cast<Dia::DeferredStep::StepKey>(week * 7));
        module.GetStage().Run(executor);
        module.GetStage().Commit();
    }
    EXPECT_EQ(3u, module.GetStage().CommittedSim()->CommittedWeek());
    const Json::Value record = Parse(RecordText(module.GetSaveParticipant()));
    module.CallStop();
    return record;
}

Json::Value DonorWeatherRecord()
{
    WsTest::Harness harness(WsTest::Config("weather", 7, true));
    WeatherProbe module(StringCRC("WeatherModule"));
    Dia::MessageBus::Bus bus;
    MatchingWeatherWorld source;
    NullHold hold;
    Dia::ValueSchema::ValueSchemaRegistry layers;
    bus.Initialize();
    bus.RegisterType<CoW::WorldGenerationComplete, 4>();
    bus.RegisterType<CoW::WorldGenerationFailed, 4>();
    bus.RegisterType<CoW::WeatherUpdated, 4>();
    CoW::WeatherModule::TestHosts hosts;
    hosts.worldStep = &harness.module;
    hosts.bus = &bus;
    hosts.worldSource = &source;
    hosts.generationHold = &hold;
    module.UseTestHosts(hosts);
    module.GetStage().SetRegistry(&Draoi::HexWorld::Weather::Testing::TestRegistry());
    module.GetStage().SetParameters(Draoi::HexWorld::Weather::Testing::MakeTestParams());
    module.GetStage().SetSpinupWeeks(4);
    module.GetStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kSynchronous);
    EXPECT_TRUE(PublishSidecar(layers, ReadSidecar(kWeatherSidecar)));
    Draoi::HexWorld::SaveError err;
    EXPECT_TRUE(module.GetSaveParticipant().ConfigureSchema(layers, err)) << err.reason.AsCStr();
    EXPECT_EQ(StartResult::kReady, module.CallStart());
    CoW::WorldGenerationComplete msg;
    msg.worldRevision = 5;
    EXPECT_TRUE(bus.Broadcast(msg));
    bus.Update();
    module.GetStage().Update();
    Dia::ParallelExecutor::SerialExecutor executor;
    for (uint32_t week = 1; week <= 3; ++week)
    {
        module.GetStage().Capture(static_cast<Dia::DeferredStep::StepKey>(week * 7));
        module.GetStage().Run(executor);
        module.GetStage().Commit();
    }
    EXPECT_EQ(3u, module.GetStage().ReadableSim()->GetCommittedWeek());
    const Json::Value record = Parse(RecordText(module.GetSaveParticipant()));
    module.CallStop();
    return record;
}

// ---- the recipient: Weather + Hydrology coupled on one harness (no fixed input on Hydrology: Weather is its water) --------

struct MixedRig
{
    explicit MixedRig(bool weatherPresent = true)
        : harness(WsTest::Config("weather,hydro", 7, true))
        , hydro(StringCRC("HydrologyModule"))
        , weather(StringCRC("WeatherModule"))
    {
        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        bus.RegisterType<CoW::WorldGenerationFailed, 4>();
        bus.RegisterType<CoW::HydrologyUpdated, 4>();
        CoW::HydrologyModule::TestHosts hosts;
        hosts.worldStep = &harness.module;
        hosts.bus = &bus;
        hosts.worldSource = &hydroSource;
        hosts.generationHold = &hydroHold;
        hosts.weather = weatherPresent ? &weather : nullptr;
        hydro.UseTestHosts(hosts);
        hydro.SetBiomeRegistry(&T::ShippedBiomeRegistry());
        hydro.GetStage().SetParametersForTest(params);
        hydro.GetStage().SetLaunchMode(CoW::Hydrology::HydrologyStage::LaunchMode::kSynchronous);
        hydro.GetStage().SetSpinUpWeeks(4);
        CoW::WeatherModule::TestHosts weatherHosts;
        weatherHosts.worldStep = &harness.module;
        weatherHosts.worldSource = &weatherSource;
        weatherHosts.generationHold = &weatherHold;
        weather.UseTestHosts(weatherHosts);
        weather.GetStage().SetRegistry(&Draoi::HexWorld::Weather::Testing::TestRegistry());
        weather.GetStage().SetParameters(Draoi::HexWorld::Weather::Testing::MakeTestParams());
        weather.GetStage().SetSpinupWeeks(4);
        weather.GetStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kSynchronous);
        EXPECT_TRUE(PublishSidecar(hydroSchema, ReadSidecar(kHydroSidecar)));
        EXPECT_TRUE(PublishSidecar(weatherSchema, ReadSidecar(kWeatherSidecar)));
        Draoi::HexWorld::SaveError err;
        EXPECT_TRUE(hydro.GetSaveParticipant().ConfigureSchema(hydroSchema, err)) << err.reason.AsCStr();
        EXPECT_TRUE(weather.GetSaveParticipant().ConfigureSchema(weatherSchema, err)) << err.reason.AsCStr();
    }
    ~MixedRig()
    {
        hydro.CallStop();
        weather.CallStop();
    }
    CoW::Hydrology::HydrologyStage& HStage() { return hydro.GetStage(); }
    CoW::Weather::WeatherStage& WStage() { return weather.GetStage(); }
    void StartBoth()
    {
        ASSERT_EQ(StartResult::kReady, weather.CallStart());
        ASSERT_EQ(StartResult::kReady, hydro.CallStart());
    }
    void AnnounceHydrology(uint32_t revision)
    {
        CoW::WorldGenerationComplete msg;
        msg.worldRevision = revision;
        ASSERT_TRUE(bus.Broadcast(msg));
        bus.Update();
    }
    // The world announced to both stages (Hydrology through the bus, Weather directly: it has no bus here).
    void AnnounceBoth(uint32_t revision)
    {
        AnnounceHydrology(revision);
        WStage().OnWorldComplete(revision);
    }
    // A bounded number of SimPU polls, Weather first (its launch is deferred to its Update).
    void Pump(uint32_t polls)
    {
        for (uint32_t i = 0; i < polls; ++i)
        {
            WStage().Update();
            HStage().Update();
        }
    }
    std::string HydroRecord() { return RecordText(hydro.GetSaveParticipant()); }

    WsTest::Harness harness;
    HydrologyProbe hydro;
    WeatherProbe weather;
    Dia::MessageBus::Bus bus;
    FakeWorldSource hydroSource;
    MatchingWeatherWorld weatherSource;
    NullHold hydroHold;
    NullHold weatherHold;
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    Dia::ValueSchema::ValueSchemaRegistry hydroSchema;
    Dia::ValueSchema::ValueSchemaRegistry weatherSchema;
    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    Draoi::HexWorld::Hydrology::FixedWaterInput fixed{ kN };
};

CoW::Weather::HydrologySpinUpStart MakeStart(std::vector<float>& coldness, std::vector<uint8_t>& mask)
{
    coldness.assign(kN, 0.4f);
    mask.assign(kN, 0);
    CoW::Weather::HydrologySpinUpStart start;
    start.coldness = coldness.data();
    start.snowSurvivesSummer = mask.data();
    start.cellCount = kN;
    return start;
}

// Shared expectations of a Hydrology that launched alone on the seed-only path: ready, OK, one seed-only Info.
void ExpectSeedOnlyHydrology(MixedRig& r)
{
    EXPECT_TRUE(r.hydro.IsReady(5));
    EXPECT_EQ(1u, r.HStage().AloneLaunchCount());
    EXPECT_FALSE(r.HStage().HasDeferredLaunch());
    EXPECT_EQ(HealthStatus::kOK, r.HStage().GetHealth().status);
    EXPECT_EQ(1u, r.log.Count(Dia::Observation::Log::LogLevel::kInfo, "seed-only start"));
    EXPECT_EQ(0u, r.HStage().LiveCoupledTickets());
}
}

// ---- AC 18 (a)+(b): Weather restored, Hydrology absent from the save (fresh) -------------------------------------------------

TEST(HydrologyCoupledSpinUpSave, WeatherRestoredAfterTheAnnounceAndReAnnouncedLetsAFreshHydrologyLaunchAloneSeedOnly)
{
    const Json::Value weatherRecord = DonorWeatherRecord();
    MixedRig r;
    r.StartBoth();
    r.AnnounceBoth(5);
    ASSERT_EQ(RestoreResult::kApplied, r.WStage().Restore(weatherRecord));
    r.WStage().OnWorldComplete(5);   // the restored revision announced again: ignored by the base, no spin-up will run
    r.Pump(8);
    EXPECT_NE(CoW::Weather::CoupledDecision::kPending, r.WStage().CoupledSpinUpDecision(5));
    EXPECT_TRUE(r.WStage().IsReadyForRevision(5));
    ExpectSeedOnlyHydrology(r);
}

TEST(HydrologyCoupledSpinUpSave, AReAnnounceOfTheRestoredRevisionAfterWeatherHasPolledStillLetsHydrologyLaunchAlone)
{
    const Json::Value weatherRecord = DonorWeatherRecord();
    MixedRig r;
    r.StartBoth();
    r.AnnounceBoth(5);
    ASSERT_EQ(RestoreResult::kApplied, r.WStage().Restore(weatherRecord));
    r.WStage().Update();   // the deferred launch of the superseded spin-up is cleared here
    r.AnnounceBoth(5);     // the re-announce re-registers the coupling; no spin-up follows
    EXPECT_FALSE(r.WStage().HasDeferredLaunch());
    r.Pump(8);
    EXPECT_NE(CoW::Weather::CoupledDecision::kPending, r.WStage().CoupledSpinUpDecision(5));
    EXPECT_TRUE(r.WStage().IsReadyForRevision(5));
    EXPECT_TRUE(r.hydro.IsReady(5));
    EXPECT_EQ(1u, r.HStage().AloneLaunchCount());
    EXPECT_EQ(HealthStatus::kOK, r.HStage().GetHealth().status);
}

TEST(HydrologyCoupledSpinUpSave, WeatherRestoredBeforeTheAnnounceLetsAFreshHydrologyLaunchAloneSeedOnly)
{
    const Json::Value weatherRecord = DonorWeatherRecord();
    MixedRig r;
    r.StartBoth();
    ASSERT_EQ(RestoreResult::kStashed, r.WStage().Restore(weatherRecord));   // no world yet: the record waits for the announce
    r.AnnounceBoth(5);                                                         // applied at the announce, no spin-up
    r.Pump(8);
    EXPECT_NE(CoW::Weather::CoupledDecision::kPending, r.WStage().CoupledSpinUpDecision(5));
    EXPECT_TRUE(r.WStage().IsReadyForRevision(5));
    ExpectSeedOnlyHydrology(r);
}

// ---- both restored ---------------------------------------------------------------------------------------------------------

TEST(HydrologyCoupledSpinUpSave, BothRestoredNeitherSpinsUpAndNoDecisionIsLeftPending)
{
    const Json::Value weatherRecord = DonorWeatherRecord();
    const Json::Value hydroRecord = DonorHydrologyRecord();
    MixedRig r;
    r.StartBoth();
    r.AnnounceBoth(5);
    ASSERT_EQ(RestoreResult::kApplied, r.WStage().Restore(weatherRecord));
    ASSERT_EQ(RestoreResult::kApplied, r.HStage().Restore(hydroRecord));
    const std::string saved = r.HydroRecord();
    r.AnnounceBoth(5);   // the re-announce of the restored revision
    r.Pump(8);
    EXPECT_NE(CoW::Weather::CoupledDecision::kPending, r.WStage().CoupledSpinUpDecision(5));
    EXPECT_TRUE(r.WStage().IsReadyForRevision(5));
    EXPECT_TRUE(r.hydro.IsReady(5));
    EXPECT_EQ(0u, r.HStage().AloneLaunchCount());
    EXPECT_FALSE(r.HStage().HasDeferredLaunch());
    EXPECT_EQ(0u, r.HStage().LiveCoupledTickets());
    EXPECT_EQ(saved, r.HydroRecord());
}

// ---- AC 18 (c): Hydrology restored, Weather absent -------------------------------------------------------------------------

TEST(HydrologyCoupledSpinUpSave, HydrologyRestoredWithNoWeatherModuleTheHostReturnsNullAndNoAloneJobRuns)
{
    const Json::Value hydroRecord = DonorHydrologyRecord();
    MixedRig r(false);   // no Weather module at all
    r.fixed.SetConstant(0.2f, 0.5f);
    r.hydro.SetFixedInput(r.fixed);
    ASSERT_EQ(StartResult::kReady, r.hydro.CallStart());
    r.AnnounceHydrology(5);
    const uint32_t aloneBeforeRestore = r.HStage().AloneLaunchCount();   // no Weather: the alone job launched at the announce
    ASSERT_EQ(RestoreResult::kApplied, r.HStage().Restore(hydroRecord));
    const std::string saved = r.HydroRecord();
    r.AnnounceHydrology(5);   // re-announce of the restored revision
    r.HStage().Update();
    r.HStage().Update();

    std::vector<float> coldness;
    std::vector<uint8_t> mask;
    const CoW::Weather::HydrologySpinUpStart start = MakeStart(coldness, mask);
    EXPECT_EQ(nullptr, r.HStage().GetSpinUpHost()->BeginSpinUp(5, start));
    EXPECT_EQ(0u, r.HStage().LiveCoupledTickets());
    EXPECT_TRUE(r.hydro.IsReady(5));
    EXPECT_EQ(aloneBeforeRestore, r.HStage().AloneLaunchCount());
    EXPECT_FALSE(r.HStage().HasDeferredLaunch());
    EXPECT_EQ(saved, r.HydroRecord());
}

TEST(HydrologyCoupledSpinUpSave, HydrologyRestoredWithAFreshWeatherWeatherSpinsUpAloneAndHydrologyIsUntouched)
{
    const Json::Value hydroRecord = DonorHydrologyRecord();
    MixedRig r;
    r.StartBoth();
    r.AnnounceBoth(5);
    ASSERT_EQ(RestoreResult::kApplied, r.HStage().Restore(hydroRecord));
    const std::string saved = r.HydroRecord();
    r.Pump(8);
    EXPECT_EQ(CoW::Weather::CoupledDecision::kNull, r.WStage().CoupledSpinUpDecision(5));
    EXPECT_TRUE(r.WStage().IsReadyForRevision(5));
    EXPECT_TRUE(r.hydro.IsReady(5));
    EXPECT_EQ(0u, r.HStage().AloneLaunchCount());
    EXPECT_FALSE(r.HStage().HasDeferredLaunch());
    EXPECT_EQ(0u, r.HStage().LiveCoupledTickets());
    EXPECT_EQ(saved, r.HydroRecord());
}

TEST(HydrologyCoupledSpinUpSave, HydrologyRestoredBeforeTheAnnounceWithAFreshWeatherNeverLaunchesAlone)
{
    const Json::Value hydroRecord = DonorHydrologyRecord();
    MixedRig r;
    r.StartBoth();
    ASSERT_EQ(RestoreResult::kStashed, r.HStage().Restore(hydroRecord));
    r.AnnounceBoth(5);
    const std::string saved = r.HydroRecord();
    r.Pump(8);
    EXPECT_EQ(CoW::Weather::CoupledDecision::kNull, r.WStage().CoupledSpinUpDecision(5));
    EXPECT_TRUE(r.WStage().IsReadyForRevision(5));
    EXPECT_TRUE(r.hydro.IsReady(5));
    EXPECT_EQ(0u, r.HStage().AloneLaunchCount());
    EXPECT_FALSE(r.HStage().HasDeferredLaunch());
    EXPECT_EQ(0u, r.HStage().LiveCoupledTickets());
    EXPECT_EQ(saved, r.HydroRecord());
}

// ---- AC 19: a restore while a coupled ticket is outstanding ----------------------------------------------------------------

TEST(HydrologyCoupledSpinUpSave, ARestoreWhileACoupledTicketIsOutstandingIgnoresTheLaterCompletion)
{
    const Json::Value hydroRecord = DonorHydrologyRecord();
    MixedRig r;
    r.StartBoth();
    r.WStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kManual);   // the result stays in the slot until Update
    r.AnnounceBoth(5);
    r.WStage().Update();   // queues the job
    ASSERT_TRUE(r.WStage().RunNextJob());
    ASSERT_EQ(CoW::Weather::CoupledDecision::kTaken, r.WStage().CoupledSpinUpDecision(5));
    ASSERT_EQ(1u, r.HStage().LiveCoupledTickets());

    ASSERT_EQ(RestoreResult::kApplied, r.HStage().Restore(hydroRecord));
    const std::string saved = r.HydroRecord();

    r.WStage().Update();   // takes the result: CompleteSpinUp for the old ticket
    r.HStage().Update();
    r.Pump(4);
    EXPECT_EQ(saved, r.HydroRecord()) << "the restored state is untouched";
    EXPECT_EQ(0u, r.HStage().LiveCoupledTickets());
    EXPECT_EQ(0u, r.HStage().AloneLaunchCount());
    EXPECT_FALSE(r.HStage().HasDeferredLaunch());
    EXPECT_TRUE(r.hydro.IsReady(5));
    EXPECT_EQ(3u, r.HStage().CommittedSim()->CommittedWeek());
}

TEST(HydrologyCoupledSpinUpSave, ARestoreWhileACoupledTicketIsOutstandingAndWeatherFailsDestroysTheTicket)
{
    const Json::Value hydroRecord = DonorHydrologyRecord();
    MixedRig r;
    r.StartBoth();
    r.WStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kManual);
    r.AnnounceBoth(5);
    r.WStage().Update();
    ASSERT_TRUE(r.WStage().RunNextJob());
    ASSERT_EQ(1u, r.HStage().LiveCoupledTickets());
    ASSERT_EQ(RestoreResult::kApplied, r.HStage().Restore(hydroRecord));
    const std::string saved = r.HydroRecord();
    r.WStage().OnWorldFailed();   // the result in the slot is dropped: the ticket is destroyed
    r.Pump(4);
    EXPECT_EQ(0u, r.HStage().LiveCoupledTickets());
    EXPECT_EQ(0u, r.HStage().AloneLaunchCount());
    EXPECT_EQ(saved, r.HydroRecord());
}
