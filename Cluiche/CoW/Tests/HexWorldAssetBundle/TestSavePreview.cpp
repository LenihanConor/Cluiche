#include "pch.h"
#include <gtest/gtest.h>

#include <Modules/HexWorldAssetBundle/SavePreview.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>
#include <Modules/HexWorldAssetBundle/Testing/TempSourceBuilder.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>

namespace fs = std::filesystem;
using namespace CoW;
using namespace CoW::Testing;

namespace
{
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
const char* kCells = "{\"cells\":[{\"q\":1,\"r\":1,\"set_field\":\"moisture\",\"value\":1},{\"q\":2,\"r\":1,\"set_field\":\"moisture\",\"value\":2}]}";
const char* kHandAuthored =
    "{\n    \"assets\": [\n        {\n            \"id\": \"%s\",\n            \"type\": \"t\"\n        }\n    ]\n}\n";

struct FakeBaker : ITerrainBaker
{
    bool accepted = true;
    int bakes = 0;
    bool HasAcceptedWorld() const override { return accepted; }
    int CellCount() const override { return 7; }
    bool Bake(const std::string&, std::string&) override { ++bakes; return true; }
};

// Real reads, counts every write path.
struct CountingFs : ICatalogueFileSystem
{
    ICatalogueFileSystem& real = RealCatalogueFileSystem();
    int replaces = 0;
    int removes = 0;
    bool Read(const std::string& p, std::string& t, CatalogueStamp& s) override { return real.Read(p, t, s); }
    CatalogueStamp Stat(const std::string& p) override { return real.Stat(p); }
    bool passThrough = false;
    bool Replace(const std::string& p, const std::string& t, std::string& e) override
    {
        ++replaces;
        if (passThrough) return real.Replace(p, t, e);
        e = "write refused";
        return false;
    }
    bool Remove(const std::string& p) override { ++removes; return real.Remove(p); }
};

struct Rig
{
    BundleLoaderFixture f;
    TempSourceBuilder tmp;
    TerrainState terrain;
    PackManager packs;
    StartStateSeams startSeams;
    StartStateManager start;
    BundleLoader loader;
    FakeBaker baker;
    CountingFs fsys;
    PackSaver packSaver;
    TerrainSaver terrainSaver;
    StartStateSaver startSaver;
    BundleSaver bundleSaver;
    SavePreview preview;

    static PackManagerSeams PackSeams(BundleLoaderFixture& f)
    {
        PackManagerSeams s;
        s.files = &f.files;
        s.registry = &f.registry;
        s.kinds = f.seams.kinds;
        s.log = f.seams.log;
        return s;
    }

    static StartStateSeams StartSeams(BundleLoaderFixture& f, TerrainState& terrain)
    {
        StartStateSeams s;
        s.files = &f.files;
        s.registry = &f.registry;
        s.kinds = f.seams.kinds;
        s.terrain = &terrain;
        s.log = f.seams.log;
        return s;
    }

    explicit Rig(const char* name, bool withSource = true, bool baked = true)
        : tmp(name), packs(PackSeams(f)), startSeams(StartSeams(f, terrain)), start(startSeams), loader(f.seams),
          packSaver(packs, PackSeams(f), withSource ? tmp.SourceRoot() : std::string(), &fsys),
          terrainSaver(baker, terrain, withSource ? tmp.SourceRoot() : std::string(), &fsys),
          startSaver(start, startSeams, terrain, withSource ? tmp.SourceRoot() : std::string(), &fsys),
          bundleSaver(loader, packs, start, startSeams, terrain, withSource ? tmp.SourceRoot() : std::string(), &fsys),
          preview(packSaver, terrainSaver, startSaver, bundleSaver, withSource ? tmp.SourceRoot() : std::string())
    {
        if (baked) terrain.SetBaked("isle", "h1");
    }

    std::string Weather(const char* id) const { return tmp.Path((std::string("Global/Weather/Packs/") + id + ".weather.json").c_str()); }
    std::string Baked(const char* id) const { return tmp.Path((std::string("Global/WorldGen/Baked/") + id + ".wld.json").c_str()); }
    std::string State(const char* id) const { return tmp.Path((std::string("Global/Ecology/StartStates/") + id + ".ecostate.json").c_str()); }
    std::string Bundle(const char* id) const { return tmp.Path((std::string("Global/Worlds/") + id + ".cowworld").c_str()); }

    void HandAuthor(const char* recordId)
    {
        std::string text = kHandAuthored;
        text.replace(text.find("%s"), 2, recordId);
        WriteAll(tmp.Path("assets.catalogue.json"), text);
    }

    void LoadPack(const char* id, const char* capture)
    {
        f.files.Add(std::string("Global/Weather/Packs/") + id + ".weather.json", BundleLoaderFixture::Pack("pack.w"));
        f.weather.SetCapture(Doc(capture));
        std::string err;
        ASSERT_TRUE(packs.Load(PackKind::Weather, id, err)) << err;
    }

    // Every file and size under the source root, to prove a preview changed nothing.
    std::map<std::string, std::uintmax_t> Listing() const
    {
        std::map<std::string, std::uintmax_t> out;
        std::error_code ec;
        for (const auto& e : fs::recursive_directory_iterator(tmp.Path(), ec))
            out[e.path().generic_string()] = e.is_directory() ? 0 : e.file_size();
        return out;
    }
};

void ExpectAllowed(const SavePreviewResult& p, const std::string& path)
{
    EXPECT_FALSE(p.blocked);
    EXPECT_EQ(p.blockedReason, "");
    EXPECT_EQ(p.path, path);
    EXPECT_FALSE(p.exists);
    EXPECT_FALSE(p.ownedByGame);
}

void ExpectBlockedSameAs(const SavePreviewResult& p, const std::string& saveError)
{
    EXPECT_TRUE(p.blocked);
    ASSERT_FALSE(saveError.empty());
    EXPECT_EQ(p.blockedReason, saveError);
}
}

// ---------------------------------------------------------------- packs

TEST(TestSavePreview, PackAllowedReturnsPathAndOverrideCount)
{
    Rig r("sp_pack_ok");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    const SavePreviewResult p = r.preview.Preview("pack weather", "mine");
    ExpectAllowed(p, r.Weather("mine"));
    EXPECT_TRUE(p.hasOverrides);
    EXPECT_EQ(p.overrides, 1);
    EXPECT_FALSE(p.hasCellCount);
    EXPECT_FALSE(p.hasParts);
}

TEST(TestSavePreview, PackEqualToDefaultsHasZeroOverrides)
{
    Rig r("sp_pack_zero");
    r.f.ecology.SetCapture(Doc("{\"format\":\"pack.e\",\"version\":1}"));
    const SavePreviewResult p = r.preview.Preview("pack ecology", "mine");
    EXPECT_FALSE(p.blocked);
    EXPECT_TRUE(p.hasOverrides);
    EXPECT_EQ(p.overrides, 0);
}

TEST(TestSavePreview, PackBadIdMatchesSave)
{
    Rig r("sp_pack_id");
    r.f.hydro.SetCapture(Doc("{\"format\":\"pack.h\",\"version\":1}"));
    const SavePreviewResult p = r.preview.Preview("pack hydro", "Bad Id");
    ExpectBlockedSameAs(p, r.packSaver.Save(PackKind::Hydro, "Bad Id", "", false).error);
}

TEST(TestSavePreview, PackNoSourceMatchesSave)
{
    Rig r("sp_pack_nosrc", false);
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    const SavePreviewResult p = r.preview.Preview("pack weather", "mine");
    ExpectBlockedSameAs(p, r.packSaver.Save(PackKind::Weather, "mine", "", false).error);
    EXPECT_EQ(p.blockedReason, kMissingSourceMessage);
}

TEST(TestSavePreview, PackExistingFileMatchesSaveAndReportsExists)
{
    Rig r("sp_pack_exists");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    WriteAll(r.Weather("mine"), "{}");
    const SavePreviewResult p = r.preview.Preview("pack weather", "mine");
    EXPECT_TRUE(p.exists);
    ExpectBlockedSameAs(p, r.packSaver.Save(PackKind::Weather, "mine", "", false).error);
}

TEST(TestSavePreview, PackExistingFileWithOverwriteIsAllowed)
{
    Rig r("sp_pack_over");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    WriteAll(r.Weather("mine"), "{}");
    const SavePreviewResult p = r.preview.Preview("pack weather", "mine", true);
    EXPECT_FALSE(p.blocked);
    EXPECT_TRUE(p.exists);
}

TEST(TestSavePreview, PackHandAuthoredRecordMatchesSave)
{
    Rig r("sp_pack_hand");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    r.HandAuthor("cow.weather_params_mine");
    const SavePreviewResult p = r.preview.Preview("pack weather", "mine", true);
    ExpectBlockedSameAs(p, r.packSaver.Save(PackKind::Weather, "mine", "", true).error);
    EXPECT_FALSE(p.ownedByGame);
}

TEST(TestSavePreview, PackGameOwnedRecordIsReported)
{
    Rig r("sp_pack_game");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    r.fsys.passThrough = true;
    ASSERT_TRUE(r.packSaver.Save(PackKind::Weather, "mine", "", false).ok);
    const SavePreviewResult p = r.preview.Preview("pack weather", "mine");
    EXPECT_TRUE(p.ownedByGame);
    EXPECT_TRUE(p.exists);
}

// ---------------------------------------------------------------- bake

TEST(TestSavePreview, BakeAllowedReturnsPathAndCellCount)
{
    Rig r("sp_bake_ok");
    const SavePreviewResult p = r.preview.Preview("bake", "isle");
    ExpectAllowed(p, r.Baked("isle"));
    EXPECT_TRUE(p.hasCellCount);
    EXPECT_EQ(p.cellCount, 7);
    EXPECT_EQ(r.baker.bakes, 0);
}

TEST(TestSavePreview, BakeNoWorldMatchesSave)
{
    Rig r("sp_bake_nowld");
    r.baker.accepted = false;
    const SavePreviewResult p = r.preview.Preview("bake", "isle");
    ExpectBlockedSameAs(p, r.terrainSaver.Bake("isle", false).error);
    EXPECT_NE(p.blockedReason.find("no world to bake"), std::string::npos);
}

TEST(TestSavePreview, BakeBadIdMatchesSave)
{
    Rig r("sp_bake_id");
    ExpectBlockedSameAs(r.preview.Preview("bake", "../x"), r.terrainSaver.Bake("../x", false).error);
}

TEST(TestSavePreview, BakeNoSourceMatchesSave)
{
    Rig r("sp_bake_nosrc", false);
    ExpectBlockedSameAs(r.preview.Preview("bake", "isle"), r.terrainSaver.Bake("isle", false).error);
}

TEST(TestSavePreview, BakeExistingFileMatchesSave)
{
    Rig r("sp_bake_exists");
    WriteAll(r.Baked("isle"), "{}");
    const SavePreviewResult p = r.preview.Preview("bake", "isle");
    EXPECT_TRUE(p.exists);
    ExpectBlockedSameAs(p, r.terrainSaver.Bake("isle", false).error);
}

TEST(TestSavePreview, BakeHandAuthoredRecordMatchesSave)
{
    Rig r("sp_bake_hand");
    r.HandAuthor("cow.world_isle");
    const SavePreviewResult p = r.preview.Preview("bake", "isle", true);
    ExpectBlockedSameAs(p, r.terrainSaver.Bake("isle", true).error);
}

// ---------------------------------------------------------------- start state

TEST(TestSavePreview, StartStateAllowedReturnsPathAndCellCount)
{
    Rig r("sp_start_ok");
    r.f.start.SetCapture(Doc(kCells));
    const SavePreviewResult p = r.preview.Preview("startstate", "dry");
    ExpectAllowed(p, r.State("dry"));
    EXPECT_TRUE(p.hasCellCount);
    EXPECT_EQ(p.cellCount, 2);
}

TEST(TestSavePreview, StartStateNotBakedMatchesSave)
{
    Rig r("sp_start_nobake", true, false);
    r.f.start.SetCapture(Doc(kCells));
    const SavePreviewResult p = r.preview.Preview("startstate", "dry");
    ExpectBlockedSameAs(p, r.startSaver.Save("dry", false).error);
    EXPECT_EQ(p.blockedReason, "bake the terrain first");
}

TEST(TestSavePreview, StartStateNoEditedCellsMatchesSave)
{
    Rig r("sp_start_nocells");
    r.f.start.SetCapture(Doc("{\"cells\":[]}"));
    const SavePreviewResult p = r.preview.Preview("startstate", "dry");
    ExpectBlockedSameAs(p, r.startSaver.Save("dry", false).error);
    EXPECT_EQ(p.blockedReason, "no edited cells");
}

TEST(TestSavePreview, StartStateBadIdAndNoSourceMatchSave)
{
    Rig r("sp_start_id");
    r.f.start.SetCapture(Doc(kCells));
    ExpectBlockedSameAs(r.preview.Preview("startstate", "A"), r.startSaver.Save("A", false).error);
    Rig n("sp_start_nosrc", false);
    n.f.start.SetCapture(Doc(kCells));
    ExpectBlockedSameAs(n.preview.Preview("startstate", "dry"), n.startSaver.Save("dry", false).error);
}

TEST(TestSavePreview, StartStateExistingFileAndHandAuthoredMatchSave)
{
    Rig r("sp_start_exists");
    r.f.start.SetCapture(Doc(kCells));
    WriteAll(r.State("dry"), "{}");
    const SavePreviewResult p = r.preview.Preview("startstate", "dry");
    EXPECT_TRUE(p.exists);
    ExpectBlockedSameAs(p, r.startSaver.Save("dry", false).error);

    r.HandAuthor("cow.ecology_start_dry");
    ExpectBlockedSameAs(r.preview.Preview("startstate", "dry", true), r.startSaver.Save("dry", true).error);
}

// ---------------------------------------------------------------- bundle

TEST(TestSavePreview, BundleAllowedListsPartsAndNoUnsaved)
{
    Rig r("sp_bundle_ok");
    r.LoadPack("a", kWeatherPack);
    const SavePreviewResult p = r.preview.Preview("bundle", "mine");
    ExpectAllowed(p, r.Bundle("mine"));
    EXPECT_TRUE(p.hasParts);
    ASSERT_EQ(p.parts.size(), 2u);
    EXPECT_EQ(p.parts[0], "terrain");
    EXPECT_EQ(p.parts[1], "weather");
    EXPECT_TRUE(p.unsaved.empty());
}

TEST(TestSavePreview, BundleUnsavedPartMatchesSaveAndIsListed)
{
    Rig r("sp_bundle_unsaved");
    r.LoadPack("a", kWeatherPack);
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    const SavePreviewResult p = r.preview.Preview("bundle", "mine");
    ExpectBlockedSameAs(p, r.bundleSaver.Save("mine", "", false).error);
    ASSERT_EQ(p.unsaved.size(), 1u);
    EXPECT_EQ(p.unsaved[0], "weather");
}

TEST(TestSavePreview, BundleUnsavedStartStateMatchesSave)
{
    Rig r("sp_bundle_unsaved_start");
    r.f.start.SetCapture(Doc(kCells));
    const SavePreviewResult p = r.preview.Preview("bundle", "mine");
    ExpectBlockedSameAs(p, r.bundleSaver.Save("mine", "", false).error);
    ASSERT_EQ(p.unsaved.size(), 1u);
    EXPECT_EQ(p.unsaved[0], "startstate");
}

TEST(TestSavePreview, BundleEditedTerrainAndNoTerrainMatchSave)
{
    Rig r("sp_bundle_edited");
    r.terrain.SetPreset("alpine", 42, Draoi::HexWorld::AssetBundle::WorldSize::Large);
    r.terrain.MarkEdited();
    const SavePreviewResult p = r.preview.Preview("bundle", "mine");
    ExpectBlockedSameAs(p, r.bundleSaver.Save("mine", "", false).error);
    EXPECT_NE(p.blockedReason.find("bake first"), std::string::npos);

    Rig n("sp_bundle_noterrain", true, false);
    ExpectBlockedSameAs(n.preview.Preview("bundle", "mine"), n.bundleSaver.Save("mine", "", false).error);
}

TEST(TestSavePreview, BundleBadIdNoSourceExistsAndHandAuthoredMatchSave)
{
    Rig r("sp_bundle_misc");
    ExpectBlockedSameAs(r.preview.Preview("bundle", "No!"), r.bundleSaver.Save("No!", "", false).error);

    WriteAll(r.Bundle("mine"), "{}");
    const SavePreviewResult p = r.preview.Preview("bundle", "mine");
    EXPECT_TRUE(p.exists);
    ExpectBlockedSameAs(p, r.bundleSaver.Save("mine", "", false).error);

    r.HandAuthor("cow.world_bundle_mine");
    ExpectBlockedSameAs(r.preview.Preview("bundle", "mine", true), r.bundleSaver.Save("mine", "", true).error);

    Rig n("sp_bundle_nosrc", false);
    const SavePreviewResult q = n.preview.Preview("bundle", "mine");
    ExpectBlockedSameAs(q, n.bundleSaver.Save("mine", "", false).error);
    EXPECT_EQ(q.blockedReason, kMissingSourceMessage);
}

// ---------------------------------------------------------------- read-only

TEST(TestSavePreview, PreviewNeverWritesAnythingForAnyKind)
{
    Rig r("sp_readonly");
    r.f.weather.SetCapture(Doc(kWeatherEdited));
    r.f.start.SetCapture(Doc(kCells));
    const auto before = r.Listing();

    const char* targets[] = { "pack weather", "pack ecology", "pack hydro", "bake", "startstate", "bundle" };
    for (const char* t : targets)
    {
        r.preview.Preview(t, "fresh");
        r.preview.Preview(t, "Bad Id");
    }
    r.HandAuthor("cow.weather_params_fresh");
    const auto withCatalogue = r.Listing();
    for (const char* t : targets) r.preview.Preview(t, "fresh", true);

    EXPECT_EQ(r.Listing(), withCatalogue);
    EXPECT_EQ(before.count(r.tmp.Path("Global/Weather")), 0u) << "precondition";
    EXPECT_EQ(r.fsys.replaces, 0);
    EXPECT_EQ(r.fsys.removes, 0);
    EXPECT_EQ(r.baker.bakes, 0);
    EXPECT_FALSE(fs::exists(r.tmp.Path("Global/Weather")));
    EXPECT_FALSE(fs::exists(r.tmp.Path("Global/WorldGen")));
    EXPECT_FALSE(fs::exists(r.tmp.Path("Global/Ecology")));
    EXPECT_FALSE(fs::exists(r.tmp.Path("Global/Worlds")));
}

TEST(TestSavePreview, UnknownTargetIsBlocked)
{
    Rig r("sp_unknown");
    const SavePreviewResult p = r.preview.Preview("terrain", "x");
    EXPECT_TRUE(p.blocked);
    EXPECT_NE(p.blockedReason.find("unknown preview target"), std::string::npos);
}
