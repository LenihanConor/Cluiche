#pragma once
#include <Modules/HexWorldAssetBundle/SaveCoordinator.h>

#include <string>

namespace CoW {

struct WorldValidatedResult
{
    bool ok = false;
    std::string error;
    int retries = 0;
};

// Sets the `validated` flag on the catalogue record of a baked world. `relPath` is the world path as World
// Generation passes it: `WorldGen/Baked/<id>.wld.json` or `Global/WorldGen/Baked/<id>.wld.json`.
// Edits only the catalogue (safe read-modify-write); never touches the .wld.json or its content hash.
// Refuses an empty source root, an unknown record and a hand-authored record (no `author`).
WorldValidatedResult SetWorldValidated(const std::string& sourceRoot, const std::string& relPath, bool ok,
                                       ICatalogueFileSystem& fs = RealCatalogueFileSystem(), SaveAsCounters* counters = nullptr);

} // namespace CoW
