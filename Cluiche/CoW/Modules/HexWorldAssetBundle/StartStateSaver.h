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

    // Read-only: every refusal Save would give (same text), plus path / exists / ownership / cell count.
    SaveCheck Check(const std::string& id, bool overwrite) const;

    SafeSaveResult Save(const std::string& id, bool overwrite);

    // Optional; must outlive the saver. Saves by kind, refusals, catalogue retries, save ms.
    void SetCounters(SaveAsCounters* counters) { mCounters = counters; }

private:
    // The refusals before any file or catalogue is looked at; empty = fine. Fills `capture` (the participant's).
    std::string Gather(Json::Value& capture) const;

    void Log(BundleLogLevel level, const std::string& text) const;

    StartStateManager& mManager;
    StartStateSeams mSeams;
    const TerrainState& mTerrain;
    std::string mSourceRoot;
    ICatalogueFileSystem* mFs;
    SaveAsCounters* mCounters = nullptr;
};

} // namespace CoW
