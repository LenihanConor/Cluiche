// A5 Hydrology debug: flood episode detection with persistent ids (pure, SimPU).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-debug.md ("History events", AC 12).
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaGeometry2D/Grid/HexTopology.h>

#include <cstdint>

namespace CoW {
namespace Hydrology {

// Thresholds come from the event config (HydroEventConfig, task 13); none are constants here.
struct FloodEpisodeConfig
{
    uint32_t minSize = 1;   // flooded sets with fewer cells are not episodes (no id, not carried to next week)
};

// Payload of `hydro.flood_start`.
struct FloodStart
{
    uint32_t id = 0;          // per world, from 1, never reused
    uint32_t size = 0;        // cell count
    uint32_t anchor = 0;      // cell with the highest ratio, ties by lowest index
    float    peakRatio = 0.0f; // ratio at the anchor
};

// Payload of `hydro.flood_end`.
struct FloodEnd
{
    uint32_t id = 0;
    uint32_t weeks = 0;       // weeks the episode was flooded
    uint32_t peakSize = 0;    // largest size over its life
};

// Tracks connected flooded sets (hex adjacency) across committed weeks.
// - A set overlapping last week's episodes keeps the oldest of those ids (merge); the others end (FloodEnd).
// - When several sets claim one id (split) the largest overlap keeps it (ties: larger set, then lower index); the
//   others start new episodes.
// - A set with no overlap starts a new episode. Ids are never reused. Deterministic: cell-index order throughout.
class FloodEpisodeDetector
{
public:
    FloodEpisodeDetector(uint32_t width, uint32_t height);

    // `flooded` has width*height flags (non-zero = flooded). `ratio` has width*height entries of riverFlow divided by
    // the flood threshold (bankfull * meanFlow), or null (anchor = lowest index, peakRatio 0). `starts` and `ends` are
    // cleared and filled (starts in cell order of each set's first cell, ends in ascending id order). Advances the
    // week.
    void Detect(Dia::Core::Containers::DynamicArray<FloodStart>& starts, Dia::Core::Containers::DynamicArray<FloodEnd>& ends,
                const uint8_t* flooded, const float* ratio, const FloodEpisodeConfig& config);

    // World change or state import: ids restart from 1 and last week is forgotten.
    void Reset();

    uint32_t CellCount() const { return mWidth * mHeight; }
    uint32_t NextId() const { return mNextId; }
    uint32_t ActiveCount() const { return mEpisodes.Size(); }

private:
    struct Episode
    {
        uint32_t id = 0;
        uint32_t weeks = 0;
        uint32_t peakSize = 0;
    };

    uint32_t mWidth;
    uint32_t mHeight;
    uint32_t mNextId = 1;
    Dia::Geometry2D::HexTopology mTopology;
    Dia::Core::Containers::DynamicArray<uint32_t> mPrevId;     // per cell: last week's episode id, 0 = none
    Dia::Core::Containers::DynamicArray<Episode>  mEpisodes;   // active episodes, ascending id
};

}  // namespace Hydrology
}  // namespace CoW
