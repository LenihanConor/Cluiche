#include "pch.h"
#include <gtest/gtest.h>

#include <DraoiHexWorldAssetBundle/CheckBundle.h>
#include <Modules/HexWorldAssetBundle/BundleSaver.h>
#include <Modules/HexWorldAssetBundle/Pure/CatalogueFile.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>
#include <Modules/HexWorldAssetBundle/Testing/TempSourceBuilder.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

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

const char* kWeatherPack = "{\"format\":\"pack.w\",\"version\":1}";
const char* kWeatherEdited = "{\"format\":\"pack.w\",\"version\":1,\"gale\":9}";
const char* kEcologyEdited = "{\"format\":\"pack.e\",\"version\":1,\"x\":2}";
const char* kHydroEdited = "{\"format\":\"pack.h\",\"version\":1,\"y\":3}";
const char* kCells = "{\"cells\":[{\"q\":1,\"r\":1,\"set_field\":\"moisture\",\"value\":1}]}";

struct Rig
{
    BundleLoaderFixture f;
    TempSourceBuilder tmp;
    TerrainState terrain;
    PackManager packs;
    StartStateSeams startSeams;
    StartStateManager start;
    BundleLoader loader;

    static PackManagerSeams PackSeams(BundleLoaderFixture& f)
    {
        PackManagerSeams s;
        s.files = &f.files;
        s.registry = &f.registry;
        s.kinds = f.seams.kinds;
        s.log = f.seams.log;
        return s;
    }

    static StartStateSeams StartSeams(Rig& r)
    {
        StartStateSeams s;
        s.files = &r.f.files;
        s.registry = &r.f.registry;
        s.kinds = r.f.seams.kinds;
        s.terrain = &r.terrain;
        s.log = r.f.seams.log;
        return s;
    }

    explicit Rig(const char* name)
        : tmp(name), packs(PackSeams(f)), start(StartStateSeams()), loader(f.seams)
    {
        startSeams = StartSeams(*this);
        start = StartStateManager(startSeams);
        terrain.SetBaked("isle", "h1");
    }

    BundleSaver Saver(bool withSource = true, ICatalogueFileSystem* fsys = nullptr)
    {
        return BundleSaver(loader, packs, start, startSeams, terrain, withSource ? tmp.SourceRoot() : std::string(), fsys);
    }

    // Loads the fixture's complete "isle" bundle through the loader (parts under Worlds/).
    void LoadFixtureBundle()
    {
        std::string err;
        ASSERT_TRUE(loader.RequestLoad("isle", err)) << err;
        for (int i = 0; i < 50 && loader.IsLoading(); ++i) loader.Update();
        ASSERT_EQ(loader.State(), BundleLoadState::Done) << loader.LastError();
    }

    // A pack file under the canonical folder, loaded through the pack manager (records the applied baseline).
    void LoadPack(PackKind kind, const char* id, const char* capture)
    {
        const HexWorldAssetBundle::AssetKind& row = PackKindRow(kind);
        const std::string path = HexWorldAssetBundle::RootRelativeFolder(row) + "/" + id + row.match;
        const std::string fmt = kind == PackKind::Weather ? "pack.w" : kind == PackKind::Ecology ? "pack.e" : "pack.h";
        f.files.Add(path, BundleLoaderFixture::Pack(fmt.c_str()));
        Participant(kind).SetCapture(Doc(capture));
        std::string err;
        ASSERT_TRUE(packs.Load(kind, id, err)) << err;
    }

    LoggingParticipant& Participant(PackKind kind)
    {
        return kind == PackKind::Weather ? f.weather : kind == PackKind::Ecology ? f.ecology : f.hydro;
    }

    void LoadStartState(const char* id)
    {
        f.files.Add(std::string("Global/Ecology/StartStates/") + id + ".ecostate.json",
            "{\"format\":\"cow.ecology_start\",\"version\":1,\"world\":{\"hash\":\"h1\"},\"cells\":[]}");
        std::string err;
        ASSERT_TRUE(start.Load(id, err)) << err;
    }

    std::string Target(const char* id) const { return tmp.Path((std::string("Global/Worlds/") + id + ".cowworld").c_str()); }

    CatalogueFile Catalogue() const
    {
        CatalogueFile c;
        c.Parse(ReadAll(tmp.Path("assets.catalogue.json")));
        return c;
    }
};

const CatalogueValue* FindRecord(const CatalogueFile& c, const std::string& id)
{
    for (const CatalogueValue& r : c.Root().members.at("assets").items)
    {
        auto it = r.members.find("id");
        if (it != r.members.end() && it->second.text == id) return &r;
    }
    return nullptr;
}

const char* kWeatherUnsaved = "weather has unsaved changes: `pack.save_as weather <id>` first, or `pack.clear weather`";
const char* kEcologyUnsaved = "ecology has unsaved changes: `pack.save_as ecology <id>` first, or `pack.clear ecology`";
const char* kHydroUnsaved = "hydro has unsaved changes: `pack.save_as hydro <id>` first, or `pack.clear hydro`";
const char* kStartUnsaved = "start state has unsaved changes: `startstate.save_as <id>` first, or `startstate.clear`";
}

TEST(TestBundleSaveAs, WritesAllLoadedPartsAsStableText)
{
    Rig r("bsa_full");
    r.LoadFixtureBundle();
    BundleSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("mine", "Mine", false);
    ASSERT_TRUE(res.ok) << res.error;
    EXPECT_EQ(ReadAll(r.Target("mine")),
        "{\n  \"format\": \"cow.world_bundle\",\n  \"version\": 1,\n"
        "  \"displayName\": \"Mine\",\n"
        "  \"ecology\": \"Worlds/e.pack\",\n"
        "  \"hydro\": \"Worlds/h.pack\",\n"
        "  \"startState\": \"Worlds/s.state\",\n"
        "  \"terrain\": {\n    \"baked\": \"WorldGen/Baked/isle.wld.json\"\n  },\n"
        "  \"weather\": \"Worlds/w.pack\"\n}\n");
}

TEST(TestBundleSaveAs, OmitsPartsThatAreNotLoaded)
{
    Rig r("bsa_bare");
    BundleSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("bare", "", false);
    ASSERT_TRUE(res.ok) << res.error;
    EXPECT_EQ(ReadAll(r.Target("bare")),
        "{\n  \"format\": \"cow.world_bundle\",\n  \"version\": 1,\n"
        "  \"displayName\": \"bare\",\n"
        "  \"terrain\": {\n    \"baked\": \"WorldGen/Baked/isle.wld.json\"\n  }\n}\n");
}

TEST(TestBundleSaveAs, UneditedPresetTerrainWritesPresetSeedAndSize)
{
    Rig r("bsa_preset");
    r.terrain.SetPreset("alpine", 42, WorldSize::Large);
    BundleSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("hills", "Hills", false);
    ASSERT_TRUE(res.ok) << res.error;
    EXPECT_EQ(ReadAll(r.Target("hills")),
        "{\n  \"format\": \"cow.world_bundle\",\n  \"version\": 1,\n"
        "  \"displayName\": \"Hills\",\n"
        "  \"terrain\": {\n    \"preset\": \"alpine\",\n    \"seed\": 42,\n    \"size\": \"Large\"\n  }\n}\n");
}

TEST(TestBundleSaveAs, EditedUnbakedTerrainIsRefusedWithBakeFirst)
{
    Rig r("bsa_edited");
    r.terrain.SetPreset("alpine", 42, WorldSize::Large);
    r.terrain.MarkEdited();
    BundleSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("hills", "", false);
    EXPECT_FALSE(res.ok);
    EXPECT_NE(res.error.find("bake first"), std::string::npos) << res.error;
    EXPECT_FALSE(fs::exists(r.Target("hills")));
}

TEST(TestBundleSaveAs, BakingAnEditedWorldMakesItSaveable)
{
    Rig r("bsa_rebaked");
    r.terrain.SetPreset("alpine", 42, WorldSize::Large);
    r.terrain.MarkEdited();
    r.terrain.SetBaked("hills", "h2");
    BundleSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save("hills", "", false).ok);
    EXPECT_NE(ReadAll(r.Target("hills")).find("\"baked\": \"WorldGen/Baked/hills.wld.json\""), std::string::npos);
}

TEST(TestBundleSaveAs, NoTerrainIsRefused)
{
    Rig r("bsa_noterrain");
    TerrainState none;
    BundleSaver saver(r.loader, r.packs, r.start, r.startSeams, none, r.tmp.SourceRoot());
    const SafeSaveResult res = saver.Save("x", "", false);
    EXPECT_FALSE(res.ok);
    EXPECT_NE(res.error.find("no terrain"), std::string::npos) << res.error;
    EXPECT_FALSE(fs::exists(r.Target("x")));
}

TEST(TestBundleSaveAs, UnsavedWeatherPackBlocksAndNamesThePart)
{
    Rig r("bsa_unsaved_weather");
    r.LoadPack(PackKind::Weather, "a", kWeatherPack);
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    BundleSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("mine", "", false);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.error, kWeatherUnsaved);
    EXPECT_FALSE(fs::exists(r.Target("mine")));
}

TEST(TestBundleSaveAs, UnsavedEcologyEditsWithNoPackLoadedBlock)
{
    Rig r("bsa_unsaved_ecology");
    r.f.ecology.SetCapture(Doc(kEcologyEdited));
    BundleSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("mine", "", false);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.error, kEcologyUnsaved);
    EXPECT_FALSE(fs::exists(r.Target("mine")));
}

TEST(TestBundleSaveAs, UnsavedHydroEditsAfterClearBlock)
{
    Rig r("bsa_unsaved_hydro");
    std::string err;
    ASSERT_TRUE(r.packs.Clear(PackKind::Hydro, err)) << err;
    r.f.hydro.SetCapture(Doc(kHydroEdited));
    BundleSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("mine", "", false);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.error, kHydroUnsaved);
    EXPECT_FALSE(fs::exists(r.Target("mine")));
}

TEST(TestBundleSaveAs, UnsavedStartStateEditsBlockAndNameThePart)
{
    Rig r("bsa_unsaved_start");
    r.LoadStartState("base");
    r.f.start.SetCapture(Doc(kCells));
    BundleSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("mine", "", false);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.error, kStartUnsaved);
    EXPECT_FALSE(fs::exists(r.Target("mine")));
}

TEST(TestBundleSaveAs, UneditedLoadedPartsDoNotBlock)
{
    Rig r("bsa_clean");
    r.LoadPack(PackKind::Weather, "a", kWeatherPack);
    r.LoadStartState("base");
    BundleSaver saver = r.Saver();
    EXPECT_TRUE(saver.Save("mine", "", false).ok);
}

TEST(TestBundleSaveAs, StartStateClearAbandonsItsEditsSoTheyNoLongerBlock)
{
    Rig r("bsa_start_clear");
    r.f.start.SetCapture(Doc(kCells));
    BundleSaver saver = r.Saver();
    EXPECT_EQ(saver.Save("mine", "", false).error, kStartUnsaved);
    r.start.Clear();
    const SafeSaveResult res = saver.Save("mine", "", false);
    EXPECT_TRUE(res.ok) << res.error;
    EXPECT_EQ(ReadAll(r.Target("mine")).find("startState"), std::string::npos);
}

TEST(TestBundleSaveAs, LoadedStartStateRecordsABaseline)
{
    Rig r("bsa_start_baseline");
    r.f.start.SetCapture(Doc(kCells));
    r.LoadStartState("base");
    EXPECT_EQ(r.start.AppliedCapture(), Doc(kCells));
}

TEST(TestBundleSaveAs, SavedPartsPathsAndRecordIdsComeFromTheLoadedPacks)
{
    Rig r("bsa_paths");
    r.LoadPack(PackKind::Weather, "a", kWeatherPack);
    r.LoadPack(PackKind::Hydro, "c", "{\"format\":\"pack.h\",\"version\":1}");
    r.LoadStartState("base");
    BundleSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save("mine", "Mine", false).ok);
    const std::string text = ReadAll(r.Target("mine"));
    EXPECT_NE(text.find("\"weather\": \"Weather/Packs/a.weather.json\""), std::string::npos) << text;
    EXPECT_NE(text.find("\"hydro\": \"Hydrology/Packs/c.hydro.json\""), std::string::npos) << text;
    EXPECT_NE(text.find("\"startState\": \"Ecology/StartStates/base.ecostate.json\""), std::string::npos) << text;
    EXPECT_EQ(text.find("\"ecology\""), std::string::npos);
}

TEST(TestBundleSaveAs, BundleRecordContainsOneReferencePerPartRecord)
{
    Rig r("bsa_record");
    r.LoadPack(PackKind::Weather, "a", kWeatherPack);
    r.LoadStartState("base");
    BundleSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save("mine", "Mine", false).ok);

    const CatalogueFile cat = r.Catalogue();
    const CatalogueValue* rec = FindRecord(cat, MakeRecordId("cow.world_bundle", "mine"));
    ASSERT_NE(rec, nullptr);
    EXPECT_EQ(rec->members.at("type").text, "cow.world_bundle");
    EXPECT_EQ(rec->members.at("author").text, "game");
    EXPECT_EQ(rec->members.at("display_name").text, "Mine");
    EXPECT_EQ(rec->members.at("source_path").text, "Global/Worlds/mine.cowworld");
    const CatalogueValue& refs = rec->members.at("references");
    ASSERT_EQ(refs.items.size(), 3u);
    const char* expected[3] = { "cow.world_isle", "cow.weather_params_a", "cow.ecology_start_base" };
    for (size_t i = 0; i < 3; ++i)
    {
        EXPECT_EQ(refs.items[i].members.at("target").text, expected[i]);
        EXPECT_EQ(refs.items[i].members.at("type").text, "contains");
    }
}

TEST(TestBundleSaveAs, SavedBundleLoadsBackThroughCheckBundle)
{
    Rig r("bsa_roundtrip");
    r.LoadPack(PackKind::Weather, "a", kWeatherPack);
    r.f.files.Add("Weather/Packs/a.weather.json", BundleLoaderFixture::Pack("pack.w"));
    r.f.files.Add("WorldGen/Baked/isle.wld.json", BundleLoaderFixture::kBakedTerrain);
    BundleSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save("mine", "Mine", false).ok);
    r.f.files.Add("Worlds/mine.cowworld", ReadAll(r.Target("mine")));

    const CheckBundleResult checked = CheckBundle(r.f.files, "mine", r.f.registry, r.f.seams.kinds, "Worlds");
    ASSERT_TRUE(checked.ok) << (checked.errors.empty() ? std::string() : checked.errors[0]);
    EXPECT_EQ(checked.spec.displayName, "Mine");
    EXPECT_FALSE(checked.spec.terrain.isPreset);
    EXPECT_EQ(checked.spec.terrain.baked, "WorldGen/Baked/isle.wld.json");
    EXPECT_TRUE(checked.hasWeather);
}

TEST(TestBundleSaveAs, ExistingFileIsRefusedUnlessOverwrite)
{
    Rig r("bsa_exists");
    WriteAll(r.Target("mine"), "KEEP\n");
    BundleSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("mine", "", false);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(ReadAll(r.Target("mine")), "KEEP\n");
    EXPECT_TRUE(saver.Save("mine", "", true).ok);
    EXPECT_NE(ReadAll(r.Target("mine")), "KEEP\n");
}

TEST(TestBundleSaveAs, HandAuthoredRecordIsRefusedEvenWithOverwrite)
{
    Rig r("bsa_hand");
    const std::string recId = MakeRecordId("cow.world_bundle", "mine");
    WriteAll(r.tmp.Path("assets.catalogue.json"), "{\"assets\": [{\"id\": \"" + recId + "\", \"type\": \"cow.world_bundle\"}]}\n");
    BundleSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save("mine", "", true);
    EXPECT_FALSE(res.ok);
    EXPECT_NE(res.error.find(recId), std::string::npos);
    EXPECT_FALSE(fs::exists(r.Target("mine")));
}

TEST(TestBundleSaveAs, MissingSourceFailsWithTheStandardMessageAndWritesNothing)
{
    Rig r("bsa_nosource");
    BundleSaver saver = r.Saver(false);
    const SafeSaveResult res = saver.Save("mine", "", false);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.error, kMissingSourceMessage);
    EXPECT_FALSE(fs::exists(r.Target("mine")));
}
