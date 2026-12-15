// Copies the S-1 world and its committed terrain cell fields into the hydrology simulation's terrain input.
// Plain function over plain data: no module, no retained pointer, never logs (the caller logs from the out flags).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md (D3, AC 5-7, 58)
#pragma once

#include <DiaCore/Strings/String256.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorld/WorldStructure.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>

namespace Draoi { namespace HexWorld { struct TerrainRules; } }

namespace CoW {
namespace Hydrology {

// Fills `out` (replacing its contents) from `world` plus the "terrain" slot of `terrain` (flow_direction, terrain_type,
// is_river and is_protected are required; basin_depth and flow_accumulation are optional). `terrain` is non-const
// because WorldCellFields reads go through a cell cursor.
//   * elevation, waterSource and BiomeIndex come from the world cells; terrainType from terrain.terrain_type.
//   * soilDepthMult is rules->terrainSoilDepthMult[terrainType]; 1.0 when `rules` is null or the type is out of range.
//   * isProtected is terrain.is_protected.
//   * Bed and basin table: when the world carries bed data (bedElevation sized to the grid) bedElevation comes from
//     WorldStructure::bedElevation, the table from WorldStructure::basins (cells ascending, spillHeight, spillCell) and
//     out.basinsFromLakesOnly from the world's flag (true for v2 imports, whose table is rebuilt from lakes alone; the
//     caller logs the one Info). A basin is a lake (isLake) when all its cells are waterSource Lake, or when the table is
//     lakes-only; lake footprint cells are never rivers. A basin with no pour point (spillCell -1) is left out.
//   * A world with no bed data (hand-built) falls back to a lake-only table from the connected components of Lake-role
//     cells, flagged lakes-only; bedElevation is elevation minus terrain.basin_depth on lake cells (clamped >= 0, equal to
//     elevation when the field is absent) and equal to elevation elsewhere.
// Returns false with `err` naming the first problem (and `out` left empty) for a world the simulation's Initialise
// would reject: empty or mismatched dimensions, a missing required field, a basin whose spill cell is out of range or
// inside the basin, or (fallback path) a lake with no cell outside its footprint or whose spill cell lies above its surface.
bool BuildHydrologyTerrain(const Draoi::HexWorld::WorldStructure& world, Draoi::HexWorld::WorldCellFields& terrain,
                           const Draoi::HexWorld::BiomeRegistry& biomes, const Draoi::HexWorld::TerrainRules* rules,
                           Draoi::HexWorld::Hydrology::HydrologyTerrain& out, Dia::Core::Containers::String256& err);

} // namespace Hydrology
} // namespace CoW
