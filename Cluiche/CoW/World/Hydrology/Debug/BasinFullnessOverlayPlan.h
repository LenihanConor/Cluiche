// A5 hydro debug: basin fullness overlay plan (pure, no drawing). Every footprint cell of every working basin carries the
// basin's fullness = committed volume / capacity, clamped to [0,1] (capacity <= 0 gives 0). The overlay class maps the
// value through the sidecar ramp (HydroOverlayConfig::BasinFullness::ramp). Recomputed only on a version change; capped
// at maxPrimitives with a coarser mask over the cap. Spec: hydrology-debug.md (overlay `hydro.basin_fullness`, AC 37).
// Grid is flat-top odd-q (cell = row * width + col).
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>

#include <cstdint>

namespace Draoi::HexWorld::Hydrology { class HydrologySimulation; struct HydrologyParameters; }

namespace CoW::Hydrology {

struct BasinFullnessPrimitive
{
    uint32_t cell = 0;
    float    fullness = 0.0f;   // 0..1, ramp input
};

// Plain per-basin input: footprint cells (not owned) plus committed volume and capacity.
struct BasinFullnessInput
{
    const uint32_t* cells = nullptr;
    uint32_t        cellCount = 0;
    float           volume = 0.0f;
    float           capacity = 0.0f;
};

// volume / capacity clamped to [0,1]; 0 when capacity <= 0 or the inputs are not finite.
float BasinFullnessValue(float volume, float capacity);

class BasinFullnessOverlayPlan
{
public:
    // maxPrimitives is clamped to at least 1. Reserves the primitive array once (never grows past the cap).
    BasinFullnessOverlayPlan(uint32_t width, uint32_t height, uint32_t maxPrimitives);

    // Recomputes only when `version` differs from the last computed one (or nothing computed yet / after ResetWorld).
    // Returns true when it recomputed. Cells outside the grid are skipped.
    bool Update(uint64_t version, const BasinFullnessInput* basins, uint32_t basinCount);

    // Adapter: builds the inputs from the working basins (footprint = Terrain().basinCells, volume = Basins().volume,
    // capacity from BasinCurve; the sim exposes no parameters, so the caller passes them as HydroFindQueries does). Only builds when `version` differs, same contract as above.
    bool Update(uint64_t version, const Draoi::HexWorld::Hydrology::HydrologySimulation& sim,
                const Draoi::HexWorld::Hydrology::HydrologyParameters& params);

    const Dia::Core::Containers::DynamicArray<BasinFullnessPrimitive>& Plan() const { return mPrims; }
    uint32_t PrimitiveCount() const { return static_cast<uint32_t>(mPrims.Size()); }

    // 1 = every footprint cell; k > 1 = only cells with col % k == 0 and row % k == 0.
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
    uint64_t mVersion = 0;
    bool     mComputed = false;
    bool     mTruncated = false;
    bool     mTruncatedThisWorld = false;
    bool     mWarned = false;
    uint32_t mStride = 1;
    uint32_t mRecomputes = 0;

    Dia::Core::Containers::DynamicArray<BasinFullnessPrimitive> mPrims;
};

}  // namespace CoW::Hydrology
