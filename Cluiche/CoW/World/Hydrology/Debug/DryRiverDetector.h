// A5 Hydrology debug: dry river reach detection, one event per episode (pure, SimPU).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-debug.md ("History events", AC 13).
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaGeometry2D/Grid/HexTopology.h>

#include <cstdint>

namespace CoW {
namespace Hydrology {

// Thresholds come from the event config (HydroEventConfig, task 13); none are constants here.
struct DryRiverConfig
{
    uint32_t dryMinCells = 1;        // `dry_min_cells`: dry sets with fewer cells are not episodes
    float    lowFlowFraction = 0.1f; // `river.low_flow_fraction`: a cell is dry when riverFlow < fraction * meanFlow
    float    floodMinFlow = 0.0f;    // `flood.min_flow`: cells with meanFlow <= this are not rivers, never dry
};

// Payload of `hydro.river_dry`.
struct RiverDry
{
    uint32_t id = 0;       // per world, from 1, never reused
    uint32_t size = 0;     // cell count
    uint32_t anchor = 0;   // lowest cell index in the set
    uint32_t region = 0;   // region id at the anchor (0 when no region array is supplied)
};

// Tracks connected dry river sets (hex adjacency) across committed weeks.
// A qualifying set (>= dryMinCells) that overlaps last week's qualifying set is the same episode: no new event. A set
// with no overlap is a new episode and emits one RiverDry. After a week with no dry set there, the next one is new.
class DryRiverDetector
{
public:
    DryRiverDetector(uint32_t width, uint32_t height);

    // `riverFlow` and `meanFlow` have width*height entries. `regionOf` (optional, width*height) gives the region id
    // reported per event. `events` is cleared and filled in cell order of each set's anchor. Advances the week.
    void Detect(Dia::Core::Containers::DynamicArray<RiverDry>& events, const float* riverFlow, const float* meanFlow,
                const uint32_t* regionOf, const DryRiverConfig& config);

    // World change or state import: ids restart from 1 and last week is forgotten.
    void Reset();

    uint32_t CellCount() const { return mWidth * mHeight; }
    uint32_t NextId() const { return mNextId; }

private:
    uint32_t mWidth;
    uint32_t mHeight;
    uint32_t mNextId = 1;
    Dia::Geometry2D::HexTopology mTopology;
    Dia::Core::Containers::DynamicArray<uint32_t> mPrevId;   // per cell: last week's episode id, 0 = none
};

}  // namespace Hydrology
}  // namespace CoW
