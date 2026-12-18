// Internal helper for the bake prechecks: multi-source hex BFS over a WorldStructure.
// Independent of any CoW code (same algorithm as the CoW testbed distance helper, small by design).
#pragma once

#include <DraoiHexWorld/WorldStructure.h>

#include <cstdint>

namespace Draoi::HexWorld::SimRunner::Bake
{
    constexpr int32_t kUnreachable = 0x7FFFFFFF;

    // Fills outDistances[0..count) with the hex-step distance from each cell to the nearest cell whose
    // waterSource != None (0 for water cells themselves). kUnreachable when the world has no water.
    // Reads cell data only. count must equal world.CellCount(); otherwise nothing is written.
    void ComputeDistanceFromWater(const ::Draoi::HexWorld::WorldStructure& world, int32_t* outDistances, int32_t count);
}
