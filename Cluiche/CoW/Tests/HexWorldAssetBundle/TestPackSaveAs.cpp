#include "pch.h"
#include <gtest/gtest.h>

#include <Modules/HexWorldAssetBundle/PackManager.h>
#include <Modules/HexWorldAssetBundle/PackSaver.h>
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

struct Rig
{
    BundleLoaderFixture f;
    TempSourceBuilder tmp;
    PackManager packs;

    explicit Rig(const char* name) : tmp(name), packs(Seams(f)) {}

    static PackManagerSeams Seams(BundleLoaderFixture& f)
    {
        PackManagerSeams s;
        s.files = &f.files;
        s.registry = &f.registry;
        s.kinds = f.seams.kinds;
        s.log = f.seams.log;
        return s;
    }

    PackSaver Saver(bool withSource = true) { return PackSaver(packs, Seams(f), withSource ? tmp.SourceRoot() : std::string()); }

    int Logs(BundleLogLevel level, const char* contains) const
    {
        int n = 0;
        for (const auto& l : f.logLines)
            if (l.first == level && l.second.find(contains) != std::string::npos) ++n;
        return n;
    }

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
}

TEST(TestPackSaveAs, WritesCaptureWithOverridesAsStableText)
{
    Rig r("psa_golden");
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"gale\":9,\"basedOn\":\"abc\",\"calm\":1.5}"));
    PackSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save(PackKind::Weather, "harsh", "", false);
    ASSERT_TRUE(res.ok) << res.error;
    EXPECT_EQ(ReadAll(r.tmp.Path("Global/Weather/Packs/harsh.weather.json")),
        "{\n  \"format\": \"pack.w\",\n  \"version\": 1,\n  \"basedOn\": \"abc\",\n  \"calm\": 1.5,\n  \"gale\": 9\n}\n");
    EXPECT_EQ(r.Logs(BundleLogLevel::Info, "harsh"), 1);
    EXPECT_EQ(r.Logs(BundleLogLevel::Warning, ""), 0);
}

TEST(TestPackSaveAs, EmptyDiffSavesEnvelopeOnlyAndLogsInfo)
{
    Rig r("psa_empty");
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"abc\"}"));
    PackSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save(PackKind::Weather, "plain", "", false);
    ASSERT_TRUE(res.ok) << res.error;
    EXPECT_EQ(ReadAll(r.tmp.Path("Global/Weather/Packs/plain.weather.json")),
        "{\n  \"format\": \"pack.w\",\n  \"version\": 1,\n  \"basedOn\": \"abc\"\n}\n");
    EXPECT_EQ(r.Logs(BundleLogLevel::Info, "pack equals the defaults"), 1);
}

TEST(TestPackSaveAs, StaleReSaveWritesCurrentBasedOnClearsStaleAndWarns)
{
    Rig r("psa_stale");
    r.f.files.Add("Global/Weather/Packs/old.weather.json", BundleLoaderFixture::Pack("pack.w", ",\"basedOn\":\"OLD\",\"gale\":9"));
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"NEW\",\"gale\":9}"));
    std::string err;
    ASSERT_TRUE(r.packs.Load(PackKind::Weather, "old", err)) << err;
    EXPECT_EQ(r.packs.LoadedBasedOn(PackKind::Weather), "OLD");
    ASSERT_EQ(r.Logs(BundleLogLevel::Warning, ""), 0);

    // pre-existing file in the source tree so overwrite is meaningful
    WriteAll(r.tmp.Path("Global/Weather/Packs/old.weather.json"), "{}\n");
    PackSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save(PackKind::Weather, "old", "", true);
    ASSERT_TRUE(res.ok) << res.error;
    EXPECT_NE(ReadAll(r.tmp.Path("Global/Weather/Packs/old.weather.json")).find("\"basedOn\": \"NEW\""), std::string::npos);
    EXPECT_EQ(r.packs.LoadedBasedOn(PackKind::Weather), "NEW");   // no longer stale
    EXPECT_EQ(r.Logs(BundleLogLevel::Warning, "was stale"), 1);
    EXPECT_EQ(r.Logs(BundleLogLevel::Warning, "overwr"), 1);
}

TEST(TestPackSaveAs, OverwriteLogsWarningAndNonStaleDoesNotWarnStale)
{
    Rig r("psa_overwrite");
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"abc\"}"));
    PackSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save(PackKind::Weather, "twice", "", false).ok);
    const SafeSaveResult again = saver.Save(PackKind::Weather, "twice", "", true);
    ASSERT_TRUE(again.ok) << again.error;
    EXPECT_TRUE(again.overwritten);
    EXPECT_EQ(r.Logs(BundleLogLevel::Warning, "overwr"), 1);
    EXPECT_EQ(r.Logs(BundleLogLevel::Warning, "was stale"), 0);
}

TEST(TestPackSaveAs, AllThreeKindsWriteToTheirFolderWithSidecarFormatIdAsType)
{
    struct Row { PackKind kind; const char* folder; const char* ext; const char* type; const char* fmt; };
    const Row rows[] = {
        { PackKind::Weather, "Weather/Packs/",   ".weather.json", "cow.weather_params", "pack.w" },
        { PackKind::Ecology, "Ecology/Packs/",   ".ecology.json", "cow.ecology_params", "pack.e" },
        { PackKind::Hydro,   "Hydrology/Packs/", ".hydro.json",   "cow.hydro_params",   "pack.h" },
    };
    Rig r("psa_kinds");
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"a\"}"));
    r.f.ecology.SetCapture(Doc("{\"format\":\"pack.e\",\"version\":1,\"basedOn\":\"b\"}"));
    r.f.hydro.SetCapture(Doc("{\"format\":\"pack.h\",\"version\":1,\"basedOn\":\"c\"}"));
    PackSaver saver = r.Saver();
    for (const Row& row : rows)
    {
        const SafeSaveResult res = saver.Save(row.kind, "k1", "", false);
        ASSERT_TRUE(res.ok) << row.folder << ": " << res.error;
        const std::string text = ReadAll(r.tmp.Path((std::string("Global/") + row.folder + "k1" + row.ext).c_str()));
        EXPECT_NE(text.find(row.fmt), std::string::npos) << row.folder;
        const CatalogueFile cat = r.Catalogue();
        const CatalogueValue* rec = FindRecord(cat, std::string(row.type) + "_k1");
        ASSERT_NE(rec, nullptr) << row.type;
        EXPECT_EQ(rec->members.at("type").text, row.type);
        EXPECT_EQ(rec->members.at("source_path").text, std::string("Global/") + row.folder + "k1" + row.ext);
        EXPECT_EQ(rec->members.at("author").text, "game");
    }
}

TEST(TestPackSaveAs, RefusesExistingWithoutOverwriteAndWritesNothingNew)
{
    Rig r("psa_exists");
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"abc\"}"));
    WriteAll(r.tmp.Path("Global/Weather/Packs/here.weather.json"), "KEEP");
    PackSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save(PackKind::Weather, "here", "", false);
    EXPECT_FALSE(res.ok);
    EXPECT_FALSE(res.error.empty());
    EXPECT_EQ(ReadAll(r.tmp.Path("Global/Weather/Packs/here.weather.json")), "KEEP");
    EXPECT_EQ(r.packs.CurrentPack(PackKind::Weather), "");
    EXPECT_EQ(r.Logs(BundleLogLevel::Error, ""), 1);
}

TEST(TestPackSaveAs, RefusesHandAuthoredRecordEvenWithOverwrite)
{
    Rig r("psa_hand");
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"abc\"}"));
    WriteAll(r.tmp.Path("assets.catalogue.json"),
        "{\n    \"assets\": [\n        {\n            \"id\": \"cow.weather_params_mine\",\n            \"type\": \"cow.weather_params\"\n        }\n    ]\n}\n");
    PackSaver saver = r.Saver();
    const SafeSaveResult res = saver.Save(PackKind::Weather, "mine", "", true);
    EXPECT_FALSE(res.ok);
    EXPECT_NE(res.error.find("hand-authored"), std::string::npos);
    EXPECT_FALSE(fs::exists(r.tmp.Path("Global/Weather/Packs/mine.weather.json")));
}

TEST(TestPackSaveAs, RefusesWhenSourceAliasMissing)
{
    Rig r("psa_nosource");
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"abc\"}"));
    PackSaver saver = r.Saver(false);
    const SafeSaveResult res = saver.Save(PackKind::Weather, "x", "", false);
    EXPECT_FALSE(res.ok);
    EXPECT_EQ(res.error, kMissingSourceMessage);
    EXPECT_EQ(r.packs.CurrentPack(PackKind::Weather), "");
}

TEST(TestPackSaveAs, RefusesBadIds)
{
    Rig r("psa_badid");
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"abc\"}"));
    PackSaver saver = r.Saver();
    for (const char* bad : { "", "Upper", "../x", "a b", "a/b" })
    {
        const SafeSaveResult res = saver.Save(PackKind::Weather, bad, "", false);
        EXPECT_FALSE(res.ok) << bad;
    }
    EXPECT_FALSE(fs::exists(r.tmp.Path("Global/Weather")));
}

TEST(TestPackSaveAs, RefusesWithoutParticipant)
{
    BundleLoaderFixture f("w");
    TempSourceBuilder tmp("psa_nopart");
    PackManager packs(Rig::Seams(f));
    PackSaver saver(packs, Rig::Seams(f), tmp.SourceRoot());
    const SafeSaveResult res = saver.Save(PackKind::Weather, "x", "", false);
    EXPECT_FALSE(res.ok);
    EXPECT_NE(res.error.find("no participant"), std::string::npos);
}

TEST(TestPackSaveAs, DisplayNameGoesOnTheCatalogueRecordNotInThePackFile)
{
    Rig r("psa_display");
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"abc\"}"));
    PackSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save(PackKind::Weather, "named", "Harsh Winters", false).ok);
    EXPECT_EQ(ReadAll(r.tmp.Path("Global/Weather/Packs/named.weather.json")).find("displayName"), std::string::npos);
    const CatalogueFile cat = r.Catalogue();
    const CatalogueValue* rec = FindRecord(cat, "cow.weather_params_named");
    ASSERT_NE(rec, nullptr);
    EXPECT_EQ(rec->members.at("display_name").text, "Harsh Winters");

    ASSERT_TRUE(saver.Save(PackKind::Weather, "unnamed", "", false).ok);
    const CatalogueFile cat2 = r.Catalogue();
    const CatalogueValue* rec2 = FindRecord(cat2, "cow.weather_params_unnamed");
    ASSERT_NE(rec2, nullptr);
    EXPECT_EQ(rec2->members.count("display_name"), 0u);
}

TEST(TestPackSaveAs, AfterSaveLoadedPackIsSavedIdAndPartIsNotUnsaved)
{
    Rig r("psa_state");
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"abc\",\"gale\":9}"));
    ASSERT_EQ(r.packs.CurrentPack(PackKind::Weather), "");
    PackSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save(PackKind::Weather, "kept", "", false).ok);
    EXPECT_EQ(r.packs.CurrentPack(PackKind::Weather), "kept");
    EXPECT_EQ(r.packs.StatusText(), "custom");
    EXPECT_EQ(r.packs.AppliedCapture(PackKind::Weather), r.f.weather.Capture());
    EXPECT_EQ(r.packs.CurrentPack(PackKind::Ecology), "");   // other kinds untouched
}

TEST(TestPackSaveAs, FailedSaveLeavesPackManagerStateUntouched)
{
    Rig r("psa_failstate");
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"abc\"}"));
    WriteAll(r.tmp.Path("Global/Weather/Packs/here.weather.json"), "KEEP");
    PackSaver saver = r.Saver();
    ASSERT_FALSE(saver.Save(PackKind::Weather, "here", "", false).ok);
    EXPECT_EQ(r.packs.CurrentPack(PackKind::Weather), "");
    EXPECT_TRUE(r.packs.AppliedCapture(PackKind::Weather).isNull());
}

TEST(TestPackManagerApplied, LoadAndClearRecordTheAppliedCaptureBaseline)
{
    Rig r("pma_baseline");
    r.f.files.Add("Global/Weather/Packs/p.weather.json", BundleLoaderFixture::Pack("pack.w", ",\"basedOn\":\"B\",\"gale\":3"));
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"B\",\"gale\":3}"));
    std::string err;
    ASSERT_TRUE(r.packs.Load(PackKind::Weather, "p", err)) << err;
    EXPECT_EQ(r.packs.AppliedCapture(PackKind::Weather), r.f.weather.Capture());
    EXPECT_EQ(r.packs.LoadedBasedOn(PackKind::Weather), "B");

    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"B\"}"));
    ASSERT_TRUE(r.packs.Clear(PackKind::Weather, err)) << err;
    EXPECT_EQ(r.packs.AppliedCapture(PackKind::Weather), r.f.weather.Capture());
    EXPECT_EQ(r.packs.LoadedBasedOn(PackKind::Weather), "");
}
