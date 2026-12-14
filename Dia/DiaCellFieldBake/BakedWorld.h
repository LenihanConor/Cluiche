#pragma once

#include "BakeWorld.h"
#include "CellFieldBake.h"
#include "CellFieldTiles.h"
#include "TilePostPass.h"

#include <cstdint>
#include <memory>

namespace Dia::ParallelExecutor { class IParallelExecutor; }

// A baked world that can be rebaked incrementally: changed cells rebake only the tiles they can touch, into a
// pending set; the live world is never modified by RebakeBegin.
namespace Dia::CellFieldBake
{
    class BakedWorld
    {
    public:
        // = BakeWorld, owns the result. Remembers (non-owning) the owner pointer, params, tileSize and progress fn
        // for later rebakes: the owner must outlive the BakedWorld. Discards any pending tiles.
        bool Bake(const BakeInputs& inputs, const ITexelOwner& owner, const BakeParams& params, uint32_t tileSize,
                  Dia::ParallelExecutor::IParallelExecutor& executor, const ProgressFn& progress,
                  const PostPassList& passes = PostPassList());

        // Fields().Hash() folded with each post pass Hash() in order; equals Fields().Hash() with no passes.
        uint64_t WorldHash() const;

        // The live, drawable world.
        const BakedFields& Fields() const { return mLive; }

        // Cells whose class or scalar inputs changed. `newInputs` is the full NEW inputs (cumulative if a rebake is
        // already pending). Rebakes only tiles overlapping AffectedRect(owner, params, cells, count) into the PENDING
        // set; the live world is untouched. BLOCKS (worker job only). A second RebakeBegin before Commit merges into
        // the same pending set: tiles already pending that overlap the new rect are rebaked from newInputs and
        // replaced; other pending tiles stay. False (state untouched) if never baked, scalarCount differs from the
        // live world's, count > 0 with null cells, or any tile bake fails. count 0 is a no-op returning true.
        bool RebakeBegin(const BakeInputs& newInputs, const uint16_t* cells, uint32_t count,
                         Dia::ParallelExecutor::IParallelExecutor& executor);

        bool     HasPending() const { return mPendingCount != 0; }
        uint32_t PendingTileCount() const { return mPendingCount; }
        uint32_t LastRebakeTileCount() const { return mLastRebakeTiles; }   // tiles baked by the latest RebakeBegin

        // Inspection / tests: pending tile at row-major tile index, or null when that tile is not pending.
        const BakedFields* PendingTile(uint32_t tileIndex) const;
        const TileGridInfo& TileGrid() const { return mInfo; }
        const TexelGrid& TexelGridSize() const { return mGrid; }

        // Extra dilation (cell units) added to AffectedRect; the effective radius is max(this, passes.MaxInfluenceRadius()).
        void  SetExtraRadius(float r) { mExtraRadius = r; }
        float ExtraRadius() const { return mExtraRadius; }

        // Copies the pending tiles into the live world (memcpy per tile row), frees them, clears the pending set.
        // Returns the texel rectangle that changed (bounding rect of the committed tiles' rects, for the consumer's
        // upload); empty rect {0,0,0,0} when nothing was pending. Render thread, frame boundary, when no
        // RebakeBegin is in flight (the owner tracks that).
        TexelRect Commit();

        // Drops pending tiles; the live world is untouched.
        void DiscardPending();

    private:
        BakedFields    mLive;
        bool           mBaked = false;
        const ITexelOwner* mOwner = nullptr;
        BakeParams     mParams;
        uint32_t       mTileSize = 0;
        ProgressFn     mProgress;
        TexelGrid      mGrid;
        TileGridInfo   mInfo;
        float          mExtraRadius = 0.0f;
        PostPassList   mPasses;          // non-owning
        bool           mPassesBegun = false;   // RebakeBegin was forwarded to the passes, Commit/Discard not yet

        // Slot table, size = mInfo.Count(); mPendingFlag[i] != 0 means mPending[i] holds a rebaked tile.
        std::unique_ptr<BakedFields[]> mPending;
        std::unique_ptr<uint8_t[]>     mPendingFlag;
        uint32_t mPendingCount = 0;
        uint32_t mLastRebakeTiles = 0;
    };
}
