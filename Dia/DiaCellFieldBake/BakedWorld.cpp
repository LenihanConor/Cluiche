#include "BakedWorld.h"

#include "AffectedRect.h"

#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaParallelExecutor/IParallelExecutor.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>

namespace Dia::CellFieldBake
{
    bool BakedWorld::Bake(const BakeInputs& inputs, const ITexelOwner& owner, const BakeParams& params, uint32_t tileSize,
                          Dia::ParallelExecutor::IParallelExecutor& executor, const ProgressFn& progress, const PostPassList& passes)
    {
        BakedFields fresh;
        if (!BakeWorld(inputs, owner, params, tileSize, executor, progress, fresh, passes))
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
        mPasses = passes;
        mPassesBegun = false;
        mGrid = grid;
        mInfo = info;
        mPending.reset(new BakedFields[info.Count()]);
        mPendingFlag.reset(new uint8_t[info.Count()]());
        mPendingCount = 0;
        mLastRebakeTiles = 0;
        mBaked = true;

        // Record resident_bytes and pending_tiles gauges
        Observation::Metric::MetricRegistry::Instance().RegisterGauge(
            Dia::Core::StringCRC(kMetricResidentBytes))->Set(static_cast<double>(mLive.ByteSize()));
        Observation::Metric::MetricRegistry::Instance().RegisterGauge(
            Dia::Core::StringCRC(kMetricPendingTiles))->Set(0.0);

        return true;
    }

    const BakedFields* BakedWorld::PendingTile(uint32_t tileIndex) const
    {
        if (!mBaked || tileIndex >= mInfo.Count() || !mPendingFlag[tileIndex])
            return nullptr;
        return &mPending[tileIndex];
    }

    uint64_t BakedWorld::WorldHash() const
    {
        uint64_t h = mLive.Hash();
        for (uint32_t i = 0; i < mPasses.count; ++i)
        {
            h ^= mPasses.passes[i]->Hash();
            h *= 1099511628211ull;
        }
        return h;
    }

    TexelRect BakedWorld::Commit()
    {
        if (!mBaked || mPendingCount == 0)
            return TexelRect();

        uint32_t x0 = mGrid.width, y0 = mGrid.height, x1 = 0, y1 = 0;
        const uint32_t liveW = mLive.rect.w;
        const uint32_t sc = mLive.scalarCount;
        for (uint32_t i = 0; i < mInfo.Count(); ++i)
        {
            if (!mPendingFlag[i])
                continue;
            BakedFields& t = mPending[i];
            const TexelRect& r = t.rect;
            for (uint32_t row = 0; row < r.h; ++row)
            {
                const size_t src = static_cast<size_t>(row) * r.w;
                const size_t dst = static_cast<size_t>(r.y + row - mLive.rect.y) * liveW + (r.x - mLive.rect.x);
                std::memcpy(mLive.scalars + dst * sc, t.scalars + src * sc, static_cast<size_t>(r.w) * sc * sizeof(uint16_t));
                std::memcpy(mLive.primaryFraction + dst * kMaxPrimary, t.primaryFraction + src * kMaxPrimary, static_cast<size_t>(r.w) * kMaxPrimary);
                std::memcpy(mLive.primary + dst, t.primary + src, r.w);
                std::memcpy(mLive.secondary + dst, t.secondary + src, r.w);
                std::memcpy(mLive.margin + dst, t.margin + src, r.w);
                std::memcpy(mLive.owner + dst, t.owner + src, static_cast<size_t>(r.w) * sizeof(uint16_t));
            }
            if (r.x < x0) x0 = r.x;
            if (r.y < y0) y0 = r.y;
            if (r.x + r.w > x1) x1 = r.x + r.w;
            if (r.y + r.h > y1) y1 = r.y + r.h;
            t.Free();
            mPendingFlag[i] = 0;
        }
        mPendingCount = 0;
        TexelRect out;
        out.x = x0; out.y = y0; out.w = x1 - x0; out.h = y1 - y0;
        for (uint32_t p = 0; p < mPasses.count; ++p)
            mPasses.passes[p]->Commit(out);
        mPassesBegun = false;

        // Update pending_tiles and resident_bytes gauges
        Observation::Metric::MetricRegistry::Instance().RegisterGauge(
            Dia::Core::StringCRC(kMetricPendingTiles))->Set(0.0);
        Observation::Metric::MetricRegistry::Instance().RegisterGauge(
            Dia::Core::StringCRC(kMetricResidentBytes))->Set(static_cast<double>(mLive.ByteSize()));

        return out;
    }

    void BakedWorld::DiscardPending()
    {
        if (!mBaked)
            return;
        for (uint32_t i = 0; i < mInfo.Count(); ++i)
        {
            if (mPendingFlag[i])
            {
                mPending[i].Free();
                mPendingFlag[i] = 0;
            }
        }
        mPendingCount = 0;
        if (mPassesBegun)
        {
            for (uint32_t p = 0; p < mPasses.count; ++p)
                mPasses.passes[p]->Discard();
            mPassesBegun = false;
        }

        // Update pending_tiles and resident_bytes gauges
        Observation::Metric::MetricRegistry::Instance().RegisterGauge(
            Dia::Core::StringCRC(kMetricPendingTiles))->Set(0.0);
        Observation::Metric::MetricRegistry::Instance().RegisterGauge(
            Dia::Core::StringCRC(kMetricResidentBytes))->Set(static_cast<double>(mLive.ByteSize()));
    }

    bool BakedWorld::RebakeBegin(const BakeInputs& newInputs, const uint16_t* cells, uint32_t count,
                                 Dia::ParallelExecutor::IParallelExecutor& executor)
    {
        DIA_PROFILE_SCOPE("cellfieldbake.rebake_begin", ::Dia::Observation::Profile::Category::kDiaGraphics);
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

        // Passes see a rebake start only when nothing is pending (merged rebakes share one pending set).
        const bool beginPasses = mPendingCount == 0 && !mPassesBegun;
        if (beginPasses)
        {
            for (uint32_t p = 0; p < mPasses.count; ++p)
                mPasses.passes[p]->RebakeBegin();
            mPassesBegun = mPasses.count != 0;
        }
        auto failRebake = [&]()
        {
            if (beginPasses && mPassesBegun)
            {
                for (uint32_t p = 0; p < mPasses.count; ++p)
                    mPasses.passes[p]->Discard();
                mPassesBegun = false;
            }
            return false;
        };

        const float radius = mExtraRadius > mPasses.MaxInfluenceRadius() ? mExtraRadius : mPasses.MaxInfluenceRadius();
        const TexelRect r = AffectedRect(*mOwner, mParams, cells, count, radius);
        if (r.w == 0 || r.h == 0)
        {
            mLastRebakeTiles = 0;
            failRebake();   // nothing will become pending: keep the passes consistent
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
        const auto startTime = std::chrono::high_resolution_clock::now();

        executor.ParallelFor(total, 1, [&](uint32_t begin, uint32_t end)
        {
            for (uint32_t i = begin; i < end; ++i)
            {
                if (failed.load())
                    return;
                const TileKey key{ tx0 + i % nx, ty0 + i / nx };
                const TexelRect region = TileRect(mInfo, mGrid, key);
                if (!BakeRegion(newInputs, *mOwner, mParams, region, scratch[i]))
                {
                    DIA_LOG_ERROR("CFB", "RebakeBegin: tile (%u,%u) failed", key.tx, key.ty);
                    failed.store(true);
                    return;
                }
                for (uint32_t p = 0; p < mPasses.count; ++p)
                    mPasses.passes[p]->Run(region, mParams, scratch[i]);
                std::lock_guard<std::mutex> lock(progressMutex);
                ++done;
                if (mProgress)
                    mProgress(done, total);
            }
        });
        if (failed.load())
            return failRebake();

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

        // Record metrics
        const auto endTime = std::chrono::high_resolution_clock::now();
        const auto rebakeMs = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime).count();

        // Calculate resident bytes = live + pending
        size_t pendingBytes = 0;
        for (uint32_t i = 0; i < mInfo.Count(); ++i)
        {
            if (mPendingFlag[i])
                pendingBytes += mPending[i].ByteSize();
        }
        const size_t totalResident = mLive.ByteSize() + pendingBytes;

        Observation::Metric::MetricRegistry::Instance().RegisterGauge(
            Dia::Core::StringCRC(kMetricRebakeMs))->Set(static_cast<double>(rebakeMs));
        Observation::Metric::MetricRegistry::Instance().RegisterGauge(
            Dia::Core::StringCRC(kMetricPendingTiles))->Set(static_cast<double>(mPendingCount));
        Observation::Metric::MetricRegistry::Instance().RegisterGauge(
            Dia::Core::StringCRC(kMetricResidentBytes))->Set(static_cast<double>(totalResident));

        DIA_LOG_INFO("CFB", "RebakeBegin: %u cells, %u tiles rebaked, %lld ms, %u pending",
                     count, total, rebakeMs, mPendingCount);
        return true;
    }
}
