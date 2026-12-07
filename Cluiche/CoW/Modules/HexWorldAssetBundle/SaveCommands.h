#pragma once
#include <Modules/HexWorldAssetBundle/BundleLoader.h>
#include <Modules/HexWorldAssetBundle/PackManager.h>
#include <Modules/HexWorldAssetBundle/StartStateManager.h>
#include <Modules/HexWorldAssetBundle/TerrainSaver.h>

namespace CoW {

// Call once per tick after BundleLoader::Update(). When a load that was in flight finishes (Done or Partial) it
// records what the load applied, so the savers can tell later edits from loaded state:
//  - terrain: TerrainState becomes `baked` (id from the file name, hash from the file) or `preset` (+ seed, size);
//  - bundle loads only: every pack kind and the start state forget a live-loaded id and record the participant's
//    current Capture() as their baseline (a terrain-only load leaves parameters and edits alone).
class LoadBaselineSync
{
public:
    LoadBaselineSync(const BundleLoader& loader, PackManager& packs, StartStateManager& startState, TerrainState& terrain,
                     Draoi::HexWorld::AssetBundle::IBundleFileSource& files, BundleLogSink log = BundleLogSink());

    void Update();

private:
    void Sync();

    const BundleLoader& mLoader;
    PackManager& mPacks;
    StartStateManager& mStartState;
    TerrainState& mTerrain;
    Draoi::HexWorld::AssetBundle::IBundleFileSource& mFiles;
    BundleLogSink mLog;
    bool mWasLoading = false;
};

} // namespace CoW
