#pragma once
#include <Modules/HexWorldAssetBundle/SaveCoordinator.h>
#include <Modules/HexWorldAssetBundle/StartStateManager.h>
#include <Modules/HexWorldAssetBundle/TerrainSaver.h>

#include <string>

namespace CoW {

// startstate.save_as. Plain class: no bus, no module. Needs baked terrain; writes `world: {baked, hash}` and only
// the cumulatively edited cells from the `ecology_start` participant's Capture() ({"cells": [...]}), through
// SerialiseStable and SafeSave (asset first, then catalogue). The saved text loads through StartStateManager::Load.
class StartStateSaver
{
public:
    // sourceRoot empty = the `source` alias is missing. fs null = the real catalogue file system.
    StartStateSaver(StartStateManager& manager, const StartStateSeams& seams, const TerrainState& terrain,
                    std::string sourceRoot, ICatalogueFileSystem* fs = nullptr);

    SafeSaveResult Save(const std::string& id, bool overwrite);

private:
    void Log(BundleLogLevel level, const std::string& text) const;

    StartStateManager& mManager;
    StartStateSeams mSeams;
    const TerrainState& mTerrain;
    std::string mSourceRoot;
    ICatalogueFileSystem* mFs;
};

} // namespace CoW
