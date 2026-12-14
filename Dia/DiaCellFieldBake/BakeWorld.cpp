#include "BakeWorld.h"

#include <DiaObservation/Log/DiaLog.h>
#include <DiaParallelExecutor/IParallelExecutor.h>

#include <atomic>
#include <mutex>

namespace Dia::CellFieldBake
{
    bool BakeWorld(const BakeInputs& inputs, const ITexelOwner& owner, const BakeParams& params, uint32_t tileSize,
                   Dia::ParallelExecutor::IParallelExecutor& executor, const ProgressFn& progress, BakedFields& out)
    {
        if (tileSize == 0)
        {
            DIA_LOG_ERROR("CFB", "BakeWorld: tileSize 0");
            return false;
        }
        TexelGrid grid;
        if (!ComputeTexelGrid(owner, params, grid))
        {
            DIA_LOG_ERROR("CFB", "BakeWorld: invalid texel grid (extent, texelsPerUnit or overflow)");
            return false;
        }
        TileGridInfo info;
        if (!ComputeTileGrid(grid, tileSize, info))
        {
            DIA_LOG_ERROR("CFB", "BakeWorld: invalid tile grid for tile size %u", tileSize);
            return false;
        }
        StitchSink sink;
        if (!sink.Init(grid, info, inputs.scalarCount))
            return false;

        const uint32_t total = info.Count();
        std::atomic<bool> failed{ false };
        std::mutex progressMutex;
        uint32_t done = 0;

        executor.ParallelFor(total, 1, [&](uint32_t begin, uint32_t end)
        {
            for (uint32_t i = begin; i < end; ++i)
            {
                if (failed.load())
                    return;
                const TileKey key = TileKeyFromIndex(info, i);
                BakedFields tile;
                if (!BakeRegion(inputs, owner, params, TileRect(info, grid, key), tile))
                {
                    DIA_LOG_ERROR("CFB", "BakeWorld: tile (%u,%u) failed", key.tx, key.ty);
                    failed.store(true);
                    return;
                }
                sink.Deliver(key, static_cast<BakedFields&&>(tile));

                std::lock_guard<std::mutex> lock(progressMutex);
                ++done;
                if (progress)
                    progress(done, total);
            }
        });

        if (failed.load() || !sink.Complete())
        {
            if (!failed.load())
                DIA_LOG_ERROR("CFB", "BakeWorld: only %u of %u tiles delivered", sink.DeliveredCount(), total);
            return false;
        }
        out = sink.Release();
        return true;
    }
}
