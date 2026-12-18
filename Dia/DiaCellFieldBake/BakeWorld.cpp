#include "BakeWorld.h"

#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaParallelExecutor/IParallelExecutor.h>

#include <atomic>
#include <chrono>
#include <mutex>

namespace Dia::CellFieldBake
{
    bool BakeWorld(const BakeInputs& inputs, const ITexelOwner& owner, const BakeParams& params, uint32_t tileSize,
                   Dia::ParallelExecutor::IParallelExecutor& executor, const ProgressFn& progress, BakedFields& out,
                   const PostPassList& passes)
    {
        DIA_PROFILE_SCOPE("cellfieldbake.bake_world", ::Dia::Observation::Profile::Category::kDiaGraphics);
        if (tileSize == 0)
        {
            DIA_LOG_ERROR("CFB", "BakeWorld: tileSize 0");
            return false;
        }
        if (!passes.IsValid())
        {
            DIA_LOG_ERROR("CFB", "BakeWorld: invalid post-pass list (%u passes, null array or null element)", passes.count);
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

        for (uint32_t p = 0; p < passes.count; ++p)
            passes.passes[p]->Allocate(grid.width, grid.height);

        const uint32_t total = info.Count();
        std::atomic<bool> failed{ false };
        std::mutex progressMutex;
        std::atomic<uint64_t> lastTileBakeNs{ 0 };  // nanoseconds, for thread safety
        uint32_t done = 0;
        const auto startTime = std::chrono::high_resolution_clock::now();

        executor.ParallelFor(total, 1, [&](uint32_t begin, uint32_t end)
        {
            for (uint32_t i = begin; i < end; ++i)
            {
                if (failed.load())
                    return;
                const TileKey key = TileKeyFromIndex(info, i);
                const auto tileStart = std::chrono::high_resolution_clock::now();
                BakedFields tile;
                const TexelRect region = TileRect(info, grid, key);
                if (!BakeRegion(inputs, owner, params, region, tile))
                {
                    DIA_LOG_ERROR("CFB", "BakeWorld: tile (%u,%u) failed", key.tx, key.ty);
                    failed.store(true);
                    return;
                }
                for (uint32_t p = 0; p < passes.count; ++p)
                    passes.passes[p]->Run(region, params, tile);
                const auto tileEnd = std::chrono::high_resolution_clock::now();
                const uint64_t tileNs = std::chrono::duration_cast<std::chrono::nanoseconds>(tileEnd - tileStart).count();
                lastTileBakeNs.store(tileNs, std::memory_order_relaxed);  // last-writer-wins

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
            // Drop the staged arrays (a rebake still pending on the passes is untouched) so passes reused from an earlier bake keep their live data.
            for (uint32_t p = 0; p < passes.count; ++p)
                passes.passes[p]->DiscardAllocate();
            return false;
        }
        out = sink.Release();
        for (uint32_t p = 0; p < passes.count; ++p)
            passes.passes[p]->CommitAllocate();

        // Record metrics
        const auto endTime = std::chrono::high_resolution_clock::now();
        const auto totalMs = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime).count();
        const double lastTileMs = static_cast<double>(lastTileBakeNs.load(std::memory_order_relaxed)) / 1e6;

        Observation::Metric::MetricRegistry::Instance().RegisterGauge(
            Dia::Core::StringCRC(kMetricTilesBaked))->Set(static_cast<double>(total));
        Observation::Metric::MetricRegistry::Instance().RegisterGauge(
            Dia::Core::StringCRC(kMetricTileBakeMs))->Set(lastTileMs);

        DIA_LOG_INFO("CFB", "BakeWorld: %u x %u tiles, %lld ms, %zu bytes",
                     total, 1u, totalMs, out.ByteSize());
        return true;
    }
}
