#pragma once

// Test helper: an ITilePostPass with a world-sized live uint32 array and a pending copy. Run() writes a hash of
// each texel's WARPED point into the array (pending while a rebake is in progress, live otherwise) and adds
// `constant` to scalar 0 of the tile (tile independent, deterministic). Header-only.

#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TilePostPass.h>

#include <atomic>
#include <cstring>
#include <vector>

namespace Dia::CellFieldBake::Testing
{
    class TestTilePostPass final : public ITilePostPass
    {
    public:
        float    radius = 3.0f;
        uint32_t extraBytes = 4;
        float    constant = 1.0f;
        std::atomic<uint32_t> runCount{ 0 };
        uint32_t commitCount = 0, discardCount = 0, discardAllocateCount = 0, rebakeBeginCount = 0;
        TexelRect lastCommit;

        float    InfluenceRadius() const override { return radius; }
        uint32_t ExtraBytesPerTexel() const override { return extraBytes; }

        void Allocate(uint32_t texW, uint32_t texH) override
        {
            mStageW = texW; mStageH = texH;
            mStaged.assign(static_cast<size_t>(texW) * texH, 0u);
            mStaging = true;
        }

        void CommitAllocate() override
        {
            mW = mStageW; mH = mStageH;
            mLive = static_cast<std::vector<uint32_t>&&>(mStaged);
            mStaged.clear();
            mStaging = false;
        }

        void Run(const TexelRect& region, const BakeParams& params, BakedFields& tile) override
        {
            runCount.fetch_add(1);
            std::vector<uint32_t>& dst = mStaging ? mStaged : (mPendingMode ? mPending : mLive);
            const uint32_t w = mStaging ? mStageW : mW;
            const float invT = 1.0f / params.texelsPerUnit;
            for (uint32_t j = 0; j < region.h; ++j)
            {
                for (uint32_t i = 0; i < region.w; ++i)
                {
                    const float px = (static_cast<float>(region.x + i) + 0.5f) * invT;
                    const float py = (static_cast<float>(region.y + j) + 0.5f) * invT;
                    float wx = 0.0f, wy = 0.0f;
                    WarpedPoint(params, px, py, wx, wy);
                    uint32_t bx, by;
                    std::memcpy(&bx, &wx, 4);
                    std::memcpy(&by, &wy, 4);
                    uint32_t h = bx * 0x9E3779B1u ^ (by + 0x7F4A7C15u) * 0x85EBCA6Bu;
                    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12;
                    dst[static_cast<size_t>(region.y + j) * w + region.x + i] = h;
                    if (tile.scalarCount > 0)
                    {
                        uint16_t& s = tile.scalars[(static_cast<size_t>(j) * region.w + i) * tile.scalarCount];
                        s = FloatToHalf(HalfToFloat(s) + constant);
                    }
                }
            }
        }

        void RebakeBegin() override
        {
            ++rebakeBeginCount;
            mPending = mLive;   // untouched texels commit as no-ops
            mPendingMode = true;
        }

        void Commit(const TexelRect& changed) override
        {
            ++commitCount;
            lastCommit = changed;
            if (mPendingMode)
            {
                for (uint32_t y = changed.y; y < changed.y + changed.h; ++y)
                    std::memcpy(&mLive[static_cast<size_t>(y) * mW + changed.x], &mPending[static_cast<size_t>(y) * mW + changed.x],
                                static_cast<size_t>(changed.w) * sizeof(uint32_t));
            }
            mPendingMode = false;
            mPending.clear();
        }

        void Discard() override
        {
            ++discardCount;
            mPendingMode = false;
            mPending.clear();
        }

        void DiscardAllocate() override
        {
            ++discardAllocateCount;
            mStaged.clear();
            mStaging = false;
        }

        uint64_t Hash() const override
        {
            uint64_t h = 1469598103934665603ull;
            for (uint32_t v : mLive) { h ^= v; h *= 1099511628211ull; }
            return h;
        }

        bool PendingMode() const { return mPendingMode; }

    private:
        uint32_t mW = 0, mH = 0;
        uint32_t mStageW = 0, mStageH = 0;
        bool mPendingMode = false, mStaging = false;
        std::vector<uint32_t> mLive, mPending, mStaged;
    };
}
