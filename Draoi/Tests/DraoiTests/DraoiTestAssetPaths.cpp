// Supplies the Draoi-owned neutral test data to the Draoi test helpers: the biome/strata asset paths
// (DraoiHexWorld/Testing/BiomeTestRegistry.h) and the terrain test config (DraoiHexWorldTerrain/Testing/TerrainTestHost.h).
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldTerrain/Testing/NeutralGuaranteeSpec.h>
#include <DraoiHexWorldTerrain/Testing/TerrainTestHost.h>
#include <DraoiHexWorldTerrain/Testing/TestNodeKinds.h>
#include <DraoiHexWorldTerrain/Testing/TestSeedNames.h>

namespace
{
    const Draoi::HexWorld::GuaranteeSpec* NeutralSpec()
    {
        return &Draoi::HexWorld::Testing::NeutralGuaranteeSpec();
    }

    const bool kDraoiTestAssetPathsSet = []()
    {
        Draoi::HexWorld::Testing::TestAssetPaths paths;
        paths.strata        = "Draoi/HexWorld/DraoiHexWorld/Testing/Data/strata.json";
        paths.strataSidecar = "Draoi/HexWorld/DraoiHexWorld/Testing/Data/strata.schema.json";
        paths.biomes        = "Draoi/HexWorld/DraoiHexWorld/Testing/Data/biomes.json";
        paths.biomesExtra   = "Draoi/HexWorld/DraoiHexWorld/Testing/Data/biomes_extra.json";
        Draoi::HexWorld::Testing::SetTestAssetPaths(paths);

        Draoi::HexWorld::Testing::TerrainTestConfig terrain;
        terrain.rulesSidecarPath = "Draoi/HexWorld/DraoiHexWorldTerrain/Testing/Data/terrain_rules.schema.json";
        terrain.stepSeedNames    = Draoi::HexWorld::Testing::NeutralStepSeedNames();
        terrain.nodeKinds        = Draoi::HexWorld::Testing::NeutralNodeKindIds();
        terrain.guaranteeSpec    = &NeutralSpec;
        Draoi::HexWorld::Testing::SetTerrainTestConfig(terrain);
        return true;
    }();
}
