#include "BakedWorld.h"

#include "AffectedRect.h"

#include <DiaObservation/Log/DiaLog.h>
#include <DiaParallelExecutor/IParallelExecutor.h>

#include <atomic>
#include <mutex>

namespace Dia::CellFieldBake
{
    bool BakedWorld::Bake(const BakeInputs& inputs, const ITexelOwner& owner, const BakeParams& params, uint32_t tileSize,
                          Dia::ParallelExecutor::IParallelExecutor& executor, const ProgressFn& progress)
    {
        BakedFields fresh;
        if (!BakeWorld(inputs, owner, params, tileSize, executor, progress, fresh))
            return false;
        TexelGrid grid;
        TileGridInfo info;
        if (!ComputeTexelGrid(owner, params, grid) || !ComputeTileGrid(grid, tileSize, info))
            return false;

        mLive = static_cast<BakedFields&&>(fresh);
        mOwner = &owner;
        mParams = params;
        mTileSize = tileSize;
        mProgress = progress;
        mGrid = grid;
        mInfo = info;
        mPending.reset(new BakedFields[info.Count()]);
        mPendingFlag.reset(new uint8_t[info.Count()]());
        mPendingCount = 0;
        mLastRebakeTiles = 0;
        mBaked = true;
        return true;
    }

    const BakedFields* BakedWorld::PendingTile(uint32_t tileIndex) const
    {
        if (!mBaked || tileIndex >= mInfo.Count() || !mPendingFlag[tileIndex])
            return nullptr;
        return &mPending[tileIndex];
    }

    bool BakedWorld::RebakeBegin(const BakeInputs& newInputs, const uint16_t* cells, uint32_t count,
                                 Dia::ParallelExecutor::IParallelExecutor& executor)
    {
        if (!mBaked)
        {
            DIA_LOG_ERROR("CFB", "RebakeBegin: no world baked yet");
            return false;
        }
        if (newInputs.scalarCount != mLive.scalarCount)
        {
            DIA_LOG_ERROR("CFB", "RebakeBegin: scalarCount %u differs from live world's %u", newInputs.scalarCount, mLive.scalarCount);
            return false;
        }
        if (count > 0 && cells == nullptr)
        {
            DIA_LOG_ERROR("CFB", "RebakeBegin: %u cells but null cell list", count);
            return false;
        }
        if (count == 0)
        {
            mLastRebakeTiles = 0;
            return true;
        }

        const TexelRect r = AffectedRect(*mOwner, mParams, cells, count, mExtraRadius);
        if (r.w == 0 || r.h == 0)
        {
            mLastRebakeTiles = 0;
            return true;
        }

        // Tile index range overlapping r (r is clipped to the texel grid).
        const uint32_t s = mInfo.tileSize;
        const uint32_t tx0 = r.x / s, tx1 = (r.x + r.w - 1) / s;
        const uint32_t ty0 = r.y / s, ty1 = (r.y + r.h - 1) / s;
        const uint32_t nx = tx1 - tx0 + 1;
        const uint32_t total = nx * (ty1 - ty0 + 1);

        // Bake into a scratch table first so a failure leaves the existing pending set untouched.
        std::unique_ptr<BakedFields[]> scratch(new BakedFields[total]);
        std::atomic<bool> failed{ false };
        std::mutex progressMutex;
        uint32_t done = 0;

        executor.ParallelFor(total, 1, [&](uint32_t begin, uint32_t end)
        {
            for (uint32_t i = begin; i < end; ++i)
            {
                if (failed.load())
                    return;
                const TileKey key{ tx0 + i % nx, ty0 + i / nx };
                if (!BakeRegion(newInputs, *mOwner, mParams, TileRect(mInfo, mGrid, key), scratch[i]))
                {
                    DIA_LOG_ERROR("CFB", "RebakeBegin: tile (%u,%u) failed", key.tx, key.ty);
                    failed.store(true);
                    return;
                }
                std::lock_guard<std::mutex> lock(progressMutex);
                ++done;
                if (mProgress)
                    mProgress(done, total);
            }
        });
        if (failed.load())
            return false;

        for (uint32_t i = 0; i < total; ++i)
        {
            const uint32_t idx = TileIndex(mInfo, TileKey{ tx0 + i % nx, ty0 + i / nx });
            if (!mPendingFlag[idx])
            {
                mPendingFlag[idx] = 1;
                ++mPendingCount;
            }
            mPending[idx] = static_cast<BakedFields&&>(scratch[i]);
        }
        mLastRebakeTiles = total;
        return true;
    }
}
