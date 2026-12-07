#include "pch.h"
#include <gtest/gtest.h>

#include <DiaAttribute/AssetEnvelope.h>
#include <DiaMessageBus/Bus.h>
#include <DraoiHexWorldAssetBundle/BundleResolver.h>
#include <Modules/HexWorldAssetBundle/BundleBusEventSink.h>
#include <Modules/HexWorldAssetBundle/HexWorldAssetBundleMessages.h>
#include <Modules/HexWorldAssetBundle/SaveCommands.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>
#include <Modules/HexWorldAssetBundle/Testing/ManagerFakes.h>
#include <Modules/HexWorldAssetBundle/Testing/TempSourceBuilder.h>
#include <Modules/HexWorldAssetBundle/WorldBundleCommands.h>
#include <TestPaths.h>

#include <DiaAPI/CommandRegistry/CommandRegistry.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace CoW;
using namespace CoW::Testing;
using namespace Draoi::HexWorld::AssetBundle;

namespace
{
std::string ReadAll(const std::string& p)
{
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void WriteAll(const std::string& p, const std::string& text)
{
    fs::create_directories(fs::path(p).parent_path());
    std::ofstream f(p, std::ios::binary);
    f << text;
}

Json::Value Doc(const char* json)
{
    Json::Value v;
    Json::Reader r;
    r.parse(json, v);
    return v;
}

bool Ok(const Json::Value& envelope) { return envelope["success"].asBool(); }

// Bundle file source over the temp source tree (set_default lists bundles through it).
class DiskSource : public IBundleFileSource
{
public:
    explicit DiskSource(std::string root) : mRoot(std::move(root)) {}
    bool Read(const std::string& path, std::string& text) override
    {
        const fs::path p = fs::path(mRoot) / path;
        if (!fs::is_regular_file(p)) return false;
        text = ReadAll(p.generic_string());
        return true;
    }
    std::vector<std::string> List(const std::string& folder) override
    {
        std::vector<std::string> out;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(fs::path(mRoot) / folder, ec))
            if (e.is_regular_file()) out.push_back(folder + "/" + e.path().filename().string());
        std::sort(out.begin(), out.end());
        return out;
    }

private:
    std::string mRoot;
};

struct FakeBaker : ITerrainBaker
{
    bool accepted = true;
    bool HasAcceptedWorld() const override { return accepted; }
    int CellCount() const override { return 7; }
    bool Bake(const std::string& path, std::string&) override
    {
        WriteAll(path, "{\"format\":\"cow.world\",\"version\":1,\"cells\":[1,2,3]}");
        return true;
    }
};

struct RecordingSaveEvents : ISaveEventSink
{
    std::vector<std::pair<std::string, std::string>> saved;
    void OnSaved(const std::string& kind, const std::string& id) override { saved.emplace_back(kind, id); }
};

const char* kWeatherEdited = "{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"abc\",\"gale\":9}";
const char* kWeatherPlain = "{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"abc\"}";
const char* kEcologyEdited = "{\"format\":\"pack.e\",\"version\":1,\"basedOn\":\"abc\",\"wet\":2}";
const char* kCells = "{\"cells\":[{\"q\":1,\"r\":1,\"set_field\":\"moisture\",\"value\":1}]}";
const char* kNoCells = "{\"cells\":[]}";

// Bundle loader fixture + managers + savers + the cow.world.* commands registered in the real DiaAPI registry.
struct SaveRig
{
    BundleLoaderFixture f;
    TempSourceBuilder tmp;
    FakeSessionFiles sessionFiles;
    TerrainState terrain;
    FakeBaker baker;
    DiskSource disk;
    RecordingSaveEvents events;
    std::unique_ptr<BundleLoader> loader;
    std::unique_ptr<PackManager> packs;
    std::unique_ptr<StartStateManager> startState;
    std::unique_ptr<SessionHint> hint;
    std::unique_ptr<PackSaver> packSaver;
    std::unique_ptr<TerrainSaver> terrainSaver;
    std::unique_ptr<StartStateSaver> startSaver;
    std::unique_ptr<BundleSaver> bundleSaver;
    std::unique_ptr<DefaultWorldSetter> setter;
    std::unique_ptr<SavePreview> preview;
    std::unique_ptr<WorldBundleCommands> commands;
    std::unique_ptr<LoadBaselineSync> sync;
    std::string source;

    explicit SaveRig(const char* name, bool withSource = true, bool withSavers = true)
        : tmp(name), disk(tmp.SourceRoot()), source(withSource ? tmp.SourceRoot() : std::string())
    {
        if (Dia::API::IsInitialized()) Dia::API::Shutdown();
        Dia::API::Initialize();
        WriteAll(tmp.Path("cow.diagame"), ReadAll(Dia::Testing::RepoPath("Cluiche/Assets/CoW/cow.diagame").generic_string()));

        loader.reset(new BundleLoader(f.seams));
        PackManagerSeams ps;
        ps.files = &f.files; ps.registry = &f.registry; ps.kinds = f.seams.kinds; ps.log = f.seams.log;
        packs.reset(new PackManager(ps));
        StartStateSeams ss;
        ss.files = &f.files; ss.registry = &f.registry; ss.kinds = f.seams.kinds; ss.terrain = &terrain; ss.log = f.seams.log;
        startState.reset(new StartStateManager(ss));
        hint.reset(new SessionHint(sessionFiles, f.clock.Fn()));
        terrain.SetBaked("isle", "h1");

        packSaver.reset(new PackSaver(*packs, ps, source));
        terrainSaver.reset(new TerrainSaver(baker, terrain, source));
        startSaver.reset(new StartStateSaver(*startState, ss, terrain, source));
        bundleSaver.reset(new BundleSaver(*loader, *packs, *startState, ss, terrain, source));
        setter.reset(new DefaultWorldSetter(disk, source));
        preview.reset(new SavePreview(*packSaver, *terrainSaver, *startSaver, *bundleSaver, source));
        sync.reset(new LoadBaselineSync(*loader, *packs, *startState, terrain, f.files, f.seams.log));

        WorldBundleCommandSeams cs;
        cs.loader = loader.get(); cs.packs = packs.get(); cs.startState = startState.get(); cs.hint = hint.get();
        cs.files = &f.files; cs.registry = &f.registry; cs.kinds = f.seams.kinds;
        cs.bundleFolder = "Worlds";
        cs.stageName = []() { return std::string("WeatherTestbed"); };
        cs.log = f.seams.log;
        cs.sourceRoot = source;
        if (withSavers)
        {
            cs.packSaver = packSaver.get(); cs.terrainSaver = terrainSaver.get(); cs.startStateSaver = startSaver.get();
            cs.bundleSaver = bundleSaver.get(); cs.defaultSetter = setter.get(); cs.preview = preview.get();
        }
        cs.saveEvents = &events;
        commands.reset(new WorldBundleCommands(cs));
        commands->Register();
    }

    ~SaveRig()
    {
        commands.reset();
        if (Dia::API::IsInitialized()) Dia::API::Shutdown();
    }

    Json::Value Run(const char* name, const Json::Value& params) { return Dia::API::ExecuteCommandJson(Dia::Core::StringCRC(name), params); }
    Json::Value RunArgs(const char* name, std::initializer_list<const char*> args)
    {
        Json::Value p(Json::objectValue);
        Json::Value a(Json::arrayValue);
        for (const char* s : args) a.append(s);
        p["args"] = a;
        return Run(name, p);
    }
    Json::Value Status() { return Run("cow.world.status", Json::Value(Json::objectValue))["data"]; }

    void LoadFixtureBundle(const char* id = "isle")
    {
        ASSERT_TRUE(Ok(RunArgs("cow.world.bundle.load", { id })));
        sync->Update();   // sees the load in flight
        RunToEnd(*loader, f);
        sync->Update();   // sees it finish
        ASSERT_EQ(loader->State(), BundleLoadState::Done) << loader->LastError();
    }

    std::string Global(const char* rel) const { return tmp.Path((std::string("Global/") + rel).c_str()); }
};

const char* kWeatherUnsaved = "weather has unsaved changes: `pack.save_as weather <id>` first, or `pack.clear weather`";
}

// ---- the source alias is checked first -------------------------------------------------------------------------------

TEST(TestSaveCommands, EveryCommandChecksTheSourceAliasFirst)
{
    SaveRig r("sc_nosource", false);
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    const struct { const char* name; std::vector<const char*> args; } cases[] = {
        { "cow.world.pack.save_as", { "weather", "BAD ID" } },
        { "cow.world.terrain.bake", { "BAD ID" } },
        { "cow.world.startstate.save_as", { "BAD ID" } },
        { "cow.world.bundle.save_as", { "BAD ID" } },
        { "cow.world.bundle.set_default", { "BAD ID" } },
        { "cow.world.save.preview", { "bundle", "BAD ID" } },
    };
    for (const auto& c : cases)
    {
        Json::Value p(Json::objectValue);
        Json::Value a(Json::arrayValue);
        for (const char* s : c.args) a.append(s);
        p["args"] = a;
        const Json::Value res = r.Run(c.name, p);
        ASSERT_FALSE(Ok(res)) << c.name;
        EXPECT_EQ(kMissingSourceMessage, res["error"].asString()) << c.name;
    }
    EXPECT_TRUE(r.events.saved.empty());
    EXPECT_FALSE(fs::exists(r.Global("Weather")));
    EXPECT_FALSE(fs::exists(r.Global("Worlds")));
}

TEST(TestSaveCommands, MissingSourceReasonComesBeforeAnUnavailableSaver)
{
    SaveRig r("sc_nosaver_nosource", false, false);
    const Json::Value res = r.RunArgs("cow.world.terrain.bake", { "x" });
    ASSERT_FALSE(Ok(res));
    EXPECT_EQ(kMissingSourceMessage, res["error"].asString());
}

TEST(TestSaveCommands, UnwiredSaversGiveAClearUnavailableError)
{
    SaveRig r("sc_nosavers", true, false);
    for (const char* name : { "cow.world.terrain.bake", "cow.world.startstate.save_as", "cow.world.bundle.save_as", "cow.world.bundle.set_default" })
    {
        const Json::Value res = r.RunArgs(name, { "x" });
        ASSERT_FALSE(Ok(res)) << name;
        EXPECT_NE(std::string::npos, res["error"].asString().find("unavailable")) << name << ": " << res["error"].asString();
    }
    const Json::Value pack = r.RunArgs("cow.world.pack.save_as", { "weather", "x" });
    ASSERT_FALSE(Ok(pack));
    EXPECT_NE(std::string::npos, pack["error"].asString().find("unavailable"));
    EXPECT_TRUE(r.events.saved.empty());
}

// ---- pack.save_as ----------------------------------------------------------------------------------------------------

TEST(TestSaveCommands, PackSaveAsWritesFileCatalogueAndOneEvent)
{
    SaveRig r("sc_pack", true);
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    Json::Value p(Json::objectValue);
    p["kind"] = "weather";
    p["id"] = "harsh";
    p["displayName"] = "Harsh";
    const Json::Value res = r.Run("cow.world.pack.save_as", p);
    ASSERT_TRUE(Ok(res)) << res["error"].asString();
    EXPECT_EQ("weather", res["data"]["kind"].asString());
    EXPECT_EQ("harsh", res["data"]["id"].asString());
    EXPECT_FALSE(res["data"]["path"].asString().empty());
    EXPECT_TRUE(fs::exists(r.Global("Weather/Packs/harsh.weather.json")));
    ASSERT_EQ(1u, r.events.saved.size());
    EXPECT_EQ("weather", r.events.saved[0].first);
    EXPECT_EQ("harsh", r.events.saved[0].second);
    const std::string catalogue = ReadAll(r.tmp.Path("assets.catalogue.json"));
    EXPECT_NE(std::string::npos, catalogue.find("\"display_name\": \"Harsh\""));
}

TEST(TestSaveCommands, PackSaveAsPositionalConsoleMappingWithOverwriteFlag)
{
    SaveRig r("sc_pack_pos", true);
    r.f.ecology.SetCapture(Doc(kEcologyEdited));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "ecology", "wet", "Wet one" })));
    EXPECT_EQ(1u, r.events.saved.size());

    const Json::Value again = r.RunArgs("cow.world.pack.save_as", { "ecology", "wet" });
    ASSERT_FALSE(Ok(again));
    EXPECT_FALSE(again["error"].asString().empty());
    EXPECT_EQ(1u, r.events.saved.size());   // none on failure

    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "ecology", "wet", "overwrite" })));
    ASSERT_EQ(2u, r.events.saved.size());
    EXPECT_EQ("ecology", r.events.saved[1].first);

    Json::Value p(Json::objectValue);
    p["kind"] = "ecology";
    p["id"] = "wet";
    p["overwrite"] = true;
    ASSERT_TRUE(Ok(r.Run("cow.world.pack.save_as", p)));
    EXPECT_EQ(3u, r.events.saved.size());
}

TEST(TestSaveCommands, PackSaveAsRefusesBadKindBadIdAndMissingArguments)
{
    SaveRig r("sc_pack_bad", true);
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    const Json::Value kind = r.RunArgs("cow.world.pack.save_as", { "rain", "x" });
    ASSERT_FALSE(Ok(kind));
    EXPECT_NE(std::string::npos, kind["error"].asString().find("unknown pack kind"));
    const Json::Value noId = r.RunArgs("cow.world.pack.save_as", { "weather" });
    ASSERT_FALSE(Ok(noId));
    EXPECT_FALSE(noId["error"].asString().empty());
    const Json::Value bad = r.RunArgs("cow.world.pack.save_as", { "weather", "Upper Case" });
    ASSERT_FALSE(Ok(bad));
    EXPECT_TRUE(r.events.saved.empty());
    EXPECT_FALSE(fs::exists(r.Global("Weather")));
}

TEST(TestSaveCommands, SaveCommandsAreRefusedWhileABundleIsLoading)
{
    SaveRig r("sc_loading", true);
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.bundle.load", { "isle" })));
    const Json::Value res = r.RunArgs("cow.world.pack.save_as", { "weather", "x" });
    ASSERT_FALSE(Ok(res));
    EXPECT_EQ(kBundleIsLoading, res["error"].asString());
    EXPECT_TRUE(r.events.saved.empty());
}

// ---- terrain.bake ----------------------------------------------------------------------------------------------------

TEST(TestSaveCommands, TerrainBakeWritesTheWorldAndPublishesOnce)
{
    SaveRig r("sc_bake", true);
    r.terrain.SetPreset("alpine", 1, WorldSize::Small);
    const Json::Value res = r.RunArgs("cow.world.terrain.bake", { "ridge" });
    ASSERT_TRUE(Ok(res)) << res["error"].asString();
    EXPECT_TRUE(fs::exists(r.Global("WorldGen/Baked/ridge.wld.json")));
    ASSERT_EQ(1u, r.events.saved.size());
    EXPECT_EQ("bake", r.events.saved[0].first);
    EXPECT_EQ("ridge", r.events.saved[0].second);
    EXPECT_TRUE(r.terrain.IsBaked());
    EXPECT_EQ("ridge", r.terrain.BakedId());

    const Json::Value again = r.RunArgs("cow.world.terrain.bake", { "ridge" });
    ASSERT_FALSE(Ok(again));
    EXPECT_EQ(1u, r.events.saved.size());
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.terrain.bake", { "ridge", "overwrite" })));
    EXPECT_EQ(2u, r.events.saved.size());
}

TEST(TestSaveCommands, TerrainBakeWithoutAnAcceptedWorldFailsWithNoEvent)
{
    SaveRig r("sc_bake_none", true);
    r.baker.accepted = false;
    const Json::Value res = r.RunArgs("cow.world.terrain.bake", { "ridge" });
    ASSERT_FALSE(Ok(res));
    EXPECT_FALSE(res["error"].asString().empty());
    EXPECT_TRUE(r.events.saved.empty());
    EXPECT_FALSE(fs::exists(r.Global("WorldGen/Baked/ridge.wld.json")));
}

// ---- startstate.save_as ----------------------------------------------------------------------------------------------

TEST(TestSaveCommands, StartStateSaveAsWritesEditedCells)
{
    SaveRig r("sc_start", true);
    r.f.start.SetCapture(Doc(kCells));
    const Json::Value res = r.RunArgs("cow.world.startstate.save_as", { "dry" });
    ASSERT_TRUE(Ok(res)) << res["error"].asString();
    EXPECT_TRUE(fs::exists(r.Global("Ecology/StartStates/dry.ecostate.json")));
    ASSERT_EQ(1u, r.events.saved.size());
    EXPECT_EQ("startstate", r.events.saved[0].first);
    EXPECT_EQ("dry", r.events.saved[0].second);
    EXPECT_EQ("dry", r.Status()["startState"]["id"].asString());
}

TEST(TestSaveCommands, StartStateSaveAsRefusesEmptyEditsAndUnbakedTerrain)
{
    SaveRig r("sc_start_bad", true);
    r.f.start.SetCapture(Doc(kNoCells));
    const Json::Value empty = r.RunArgs("cow.world.startstate.save_as", { "dry" });
    ASSERT_FALSE(Ok(empty));
    EXPECT_NE(std::string::npos, empty["error"].asString().find("no edited cells"));

    r.f.start.SetCapture(Doc(kCells));
    r.terrain.SetPreset("alpine", 1, WorldSize::Small);
    const Json::Value unbaked = r.RunArgs("cow.world.startstate.save_as", { "dry" });
    ASSERT_FALSE(Ok(unbaked));
    EXPECT_NE(std::string::npos, unbaked["error"].asString().find("bake the terrain first"));
    EXPECT_TRUE(r.events.saved.empty());
}

// ---- bundle.save_as and set_default ----------------------------------------------------------------------------------

TEST(TestSaveCommands, BundleSaveAsWritesTheBundleWithDisplayName)
{
    SaveRig r("sc_bundle", true);
    const Json::Value res = r.RunArgs("cow.world.bundle.save_as", { "mine", "Mine" });
    ASSERT_TRUE(Ok(res)) << res["error"].asString();
    EXPECT_NE(std::string::npos, ReadAll(r.Global("Worlds/mine.cowworld")).find("\"displayName\": \"Mine\""));
    ASSERT_EQ(1u, r.events.saved.size());
    EXPECT_EQ("bundle", r.events.saved[0].first);
    EXPECT_EQ("mine", r.events.saved[0].second);

    const Json::Value again = r.RunArgs("cow.world.bundle.save_as", { "mine" });
    ASSERT_FALSE(Ok(again));
    EXPECT_EQ(1u, r.events.saved.size());
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.bundle.save_as", { "mine", "overwrite" })));
    EXPECT_EQ(2u, r.events.saved.size());
}

TEST(TestSaveCommands, BundleSetDefaultEditsTheDiagameAndPublishesNothing)
{
    SaveRig r("sc_default", true);
    WorldBundleSpec spec;
    spec.displayName = "P";
    spec.terrain.isPreset = true;
    spec.terrain.preset = "alpine";
    spec.terrain.seed = 3;
    WriteAll(r.Global("Worlds/hills.cowworld"), Dia::Attribute::SerialiseStable(ToJson(spec)));

    const Json::Value unknown = r.RunArgs("cow.world.bundle.set_default", { "nope" });
    ASSERT_FALSE(Ok(unknown));
    EXPECT_FALSE(unknown["error"].asString().empty());

    const Json::Value res = r.RunArgs("cow.world.bundle.set_default", { "hills" });
    ASSERT_TRUE(Ok(res)) << res["error"].asString();
    EXPECT_NE(std::string::npos, ReadAll(r.tmp.Path("cow.diagame")).find("\"default_world\": \"hills\""));
    EXPECT_TRUE(r.events.saved.empty());
}

// ---- status ----------------------------------------------------------------------------------------------------------

TEST(TestSaveCommands, StatusShowsTheSavedIdAndTheLastSaveWins)
{
    SaveRig r("sc_status", true);
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    const Json::Value before = r.Status();
    EXPECT_EQ("", before["saved"]["id"].asString());
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "harsh" })));
    Json::Value d = r.Status();
    EXPECT_EQ("weather", d["saved"]["kind"].asString());
    EXPECT_EQ("harsh", d["saved"]["id"].asString());
    EXPECT_EQ("harsh", d["weather"]["pack"].asString());
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.bundle.save_as", { "mine" })));
    d = r.Status();
    EXPECT_EQ("bundle", d["saved"]["kind"].asString());
    EXPECT_EQ("mine", d["saved"]["id"].asString());
}

TEST(TestSaveCommands, StatusDoesNotChangeTheSavedIdOnFailure)
{
    SaveRig r("sc_status_fail", true);
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "harsh" })));
    ASSERT_FALSE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "harsh" })));
    EXPECT_EQ("harsh", r.Status()["saved"]["id"].asString());
}

TEST(TestSaveCommands, SaveActionsFlipWithTheSourceAlias)
{
    const char* names[] = { "pack.save_as", "bundle.save_as", "startstate.save_as", "terrain.bake", "set_default" };
    {
        SaveRig r("sc_actions_off", false);
        const Json::Value d = r.Status();
        for (const char* a : names)
        {
            ASSERT_TRUE(d["actions"].isMember(a)) << a;
            EXPECT_FALSE(d["actions"][a]["enabled"].asBool()) << a;
            EXPECT_EQ(kSavingNeedsDevLaunch, d["actions"][a]["reason"].asString()) << a;
        }
    }
    {
        SaveRig r("sc_actions_on", true);
        const Json::Value d = r.Status();
        for (const char* a : names)
        {
            EXPECT_TRUE(d["actions"][a]["enabled"].asBool()) << a;
            EXPECT_EQ("", d["actions"][a]["reason"].asString()) << a;
        }
    }
}

// ---- save.preview ----------------------------------------------------------------------------------------------------

TEST(TestSaveCommands, PreviewReturnsTheDocumentedShapeForEveryKind)
{
    SaveRig r("sc_preview", true);
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    r.f.start.SetCapture(Doc(kCells));

    const Json::Value pack = r.RunArgs("cow.world.save.preview", { "pack", "weather", "harsh" });
    ASSERT_TRUE(Ok(pack)) << pack["error"].asString();
    const Json::Value& pd = pack["data"];
    EXPECT_NE(std::string::npos, pd["path"].asString().find("harsh.weather.json"));
    EXPECT_FALSE(pd["exists"].asBool());
    EXPECT_FALSE(pd["ownedByGame"].asBool());
    EXPECT_FALSE(pd.isMember("blockedReason"));
    EXPECT_TRUE(pd["overrides"].isInt());
    EXPECT_FALSE(pd.isMember("cellCount"));
    EXPECT_FALSE(pd.isMember("parts"));

    const Json::Value bake = r.RunArgs("cow.world.save.preview", { "bake", "ridge" });
    ASSERT_TRUE(Ok(bake));
    EXPECT_EQ(7, bake["data"]["cellCount"].asInt());
    EXPECT_FALSE(bake["data"].isMember("overrides"));

    const Json::Value start = r.RunArgs("cow.world.save.preview", { "startstate", "dry" });
    ASSERT_TRUE(Ok(start));
    EXPECT_EQ(1, start["data"]["cellCount"].asInt());

    const Json::Value bundle = r.RunArgs("cow.world.save.preview", { "bundle", "mine" });
    ASSERT_TRUE(Ok(bundle));
    EXPECT_TRUE(bundle["data"]["parts"].isArray());
    EXPECT_TRUE(bundle["data"]["unsaved"].isArray());
    EXPECT_FALSE(bundle["data"].isMember("cellCount"));

    // Read-only: nothing written, nothing published.
    EXPECT_FALSE(fs::exists(r.Global("Weather")));
    EXPECT_FALSE(fs::exists(r.Global("Worlds")));
    EXPECT_FALSE(fs::exists(r.Global("WorldGen")));
    EXPECT_TRUE(r.events.saved.empty());
}

TEST(TestSaveCommands, PreviewBlockedReasonEqualsTheSaveRefusal)
{
    SaveRig r("sc_preview_blocked", true);
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "harsh" })));
    const Json::Value refused = r.RunArgs("cow.world.pack.save_as", { "weather", "harsh" });
    ASSERT_FALSE(Ok(refused));

    Json::Value p(Json::objectValue);
    p["what"] = "pack weather";
    p["id"] = "harsh";
    const Json::Value preview = r.Run("cow.world.save.preview", p);
    ASSERT_TRUE(Ok(preview));
    EXPECT_TRUE(preview["data"]["exists"].asBool());
    EXPECT_TRUE(preview["data"]["ownedByGame"].asBool());
    EXPECT_EQ(refused["error"].asString(), preview["data"]["blockedReason"].asString());
}

TEST(TestSaveCommands, PreviewRejectsUnknownKindsAndMissingId)
{
    SaveRig r("sc_preview_bad", true);
    const Json::Value what = r.RunArgs("cow.world.save.preview", { "everything", "x" });
    ASSERT_FALSE(Ok(what));
    EXPECT_FALSE(what["error"].asString().empty());
    const Json::Value noId = r.RunArgs("cow.world.save.preview", { "bundle" });
    ASSERT_FALSE(Ok(noId));
    EXPECT_FALSE(noId["error"].asString().empty());
}

// ---- terrain state and baselines after a load ------------------------------------------------------------------------

TEST(TestSaveCommands, BundleLoadRecordsTheBakedTerrainInTheTerrainState)
{
    SaveRig r("sc_sync_baked", true);
    r.terrain.SetPreset("old", 9, WorldSize::Large);
    r.LoadFixtureBundle();
    EXPECT_TRUE(r.terrain.IsBaked());
    EXPECT_EQ("t", r.terrain.BakedId());
    EXPECT_EQ(BundleLoaderFixture::HashOfTerrain(), r.terrain.ContentHash());
}

TEST(TestSaveCommands, BundleLoadRecordsPresetTerrainWithSeedAndSize)
{
    SaveRig r("sc_sync_preset", true);
    r.f.files.Add("Worlds/pre.cowworld",
        "{\"format\":\"cow.world_bundle\",\"version\":1,\"displayName\":\"P\",\"terrain\":{\"preset\":\"alpine\",\"seed\":42,\"size\":\"Large\"}}");
    r.LoadFixtureBundle("pre");
    EXPECT_FALSE(r.terrain.IsBaked());
    EXPECT_TRUE(r.terrain.IsPreset());
    EXPECT_EQ("alpine", r.terrain.PresetId());
    EXPECT_EQ(42u, r.terrain.Seed());
    EXPECT_EQ(WorldSize::Large, r.terrain.Size());
}

TEST(TestSaveCommands, UneditedBundleSavesRightAfterALoad)
{
    SaveRig r("sc_sync_clean", true);
    r.f.weather.SetCapture(Doc(kWeatherPlain));
    r.LoadFixtureBundle();
    const Json::Value res = r.RunArgs("cow.world.bundle.save_as", { "copy" });
    ASSERT_TRUE(Ok(res)) << res["error"].asString();
}

TEST(TestSaveCommands, EditAfterABundleLoadIsUnsavedAndBlocksBundleSaveAs)
{
    SaveRig r("sc_sync_edit", true);
    r.f.weather.SetCapture(Doc(kWeatherPlain));
    r.LoadFixtureBundle();
    r.f.weather.SetCapture(Doc(kWeatherEdited));   // edited after the load
    const Json::Value res = r.RunArgs("cow.world.bundle.save_as", { "copy" });
    ASSERT_FALSE(Ok(res));
    EXPECT_EQ(kWeatherUnsaved, res["error"].asString());
    EXPECT_TRUE(r.events.saved.empty());
    EXPECT_FALSE(fs::exists(r.Global("Worlds/copy.cowworld")));
    const Json::Value preview = r.RunArgs("cow.world.save.preview", { "bundle", "copy" });
    ASSERT_TRUE(Ok(preview));
    EXPECT_EQ(kWeatherUnsaved, preview["data"]["blockedReason"].asString());
}

TEST(TestSaveCommands, StartStateCellsPaintedAfterABundleLoadBlockBundleSaveAs)
{
    SaveRig r("sc_sync_start", true);
    r.f.weather.SetCapture(Doc(kWeatherPlain));
    r.f.start.SetCapture(Doc(kNoCells));
    r.LoadFixtureBundle();
    r.f.start.SetCapture(Doc(kCells));
    const Json::Value res = r.RunArgs("cow.world.bundle.save_as", { "copy" });
    ASSERT_FALSE(Ok(res));
    EXPECT_NE(std::string::npos, res["error"].asString().find("start state has unsaved changes"));
}

TEST(TestSaveCommands, SavingThePackAfterTheEditClearsTheBlock)
{
    SaveRig r("sc_sync_resolve", true);
    r.f.weather.SetCapture(Doc(kWeatherPlain));
    r.LoadFixtureBundle();
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    ASSERT_FALSE(Ok(r.RunArgs("cow.world.bundle.save_as", { "copy" })));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.pack.save_as", { "weather", "mine" })));
    ASSERT_TRUE(Ok(r.RunArgs("cow.world.bundle.save_as", { "copy" })));
    EXPECT_EQ(2u, r.events.saved.size());
}

TEST(TestSaveCommands, TerrainEditedFlagBlocksBundleSaveUntilBaked)
{
    SaveRig r("sc_edited", true);
    r.terrain.SetPreset("alpine", 1, WorldSize::Small);
    r.terrain.MarkEdited();   // an edit signal from the editor
    const Json::Value res = r.RunArgs("cow.world.bundle.save_as", { "copy" });
    ASSERT_FALSE(Ok(res));
    EXPECT_NE(std::string::npos, res["error"].asString().find("bake"));
}

// ---- bus event -------------------------------------------------------------------------------------------------------

TEST(TestSaveCommands, WorldAssetSavedIsAPodBusMessageThatRoundTrips)
{
    static_assert(std::is_trivially_copyable<WorldAssetSaved>::value, "bus messages must be trivially copyable");
    EXPECT_EQ(Dia::Core::StringCRC("CoW.WorldAssetSaved"), WorldAssetSaved::kTypeId);
    Dia::MessageBus::Bus bus;
    bus.Initialize();
    bus.RegisterType<WorldAssetSaved, 4>();
    WorldAssetSaved received;
    int got = 0;
    auto sub = bus.Subscribe<WorldAssetSaved>(Dia::Core::StringCRC("SaveTest"), [&](const WorldAssetSaved& m) { received = m; ++got; });
    ASSERT_TRUE(sub.IsValid());
    BundleBusEventSink sink([&]() -> Dia::MessageBus::Bus* { return &bus; });
    sink.OnSaved("weather", "harsh");
    bus.Update();
    ASSERT_EQ(1, got);
    EXPECT_STREQ("weather", received.kind);
    EXPECT_STREQ("harsh", received.id);
}
