#include "SavePreview.h"

#include <filesystem>
#include <system_error>
#include <utility>

namespace CoW {

SavePreview::SavePreview(PackSaver& packs, TerrainSaver& terrain, StartStateSaver& startState, BundleSaver& bundle,
                         std::string sourceRoot)
    : mPacks(packs), mTerrain(terrain), mStartState(startState), mBundle(bundle), mSourceRoot(std::move(sourceRoot))
{
}

SavePreviewResult SavePreview::Preview(const std::string& what, const std::string& id, bool overwrite) const
{
    SaveCheck c;
    std::string kind;   // kind passed to BuildSaveTargetPath, for a path when a refusal came before the file checks
    if (what == "pack weather" || what == "pack ecology" || what == "pack hydro")
    {
        kind = what.substr(5);
        const PackKind pk = kind == "weather" ? PackKind::Weather : kind == "ecology" ? PackKind::Ecology : PackKind::Hydro;
        c = mPacks.Check(pk, id, overwrite);
    }
    else if (what == "bake")
    {
        kind = what;
        c = mTerrain.Check(id, overwrite);
    }
    else if (what == "startstate")
    {
        kind = what;
        c = mStartState.Check(id, overwrite);
    }
    else if (what == "bundle")
    {
        kind = what;
        c = mBundle.Check(id, std::string(), overwrite);
    }
    else
    {
        SavePreviewResult r;
        r.blocked = true;
        r.blockedReason = "unknown preview target `" + what + "`: use pack weather|pack ecology|pack hydro|bake|startstate|bundle";
        return r;
    }

    if (c.path.empty()) BuildSaveTargetPath(mSourceRoot, kind, id, c.path);
    if (!c.path.empty())
    {
        std::error_code ec;
        c.exists = std::filesystem::exists(std::filesystem::path(c.path), ec);
    }

    SavePreviewResult r;
    r.path = c.path;
    r.exists = c.exists;
    r.ownedByGame = c.OwnedByGame();
    r.blocked = !c.error.empty();
    r.blockedReason = c.error;
    if (c.overrides >= 0) { r.hasOverrides = true; r.overrides = c.overrides; }
    if (c.cellCount >= 0) { r.hasCellCount = true; r.cellCount = c.cellCount; }
    if (what == "bundle") { r.hasParts = true; r.parts = c.parts; r.unsaved = c.unsaved; }
    return r;
}

} // namespace CoW
