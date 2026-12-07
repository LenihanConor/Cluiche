#pragma once
#include <Modules/HexWorldAssetBundle/SaveCoordinator.h>
#include <Modules/HexWorldAssetBundle/StartStateManager.h>
#include <Modules/HexWorldAssetBundle/TerrainBaker.h>

#include <DraoiHexWorldAssetBundle/WorldBundleSpec.h>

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
        mEdited = false;
        mPreset = false;
        ++mRevision;
    }
    const std::string& BakedId() const { return mBakedId; }

    // Unedited preset terrain (what bundle.save_as writes as {preset, seed, size}).
    void SetPreset(const std::string& preset, uint64_t seed, Draoi::HexWorld::AssetBundle::WorldSize size)
    {
        mBaked = false;
        mBakedId.clear();
        mPreset = true;
        mEdited = false;
        mPresetId = preset;
        mSeed = seed;
        mSize = size;
        ++mRevision;
    }
    // The world was hand-edited and is not baked: a bundle cannot reference it until terrain.bake.
    void MarkEdited() { mEdited = true; }
    bool IsEdited() const { return mEdited; }
    bool IsPreset() const { return mPreset && !mEdited; }
    const std::string& PresetId() const { return mPresetId; }
    uint64_t Seed() const { return mSeed; }
    Draoi::HexWorld::AssetBundle::WorldSize Size() const { return mSize; }

private:
    bool mBaked = false;
    bool mPreset = false;
    bool mEdited = false;
    std::string mPresetId;
    uint64_t mSeed = 0;
    Draoi::HexWorld::AssetBundle::WorldSize mSize = Draoi::HexWorld::AssetBundle::WorldSize::Small;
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

    // Read-only: every refusal Bake would give (same text), plus path / exists / ownership / cell count.
    SaveCheck Check(const std::string& id, bool overwrite) const;

    SafeSaveResult Bake(const std::string& id, bool overwrite);

    // Optional; must outlive the saver. Saves by kind, refusals, catalogue retries, save ms.
    void SetCounters(SaveAsCounters* counters) { mCounters = counters; }

private:
    // The refusals before any file or catalogue is looked at (source alias, accepted world); empty = fine.
    std::string PreCheck() const;

    ITerrainBaker& mBaker;
    TerrainState& mTerrain;
    std::string mSourceRoot;
    ICatalogueFileSystem* mFs;
    SaveAsCounters* mCounters = nullptr;
};

} // namespace CoW
