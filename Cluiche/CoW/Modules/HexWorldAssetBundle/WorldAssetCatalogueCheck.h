#pragma once
#include <Modules/HexWorldAssetBundle/AssetLocator.h>

#include <string>
#include <vector>

namespace CoW {

// Catalogue consistency check (deploy-and-aliases AC 9). Scope: records tagged lower-case "world" (the tag the
// deploy rule keys on) and kind-table folders under <sourceRoot>/Global/. Records tagged "World" are out of scope.
// Each finding is one human-readable line; an empty result means the catalogue is consistent.
// Findings: source_path outside Global/; extension does not match type; source file missing; unknown type;
// file under Global/ in a kind-table folder with a matching extension and no catalogue record (any tag).
std::vector<std::string> CheckWorldAssetCatalogue(const std::string& catalogueJson,
                                                  IAssetFileSystem& sourceFs,
                                                  const std::string& sourceRoot);

} // namespace CoW
