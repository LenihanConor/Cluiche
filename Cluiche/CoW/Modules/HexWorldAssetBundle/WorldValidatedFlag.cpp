#include "WorldValidatedFlag.h"

#include <Modules/HexWorldAssetBundle/Pure/CatalogueFile.h>

namespace CoW {

namespace {
    // "WorldGen/Baked/x.wld.json" or "Global/WorldGen/..." -> "Global/WorldGen/Baked/x.wld.json" (slashes forward).
    std::string ToSourcePath(std::string rel)
    {
        for (char& c : rel) if (c == '\\') c = '/';
        while (rel.compare(0, 2, "./") == 0) rel.erase(0, 2);
        while (!rel.empty() && rel.front() == '/') rel.erase(0, 1);
        if (rel.compare(0, 7, "Global/") != 0) rel = "Global/" + rel;
        return rel;
    }
}

WorldValidatedResult SetWorldValidated(const std::string& sourceRoot, const std::string& relPath, bool ok,
                                       ICatalogueFileSystem& fs, SaveAsCounters* counters)
{
    WorldValidatedResult r;
    const std::string sourcePath = ToSourcePath(relPath);
    const CatalogueEditResult e = SafeCatalogueEdit(sourceRoot, [&](CatalogueFile& cat, std::string& error) {
        const auto assets = cat.Root().members.find("assets");
        if (assets != cat.Root().members.end())
        {
            for (CatalogueValue& rec : assets->second.items)
            {
                if (rec.kind != CatalogueValue::Kind::Object) continue;
                const auto sp = rec.members.find("source_path");
                if (sp == rec.members.end() || sp->second.text != sourcePath) continue;
                const auto idIt = rec.members.find("id");
                const std::string id = idIt != rec.members.end() ? idIt->second.text : sourcePath;
                if (rec.members.find("author") == rec.members.end())
                {
                    error = "the catalogue record `" + id + "` is hand-authored and its validated flag is never changed";
                    return false;
                }
                CatalogueValue flag;
                flag.kind = CatalogueValue::Kind::Bool;
                flag.boolValue = ok;
                rec.members["validated"] = flag;
                return true;
            }
        }
        error = "no catalogue record for the world `" + sourcePath + "`";
        return false;
    }, fs, counters);
    r.ok = e.ok;
    r.error = e.error;
    r.retries = e.retries;
    if (e.ok)
        LogWas(BundleLogLevel::Info, "world `" + sourcePath + "` validated flag set to " + (ok ? "true" : "false"));
    else
        LogWas(BundleLogLevel::Error, "validated flag of `" + sourcePath + "` not changed: " + e.error);
    return r;
}

} // namespace CoW
