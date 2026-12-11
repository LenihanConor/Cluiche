#pragma once
// Bakes a shipped shared test world (coast_range, dry_interior) from the accepted World Generation world.
// Plain class (no bus, no module); testable on a fake ITerrainBaker and a temp source tree. It only RUNS the
// pipeline: the prechecks are the Draoi SimRunner Bake library, the files are written by the existing TerrainSaver
// (baked world + its catalogue record and terrain_hash) and the existing SafeSave route (terrain-only `.cowworld`).
// No new writer, no new hash.
#include <World/AssetBundle/SaveCoordinator.h>
#include <World/AssetBundle/TerrainBaker.h>
#include <World/AssetBundle/TerrainSaver.h>

#include <DraoiHexWorld/WorldStructure.h>
#include <DraoiHexWorldSimRunner/Bake/Recipe.h>
#include <DraoiHexWorldWeather/WindDirection.h>

#include <cstdint>
#include <string>
#include <vector>

namespace CoW {

// The accepted World Generation world and where it came from (what a recipe is compared with).
struct AcceptedWorld
{
    const Draoi::HexWorld::WorldStructure* world = nullptr;
    std::string presetId;     // empty = no preset, or the preset was modified or the world was imported
    uint64_t    seed = 0;
    uint32_t    size = 0;     // 0 Small, 1 Standard, 2 Large (Draoi WorldSize order)
};

struct TestWorldBakeResult
{
    bool ok = false;
    std::string error;                       // refusal text (names the field); empty when ok
    std::string field;                       // "id", "overwrite", "world", "prechecks", ... the refusal is about
    bool prechecksRan = false;
    Draoi::HexWorld::SimRunner::Bake::PrecheckReport report;
    float windRadians = 0.0f;
    double windLatitude = 0.0;
    bool windIsEastWestTie = false;
    std::string windText;                    // "prevailing wind ..., latitude ..., [exact east/west tie ...]"
    std::string oldHash;                     // baked-world catalogue terrain_hash before the bake; empty = none
    std::string newHash;                     // empty unless the bake wrote
    std::string bakedPath;
    std::string bundlePath;
    bool bakedWritten = false;
    bool bundleWritten = false;
};

struct TestWorldListRow
{
    std::string id;
    std::string displayName;
    std::string preset;
    uint64_t    seed = 0;
    std::vector<std::string> prechecks;
    bool baked = false;                      // the baked-world catalogue record exists
    std::string terrainHash;                 // its terrain_hash (empty = none recorded)
};

class TestWorldBaker
{
public:
    // sourceRoot empty = the `source` alias is missing: every bake refuses. fs null = the real catalogue file system.
    TestWorldBaker(ITerrainBaker& baker, std::string sourceRoot, ICatalogueFileSystem* fs = nullptr);
    TestWorldBaker(const TestWorldBaker&) = delete;
    TestWorldBaker& operator=(const TestWorldBaker&) = delete;

    // Thresholds default to the library defaults. The westerly band is an injected default (WindDirection.h): the
    // weather sidecar carries no band today, so there is nothing to read; a caller with a configured band sets it here.
    void SetThresholds(const Draoi::HexWorld::SimRunner::Bake::Thresholds& thresholds) { mThresholds = thresholds; }
    void SetWesterlyBand(const Draoi::HexWorld::Weather::WesterlyBand& band) { mBand = band; }

    // Optional; must outlive the baker.
    void SetCounters(SaveAsCounters* counters) { mSaver.SetCounters(counters); mCounters = counters; }

    // The one bake. Refusals (unknown id, no world, provenance mismatch, failing precheck, existing file without
    // overwrite) touch no file. On success writes `.wld.json` + `.cowworld` and fills old/new hash and the results.
    TestWorldBakeResult Bake(const std::string& id, const AcceptedWorld& accepted, bool overwrite);

    // Every shipped recipe with its declared prechecks and what the catalogue says about its baked world.
    std::vector<TestWorldListRow> List() const;

    // Prevailing wind for a world: the westerly-band direction at the mean latitude of the middle row.
    static float WindAngleFor(const Draoi::HexWorld::WorldStructure& world, const Draoi::HexWorld::Weather::WesterlyBand& band,
                              double* meanLatitudeOut = nullptr);
    // True when the angle is exactly east or west (a hex tie: directions zigzag by column parity).
    static bool IsEastWestTie(float radians);

    // The worldgen command sequence that loads a recipe (shown in refusals and in the bake command's help).
    static std::string LoadSequenceFor(const Draoi::HexWorld::SimRunner::Bake::Recipe& recipe);

private:
    ITerrainBaker& mBaker;
    TerrainState mScratch;                   // TerrainSaver records the bake here; it is not the module's live terrain
    TerrainSaver mSaver;
    std::string mSourceRoot;
    ICatalogueFileSystem* mFs;
    SaveAsCounters* mCounters = nullptr;
    Draoi::HexWorld::SimRunner::Bake::Thresholds mThresholds;
    Draoi::HexWorld::Weather::WesterlyBand mBand;
};

} // namespace CoW
