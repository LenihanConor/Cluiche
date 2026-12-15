// A5 hydrology debug: inundation overlay plan (pure, no drawing). Fill on every cell with openWater > 0 plus an outline
// on the boundary cells (inundated cells with a non-inundated neighbour). Recomputed only on a version change; capped at
// maxPrimitives with a coarser mask over the cap. Spec: hydrology-debug.md ("Inundation overlay", AC 5, AC 6).
// Grid is flat-top odd-q (cell = row * width + col), matching WorldHexGrid.
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>

#include <cstdint>

namespace CoW::Hydrology {

struct InundationPrimitive
{
    enum class Kind : uint8_t { Fill, Outline };
    uint32_t cell = 0;
    Kind     kind = Kind::Fill;
};

class InundationOverlayPlan
{
public:
    // maxPrimitives is clamped to at least 1. Reserves the primitive array once (never grows past the cap).
    InundationOverlayPlan(uint32_t width, uint32_t height, uint32_t maxPrimitives);

    // Recomputes only when `version` differs from the last computed one (or nothing was computed yet or ResetWorld was
    // called). `openWater` has width * height entries (may be null only for an empty grid). Returns true when it recomputed.
    bool Update(uint64_t version, const float* openWater);

    const Dia::Core::Containers::DynamicArray<InundationPrimitive>& Plan() const { return mPrims; }
    uint32_t PrimitiveCount() const { return static_cast<uint32_t>(mPrims.Size()); }
    uint32_t FillCount() const { return mFills; }
    uint32_t OutlineCount() const { return mOutlines; }

    // 1 = every inundated cell; k > 1 = only cells with col % k == 0 and row % k == 0 (coarser mask over the cap).
    uint32_t CoarseStride() const { return mStride; }
    // True when the current plan is a coarser or cut-down mask.
    bool     Truncated() const { return mTruncated; }
    // Latched true once any recompute truncated, until ResetWorld().
    bool     TruncatedThisWorld() const { return mTruncatedThisWorld; }
    // True exactly once per world after truncation (the caller logs one Warning); false otherwise until ResetWorld().
    bool     TakeTruncationWarning();

    uint32_t RecomputeCount() const { return mRecomputes; }
    uint32_t MaxPrimitives() const { return mMax; }

    // New world: clears the once-per-world flags, the plan, and forces the next Update to recompute.
    void ResetWorld();

private:
    uint32_t mWidth;
    uint32_t mHeight;
    uint32_t mMax;
    uint64_t mVersion = 0;
    bool     mComputed = false;
    bool     mTruncated = false;
    bool     mTruncatedThisWorld = false;
    bool     mWarned = false;
    uint32_t mStride = 1;
    uint32_t mFills = 0;
    uint32_t mOutlines = 0;
    uint32_t mRecomputes = 0;

    Dia::Core::Containers::DynamicArray<InundationPrimitive> mPrims;
};

}  // namespace CoW::Hydrology
