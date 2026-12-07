#pragma once
#include <Modules/HexWorldAssetBundle/BundleSaver.h>
#include <Modules/HexWorldAssetBundle/PackSaver.h>
#include <Modules/HexWorldAssetBundle/StartStateSaver.h>
#include <Modules/HexWorldAssetBundle/TerrainSaver.h>

#include <string>
#include <vector>

namespace CoW {

// What a save would do, without doing it (`cow.world.save.preview`).
struct SavePreviewResult
{
    std::string path;
    bool exists = false;
    bool ownedByGame = false;
    bool blocked = false;
    std::string blockedReason;            // the save's own refusal text (blocked only)
    bool hasOverrides = false;            // pack: count of differing values
    int overrides = 0;
    bool hasCellCount = false;            // bake / startstate
    int cellCount = 0;
    bool hasParts = false;                // bundle: parts it would include, and parts with unsaved changes
    std::vector<std::string> parts;
    std::vector<std::string> unsaved;
};

// Read-only: asks each saver's Check() (the same function its Save runs first), so the refusal text is the save's.
// Never writes the asset file or the catalogue and never creates a folder.
class SavePreview
{
public:
    SavePreview(PackSaver& packs, TerrainSaver& terrain, StartStateSaver& startState, BundleSaver& bundle,
                std::string sourceRoot);

    // what: "pack weather" | "pack ecology" | "pack hydro" | "bake" | "startstate" | "bundle".
    // overwrite mirrors the save's flag (default false: an existing file then blocks, and `exists` says why).
    SavePreviewResult Preview(const std::string& what, const std::string& id, bool overwrite = false) const;

private:
    PackSaver& mPacks;
    TerrainSaver& mTerrain;
    StartStateSaver& mStartState;
    BundleSaver& mBundle;
    std::string mSourceRoot;
};

} // namespace CoW
