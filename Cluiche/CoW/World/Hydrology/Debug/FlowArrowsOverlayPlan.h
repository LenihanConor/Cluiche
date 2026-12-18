// A5 hydro debug: flow arrows overlay plan (pure, no drawing). One arrow per cell whose committed riverFlow is at or above
// the skip threshold. Direction is the cell's EFFECTIVE flow direction (0..5 hex direction; World Generation's, except
// inside real basins where the sim has already redirected it down the bed toward the pit, i.e. the in-basin override).
// Sink cells (direction >= 6) have no direction and get no arrow. magnitude = clamp(riverFlow / scale, 0, 1), the ramp
// input. Recomputed only on a version change or when SetConfig changed scale or threshold; capped at maxPrimitives with a
// coarser mask over the cap. Spec: hydrology-debug.md (overlay `hydro.flow_arrows`, AC 38, AC 40).
// Grid is flat-top odd-q (cell = row * width + col).
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>

#include <cstdint>

namespace Draoi::HexWorld::Hydrology { class HydrologySimulation; }

namespace CoW::Hydrology {

struct FlowArrowPrimitive
{
    uint32_t cell = 0;
    uint8_t  direction = 0;     // 0..5 hex direction (0=NE 1=N 2=NW 3=SW 4=S 5=SE)
    float    flow = 0.0f;       // committed riverFlow
    float    magnitude = 0.0f;  // 0..1, clamp(flow / scale)
};

// clamp(flow / scale, 0, 1); 0 when scale <= 0 or inputs are not finite.
float FlowArrowMagnitude(float flow, float scale);

class FlowArrowsOverlayPlan
{
public:
    // maxPrimitives is clamped to at least 1. Reserves the primitive array once (never grows past the cap).
    FlowArrowsOverlayPlan(uint32_t width, uint32_t height, uint32_t maxPrimitives);

    // Sidecar values. A change of either invalidates the plan so the next Update recomputes even at the same version.
    // scale must be finite and > 0 and threshold finite and >= 0 (as ValidateHydroOverlayConfig guarantees); others are ignored.
    void SetConfig(float scale, float threshold);
    float Scale() const { return mScale; }
    float Threshold() const { return mThreshold; }

    // Recomputes only when `version` differs from the last computed one, nothing was computed yet, ResetWorld was called,
    // or SetConfig changed a value. `riverFlow` and `flowDirection` (effective, 6 = sink) have width * height entries
    // (either may be null only for an empty grid). Returns true when it recomputed.
    bool Update(uint64_t version, const float* riverFlow, const uint8_t* flowDirection);

    // Adapter: reads sim.Fields().riverFlow and sim.FlowDirection() (effective, in-basin overrides applied). Same contract.
    bool Update(uint64_t version, const Draoi::HexWorld::Hydrology::HydrologySimulation& sim);

    const Dia::Core::Containers::DynamicArray<FlowArrowPrimitive>& Plan() const { return mPrims; }
    uint32_t PrimitiveCount() const { return static_cast<uint32_t>(mPrims.Size()); }

    // 1 = every qualifying cell; k > 1 = only cells with col % k == 0 and row % k == 0.
    uint32_t CoarseStride() const { return mStride; }
    bool     Truncated() const { return mTruncated; }
    bool     TruncatedThisWorld() const { return mTruncatedThisWorld; }
    // True exactly once per world after truncation (caller logs one Warning).
    bool     TakeTruncationWarning();

    uint32_t RecomputeCount() const { return mRecomputes; }
    uint32_t MaxPrimitives() const { return mMax; }

    void ResetWorld();

private:
    uint32_t mWidth;
    uint32_t mHeight;
    uint32_t mMax;
    float    mScale = 1.0f;
    float    mThreshold = 0.05f;
    uint64_t mVersion = 0;
    bool     mComputed = false;
    bool     mTruncated = false;
    bool     mTruncatedThisWorld = false;
    bool     mWarned = false;
    uint32_t mStride = 1;
    uint32_t mRecomputes = 0;

    Dia::Core::Containers::DynamicArray<FlowArrowPrimitive> mPrims;
};

}  // namespace CoW::Hydrology
