// save-as row 16: observability of the save path. Counters (SaveAsCounters) move on success per kind, on refusal and
// on a catalogue retry; channel WAS log lines carry the right level; the module-side metrics mirror the counters.
#include "pch.h"
#include <gtest/gtest.h>

#include <DiaAttribute/AssetEnvelope.h>
#include <DiaObservation/Log/ISink.h>
#include <DiaObservation/Log/LogEntry.h>
#include <DiaObservation/Log/Logger.h>
#include <DiaObservation/Metric/Counter.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DraoiHexWorldAssetBundle/BundleResolver.h>
#include <Modules/HexWorldAssetBundle/BakedWorlds.h>
#include <Modules/HexWorldAssetBundle/DefaultWorldSetter.h>
#include <Modules/HexWorldAssetBundle/HexWorldAssetBundleMetrics.h>
#include <Modules/HexWorldAssetBundle/PackSaver.h>
#include <Modules/HexWorldAssetBundle/Pure/CatalogueFile.h>
#include <Modules/HexWorldAssetBundle/SaveCoordinator.h>
#include <Modules/HexWorldAssetBundle/TerrainSaver.h>
#include <Modules/HexWorldAssetBundle/WorldBundleCommands.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>
#include <Modules/HexWorldAssetBundle/Testing/ManagerFakes.h>
#include <Modules/HexWorldAssetBundle/Testing/TempSourceBuilder.h>
#include <Modules/HexWorldAssetBundle/WorldValidatedFlag.h>
#include <TestPaths.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace CoW;
using namespace CoW::Testing;

namespace
{
using Dia::Observation::Log::LogLevel;

class Sink : public Dia::Observation::Log::ISink
{
public:
    void OnLogEntry(const Dia::Observation::Log::LogEntry& e) override
    {
        if (e.channel == Dia::Core::StringCRC("WAS")) entries.push_back({ e.level, e.message });
    }
    const char* GetName() const override { return "TestSaveAsMetricsSink"; }
    std::vector<std::pair<LogLevel, std::string>> entries;
};

struct Capture
{
    Capture()
    {
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.RegisterThreadBuffer();
        l.RegisterSink(&sink);
    }
    ~Capture()
    {
        auto& l = Dia::Observation::Log::Logger::Instance();
        l.FlushSync();
        l.UnregisterSink(&sink);
        l.UnregisterThreadBuffer();
    }
    bool Has(LogLevel level, const std::string& needle)
    {
        Dia::Observation::Log::Logger::Instance().FlushSync();
        for (const auto& e : sink.entries)
            if (e.first == level && e.second.find(needle) != std::string::npos) return true;
        return false;
    }
    Sink sink;
};

void WriteAll(const std::string& p, const std::string& text)
{
    fs::create_directories(fs::path(p).parent_path());
    std::ofstream f(p, std::ios::binary);
    f << text;
}

std::string ReadAll(const std::string& p)
{
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

Json::Value Doc(const char* json)
{
    Json::Value v;
    Json::Reader r;
    r.parse(json, v);
    return v;
}

CatalogueRecordSpec Spec(const std::string& id)
{
    CatalogueRecordSpec s;
    s.id = MakeRecordId("cow.weather_params", id);
    s.type = "cow.weather_params";
    s.sourcePath = "Global/Weather/Packs/" + id + ".weather.json";
    return s;
}

// In-memory catalogue with scripted interference.
class FakeFs : public ICatalogueFileSystem
{
public:
    std::string catalogue = "{\n    \"assets\": []\n}\n";
    std::int64_t modified = 1;
    int mutateOnNextStats = 0;
    bool failReplace = false;

    bool Read(const std::string&, std::string& t, CatalogueStamp& s) override { t = catalogue; s = Cur(); return true; }
    CatalogueStamp Stat(const std::string&) override
    {
        if (mutateOnNextStats > 0) { --mutateOnNextStats; ++modified; }
        return Cur();
    }
    bool Replace(const std::string&, const std::string& text, std::string& err) override
    {
        if (failReplace) { err = "disk full"; return false; }
        catalogue = text;
        return true;
    }
    bool Remove(const std::string& p) override { std::error_code ec; fs::remove(p, ec); return true; }

private:
    CatalogueStamp Cur() const { CatalogueStamp s; s.exists = true; s.size = catalogue.size(); s.modified = modified; return s; }
};

struct PackRig
{
    BundleLoaderFixture f;
    TempSourceBuilder tmp;
    PackManager packs;
    SaveAsCounters counters;

    explicit PackRig(const char* name) : tmp(name), packs(Seams(f))
    {
        f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"gale\":9,\"basedOn\":\"abc\"}"));
    }
    static PackManagerSeams Seams(BundleLoaderFixture& f)
    {
        PackManagerSeams s;
        s.files = &f.files;
        s.registry = &f.registry;
        s.kinds = f.seams.kinds;
        s.log = &LogWas; // the same mechanism the module wires: DIA_LOG_* on channel WAS
        return s;
    }
    PackSaver Saver(bool withSource = true, ICatalogueFileSystem* fsys = nullptr)
    {
        PackSaver s(packs, Seams(f), withSource ? tmp.SourceRoot() : std::string(), fsys);
        s.SetCounters(&counters);
        return s;
    }
};

struct FakeTerrainBaker : ITerrainBaker
{
    bool accepted = true;
    bool HasAcceptedWorld() const override { return accepted; }
    bool Bake(const std::string& path, std::string&) override
    {
        WriteAll(path, "{\"format\":\"cow.world\",\"version\":1,\"size\":2,\"cells\":[1,2,3]}");
        return true;
    }
};

class DiskSource : public Draoi::HexWorld::AssetBundle::IBundleFileSource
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

uint64_t Metric(const char* name)
{
    auto* c = Dia::Observation::Metric::MetricRegistry::Instance().FindCounter(Dia::Core::StringCRC(name));
    return c ? c->Value() : 0;
}
} // namespace

// ---- counters ---------------------------------------------------------------------------------------------------

TEST(TestSaveAsMetrics, EverySuccessfulSaveCountsUnderItsKind)
{
    const char* kinds[] = { "weather", "ecology", "hydro", "bake", "startstate", "bundle" };
    for (const char* kind : kinds)
    {
        TempSourceBuilder tmp((std::string("sam_kind_") + kind).c_str());
        FakeFs fake;
        SaveAsCounters c;
        const SafeSaveResult r = SafeSave(tmp.SourceRoot(), kind, "x", "{}\n", Spec("x"), false, fake, &c);
        ASSERT_TRUE(r.ok) << kind << ": " << r.error;
        const uint32_t sum = c.savesWeather + c.savesEcology + c.savesHydro + c.savesBake + c.savesStartState + c.savesBundle;
        EXPECT_EQ(sum, 1u) << kind;
        EXPECT_EQ(c.refusals, 0u) << kind;
        EXPECT_GE(c.lastSaveMs, 0.0) << kind;
        const std::string k = kind;
        EXPECT_EQ(c.savesWeather, k == "weather" ? 1u : 0u);
        EXPECT_EQ(c.savesEcology, k == "ecology" ? 1u : 0u);
        EXPECT_EQ(c.savesHydro, k == "hydro" ? 1u : 0u);
        EXPECT_EQ(c.savesBake, k == "bake" ? 1u : 0u);
        EXPECT_EQ(c.savesStartState, k == "startstate" ? 1u : 0u);
        EXPECT_EQ(c.savesBundle, k == "bundle" ? 1u : 0u);
    }
}

TEST(TestSaveAsMetrics, RefusalCountsAndNoSaveIsCounted)
{
    TempSourceBuilder tmp("sam_refuse");
    FakeFs fake;
    SaveAsCounters c;
    const SafeSaveResult r = SafeSave(std::string(), "weather", "x", "{}\n", Spec("x"), false, fake, &c);
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(c.refusals, 1u);
    EXPECT_EQ(c.savesWeather, 0u);
}

TEST(TestSaveAsMetrics, CatalogueRetryIsCountedAndTheSaveStillSucceeds)
{
    TempSourceBuilder tmp("sam_retry");
    FakeFs fake;
    fake.mutateOnNextStats = 1;
    SaveAsCounters c;
    const SafeSaveResult r = SafeSave(tmp.SourceRoot(), "weather", "x", "{}\n", Spec("x"), false, fake, &c);
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(c.catalogueRetries, 1u);
    EXPECT_EQ(c.savesWeather, 1u);
    EXPECT_EQ(c.refusals, 0u);
}

TEST(TestSaveAsMetrics, ConflictAfterTheRetryCountsRetryAndRefusal)
{
    TempSourceBuilder tmp("sam_conflict");
    FakeFs fake;
    fake.mutateOnNextStats = 2;
    SaveAsCounters c;
    const SafeSaveResult r = SafeSave(tmp.SourceRoot(), "weather", "x", "{}\n", Spec("x"), false, fake, &c);
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(c.catalogueRetries, 1u);
    EXPECT_EQ(c.refusals, 1u);
    EXPECT_EQ(c.savesWeather, 0u);
}

TEST(TestSaveAsMetrics, PackSaverFeedsTheCountersAndCapturelessRefusalCounts)
{
    PackRig r("sam_pack");
    PackSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save(PackKind::Weather, "a", "", false).ok);
    EXPECT_EQ(r.counters.savesWeather, 1u);
    EXPECT_FALSE(saver.Save(PackKind::Weather, "a", "", false).ok); // exists, no overwrite
    EXPECT_EQ(r.counters.refusals, 1u);
    EXPECT_EQ(r.counters.savesWeather, 1u);
}

TEST(TestSaveAsMetrics, TerrainSaverCountsBakeAndRefusal)
{
    TempSourceBuilder tmp("sam_terrain");
    FakeTerrainBaker baker;
    TerrainState terrain;
    SaveAsCounters c;
    TerrainSaver saver(baker, terrain, tmp.SourceRoot());
    saver.SetCounters(&c);
    ASSERT_TRUE(saver.Bake("isle", false).ok);
    EXPECT_EQ(c.savesBake, 1u);
    baker.accepted = false;
    EXPECT_FALSE(saver.Bake("isle2", false).ok);
    EXPECT_EQ(c.refusals, 1u);
    EXPECT_EQ(c.savesBake, 1u);
}

TEST(TestSaveAsMetrics, ValidatedFlagRefusalCounts)
{
    TempSourceBuilder tmp("sam_flag");
    SaveAsCounters c;
    const WorldValidatedResult r = SetWorldValidated(tmp.SourceRoot(), "WorldGen/Baked/none.wld.json", true, RealCatalogueFileSystem(), &c);
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(c.refusals, 1u);
}

TEST(TestSaveAsMetrics, ModuleMetricsMirrorTheCountersOnPublish)
{
    BundleLoaderCounters loader;
    SaveAsCounters c;
    HexWorldAssetBundleMetrics metrics(loader);
    metrics.SetSaveAsCounters(&c);
    const uint64_t w0 = Metric("cow.worldbundle.saves_weather");
    const uint64_t b0 = Metric("cow.worldbundle.saves_bake");
    const uint64_t r0 = Metric("cow.worldbundle.save_refusals");
    const uint64_t t0 = Metric("cow.worldbundle.catalogue_retries");
    c.savesWeather = 2;
    c.savesBake = 1;
    c.refusals = 3;
    c.catalogueRetries = 4;
    c.lastSaveMs = 12.5;
    metrics.Publish();
    EXPECT_EQ(Metric("cow.worldbundle.saves_weather") - w0, 2u);
    EXPECT_EQ(Metric("cow.worldbundle.saves_bake") - b0, 1u);
    EXPECT_EQ(Metric("cow.worldbundle.save_refusals") - r0, 3u);
    EXPECT_EQ(Metric("cow.worldbundle.catalogue_retries") - t0, 4u);
    metrics.Publish(); // no change: nothing added twice
    EXPECT_EQ(Metric("cow.worldbundle.saves_weather") - w0, 2u);
}

// ---- log lines --------------------------------------------------------------------------------------------------

TEST(TestSaveAsMetrics, PackSaveLogsInfoWithPathThenWarnsOnOverwrite)
{
    Capture cap;
    PackRig r("sam_log_pack");
    PackSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save(PackKind::Weather, "lush", "", false).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kInfo, "lush.weather.json"));
    ASSERT_TRUE(saver.Save(PackKind::Weather, "lush", "", true).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kWarning, "overwritten"));
}

TEST(TestSaveAsMetrics, EmptyDiffPackLogsTheNoOverrideNote)
{
    Capture cap;
    PackRig r("sam_log_empty");
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"abc\"}"));
    PackSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save(PackKind::Weather, "plain", "", false).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kInfo, "pack equals the defaults"));
}

TEST(TestSaveAsMetrics, StalePackReSaveWarns)
{
    Capture cap;
    PackRig r("sam_log_stale");
    r.f.files.Add("Global/Weather/Packs/old.weather.json", BundleLoaderFixture::Pack("pack.w", ",\"basedOn\":\"OLD\",\"gale\":9"));
    r.f.weather.SetCapture(Doc("{\"format\":\"pack.w\",\"version\":1,\"basedOn\":\"NEW\",\"gale\":9}"));
    std::string err;
    ASSERT_TRUE(r.packs.Load(PackKind::Weather, "old", err)) << err;
    WriteAll(r.tmp.Path("Global/Weather/Packs/old.weather.json"), "{}\n");
    PackSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save(PackKind::Weather, "old", "", true).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kWarning, "stale"));
}

TEST(TestSaveAsMetrics, MissingSourceLogsError)
{
    Capture cap;
    PackRig r("sam_log_nosource");
    PackSaver saver = r.Saver(false);
    EXPECT_FALSE(saver.Save(PackKind::Weather, "x", "", false).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kError, "source"));
}

TEST(TestSaveAsMetrics, RefusedOverwriteLogsError)
{
    Capture cap;
    PackRig r("sam_log_exists");
    PackSaver saver = r.Saver();
    ASSERT_TRUE(saver.Save(PackKind::Weather, "x", "", false).ok);
    EXPECT_FALSE(saver.Save(PackKind::Weather, "x", "", false).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kError, "refused"));
}

TEST(TestSaveAsMetrics, HandAuthoredRecordRefusalLogsError)
{
    Capture cap;
    PackRig r("sam_log_hand");
    WriteAll(r.tmp.Path("assets.catalogue.json"),
        "{\n    \"assets\": [\n        {\n            \"id\": \"cow.weather_params_hand\",\n"
        "            \"type\": \"cow.weather_params\"\n        }\n    ]\n}\n");
    PackSaver saver = r.Saver();
    EXPECT_FALSE(saver.Save(PackKind::Weather, "hand", "", true).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kError, "hand-authored"));
}

TEST(TestSaveAsMetrics, CatalogueConflictLogsError)
{
    Capture cap;
    PackRig r("sam_log_conflict");
    FakeFs fake;
    fake.mutateOnNextStats = 2;
    PackSaver saver = r.Saver(true, &fake);
    EXPECT_FALSE(saver.Save(PackKind::Weather, "x", "", false).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kError, "the catalogue changed while saving"));
}

TEST(TestSaveAsMetrics, WriteFailureLogsError)
{
    Capture cap;
    PackRig r("sam_log_writefail");
    FakeFs fake;
    fake.failReplace = true;
    PackSaver saver = r.Saver(true, &fake);
    EXPECT_FALSE(saver.Save(PackKind::Weather, "x", "", false).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kError, "disk full"));
}

TEST(TestSaveAsMetrics, TerrainBakeLogsInfoWithPathWarnsOnOverwriteAndErrorsOnRefusals)
{
    Capture cap;
    TempSourceBuilder tmp("sam_log_terrain");
    FakeTerrainBaker baker;
    TerrainState terrain;
    TerrainSaver saver(baker, terrain, tmp.SourceRoot());
    ASSERT_TRUE(saver.Bake("isle", false).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kInfo, "isle.wld.json"));
    EXPECT_FALSE(saver.Bake("isle", false).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kError, "isle"));
    ASSERT_TRUE(saver.Bake("isle", true).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kWarning, "overwritten"));
    baker.accepted = false;
    EXPECT_FALSE(saver.Bake("other", false).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kError, "no world to bake"));
}

TEST(TestSaveAsMetrics, TerrainBakeWithoutSourceLogsError)
{
    Capture cap;
    FakeTerrainBaker baker;
    TerrainState terrain;
    TerrainSaver saver(baker, terrain, std::string());
    EXPECT_FALSE(saver.Bake("isle", false).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kError, "source"));
}

TEST(TestSaveAsMetrics, ValidatedFlagRefusalLogsError)
{
    Capture cap;
    TempSourceBuilder tmp("sam_log_flag");
    EXPECT_FALSE(SetWorldValidated(tmp.SourceRoot(), "WorldGen/Baked/none.wld.json", true).ok);
    EXPECT_TRUE(cap.Has(LogLevel::kError, "validated flag of"));
}

TEST(TestSaveAsMetrics, SetDefaultLogsInfoOnSuccessAndErrorOnUnvalidatedDefault)
{
    Capture cap;
    const fs::path root = Dia::Testing::TempDir() / "CoWSaveAsMetrics_default";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);
    WriteAll((root / "cow.diagame").generic_string(),
        ReadAll(Dia::Testing::RepoPath("Cluiche/Assets/CoW/cow.diagame").generic_string()));

    auto addBundle = [&](const std::string& id, const char* worldId) {
        Draoi::HexWorld::AssetBundle::WorldBundleSpec spec;
        spec.displayName = "x";
        spec.terrain.isPreset = false;
        spec.terrain.baked = HexWorldAssetBundle::FolderNoSlash(BakedWorldKind()) + "/" + worldId + BakedWorldKind().match;
        WriteAll((root / (BundleFolder() + "/" + id + BundleKind().match)).generic_string(),
            Dia::Attribute::SerialiseStable(Draoi::HexWorld::AssetBundle::ToJson(spec)));
    };
    auto addRecord = [&](const char* worldId, bool validated) {
        CatalogueFile cat;
        CatalogueRecordSpec r;
        r.id = MakeRecordId(BakedWorldKind().formatId, worldId);
        r.type = BakedWorldKind().formatId;
        r.sourcePath = HexWorldAssetBundle::RootRelativeFolder(BakedWorldKind()) + "/" + worldId + BakedWorldKind().match;
        r.hasValidated = true;
        r.validated = validated;
        cat.Upsert(r);
        WriteAll((root / "assets.catalogue.json").generic_string(), cat.Write());
    };

    DiskSource files(root.generic_string());
    DefaultWorldSetter setter(files, root.generic_string());
    SaveAsCounters c;
    setter.SetCounters(&c);

    addRecord("w1", false);
    addBundle("bad", "w1");
    EXPECT_FALSE(setter.SetDefault("bad").ok);
    EXPECT_TRUE(cap.Has(LogLevel::kError, "has not been validated"));
    EXPECT_EQ(c.refusals, 1u);

    addRecord("w2", true);
    addBundle("good", "w2");
    ASSERT_TRUE(setter.SetDefault("good").ok);
    EXPECT_TRUE(cap.Has(LogLevel::kInfo, "cow.diagame"));

    DefaultWorldSetter noSource(files, std::string());
    EXPECT_FALSE(noSource.SetDefault("good").ok);
    EXPECT_TRUE(cap.Has(LogLevel::kError, "source"));

    fs::remove_all(root, ec);
}
