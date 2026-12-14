// DiaCellFieldBake tile geometry and sinks
#include "CellFieldTiles.h"

#include <DiaObservation/Log/DiaLog.h>

#include <cstring>

namespace Dia::CellFieldBake
{
    bool ComputeTileGrid(const TexelGrid& grid, uint32_t tileSize, TileGridInfo& out)
    {
        out = TileGridInfo();
        if (tileSize == 0 || grid.width == 0 || grid.height == 0)
        {
            return false;
        }
        out.tileSize = tileSize;
        out.tilesX = static_cast<uint32_t>((static_cast<uint64_t>(grid.width) + tileSize - 1) / tileSize);
        out.tilesY = static_cast<uint32_t>((static_cast<uint64_t>(grid.height) + tileSize - 1) / tileSize);
        return true;
    }

    TexelRect TileRect(const TileGridInfo& info, const TexelGrid& grid, TileKey key)
    {
        TexelRect r;
        if (key.tx >= info.tilesX || key.ty >= info.tilesY)
        {
            return r;
        }
        r.x = key.tx * info.tileSize;
        r.y = key.ty * info.tileSize;
        r.w = (grid.width - r.x < info.tileSize) ? grid.width - r.x : info.tileSize;
        r.h = (grid.height - r.y < info.tileSize) ? grid.height - r.y : info.tileSize;
        return r;
    }

    uint32_t TileIndex(const TileGridInfo& info, TileKey key) { return key.ty * info.tilesX + key.tx; }

    TileKey TileKeyFromIndex(const TileGridInfo& info, uint32_t index)
    {
        TileKey k;
        if (info.tilesX == 0) return k;
        k.tx = index % info.tilesX;
        k.ty = index / info.tilesX;
        return k;
    }

    ITileSink::~ITileSink() = default;

    bool StitchSink::Init(const TexelGrid& grid, const TileGridInfo& info, uint32_t scalarCount)
    {
        mGrid = grid;
        mInfo = info;
        mTotal = info.Count();
        mDelivered.store(0);
        TexelRect full;
        full.w = grid.width;
        full.h = grid.height;
        if (!AllocateFields(full, scalarCount, mOut))
        {
            DIA_LOG_ERROR("CFB", "StitchSink: allocation of %u x %u texels failed", grid.width, grid.height);
            mTotal = 0;
            return false;
        }
        return true;
    }

    void StitchSink::Deliver(TileKey key, BakedFields&& tile)
    {
        const TexelRect expect = TileRect(mInfo, mGrid, key);
        if (!mOut.primary || expect.w == 0 || tile.rect.x != expect.x || tile.rect.y != expect.y ||
            tile.rect.w != expect.w || tile.rect.h != expect.h || tile.scalarCount != mOut.scalarCount || !tile.primary)
        {
            DIA_LOG_ERROR("CFB", "StitchSink: rejected tile (%u,%u): rect or layout mismatch", key.tx, key.ty);
            return;
        }
        const size_t sc = mOut.scalarCount;
        for (uint32_t j = 0; j < tile.rect.h; ++j)
        {
            const size_t src = static_cast<size_t>(j) * tile.rect.w;
            const size_t dst = static_cast<size_t>(tile.rect.y + j) * mGrid.width + tile.rect.x;
            const size_t n = tile.rect.w;
            if (sc) std::memcpy(mOut.scalars + dst * sc, tile.scalars + src * sc, n * sc * sizeof(uint16_t));
            std::memcpy(mOut.primaryFraction + dst * kMaxPrimary, tile.primaryFraction + src * kMaxPrimary, n * kMaxPrimary);
            std::memcpy(mOut.primary + dst, tile.primary + src, n);
            std::memcpy(mOut.secondary + dst, tile.secondary + src, n);
            std::memcpy(mOut.margin + dst, tile.margin + src, n);
            std::memcpy(mOut.owner + dst, tile.owner + src, n * sizeof(uint16_t));
        }
        tile.Free();
        mDelivered.fetch_add(1);
    }

    TileSink::~TileSink()
    {
        delete[] mEntries;
    }

    void TileSink::Deliver(TileKey key, BakedFields&& tile)
    {
        if (mCount == mCap)
        {
            const uint32_t cap = mCap ? mCap * 2 : 8;
            Entry* grown = new Entry[cap];
            for (uint32_t i = 0; i < mCount; ++i)
            {
                grown[i].key = mEntries[i].key;
                grown[i].fields = static_cast<BakedFields&&>(mEntries[i].fields);
            }
            delete[] mEntries;
            mEntries = grown;
            mCap = cap;
        }
        mEntries[mCount].key = key;
        mEntries[mCount].fields = static_cast<BakedFields&&>(tile);
        ++mCount;
    }
}
