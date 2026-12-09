#pragma once
// Alias resolution for the AssetLocator at module start (deploy-and-aliases row 11). The lookup callback keeps it
// testable without a real PathStore.
#include <functional>
#include <string>

namespace CoW {

using AliasLookup = std::function<bool(const char* alias, std::string& path)>;
using DirExists = std::function<bool(const std::string& path)>;

struct LocatorAliasSet
{
    bool worldPresent = false;
    std::string world;
    bool sourcePresent = false;   // false when the alias is absent or its root is not a directory on disk
    std::string source;           // trailing separators trimmed
};

// `world` is required (absent: DIA_LOG_ERROR on WAS). `source` is optional. Logs the active alias set at Info on WAS.
LocatorAliasSet ResolveLocatorAliases(const AliasLookup& lookup, const DirExists& dirExists);

// Lookup / directory test over the real PathStore and file system.
bool PathStoreAliasLookup(const char* alias, std::string& path);
bool RealDirExists(const std::string& path);

} // namespace CoW
