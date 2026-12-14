#pragma once

#include "BakeWorld.h"
#include "CellFieldBake.h"
#include "CellFieldTiles.h"
#include "TilePostPass.h"

#include <chrono>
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
        // for later rebakes: the owner must outlive the BakedWorld. Discards any pending tiles (and Discard()s the
        // previous passes if their rebake was begun). False, with the previous world and pending set untouched, for an
        // invalid pass list (see PostPassList::IsValid) or any BakeWorld failure.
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
        // live world's, count > 0 with null cells. count 0 is a no-op returning true.
        // A tile bake FAILING mid-bake: without post-passes the existing pending set is left untouched; WITH
        // post-passes (begun by an earlier pending rebake or by this one) the passes' pending arrays are dirty, so the
        // WHOLE pending set is dropped (as DiscardPending: tiles, pending params, every pass Discard()ed), DIA_LOG_ERROR
        // is logged, and false is returned. The consumer must resubmit every cell changed since the last Commit.
        // Failures of the early guards above never touch anything.
        bool RebakeBegin(const BakeInputs& newInputs, const uint16_t* cells, uint32_t count,
                         Dia::ParallelExecutor::IParallelExecutor& executor);

        // Every tile, into the pending set, for a changed BakeParams or post-pass parameter (no cell changed).
        // Same threading, merge and Commit rules as RebakeBegin; runs the progress callback given to Bake. BLOCKS
        // (worker job only). `newParams` must give the SAME texel grid as the live world: a changed texelsPerUnit
        // is rejected (DIA_LOG_ERROR, false) and needs a fresh Bake; every other field (warpAmplitude, sigma2, seed,
        // class ids) may change. Also false (state untouched) if never baked, scalarCount differs, null inputs, or
        // any tile bake fails. Commit() adopts newParams as the live params (later RebakeBegin / AffectedRect use
        // them); DiscardPending() drops them. A RebakeBegin issued while this is pending bakes with the pending
        // params and merges into the same set. A RebakeAll issued while a RebakeBegin is pending replaces it
        // (every tile is rebaked from `inputs`). Resident bytes double until Commit: expected. Commit() returns the
        // whole texel grid as the changed rect; LastRebakeTileCount is the total tile count.
        bool RebakeAll(const BakeInputs& inputs, const BakeParams& newParams,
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
        // Bakes `total` tiles (nx per row, from tile (tx0,ty0)) with `params` into `scratch`, running post passes and
        // the progress callback. False (logged with `what`) on any tile failure.
        bool BakeTilesToScratch(const char* what, const BakeInputs& inputs, const BakeParams& params, uint32_t tx0, uint32_t ty0,
                                uint32_t nx, uint32_t total, BakedFields* scratch,
                                Dia::ParallelExecutor::IParallelExecutor& executor);
        // Moves scratch tiles into the pending set (replacing tiles already pending).
        void MergeScratch(uint32_t tx0, uint32_t ty0, uint32_t nx, uint32_t total, BakedFields* scratch);
        // Mid-bake failure with post-passes begun: drops the whole pending set (tiles, params, pass Discard) and logs.
        // No-op without passes (the scratch table left the existing pending set untouched).
        void DropPendingAfterFailure(const char* what);
        // rebake_ms / pending_tiles / resident_bytes gauges after a rebake; returns elapsed ms.
        long long RecordRebakeMetrics(std::chrono::high_resolution_clock::time_point startTime, uint32_t tilesBaked);

        BakedFields    mLive;
        bool           mBaked = false;
        const ITexelOwner* mOwner = nullptr;
        BakeParams     mParams;
        BakeParams     mPendingParams;         // valid while mHasPendingParams (a RebakeAll is pending)
        bool           mHasPendingParams = false;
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
