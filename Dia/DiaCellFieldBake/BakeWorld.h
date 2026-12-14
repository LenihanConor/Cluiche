#pragma once

#include "CellFieldBake.h"
#include "CellFieldTiles.h"

#include <cstdint>
#include <functional>

namespace Dia::ParallelExecutor { class IParallelExecutor; }

// Whole-world parallel bake: tiles baked on an executor and stitched into one world-sized allocation.
namespace Dia::CellFieldBake
{
    // Called once per finished tile; `tilesDone` is non-decreasing across calls and the last call has
    // tilesDone == tilesTotal. Calls are serialised but may come from worker threads. May be empty.
    using ProgressFn = std::function<void(uint32_t tilesDone, uint32_t tilesTotal)>;

    // Bakes every tile in parallel and stitches into `out`. BLOCKS until finished. Result is byte-identical
    // to Bake() at any worker count. False for tileSize 0, bad params/grid, or any tile failure.
    bool BakeWorld(const BakeInputs& inputs, const ITexelOwner& owner, const BakeParams& params, uint32_t tileSize,
                   Dia::ParallelExecutor::IParallelExecutor& executor, const ProgressFn& progress, BakedFields& out);
}
