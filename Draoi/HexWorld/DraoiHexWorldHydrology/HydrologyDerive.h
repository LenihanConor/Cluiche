// A5 hydrology: recompute DERIVED committed fields (basin level, openWater, passability) from the stored ones.
// Pure and allocation-free given pre-sized outputs. Used by Initialise, Feature 2 passes 7 and 9, and load.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-data.md
#pragma once

#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldHydrology/BasinCurve.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>

#include <cstdint>

namespace Draoi::HexWorld::Hydrology {

constexpr uint32_t kNoBasin = 0xFFFFFFFFu;

// True when `cell` belongs to working basin `basin` (not kNoBasin) and its bed is below the basin level. Lakes-only
// worlds have no usable bed, so every basin cell counts as inundated there.
bool IsInundated(const HydrologyTerrain& terrain, const BasinState& basins, uint32_t cell, uint32_t basin);

// Passability of one cell (first match wins): inundated with iceFraction >= ice_crossing_min, or a river cell with
// ice >= ice_crossing_min -> Frozen; inundated deeper than ford_depth -> Deep (a protected cell -> Fordable; lakes-only worlds:
// Deep, protected Fordable); shallower inundation -> Fordable; flooded flag -> Wet; else Dry. `basin` is the working-basin
// index of the cell (kNoBasin for none). basins.level must be current. Shared by RederiveCommitted and pass 9.
Passability DerivePassability(const HydrologyTerrain& terrain, const HydrologyParameters& params, const HydrologyFields& fields,
                              const BasinState& basins, uint32_t cell, uint32_t basin);

// basinOfCell: per-cell index into the working basins (kNoBasin for none, e.g. a dropped tiny depression).
// curves/basinCount: one curve per working basin. fields/basins must already be sized (Resize).
void RederiveCommitted(const HydrologyTerrain& terrain, const HydrologyParameters& params, const BiomeRegistry& biomes,
                       const BasinCurve* curves, const uint32_t* basinOfCell, uint32_t basinCount,
                       HydrologyFields& fields, BasinState& basins);
// Same, with the registry's Ocean biome index already resolved (for callers that do not retain the registry).
void RederiveCommitted(const HydrologyTerrain& terrain, const HydrologyParameters& params, BiomeIndex ocean,
                       const BasinCurve* curves, const uint32_t* basinOfCell, uint32_t basinCount,
                       HydrologyFields& fields, BasinState& basins);

} // namespace Draoi::HexWorld::Hydrology
