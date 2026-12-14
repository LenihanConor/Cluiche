#pragma once
#include <array>
#include <cstring>
#include <string>

// Single-source table of world asset kinds (deploy-and-aliases spec, "The asset-kind table").
// Folders are relative to Global/. A row matches either a whole fixed file name
// (fixedName == true) or a file-name suffix (the extension). Lookups by path use
// the longest matching suffix, so ".weather.json", ".schema.json" and ".json" never clash.
// Pack rows share their sidecar's format id (the sidecar's `for`).

namespace CoW::HexWorldAssetBundle {

struct AssetKind
{
    const char* name;
    const char* folder;     // relative to Global/, trailing slash
    const char* match;      // suffix (extension) or whole file name when fixedName
    bool        fixedName;
    const char* formatId;
    bool        isPack;
    const char* owner;
};

inline constexpr std::array<AssetKind, 14> kWorldAssetKinds = { {
    { "world-shape preset",    "WorldGen/Presets/",    ".worldshape.json",              false, "cow.worldshape",       false, "World Generation" },
    { "baked world",           "WorldGen/Baked/",      ".wld.json",                     false, "cow.world",            false, "World Generation" },
    { "terrain rules sidecar", "WorldGen/Rules/",      "terrain_rules.schema.json",     true,  "cow.terrain_rules",    false, "World Generation" },
    { "weather parameters",    "Weather/",             "weather_parameters.schema.json",true,  "draoi.weather_params",   false, "DraoiHexWorldWeather" },
    { "weather pack",          "Weather/Packs/",       ".weather.json",                 false, "draoi.weather_params",   true,  "DraoiHexWorldWeather" },
    { "ecology parameters",    "Ecology/",             "ecology_parameters.schema.json",true,  "cow.ecology_params",   false, "DraoiHexWorldEcology" },
    { "ecology pack",          "Ecology/Packs/",       ".ecology.json",                 false, "cow.ecology_params",   true,  "DraoiHexWorldEcology" },
    { "species",               "Ecology/",             "species.json",                  true,  "cow.species",          false, "DraoiHexWorldEcology" },
    { "biomes",                "Ecology/",             "biomes.json",                   true,  "draoi.biomes",           false, "DraoiHexWorldEcology" },
    { "ecology start state",   "Ecology/StartStates/", ".ecostate.json",                false, "cow.ecology_start",    false, "DraoiHexWorldEcology" },
    { "succession rules",      "Succession/",          "succession_rules.json",         true,  "cow.succession_rules", false, "DraoiHexWorldEcologySuccession" },
    { "hydrology parameters",  "Hydrology/",           "hydro_parameters.schema.json",  true,  "draoi.hydro_params",     false, "DraoiHexWorldHydrology" },
    { "hydrology pack",        "Hydrology/Packs/",     ".hydro.json",                   false, "draoi.hydro_params",     true,  "DraoiHexWorldHydrology" },
    { "world bundle",          "Worlds/",              ".cowworld",                     false, "cow.world_bundle",     false, "DraoiHexWorldAssetBundle" },
} };

namespace Detail {

inline bool FolderEquals(const char* tableFolder, const char* folder)
{
    if (!tableFolder || !folder) return false;
    size_t a = std::strlen(tableFolder);
    size_t b = std::strlen(folder);
    while (a > 0 && (tableFolder[a - 1] == '/' || tableFolder[a - 1] == '\\')) --a;
    while (b > 0 && (folder[b - 1] == '/' || folder[b - 1] == '\\')) --b;
    if (a != b) return false;
    for (size_t i = 0; i < a; ++i)
    {
        char x = tableFolder[i] == '\\' ? '/' : tableFolder[i];
        char y = folder[i] == '\\' ? '/' : folder[i];
        if (x != y) return false;
    }
    return true;
}

}  // namespace Detail

// Sidecar / record row for a format id (never a pack row). nullptr on miss.
inline const AssetKind* FindKindByFormatId(const char* formatId)
{
    if (!formatId) return nullptr;
    for (const AssetKind& k : kWorldAssetKinds)
        if (!k.isPack && std::strcmp(k.formatId, formatId) == 0) return &k;
    return nullptr;
}

// Pack row for a sidecar format id (e.g. "draoi.weather_params" -> Weather/Packs/). nullptr on miss.
inline const AssetKind* FindPackKindByFormatId(const char* formatId)
{
    if (!formatId) return nullptr;
    for (const AssetKind& k : kWorldAssetKinds)
        if (k.isPack && std::strcmp(k.formatId, formatId) == 0) return &k;
    return nullptr;
}

// Row for (folder under Global/, file name). Fixed-name rows match the whole name;
// suffix rows need a non-empty stem and the longest matching suffix wins. nullptr on miss.
inline const AssetKind* FindKindByPath(const char* folder, const char* fileName)
{
    if (!folder || !fileName || !*fileName) return nullptr;
    const size_t nameLen = std::strlen(fileName);
    const AssetKind* best = nullptr;
    size_t bestLen = 0;
    for (const AssetKind& k : kWorldAssetKinds)
    {
        if (!Detail::FolderEquals(k.folder, folder)) continue;
        const size_t mLen = std::strlen(k.match);
        if (k.fixedName)
        {
            if (nameLen == mLen && std::strcmp(fileName, k.match) == 0) return &k;
            continue;
        }
        if (nameLen > mLen && std::strcmp(fileName + nameLen - mLen, k.match) == 0 && mLen > bestLen)
        {
            best = &k;
            bestLen = mLen;
        }
    }
    return best;
}

// ---- helpers for callers that address files root-relative (the bundle file-source seam) ----

// Root-relative prefix of every world asset path ("Global/<folder>/<file>").
inline constexpr const char* kGlobalPrefix = "Global/";

// Row by its table name ("world bundle", "baked world", "ecology start state", ...). nullptr on miss.
inline const AssetKind* FindKindByName(const char* name)
{
    if (!name) return nullptr;
    for (const AssetKind& k : kWorldAssetKinds)
        if (std::strcmp(k.name, name) == 0) return &k;
    return nullptr;
}

// Pack row for a system name ("weather", "ecology", "hydro"): the pack row whose name starts with the system and ends in " pack". nullptr on miss.
inline const AssetKind* FindPackKindBySystem(const char* system)
{
    if (!system) return nullptr;
    const size_t n = std::strlen(system);
    for (const AssetKind& k : kWorldAssetKinds)
        if (k.isPack && n > 0 && std::strncmp(k.name, system, n) == 0 && std::strcmp(k.name + std::strlen(k.name) - 5, " pack") == 0)
            return &k;                       // "weather" -> "weather pack", "hydro" -> "hydrology pack"
    return nullptr;
}

// Folder under Global/ without the trailing slash ("Weather/Packs").
inline std::string FolderNoSlash(const AssetKind& k)
{
    std::string f = k.folder;
    while (!f.empty() && (f.back() == '/' || f.back() == '\\')) f.pop_back();
    return f;
}

// Root-relative folder, no trailing slash ("Global/Weather/Packs").
inline std::string RootRelativeFolder(const AssetKind& k) { return std::string(kGlobalPrefix) + FolderNoSlash(k); }


}  // namespace CoW::HexWorldAssetBundle
