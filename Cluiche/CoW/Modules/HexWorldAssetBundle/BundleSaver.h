#pragma once
#include <Modules/HexWorldAssetBundle/BundleLoader.h>
#include <Modules/HexWorldAssetBundle/PackManager.h>
#include <Modules/HexWorldAssetBundle/SaveCoordinator.h>
#include <Modules/HexWorldAssetBundle/StartStateManager.h>
#include <Modules/HexWorldAssetBundle/TerrainSaver.h>

#include <string>

namespace CoW {

// bundle.save_as. Plain class: no bus, no module. Writes the loaded parts as a .cowworld (the format
// ParseWorldBundle / CheckBundle read): terrain {baked} or {preset, seed, size}, and the weather / ecology /
// hydro pack paths and the start-state path when those are loaded. Any part with unsaved changes blocks the
// save and is named in the refusal. The bundle catalogue record lists one `contains` reference per part record.
class BundleSaver
{
public:
    // sourceRoot empty = the `source` alias is missing. fs null = the real catalogue file system.
    BundleSaver(const BundleLoader& loader, PackManager& packs, StartStateManager& startState, const StartStateSeams& startSeams,
                const TerrainState& terrain, std::string sourceRoot, ICatalogueFileSystem* fs = nullptr);

    // Read-only: every refusal Save would give (same text), plus path / exists / ownership, the parts the bundle
    // would include and the parts with unsaved changes.
    SaveCheck Check(const std::string& id, const std::string& displayName, bool overwrite) const;

    SafeSaveResult Save(const std::string& id, const std::string& displayName, bool overwrite);

    // Optional; must outlive the saver. Saves by kind, refusals, catalogue retries, save ms.
    void SetCounters(SaveAsCounters* counters) { mCounters = counters; }

private:
    // Source alias, terrain and unsaved-part refusals, then fills `spec` and `record` (parts + contains). Empty = fine.
    std::string BuildSpec(const std::string& displayName, Draoi::HexWorld::AssetBundle::WorldBundleSpec& spec,
                          CatalogueRecordSpec& record) const;
    bool PackLoadedAny(PackKind kind) const;
    std::vector<std::string> UnsavedParts() const;

    void Log(BundleLogLevel level, const std::string& text) const;
    bool StartStateUnsaved() const;
    bool PackUnsaved(PackKind kind, bool loadedByBundle) const;

    const BundleLoader& mLoader;
    PackManager& mPacks;
    StartStateManager& mStartState;
    StartStateSeams mStartSeams;
    const TerrainState& mTerrain;
    std::string mSourceRoot;
    ICatalogueFileSystem* mFs;
    SaveAsCounters* mCounters = nullptr;
};

} // namespace CoW
