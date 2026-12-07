#include "LocatorBundleFileSource.h"

#include <Modules/HexWorldAssetBundle/WorldAssetKinds.h>

#include <DiaObservation/Log/DiaLog.h>

#include <cstring>

namespace CoW {

namespace {
    // Drops a leading "Global/" (either separator); other paths are already relative to Global/.
    std::string GlobalRelative(const std::string& path)
    {
        const size_t n = std::strlen(HexWorldAssetBundle::kGlobalPrefix);
        if (path.size() > n && path.compare(0, n - 1, HexWorldAssetBundle::kGlobalPrefix, n - 1) == 0
            && (path[n - 1] == '/' || path[n - 1] == '\\'))
            return path.substr(n);
        return path;
    }
}

bool LocatorBundleFileSource::Read(const std::string& path, std::string& text)
{
    if (!mLocator || !mLocator->Read(GlobalRelative(path).c_str(), text))
    {
        DIA_LOG_WARNING("WAS", "WAS: cannot read bundle file '%s'", path.c_str());
        return false;
    }
    return true;
}

std::vector<std::string> LocatorBundleFileSource::List(const std::string& folder)
{
    std::vector<std::string> out;
    if (!mLocator) return out;
    AssetList entries;
    mLocator->List(GlobalRelative(folder).c_str(), "", entries);
    for (const AssetListEntry& e : entries)
    {
        const size_t slash = e.path.find_last_of('/');
        out.push_back(folder + "/" + (slash == std::string::npos ? e.path : e.path.substr(slash + 1)));
    }
    return out;
}

} // namespace CoW
