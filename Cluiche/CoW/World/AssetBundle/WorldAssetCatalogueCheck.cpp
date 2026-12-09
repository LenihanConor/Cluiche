#include "WorldAssetCatalogueCheck.h"
#include "WorldAssetKinds.h"

#include <DiaCore/Json/external/json/json.h>
#include <DiaObservation/Log/DiaLog.h>

#include <cstring>
#include <set>

namespace CoW {

namespace {
    using HexWorldAssetBundle::AssetKind;
    using HexWorldAssetBundle::kWorldAssetKinds;

    bool EndsWith(const std::string& s, const char* suffix)
    {
        const std::string suf(suffix);
        return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
    }

    bool KindMatchesName(const AssetKind& k, const std::string& name)
    {
        if (k.fixedName) return name == k.match;
        return name.size() > std::strlen(k.match) && EndsWith(name, k.match);
    }

    bool HasTag(const Json::Value& rec, const char* tag)
    {
        const Json::Value& tags = rec["tags"];
        if (!tags.isArray()) return false;
        for (const Json::Value& t : tags)
            if (t.isString() && t.asString() == tag) return true;
        return false;
    }
}

std::vector<std::string> CheckWorldAssetCatalogue(const std::string& catalogueJson,
                                                  IAssetFileSystem& sourceFs,
                                                  const std::string& sourceRoot)
{
    std::vector<std::string> findings;
    Json::Value doc;
    Json::Reader reader;
    if (!reader.parse(catalogueJson, doc) || !doc["assets"].isArray())
    {
        DIA_LOG_WARNING("WAS", "WAS: catalogue not parseable or missing assets array");
        findings.push_back("catalogue: not parseable or has no assets array");
        return findings;
    }

    const std::string globalPrefix = "Global/";
    std::set<std::string> recorded;   // every source_path, any tag

    for (const Json::Value& rec : doc["assets"])
    {
        const std::string path = rec["source_path"].asString();
        recorded.insert(path);
        if (!HasTag(rec, "world")) continue;

        const std::string id = rec["id"].asString();
        const std::string type = rec["type"].asString();

        if (path.compare(0, globalPrefix.size(), globalPrefix) != 0)
        {
            findings.push_back("record '" + id + "': source_path '" + path + "' is outside Global/");
            continue;
        }

        const AssetKind* kind = HexWorldAssetBundle::FindKindByFormatId(type.c_str());
        if (!kind)
        {
            findings.push_back("record '" + id + "': unknown type '" + type + "' (not a format id in the kind table)");
        }
        else
        {
            const std::string name = path.substr(path.find_last_of('/') + 1);
            const AssetKind* pack = HexWorldAssetBundle::FindPackKindByFormatId(type.c_str());
            if (!KindMatchesName(*kind, name) && !(pack && KindMatchesName(*pack, name)))
                findings.push_back("record '" + id + "': extension does not match type '" + type + "' for '" + path + "'");
        }

        if (!sourceFs.Exists(sourceRoot + "/" + path))
            findings.push_back("record '" + id + "': source file missing '" + path + "'");
    }

    std::set<std::string> folders;
    for (const AssetKind& k : kWorldAssetKinds) folders.insert(k.folder);
    for (const std::string& folder : folders)
    {
        for (const std::string& name : sourceFs.List(sourceRoot + "/Global/" + folder.substr(0, folder.size() - 1)))
        {
            bool matches = false;
            for (const AssetKind& k : kWorldAssetKinds)
                if (folder == k.folder && KindMatchesName(k, name)) { matches = true; break; }
            if (!matches) continue;
            const std::string path = globalPrefix + folder + name;
            if (!recorded.count(path))
                findings.push_back("file '" + path + "' has no catalogue record");
        }
    }
    return findings;
}

} // namespace CoW
