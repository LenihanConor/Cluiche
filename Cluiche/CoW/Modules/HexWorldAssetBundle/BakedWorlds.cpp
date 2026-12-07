#include "BakedWorlds.h"

#include <algorithm>

using namespace Draoi::HexWorld::AssetBundle;

namespace CoW {

namespace {
    std::string Stem(const std::string& path)
    {
        const size_t slash = path.find_last_of("/\\");
        std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
        const size_t dot = file.find('.');   // "alpha.baked.json" -> "alpha"
        if (dot != std::string::npos && dot > 0) file.erase(dot);
        return file;
    }

    std::string TextField(const Json::Value& doc, const char* key)
    {
        const Json::Value& v = doc[key];
        if (v.isString() && !v.asString().empty()) return v.asString();
        if (v.isIntegral()) return std::to_string(v.asInt64());
        return "unknown";
    }

    bool Parse(IBundleFileSource& files, const std::string& path, Json::Value& doc)
    {
        std::string text;
        Json::Reader reader;
        return files.Read(path, text) && reader.parse(text, doc) && doc.isObject();
    }
}

std::vector<BakedWorldInfo> ListBakedWorlds(IBundleFileSource& files, const std::string& folder,
                                            const std::function<void(bool, const std::string&)>& log)
{
    std::vector<BakedWorldInfo> out;
    const std::vector<std::string> paths = files.List(folder);
    if (paths.empty() && log)
    {
        log(false, "baked worlds folder '" + folder + "' is empty or unreadable");
    }
    for (const std::string& path : paths)
    {
        const std::string id = Stem(path);
        if (id.empty()) continue;
        Json::Value doc;
        if (!Parse(files, path, doc))
        {
            if (log) log(true, "baked world '" + path + "' is unreadable: skipped in list");
            continue;
        }
        BakedWorldInfo info;
        info.id = id;
        info.path = path;
        info.origin = TextField(doc, "origin");
        info.size = TextField(doc, "size");
        out.push_back(info);
    }
    std::sort(out.begin(), out.end(), [](const BakedWorldInfo& a, const BakedWorldInfo& b) { return a.id < b.id; });
    return out;
}

bool ReadBakedWorld(IBundleFileSource& files, const std::string& folder, const std::string& id,
                    BakedWorldInfo& info, Json::Value& doc, std::string& error)
{
    if (id.empty() || id.find('/') != std::string::npos || id.find('\\') !=std::string::npos || id.find("..") != std::string::npos)
    {
        error = "invalid baked world id '" + id + "'";
        return false;
    }
    const std::vector<std::string> paths = files.List(folder);
    for (const std::string& path : paths)
    {
        if (Stem(path) != id) continue;
        if (!Parse(files, path, doc))
        {
            error = "baked world '" + path + "' is unreadable";
            return false;
        }
        info.id = id;
        info.path = path;
        info.origin = TextField(doc, "origin");
        info.size = TextField(doc, "size");
        return true;
    }
    error = "unknown baked world '" + id + "'";
    return false;
}

} // namespace CoW
