#pragma once

#include "CellFieldBake.h"

#include <atomic>
#include <cstdint>

// Tile geometry and tile sinks for the parallel / incremental bake.
namespace Dia::CellFieldBake
{
    static constexpr uint32_t kDefaultTileSize = 256;

    struct TileKey
    {
        uint32_t tx = 0, ty = 0;
        bool operator==(const TileKey& o) const { return tx == o.tx && ty == o.ty; }
    };

    struct TileGridInfo
    {
        uint32_t tileSize = 0, tilesX = 0, tilesY = 0;
        uint32_t Count() const { return tilesX * tilesY; }
    };

    // tilesX = ceil(W / S), tilesY = ceil(H / S). False for tileSize 0 or an empty grid.
    bool ComputeTileGrid(const TexelGrid& grid, uint32_t tileSize, TileGridInfo& out);

    // Texels covered by tile `key`, clipped to the grid (ragged edge tiles get the clipped size).
    TexelRect TileRect(const TileGridInfo& info, const TexelGrid& grid, TileKey key);

    // Row-major: index = ty * tilesX + tx.
    uint32_t TileIndex(const TileGridInfo& info, TileKey key);
    TileKey  TileKeyFromIndex(const TileGridInfo& info, uint32_t index);

    class ITileSink
    {
    public:
        virtual ~ITileSink();
        virtual void Deliver(TileKey key, BakedFields&& tile) = 0;
    };

    // Copies delivered tiles into one world-sized BakedFields (same packed layout as a single Bake).
    // Deliver may be called concurrently for different tiles.
    class StitchSink : public ITileSink
    {
    public:
        bool Init(const TexelGrid& grid, const TileGridInfo& info, uint32_t scalarCount);
        void Deliver(TileKey key, BakedFields&& tile) override;

        uint32_t DeliveredCount() const { return mDelivered.load(); }
        bool     Complete() const { return mTotal != 0 && mDelivered.load() == mTotal; }
        BakedFields& Result() { return mOut; }
        BakedFields  Release() { return static_cast<BakedFields&&>(mOut); }

    private:
        TexelGrid    mGrid;
        TileGridInfo mInfo;
        BakedFields  mOut;
        uint32_t     mTotal = 0;
        std::atomic<uint32_t> mDelivered{ 0 };
    };

    // Minimal collector: keeps every delivered tile, in delivery order. Not thread-safe.
    class TileSink : public ITileSink
    {
    public:
        struct Entry { TileKey key; BakedFields fields; };
        void Deliver(TileKey key, BakedFields&& tile) override;
        uint32_t Count() const { return mCount; }
        const Entry& At(uint32_t i) const { return mEntries[i]; }
        ~TileSink() override;
    private:
        Entry*   mEntries = nullptr;
        uint32_t mCount = 0, mCap = 0;
    };
}
