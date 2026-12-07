#include "Modules/HexWorldAssetBundle/BundleModuleConfig.h"

#include <DiaCore/Json/external/json/json.h>

namespace CoW {

namespace {

void ReadTimeout(const Json::Value& root, const char* key, int& out, BundleModuleConfig& cfg)
{
    if (!root.isMember(key)) { return; }
    const Json::Value& v = root[key];
    if (v.isIntegral() && v.asLargestInt() > 0 && v.asLargestInt() <= 86400)
    {
        out = static_cast<int>(v.asLargestInt());
        return;
    }
    cfg.warnings.push_back(std::string(key) + " must be a positive integer number of seconds; using default");
}

} // namespace

BundleModuleConfig ParseBundleModuleConfig(const char* json)
{
    BundleModuleConfig cfg;
    if (json == nullptr || json[0] == '\0') { return cfg; }

    Json::Value root;
    Json::Reader reader;
    if (!reader.parse(json, root) || !root.isObject())
    {
        cfg.warnings.push_back("config is not a JSON object; using defaults");
        return cfg;
    }

    if (root.isMember("participants"))
    {
        const Json::Value& list = root["participants"];
        if (!list.isArray())
        {
            cfg.warnings.push_back("participants must be an array; ignored");
        }
        else
        {
            for (Json::ArrayIndex i = 0; i < list.size(); ++i)
            {
                const Json::Value& e = list[i];
                if (!e.isObject() || !e["kind"].isString() || !e["module"].isString() ||
                    e["kind"].asString().empty() || e["module"].asString().empty())
                {
                    cfg.warnings.push_back("participants entry " + std::to_string(i) + " needs string kind and module; skipped");
                    continue;
                }
                cfg.participants.push_back({ e["kind"].asString(), e["module"].asString() });
            }
        }
    }

    ReadTimeout(root, "terrainTimeoutSeconds", cfg.terrainTimeoutSeconds, cfg);
    ReadTimeout(root, "readyTimeoutSeconds", cfg.readyTimeoutSeconds, cfg);
    return cfg;
}

} // namespace CoW
