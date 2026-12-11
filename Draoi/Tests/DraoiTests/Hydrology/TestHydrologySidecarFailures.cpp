// Hydrology Feature 1 task 17: strict ParameterFile::Load FAILURE paths on the Hydrology sidecar.
// The sidecar text is parsed, mutated in memory (JSON edit) and written back before Load; the shipped file is never touched.
#include <gtest/gtest.h>

#include <DiaAttribute/ParameterFile.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldWeather/Testing/RegistryMapKeys.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    using Dia::Attribute::ParameterFile;
    using Dia::Attribute::ParamError;
    using namespace Draoi::HexWorld;
    using Draoi::HexWorld::Weather::Testing::RegistryMapKeySource;
    namespace T = Draoi::HexWorld::Testing;

    const char* kSidecarPath = "Draoi/HexWorld/DraoiHexWorldHydrology/Testing/Data/hydro_parameters.schema.json";
    const char* const kMaps[3] = { "hydro.biome.soil_capacity", "hydro.biome.infil_rate", "hydro.biome.veg_factor" };

    std::string ReadSidecar()
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / kSidecarPath;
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
        ADD_FAILURE() << "sidecar not found: " << kSidecarPath;
        return std::string();
    }

    const Json::Value& Pristine()
    {
        static const Json::Value root = []
        {
            Json::Value v;
            Json::Reader reader;
            EXPECT_TRUE(reader.parse(ReadSidecar(), v)) << "sidecar does not parse";
            return v;
        }();
        return root;
    }

    const BiomeRegistry& Reg() { return T::ShippedBiomeRegistry(); }
    const RegistryMapKeySource& Keys() { static const RegistryMapKeySource keys(Reg()); return keys; }

    Json::Value* FindEntry(Json::Value& root, const char* key)
    {
        Json::Value& entries = root["entries"];
        for (Json::ArrayIndex i = 0; i < entries.size(); ++i)
            if (entries[i]["key"].asString() == key) return &entries[i];
        return nullptr;
    }

    struct Attempt
    {
        ParameterFile file;
        ParamError    err;
        bool          ok = true;
        explicit Attempt(const Json::Value& root)
        {
            Json::StreamWriterBuilder b;
            b["indentation"] = "";
            const std::string text = Json::writeString(b, root);
            ok = file.Load(text.c_str(), "hydro_parameters", &Keys(), err);
        }
        std::string Key() const      { return err.key.AsCStr(); }
        std::string OtherKey() const { return err.otherKey.AsCStr(); }
        std::string Reason() const   { return err.reason.AsCStr(); }
        std::string Everything() const { return Key() + " | " + OtherKey() + " | " + Reason(); }
    };

    // Load must fail, leave the file unloaded, and name `needle` in key/otherKey/reason.
    void ExpectRejected(const Json::Value& root, const std::string& needle, const std::string& what)
    {
        Attempt a(root);
        EXPECT_FALSE(a.ok) << what;
        EXPECT_FALSE(a.file.IsLoaded()) << what;
        EXPECT_NE(a.Everything().find(needle), std::string::npos) << what << ": expected '" << needle << "' in [" << a.Everything() << "]";
    }

    void SetDefault(Json::Value& root, const char* key, const Json::Value& v)
    {
        Json::Value* e = FindEntry(root, key);
        ASSERT_NE(e, nullptr) << key;
        (*e)["default"] = v;
    }
}

TEST(HydrologyParametersFailures, PristineSidecarStillLoads)
{
    Attempt a(Pristine());
    EXPECT_TRUE(a.ok) << a.Everything();
    EXPECT_TRUE(a.file.IsLoaded());
}

TEST(HydrologyParametersFailures, ReleaseFloorAboveCeilNamesBothKeys)
{
    Json::Value root = Pristine();
    SetDefault(root, "routing.release_floor", 0.9);   // ceil default 0.85
    Attempt a(root);
    EXPECT_FALSE(a.ok);
    EXPECT_FALSE(a.file.IsLoaded());
    const std::string all = a.Everything();
    EXPECT_NE(all.find("routing.release_floor"), std::string::npos) << all;
    EXPECT_NE(all.find("routing.release_ceil"), std::string::npos) << all;
}

TEST(HydrologyParametersFailures, FreezeThresholdAboveThawTempNamesBothKeys)
{
    Json::Value root = Pristine();
    SetDefault(root, "freeze.threshold", 0.5);   // thaw_temp default 0.32
    Attempt a(root);
    EXPECT_FALSE(a.ok);
    EXPECT_FALSE(a.file.IsLoaded());
    const std::string all = a.Everything();
    EXPECT_NE(all.find("freeze.threshold"), std::string::npos) << all;
    EXPECT_NE(all.find("freeze.thaw_temp"), std::string::npos) << all;
}

TEST(HydrologyParametersFailures, FractionalDefaultOnIntKindsFails)
{
    const char* const intKeys[] = { "basin.min_cells", "glacier.onset_years", "glacier.check_week" };
    for (const char* key : intKeys)
    {
        Json::Value root = Pristine();
        SetDefault(root, key, 3.5);
        ExpectRejected(root, key, key);
    }
}

TEST(HydrologyParametersFailures, MapMissingARegistryBiomeFailsNamingMapAndBiome)
{
    ASSERT_GT(Reg().Count(), 0u);
    for (const char* mapKey : kMaps)
    {
        // Drop each registry biome in turn from this map's default.
        for (uint32_t b = 0; b < Reg().Count(); ++b)
        {
            const std::string id = Reg().IdText(b);
            Json::Value root = Pristine();
            Json::Value* e = FindEntry(root, mapKey);
            ASSERT_NE(e, nullptr) << mapKey;
            ASSERT_TRUE((*e)["default"].isMember(id)) << mapKey << " " << id;
            (*e)["default"].removeMember(id);
            Attempt a(root);
            EXPECT_FALSE(a.ok) << mapKey << " missing " << id;
            EXPECT_FALSE(a.file.IsLoaded()) << mapKey << " missing " << id;
            EXPECT_NE(a.Everything().find(mapKey), std::string::npos) << mapKey << " missing " << id << ": [" << a.Everything() << "]";
            EXPECT_NE(a.Everything().find(id), std::string::npos) << "biome id not named: " << mapKey << " missing " << id << ": [" << a.Everything() << "]";
        }
    }
}

namespace
{
    // Every scalar and every map value in the schema, mutated one at a time to just outside [min, max].
    void ForEveryDefaultOutOfRange(bool below)
    {
        const Json::Value& pristine = Pristine();
        const Json::Value& entries = pristine["entries"];
        ASSERT_GT(entries.size(), 0u);
        uint32_t cases = 0;
        for (Json::ArrayIndex i = 0; i < entries.size(); ++i)
        {
            const std::string key = entries[i]["key"].asString();
            const std::string type = entries[i]["type"].asString();
            const double bound = below ? entries[i]["min"].asDouble() : entries[i]["max"].asDouble();
            const double outside = below ? bound - 1.0 : bound + 1.0;
            if (type == "map")
            {
                const std::vector<std::string> ids = entries[i]["default"].getMemberNames();
                for (const std::string& id : ids)
                {
                    Json::Value root = pristine;
                    (*FindEntry(root, key.c_str()))["default"][id] = outside;
                    ExpectRejected(root, key, key + "." + id + (below ? " below min" : " above max"));
                    ++cases;
                }
            }
            else
            {
                Json::Value root = pristine;
                SetDefault(root, key.c_str(), type == "int" ? Json::Value(static_cast<int>(outside)) : Json::Value(outside));
                ExpectRejected(root, key, key + (below ? " below min" : " above max"));
                ++cases;
            }
        }
        EXPECT_GE(cases, 43u + 3u * Reg().Count());
    }
}

TEST(HydrologyParametersFailures, EveryDefaultBelowMinFailsNamingItsKey) { ForEveryDefaultOutOfRange(true); }
TEST(HydrologyParametersFailures, EveryDefaultAboveMaxFailsNamingItsKey) { ForEveryDefaultOutOfRange(false); }

TEST(HydrologyParametersFailures, WrongFormatFails)
{
    Json::Value root = Pristine();
    root["format"] = "dia.something_else";
    Attempt a(root);
    EXPECT_FALSE(a.ok);
    EXPECT_FALSE(a.file.IsLoaded());
    EXPECT_NE(a.Everything().find("format"), std::string::npos) << a.Everything();
}

TEST(HydrologyParametersFailures, WrongVersionFails)
{
    Json::Value root = Pristine();
    root["version"] = 99;
    Attempt a(root);
    EXPECT_FALSE(a.ok);
    EXPECT_FALSE(a.file.IsLoaded());
    EXPECT_NE(a.Everything().find("version"), std::string::npos) << a.Everything();
}
