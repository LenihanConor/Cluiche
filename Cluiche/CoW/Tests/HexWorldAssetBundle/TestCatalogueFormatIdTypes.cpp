// deploy-and-aliases row 9 (AC 11): catalogue records typed with CoW format ids ("cow.weather_params",
// "cow.world_bundle", ...) must load through the catalogue serializer and the runtime manifest path with no
// Warning or Error logged about them. The runtime never reads a record's `type`; it keys handlers on the id
// prefix ("cow") and falls back to auto-validation when no handler is registered, so nothing needs registering.
#include "pch.h"
#include <gtest/gtest.h>
#include <TestPaths.h>

#include <DiaAssetCatalogue/CatalogueManifestSerializer.h>
#include <DiaAssetRuntime/AssetRuntime.h>
#include <DiaCore/FilePath/FilePath.h>
#include <DiaCore/FilePath/PathStore.h>
#include <DiaCore/FilePath/Path.h>
#include <DiaObservation/Log/ISink.h>
#include <DiaObservation/Log/LogEntry.h>
#include <DiaObservation/Log/Logger.h>
#include <Modules/HexWorldAssetBundle/WorldAssetKinds.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{
    using Dia::Observation::Log::LogLevel;

    // Keeps every log entry at Warning or above.
    class WarnErrorSink : public Dia::Observation::Log::ISink
    {
    public:
        void OnLogEntry(const Dia::Observation::Log::LogEntry& e) override
        {
            if (e.level >= LogLevel::kWarning) { lines.push_back(e.message); }
        }
        const char* GetName() const override { return "CatalogueFormatIdTypesSink"; }
        std::vector<std::string> lines;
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
        const std::vector<std::string>& Lines()
        {
            Dia::Observation::Log::Logger::Instance().FlushSync();
            return sink.lines;
        }
        WarnErrorSink sink;
    };

    // The format ids the kind table declares, plus the baked-world id the spec names.
    std::vector<std::string> FormatIds()
    {
        std::vector<std::string> ids;
        for (const auto& k : CoW::HexWorldAssetBundle::kWorldAssetKinds)
        {
            bool dup = false;
            for (const auto& s : ids) { if (s == k.formatId) { dup = true; } }
            if (!dup) { ids.push_back(k.formatId); }
        }
        return ids;
    }

    std::string Write(const std::filesystem::path& p, const std::string& text)
    {
        std::filesystem::create_directories(p.parent_path());
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        out << text;
        return p.generic_string();
    }

    std::filesystem::path Root()
    {
        return Dia::Testing::TempDir() / "CatalogueFormatIdTypes";
    }

    // "cow.weather_params" -> runtime asset id "cow.weather_params.sample" (the deploy-contract shape).
    std::string AssetId(const std::string& formatId) { return formatId + ".sample"; }

    // The catalogue's AssetRegistry::IsValidAssetId accepts exactly one '.', so the two-dot contract id is
    // rejected there; this single-dot id ("cow.weather_params_sample") keeps the record loadable so the test
    // can still check that the format-id `type` itself is tolerated.
    std::string CatalogueId(const std::string& formatId)
    {
        std::string n = formatId;
        for (char& c : n) { if (c == '.') { c = '_'; } }
        return "cow." + n + "_sample";
    }
}

TEST(TestCatalogueFormatIdTypes, CatalogueSerializerLoadsFormatIdTypedRecordsWithoutWarnings)
{
    const auto ids = FormatIds();
    ASSERT_GE(ids.size(), 5u);

    std::string json = "{\"assets\":[";
    for (size_t i = 0; i < ids.size(); ++i)
    {
        if (i) { json += ","; }
        json += "{\"id\":\"" + CatalogueId(ids[i]) + "\",\"type\":\"" + ids[i] + "\",\"source_path\":\"Global/" + ids[i] +
                ".json\",\"scope\":\"global\",\"tags\":[\"world\"],\"author\":\"game\"}";
    }
    json += "]}";
    const std::string path = Write(Root() / "catalogue" / "assets.catalogue.json", json);

    Capture cap;
    Dia::AssetCatalogue::CatalogueManifestSerializer serializer;
    auto result = serializer.LoadManifest(path.c_str());

    EXPECT_TRUE(result.mSuccess);
    EXPECT_EQ(result.mValue.GetCount(), ids.size());
    for (const auto& id : ids)
    {
        const auto* rec = result.mValue.FindById(Dia::Core::StringCRC(CatalogueId(id).c_str()));
        ASSERT_NE(rec, nullptr) << id;
        EXPECT_EQ(rec->mAssetTypeId, Dia::Core::StringCRC(id.c_str())) << id;
    }
    EXPECT_TRUE(cap.Lines().empty()) << (cap.Lines().empty() ? "" : cap.Lines().front());
}

TEST(TestCatalogueFormatIdTypes, RuntimeLoadsAndStagesFormatIdIdsWithoutWarnings)
{
    const auto ids = FormatIds();
    const std::filesystem::path dir = Root() / "runtime";

    // A deploy manifest with one global record per format id, each backed by a real deployed file.
    std::string assets;
    std::string stageAssets;
    for (size_t i = 0; i < ids.size(); ++i)
    {
        Write(dir / "global" / "world" / (ids[i] + ".json"), "{}");
        if (i) { assets += ","; stageAssets += ","; }
        assets += "{\"id\":\"" + AssetId(ids[i]) + "\",\"scope\":\"global\",\"deploy_path\":\"global/world/" + ids[i] + ".json\"}";
        stageAssets += "\"" + AssetId(ids[i]) + "\"";
    }
    Write(dir / "assets.manifest.json",
          "{\"assets\":[" + assets + "],\"stages\":[{\"id\":\"formatid_stage\",\"assets\":[" + stageAssets + "]}]}");

    const Dia::Core::StringCRC alias("cow_catalogue_formatid");
    if (!Dia::Core::PathStore::IsPathAliasRegistered(alias))
    {
        Dia::Core::Path::String p(dir.generic_string().c_str());
        Dia::Core::PathStore::RegisterToStore(alias, p);
    }

    Capture cap;
    Dia::AssetRuntime::AssetRuntime runtime;
    ASSERT_TRUE(runtime.LoadManifest(Dia::Core::FilePath(alias, "assets.manifest.json")));
    runtime.RequestStageLoad(Dia::Core::StringCRC("formatid_stage"));

    for (const auto& id : ids)
    {
        EXPECT_TRUE(runtime.IsAssetReady(Dia::Core::StringCRC(AssetId(id).c_str()))) << id;
    }
    EXPECT_TRUE(cap.Lines().empty()) << (cap.Lines().empty() ? "" : cap.Lines().front());
}

// Proves the capture is live: the same runtime path does warn for a genuinely unknown asset.
TEST(TestCatalogueFormatIdTypes, CaptureSeesWarningForUnknownAsset)
{
    Capture cap;
    Dia::AssetRuntime::AssetRuntime runtime;
    runtime.ResolveAssetPath(Dia::Core::StringCRC("cow.not_in_manifest.x"));
    EXPECT_FALSE(cap.Lines().empty());
}
