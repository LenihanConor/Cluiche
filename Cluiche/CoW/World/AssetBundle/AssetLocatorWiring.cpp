#include "AssetLocatorWiring.h"

#include <DiaCore/FilePath/Path.h>
#include <DiaCore/FilePath/PathStore.h>
#include <DiaObservation/Log/DiaLog.h>

#include <filesystem>

namespace CoW {

namespace {
std::string TrimTrailingSeparators(std::string p)
{
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    return p;
}
}

LocatorAliasSet ResolveLocatorAliases(const AliasLookup& lookup, const DirExists& dirExists)
{
    LocatorAliasSet out;
    std::string path;
    if (lookup("world", path) && !path.empty())
    {
        out.worldPresent = true;
        out.world = TrimTrailingSeparators(path);
    }
    else
    {
        DIA_LOG_ERROR("WAS", "WAS: required alias 'world' is not registered; the asset locator is unavailable");
    }
    if (lookup("source", path) && !path.empty())
    {
        const std::string root = TrimTrailingSeparators(path);
        if (dirExists(root)) { out.sourcePresent = true; out.source = root; }
        else DIA_LOG_INFO("WAS", "WAS: alias 'source' -> '%s' does not exist on disk; treated as absent", root.c_str());
    }
    DIA_LOG_INFO("WAS", "WAS: aliases: source present: %s, source='%s', world='%s'",
        out.sourcePresent ? "yes" : "no", out.source.c_str(), out.world.c_str());
    return out;
}

bool PathStoreAliasLookup(const char* alias, std::string& path)
{
    const Dia::Core::Path::Alias a(alias);
    if (!Dia::Core::PathStore::IsPathAliasRegistered(a)) return false;
    path = Dia::Core::PathStore::ResolvePathToCString(a);
    return true;
}

bool RealDirExists(const std::string& path)
{
    std::error_code ec;
    bool exists = std::filesystem::is_directory(path, ec);
    if (ec)
    {
        DIA_LOG_WARNING("WAS", "WAS: error checking if directory exists '%s': %s", path.c_str(), ec.message().c_str());
        return false;
    }
    return exists;
}

} // namespace CoW
