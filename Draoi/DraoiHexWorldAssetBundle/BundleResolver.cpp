#include <DraoiHexWorldAssetBundle/BundleResolver.h>
#include <DiaAttribute/AssetEnvelope.h>
#include <DiaCore/Json/external/json/json.h>

#include <cstdint>

namespace Draoi::HexWorld::AssetBundle
{
    namespace
    {
        const char* const kFormat = "cow.world_bundle";
        constexpr int32_t kCurrentVersion = 1;

        BundleParseResult Fail(std::string message)
        {
            BundleParseResult r;
            r.ok = false;
            r.error = std::move(message);
            return r;
        }

        bool ParseSize(const std::string& s, WorldSize& out)
        {
            if (s == "Small")    { out = WorldSize::Small;    return true; }
            if (s == "Standard") { out = WorldSize::Standard; return true; }
            if (s == "Large")    { out = WorldSize::Large;    return true; }
            return false;
        }

        const char* SizeName(WorldSize s)
        {
            switch (s)
            {
                case WorldSize::Small:    return "Small";
                case WorldSize::Standard: return "Standard";
                case WorldSize::Large:    return "Large";
            }
            return "Small";
        }

        // Optional string field: absent is fine, present must be a string.
        bool ReadOptionalString(const Json::Value& root, const char* key, std::string& out, std::string& error)
        {
            if (!root.isMember(key))
            {
                return true;
            }
            const Json::Value& v = root[key];
            if (!v.isString())
            {
                error = std::string("field '") + key + "' must be a string";
                return false;
            }
            out = v.asString();
            return true;
        }

        bool ReadTerrain(const Json::Value& root, TerrainSource& out, std::string& error)
        {
            if (!root.isMember("terrain"))
            {
                error = "missing required field 'terrain'";
                return false;
            }
            const Json::Value& t = root["terrain"];
            if (!t.isObject())
            {
                error = "field 'terrain' must be an object";
                return false;
            }

            const bool hasBaked = t.isMember("baked");
            const bool hasPreset = t.isMember("preset");
            if (hasBaked == hasPreset)
            {
                error = hasBaked ? "terrain must be either 'baked' or 'preset', not both"
                                 : "terrain must have either 'baked' or 'preset'";
                return false;
            }

            if (hasBaked)
            {
                if (!t["baked"].isString())
                {
                    error = "terrain.baked must be a string";
                    return false;
                }
                out.isPreset = false;
                out.baked = t["baked"].asString();
                return true;
            }

            if (!t["preset"].isString())
            {
                error = "terrain.preset must be a string";
                return false;
            }
            if (!t.isMember("seed") || !t["seed"].isUInt64() || t["seed"].type() == Json::realValue)
            {
                error = "terrain.seed must be a non-negative integer";
                return false;
            }
            if (!t.isMember("size") || !t["size"].isString())
            {
                error = "terrain.size must be one of Small, Standard, Large";
                return false;
            }
            WorldSize size = WorldSize::Small;
            if (!ParseSize(t["size"].asString(), size))
            {
                error = "terrain.size must be one of Small, Standard, Large";
                return false;
            }
            out.isPreset = true;
            out.preset = t["preset"].asString();
            out.seed = t["seed"].asUInt64();
            out.size = size;
            return true;
        }

        bool IsKnownKey(const std::string& k)
        {
            return k == "format" || k == "version" || k == "displayName" || k == "terrain"
                || k == "weather" || k == "ecology" || k == "hydro" || k == "startState";
        }
    }

    BundleParseResult ParseWorldBundle(const std::string& text)
    {
        Json::Value root;
        Json::Reader reader;
        if (!reader.parse(text, root) || !root.isObject())
        {
            return Fail("not a JSON object");
        }

        const Dia::Attribute::EnvelopeSpec envSpec{ Dia::Core::StringCRC(kFormat), kCurrentVersion };
        const Dia::Attribute::EnvelopeResult env = Dia::Attribute::CheckEnvelope(root, envSpec);
        if (!Dia::Attribute::EnvelopeLoads(env.status))
        {
            return Fail(std::string("envelope rejected: ") + env.message);
        }

        BundleParseResult r;
        std::string error;

        if (root.isMember("displayName") && !root["displayName"].isString())
        {
            return Fail("field 'displayName' must be a string");
        }
        if (root.isMember("displayName"))
        {
            r.spec.displayName = root["displayName"].asString();
        }
        if (!ReadTerrain(root, r.spec.terrain, error)
            || !ReadOptionalString(root, "weather", r.spec.weather, error)
            || !ReadOptionalString(root, "ecology", r.spec.ecology, error)
            || !ReadOptionalString(root, "hydro", r.spec.hydro, error)
            || !ReadOptionalString(root, "startState", r.spec.startState, error))
        {
            return Fail(error);
        }

        for (const std::string& key : root.getMemberNames())
        {
            if (!IsKnownKey(key))
            {
                r.warnings.push_back("unknown top-level key '" + key + "' ignored");
            }
        }
        r.ok = true;
        return r;
    }

    Json::Value ToJson(const WorldBundleSpec& spec)
    {
        Json::Value root(Json::objectValue);
        Dia::Attribute::WriteEnvelope(root, kFormat, kCurrentVersion);
        root["displayName"] = spec.displayName;

        Json::Value terrain(Json::objectValue);
        if (spec.terrain.isPreset)
        {
            terrain["preset"] = spec.terrain.preset;
            terrain["seed"] = Json::Value(static_cast<Json::UInt64>(spec.terrain.seed));
            terrain["size"] = SizeName(spec.terrain.size);
        }
        else
        {
            terrain["baked"] = spec.terrain.baked;
        }
        root["terrain"] = terrain;

        if (!spec.weather.empty())    { root["weather"] = spec.weather; }
        if (!spec.ecology.empty())    { root["ecology"] = spec.ecology; }
        if (!spec.hydro.empty())      { root["hydro"] = spec.hydro; }
        if (!spec.startState.empty()) { root["startState"] = spec.startState; }
        return root;
    }
}
