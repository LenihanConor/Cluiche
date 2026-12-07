#pragma once
#include <Modules/HexWorldAssetBundle/SaveCoordinator.h>
#include <Modules/HexWorldAssetBundle/StartStateManager.h>
#include <Modules/HexWorldAssetBundle/TerrainBaker.h>

#include <string>

namespace CoW {

// The loaded terrain as the start-state manager sees it. After a bake it counts as `baked:<id>`.
class TerrainState : public ITerrainInfo
{
public:
    bool IsBaked() const override { return mBaked; }
    std::string ContentHash() const override { return mHash; }
    uint32_t WorldRevision() const override { return mRevision; }

    void SetBaked(const std::string& id, const std::string& hash)
    {
        mBaked = true;
        mBakedId = id;
        mHash = hash;
        ++mRevision;
    }
    const std::string& BakedId() const { return mBakedId; }

private:
    bool mBaked = false;
    std::string mBakedId;
    std::string mHash;
    uint32_t mRevision = 0;
};

// terrain.bake. Plain class: no bus, no module. The baker writes the .wld.json itself; the same refusals,
// retry and rollback as every other save apply (SafeSaveProduced).
class TerrainSaver
{
public:
    // sourceRoot empty = the `source` alias is missing. fs null = the real catalogue file system.
    TerrainSaver(ITerrainBaker& baker, TerrainState& terrain, std::string sourceRoot, ICatalogueFileSystem* fs = nullptr);

    SafeSaveResult Bake(const std::string& id, bool overwrite);

private:
    ITerrainBaker& mBaker;
    TerrainState& mTerrain;
    std::string mSourceRoot;
    ICatalogueFileSystem* mFs;
};

} // namespace CoW
