// Terrain is a preset part in most cases here; the Baked* cases use terrain.baked, where BundleHandOut hands the terrain
// participant the baked DOCUMENT (TerrainParticipant::Apply accepts it beside {baked:<path>} and {preset,seed,size}).
// BundleLoadRealTerrainWeather: the real BundleLoader driving the REAL TerrainParticipant (over a real WorldGenerationModule)
// and the REAL WeatherPackParticipant (over a real WeatherModule). Faked: the file source is in memory, the terrain-complete
// signal is a driver that reads the module's session revision and then spins the weather stage up (what the bus message
// WorldGenerationComplete does in the game), and the weather stage reads a hand-built 8x6 world instead of the generated one.
#include <World/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <World/Weather/WeatherPackParticipant.h>
#include <World/WorldGen/TerrainParticipant.h>
#include <World/AssetBundle/BundleLoader.h>
#include <World/AssetBundle/Testing/BundleLoaderFakes.h>
#include <DraoiHexWorldAssetBundle/Testing/FakeBundleFileSource.h>
#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <World/WorldGen/CoWTesting/CoWTerrainRulesTestHelpers.h>
#include <TestPaths.h>
#include "../Weather/WeatherParamTestKit.h"
#include "../WorldStep/WorldStepTestRig.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

namespace
{
using namespace WeatherParamKit;
using Dia::Core::StringCRC;
namespace fs = std::filesystem;
using namespace CoW;
using namespace CoW::Testing;

constexpr const char* kWeatherFormat = "draoi.weather_params";

class WeatherProbe : public CoW::WeatherModule
{
public:
    explicit WeatherProbe(const StringCRC& id) : CoW::WeatherModule(id) {}
    Dia::ApplicationFlow::StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
};

// A real WorldGenerationModule on its own (no bus): the session is settled by hand.
struct TerrainSide
{
    WorldGenerationModule module{ StringCRC("WorldGenerationModule") };
    bool rulesReady = [this]
    {
        module.SetRulesSidecarText(CoW::WorldGeneration::TestSidecarText());
        module.LoadRulesSidecar();
        module.GetSession().SetBiomeRegistry(&::Draoi::HexWorld::Testing::ShippedBiomeRegistry());
        module.GetSession().SetPresetDirectories(
            Dia::Testing::RepoPath("Cluiche/Assets/CoW/Global/WorldGen/Presets").string(), std::string());
        return true;
    }();
    Dia::Maths::RandomStream rng{ 1 };
    void Settle()
    {
        for (int i = 0; i < 200 && (module.GetSession().IsDirty() || module.GetSession().IsGenerating()); ++i)
            module.GetSession().Tick(rng);
    }
};

// A real, started WeatherModule with the shipped sidecar and a hand-built world.
struct WeatherSide
{
    WeatherSide() : harness(WsTest::Config("weather", 7, true)), module(StringCRC("WeatherModule"))
    {
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.RegisterThreadBuffer();
        CoW::WeatherModule::TestHosts hosts;
        hosts.worldStep = &harness.module;
        hosts.worldSource = &world;
        hosts.generationHold = &hold;
        module.UseTestHosts(hosts);
        module.GetStage().SetRegistry(&WT::TestRegistry());
        module.GetStage().SetSpinupWeeks(kSpinUpWeeks);
        module.GetStage().SetLaunchMode(CoW::Weather::WeatherStage::LaunchMode::kSynchronous);
        module.SetSidecarSource(&source);
        started = module.CallStart() == Dia::ApplicationFlow::StartResult::kReady;
    }
    ~WeatherSide()
    {
        module.CallStop();
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.FlushSync();
        l.UnregisterThreadBuffer();
    }
    void SpinUp(uint32_t revision) { module.GetStage().OnWorldComplete(revision); module.GetStage().Update(); }

    WsTest::Harness harness;
    WeatherProbe module;
    CountingSource source;
    FakeWorldSource world;
    FakeHold hold;
    bool started = false;
};

// The driver standing in for WorldGenerationComplete: complete once the module holds a world; spins weather up once.
class RealTerrainSignal : public ITerrainLoadSignal
{
public:
    RealTerrainSignal(TerrainSide& t, WeatherSide* weather) : mSide(t), mWg(t.module), mWeather(weather) {}
    Result Poll() override
    {
        // The module's own update would tick the session; the driver does it, one tick per poll.
        if (mWg.GetSession().IsDirty() || mWg.GetSession().IsGenerating()) { mWg.GetSession().Tick(mSide.rng); return Result::Pending; }
        if (mWg.GetSession().Revision() == 0) return Result::Pending;
        if (mWeather && mSpunFor != mWg.GetSession().Revision())
        {
            mSpunFor = mWg.GetSession().Revision();
            mWeather->SpinUp(mSpunFor);
        }
        return Result::Complete;
    }
    uint32_t WorldRevision() const override { return mWg.GetSession().Revision(); }
private:
    TerrainSide& mSide;
    WorldGenerationModule& mWg;
    WeatherSide* mWeather;
    uint32_t mSpunFor = 0;
};

std::string Write(const Json::Value& v)
{
    Json::StreamWriterBuilder w;
    w["indentation"] = "";
    return Json::writeString(w, v);
}

fs::path ScratchDir()
{
    const fs::path dir = Dia::Testing::TempDir() / "cow_bundle_real_terrain_weather";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir;
}

Json::Value WeatherPack(double albedo)
{
    Json::Value v(Json::objectValue);
    v["format"] = kWeatherFormat;
    v["version"] = 1;
    v["solar.cloud_albedo"] = albedo;
    return v;
}

// Everything one load needs. withWeather: register the real weather participant (and host the module).
struct LoadRig
{
    // bakedWorldText non-empty: the bundle's terrain is that baked world (terrain.baked) instead of the highlands preset.
    explicit LoadRig(bool withWeather, bool bundleHasWeather, const std::string& bakedWorldText = std::string())
    {
        if (withWeather) weather = std::make_unique<WeatherSide>();
        terrainPart = std::make_unique<TerrainParticipant>(terrain.module);
        registry.Register(terrainPart.get());
        if (withWeather)
        {
            weatherPart = std::make_unique<WeatherPackParticipant>(weather->module);
            registry.Register(weatherPart.get());
        }
        signal = std::make_unique<RealTerrainSignal>(terrain, weather.get());

        Json::Value bundle(Json::objectValue);
        bundle["format"] = "cow.world_bundle";
        bundle["version"] = 1;
        bundle["displayName"] = "Isle";
        if (bakedWorldText.empty())
        {
            bundle["terrain"]["preset"] = "highlands";
            bundle["terrain"]["seed"] = 99;
            bundle["terrain"]["size"] = "Small";
        }
        else
        {
            bundle["terrain"]["baked"] = "Worlds/isle.wld.json";
            files.Add("Worlds/isle.wld.json", bakedWorldText);
        }
        if (bundleHasWeather) bundle["weather"] = "Worlds/w.pack";
        files.Add("Worlds/isle.cowworld", Write(bundle));
        if (bundleHasWeather) files.Add("Worlds/w.pack", Write(WeatherPack(0.55)));

        seams.files = &files;
        seams.registry = &registry;
        seams.kinds.terrain = "terrain";
        seams.kinds.weather = "weather";
        seams.kinds.ecology = "ecology";
        seams.kinds.hydro = "hydro";
        seams.kinds.startState = "startState";
        seams.bundleFolder = "Worlds";
        seams.terrainTimeoutSeconds = 10;
        seams.readyTimeoutSeconds = 5;
        seams.clock = clock.Fn();
        seams.events = &events;
        seams.log = [this](BundleLogLevel l, const std::string& m) { lines.emplace_back(l, m); };
        seams.terrain = signal.get();
    }

    // Requests the bundle and runs Update to the end; returns the final state.
    BundleLoadState Load(BundleLoader& loader)
    {
        std::string err;
        EXPECT_TRUE(loader.RequestLoad("isle", err)) << err;
        int n = 0;
        while (loader.IsLoading() && n++ < 200) loader.Update();
        return loader.State();
    }
    int Errors() const { int n = 0; for (const auto& l : lines) if (l.first == BundleLogLevel::Error) ++n; return n; }

    TerrainSide terrain;
    std::unique_ptr<WeatherSide> weather;
    std::unique_ptr<TerrainParticipant> terrainPart;
    std::unique_ptr<WeatherPackParticipant> weatherPart;
    Draoi::HexWorld::AssetBundle::ParticipantRegistry registry;
    Draoi::HexWorld::AssetBundle::Testing::FakeBundleFileSource files;
    std::unique_ptr<RealTerrainSignal> signal;
    FakeEventSink events;
    FakeClock clock;
    std::vector<std::pair<BundleLogLevel, std::string>> lines;
    BundleLoaderSeams seams;
};

bool DiffHas(const Json::Value& capture, const char* key, double value)
{
    return capture.isMember(key) && std::fabs(capture[key].asDouble() - value) < 1e-6;
}

// A Small world written by the module's own export (ExportWorldFileToPath), read back as text; also reports its hash.
std::string ExportedSmallWorld(std::string& hashOut)
{
    TerrainSide side;
    side.Settle();
    const fs::path file = ScratchDir() / "isle_export.wld.json";
    EXPECT_TRUE(side.module.ExportWorldFileToPath(file.string())["success"].asBool());
    hashOut = side.module.GetWorldContentHash();
    std::ifstream in(file, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::vector<std::string> NonEnvelopeKeys(const Json::Value& c)
{
    std::vector<std::string> keys;
    for (const std::string& k : c.getMemberNames())
        if (k != "format" && k != "version" && k != "basedOn") keys.push_back(k);
    return keys;
}
}

TEST(BundleLoadRealTerrainWeather, TerrainAndWeatherBundleReachesDoneWithRealParticipants)
{
    LoadRig r(true, true);
    ASSERT_TRUE(r.weather->started);
    BundleLoader loader(r.seams);
    ASSERT_EQ(r.Load(loader), BundleLoadState::Done) << loader.LastError();
    EXPECT_EQ(r.events.loaded.size(), 1u);
    EXPECT_TRUE(r.events.failed.empty());
    EXPECT_EQ(r.Errors(), 0);
    EXPECT_FALSE(loader.Partial());
    EXPECT_TRUE(loader.SkippedLabels().empty());
    EXPECT_EQ(loader.LoadedBundleId(), "isle");
    EXPECT_EQ(loader.WorldRevision(), r.terrain.module.GetSession().Revision());
}

TEST(BundleLoadRealTerrainWeather, BakedBundleReachesDoneThroughTheRealLoader)
{
    std::string exportedHash;
    const std::string world = ExportedSmallWorld(exportedHash);
    ASSERT_FALSE(world.empty());
    LoadRig r(true, true, world);
    BundleLoader loader(r.seams);
    ASSERT_EQ(r.Load(loader), BundleLoadState::Done) << loader.LastError();
    EXPECT_EQ(r.events.loaded.size(), 1u);
    EXPECT_TRUE(r.events.failed.empty());
    EXPECT_EQ(r.Errors(), 0);
    EXPECT_FALSE(loader.Partial());
    EXPECT_EQ(loader.TerrainSource(), "Worlds/isle.wld.json");
    EXPECT_EQ(loader.WorldRevision(), r.terrain.module.GetSession().Revision());
    EXPECT_TRUE(r.terrain.module.GetSession().IsLocked());
}

TEST(BundleLoadRealTerrainWeather, BakedBundleTerrainCaptureIsBakedWithTheExportedHash)
{
    std::string exportedHash;
    const std::string world = ExportedSmallWorld(exportedHash);
    ASSERT_EQ(exportedHash.size(), 16u);
    LoadRig r(true, true, world);
    BundleLoader loader(r.seams);
    ASSERT_EQ(r.Load(loader), BundleLoadState::Done) << loader.LastError();
    const Json::Value c = r.terrainPart->Capture();
    EXPECT_EQ(c["source"].asString(), "baked");
    EXPECT_EQ(c["hash"].asString(), exportedHash);
    EXPECT_EQ(c["size"].asString(), "Small");
    EXPECT_EQ(r.terrain.module.GetWorldContentHash(), exportedHash);
}

TEST(BundleLoadRealTerrainWeather, BakedBundleLoadedTwiceGivesTheSameHash)
{
    std::string exportedHash;
    const std::string world = ExportedSmallWorld(exportedHash);
    LoadRig r(true, true, world);
    BundleLoader loader(r.seams);
    ASSERT_EQ(r.Load(loader), BundleLoadState::Done) << loader.LastError();
    const Json::Value first = r.terrainPart->Capture();
    ASSERT_EQ(r.Load(loader), BundleLoadState::Done) << loader.LastError();
    EXPECT_EQ(r.terrainPart->Capture(), first);
    EXPECT_EQ(r.terrain.module.GetWorldContentHash(), exportedHash);
    EXPECT_EQ(r.events.loaded.size(), 2u);
    EXPECT_TRUE(r.events.failed.empty());

    LoadRig other(true, true, world);   // and a fresh rig agrees
    BundleLoader l2(other.seams);
    ASSERT_EQ(other.Load(l2), BundleLoadState::Done) << l2.LastError();
    EXPECT_EQ(other.terrainPart->Capture(), first);
}

TEST(BundleLoadRealTerrainWeather, TerrainCaptureIsThePresetAndTheWorldHashIsStable)
{
    LoadRig r(true, true);
    BundleLoader loader(r.seams);
    ASSERT_EQ(r.Load(loader), BundleLoadState::Done) << loader.LastError();
    const Json::Value c = r.terrainPart->Capture();
    EXPECT_EQ(c["source"].asString(), "preset");
    EXPECT_EQ(c["preset"].asString(), "highlands");
    EXPECT_EQ(c["seed"].asUInt64(), 99u);
    EXPECT_EQ(c["size"].asString(), "Small");
    EXPECT_FALSE(r.terrain.module.GetWorldContentHash().empty());
    EXPECT_EQ(loader.TerrainSource(), "preset:highlands");
}

TEST(BundleLoadRealTerrainWeather, WeatherCaptureEqualsThePacksDiff)
{
    LoadRig r(true, true);
    BundleLoader loader(r.seams);
    ASSERT_EQ(r.Load(loader), BundleLoadState::Done) << loader.LastError();
    const Json::Value c = r.weatherPart->Capture();
    EXPECT_EQ(c["format"].asString(), kWeatherFormat);
    const std::vector<std::string> keys = NonEnvelopeKeys(c);
    ASSERT_EQ(keys.size(), 1u);
    EXPECT_TRUE(DiffHas(c, "solar.cloud_albedo", 0.55));
    Draoi::HexWorld::Weather::WeatherParameters live;
    r.weather->module.GetStage().SnapshotParameters(live);
    EXPECT_NEAR(live.cloudAlbedo, 0.55f, 1e-6f);
    EXPECT_TRUE(r.weatherPart->IsReady(loader.WorldRevision()));
    EXPECT_EQ(loader.Loaded().weather, "Worlds/w.pack");
}

TEST(BundleLoadRealTerrainWeather, TerrainOnlyBundleLoadsWithNoWeatherParticipantRegistered)
{
    LoadRig r(false, false);
    ASSERT_EQ(r.weatherPart, nullptr);
    BundleLoader loader(r.seams);
    ASSERT_EQ(r.Load(loader), BundleLoadState::Done) << loader.LastError();
    EXPECT_EQ(r.Errors(), 0);
    EXPECT_TRUE(r.events.failed.empty());
    EXPECT_EQ(r.events.loaded.size(), 1u);
    EXPECT_TRUE(loader.SkippedLabels().empty());
    const Json::Value c = r.terrainPart->Capture();
    EXPECT_EQ(c["source"].asString(), "preset");
    EXPECT_FALSE(r.terrain.module.GetWorldContentHash().empty());
}

TEST(BundleLoadRealTerrainWeather, TerrainOnlyBundleLeavesRegisteredWeatherAtItsDefaults)
{
    LoadRig r(true, false);
    BundleLoader loader(r.seams);
    ASSERT_EQ(r.Load(loader), BundleLoadState::Done) << loader.LastError();
    EXPECT_TRUE(NonEnvelopeKeys(r.weatherPart->Capture()).empty());
    EXPECT_EQ(r.terrainPart->Capture()["source"].asString(), "preset");
}

TEST(BundleLoadRealTerrainWeather, WeatherPackWithNoWeatherParticipantIsSkippedNotFatal)
{
    LoadRig r(false, true);
    BundleLoader loader(r.seams);
    ASSERT_EQ(r.Load(loader), BundleLoadState::Done) << loader.LastError();
    EXPECT_EQ(r.Errors(), 0);
    ASSERT_EQ(loader.SkippedLabels().size(), 1u);
    EXPECT_EQ(loader.SkippedLabels()[0], "weather");
    EXPECT_FALSE(r.terrain.module.GetWorldContentHash().empty());
}

TEST(BundleLoadRealTerrainWeather, LoadingTheSameBundleOnTwoFreshRigsGivesIdenticalCaptures)
{
    LoadRig a(true, true);
    LoadRig b(true, true);
    BundleLoader la(a.seams);
    BundleLoader lb(b.seams);
    ASSERT_EQ(a.Load(la), BundleLoadState::Done) << la.LastError();
    ASSERT_EQ(b.Load(lb), BundleLoadState::Done) << lb.LastError();
    EXPECT_EQ(a.weatherPart->Capture(), b.weatherPart->Capture());
    EXPECT_EQ(a.terrain.module.GetWorldContentHash(), b.terrain.module.GetWorldContentHash());
    EXPECT_FALSE(a.terrain.module.GetWorldContentHash().empty());
    EXPECT_EQ(a.terrainPart->Capture(), b.terrainPart->Capture());
}

// The content hash is kept per session revision (the world debug section reads it every snapshot), so it must repeat while the
// world is unchanged and follow every change of the world.
TEST(BundleLoadRealTerrainWeather, ContentHashIsStableWhileTheWorldIsUnchangedAndFollowsEveryRegenerate)
{
    TerrainSide side;
    side.Settle();
    const std::string first = side.module.GetWorldContentHash();
    ASSERT_FALSE(first.empty());
    EXPECT_EQ(side.module.GetWorldContentHash(), first);

    Json::Value args(Json::objectValue);
    args["seed"] = Json::Value(static_cast<Json::UInt64>(987654321ull));
    side.module.GetSession().Regenerate(args);
    side.Settle();
    const std::string second = side.module.GetWorldContentHash();
    ASSERT_FALSE(second.empty());
    EXPECT_NE(second, first);
    EXPECT_EQ(side.module.GetWorldContentHash(), second);
}

TEST(BundleLoadRealTerrainWeather, ReloadingTheSameBundleOnTheSameRigIsIdempotent)
{
    LoadRig r(true, true);
    BundleLoader loader(r.seams);
    ASSERT_EQ(r.Load(loader), BundleLoadState::Done) << loader.LastError();
    const Json::Value weather1 = r.weatherPart->Capture();
    const Json::Value terrain1 = r.terrainPart->Capture();
    const std::string hash1 = r.terrain.module.GetWorldContentHash();
    ASSERT_EQ(r.Load(loader), BundleLoadState::Done) << loader.LastError();
    EXPECT_EQ(r.weatherPart->Capture(), weather1);
    EXPECT_EQ(r.terrain.module.GetWorldContentHash(), hash1);
    EXPECT_EQ(r.terrainPart->Capture(), terrain1);
    EXPECT_EQ(r.events.loaded.size(), 2u);
    EXPECT_TRUE(r.events.failed.empty());
}
