#pragma once

#include "CellFieldBake.h"
#include "CellFieldTiles.h"
#include "TilePostPass.h"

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
    // to Bake() at any worker count. Each pass is Allocate()d once (staging its arrays), then Run() on every tile after its bake, in
    // registration order, then CommitAllocate()d on success or DiscardAllocate()d on failure (live pass data survives a failed bake); with no passes the output is unchanged. False for tileSize 0, bad params/grid, an invalid pass
    // list (count > 0 with a null array or null element; logged), or any tile failure.
    bool BakeWorld(const BakeInputs& inputs, const ITexelOwner& owner, const BakeParams& params, uint32_t tileSize,
                   Dia::ParallelExecutor::IParallelExecutor& executor, const ProgressFn& progress, BakedFields& out,
                   const PostPassList& passes = PostPassList());
}
