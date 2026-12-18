// What one Capture latches into the hydrology simulation: a parameter value and the pending biome edits.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md ("HydrologySimulation additions")
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>

#include <cstdint>

namespace Draoi::HexWorld::Hydrology {

struct BiomeEdit
{
    uint32_t   cell  = 0;
    BiomeIndex biome = kNoBiome;
};

// A neutral latch (default parameters, no edits) is what Step builds internally from its own `params`.
struct HydrologyLatch
{
    HydrologyParameters                          params;      // the caller's ParamBinding snapshot
    Dia::Core::Containers::DynamicArray<BiomeEdit> biomeEdits; // applied in order to the working biome only
};

} // namespace Draoi::HexWorld::Hydrology
