#pragma once
#include <DraoiHexWorldAssetBundle/CheckBundle.h>
#include <DiaCore/Json/external/json/json.h>

#include <Modules/HexWorldAssetBundle/WorldAssetKinds.h>

#include <functional>
#include <string>
#include <vector>

namespace CoW {

// The "baked world" row of the kind table (folder under Global/; the bundle file source accepts Global-relative paths).
inline const HexWorldAssetBundle::AssetKind& BakedWorldKind() { return *HexWorldAssetBundle::FindKindByName("baked world"); }
inline std::string BakedWorldFolder() { return HexWorldAssetBundle::FolderNoSlash(BakedWorldKind()); }

// One baked terrain file. The header is read from two optional top-level fields of the file: `origin` (string, e.g.
// "generated" or "imported") and `size` (string name or a number). A missing or mistyped field reads as "unknown".
struct BakedWorldInfo
{
    std::string id;       // file name up to its first dot
    std::string path;     // as the file source listed it
    std::string origin;
    std::string size;
};

// Listing sorted by id. Files that cannot be read or are not JSON objects are skipped with a Warning.
// `log` may be empty. Folder is passed to the file source as written.
std::vector<BakedWorldInfo> ListBakedWorlds(Draoi::HexWorld::AssetBundle::IBundleFileSource& files, const std::string& folder,
                                            const std::function<void(bool warning, const std::string&)>& log = {});

// Finds `id` in the listing and reads its document. False with `error` when unknown, unreadable or not an object.
bool ReadBakedWorld(Draoi::HexWorld::AssetBundle::IBundleFileSource& files, const std::string& folder, const std::string& id,
                    BakedWorldInfo& info, Json::Value& doc, std::string& error);

} // namespace CoW
