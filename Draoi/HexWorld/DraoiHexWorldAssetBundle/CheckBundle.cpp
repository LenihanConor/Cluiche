#include <DraoiHexWorldAssetBundle/CheckBundle.h>
#include <DraoiHexWorldAssetBundle/BundleResolver.h>
#include <DraoiHexWorldAssetBundle/IWorldAssetParticipant.h>
#include <DraoiHexWorldAssetBundle/ParticipantRegistry.h>
#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
#include <DiaAttribute/AssetEnvelope.h>

namespace Draoi::HexWorld::AssetBundle
{
    namespace
    {
        bool ReadJson(IBundleFileSource& files, const std::string& path, Json::Value& out, std::string& error)
        {
            std::string text;
            if (!files.Read(path, text))
            {
                error = "cannot read '" + path + "'";
                return false;
            }
            Json::Reader reader;
            if (!reader.parse(text, out))
            {
                error = "'" + path + "' is not valid JSON";
                return false;
            }
            return true;
        }

        // Reads, envelope-checks and records one parameter pack. Returns false only on error.
        void CheckPack(IBundleFileSource& files, const char* label, const std::string& path,
                       Dia::Core::StringCRC kind, const ParticipantRegistry& registry, int32_t packVersion,
                       const std::string& bundlePath, CheckBundleResult& result,
                       Json::Value& outJson, bool& outHas, std::string& outBasedOn)
        {
            if (path.empty())
                return;
            if (path == bundlePath)
            {
                result.errors.push_back(std::string(label) + " part references the bundle itself");
                return;
            }
            std::string error;
            Json::Value doc;
            if (!ReadJson(files, path, doc, error))
            {
                result.errors.push_back(std::string(label) + ": " + error);
                return;
            }
            const IWorldAssetParticipant* participant = registry.Find(kind);
            if (!participant)
            {
                result.warnings.push_back(std::string("no participant for ") + label + ": pack ignored");
                return;
            }
            const Dia::Attribute::EnvelopeSpec spec{ participant->PackFormat(), packVersion };
            const Dia::Attribute::EnvelopeResult env = Dia::Attribute::CheckEnvelope(doc, spec);
            if (!Dia::Attribute::EnvelopeLoads(env.status))
            {
                result.errors.push_back(std::string(label) + " pack '" + path + "': " + env.message);
                return;
            }
            outJson = doc;
            outHas = true;
            if (doc.isObject() && doc["basedOn"].isString())
                outBasedOn = doc["basedOn"].asString();
        }
    }

    CheckBundleResult CheckBundle(IBundleFileSource& files, const std::string& bundleId,
                                  const ParticipantRegistry& registry, const PartKinds& kinds,
                                  const std::string& bundleFolder)
    {
        CheckBundleResult result;

        if (bundleId.empty() || bundleId.find('/') != std::string::npos || bundleId.find('\\') != std::string::npos
            || bundleId.find("..") != std::string::npos)
        {
            result.errors.push_back("invalid bundle id '" + bundleId + "'");
            return result;
        }

        const std::string bundlePath = bundleFolder + "/" + bundleId + ".cowworld";
        std::string text;
        if (!files.Read(bundlePath, text))
        {
            result.errors.push_back("cannot read bundle '" + bundlePath + "'");
            return result;
        }
        const BundleParseResult parsed = ParseWorldBundle(text);
        result.warnings = parsed.warnings;
        if (!parsed.ok)
        {
            result.errors.push_back("bundle '" + bundlePath + "': " + parsed.error);
            return result;
        }
        result.spec = parsed.spec;
        const WorldBundleSpec& spec = result.spec;

        // Terrain: baked file must exist and parse; preset needs no file.
        if (!spec.terrain.isPreset)
        {
            std::string error;
            if (spec.terrain.baked == bundlePath)
                result.errors.push_back("terrain part references the bundle itself");
            else if (!ReadJson(files, spec.terrain.baked, result.terrainJson, error))
                result.errors.push_back("terrain: " + error);
        }

        CheckPack(files, "weather", spec.weather, kinds.weather, registry, kinds.packVersion, bundlePath,
                  result, result.weatherJson, result.hasWeather, result.weatherBasedOn);
        CheckPack(files, "ecology", spec.ecology, kinds.ecology, registry, kinds.packVersion, bundlePath,
                  result, result.ecologyJson, result.hasEcology, result.ecologyBasedOn);
        CheckPack(files, "hydro", spec.hydro, kinds.hydro, registry, kinds.packVersion, bundlePath,
                  result, result.hydroJson, result.hasHydro, result.hydroBasedOn);

        // Start state: baked terrain only, and only valid for the exact terrain it was saved from.
        if (!spec.startState.empty())
        {
            if (spec.startState == bundlePath)
            {
                result.errors.push_back("start state references the bundle itself");
            }
            else if (spec.terrain.isPreset)
            {
                result.errors.push_back("start state requires baked terrain");
            }
            else
            {
                std::string error;
                Json::Value state;
                if (!ReadJson(files, spec.startState, state, error))
                {
                    result.errors.push_back("start state: " + error);
                }
                else if (!result.terrainJson.isNull())
                {
                    const Json::Value& hash = state["world"]["hash"];
                    if (hash.isString() && hash.asString() == WorldContentHash(result.terrainJson))
                    {
                        result.startStateJson = state;
                        result.hasStartState = true;
                    }
                    else
                    {
                        result.warnings.push_back("start state does not match the terrain: start state dropped");
                        result.startStateDropped = true;
                    }
                }
            }
        }

        result.ok = result.errors.empty();
        return result;
    }
}
