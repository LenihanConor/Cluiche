// A4 weather debug: storm detection with persistent ids (pure, SimPU).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md ("Commands" find storms, "History events",
// "T-1 consumer amendment" storm ids and continuity).
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>

#include <cstdint>
#include <vector>

namespace CoW {
namespace Weather {

// One connected low-pressure region without an id (the stateless read used by `cow.weather.find storms`).
struct StormRegion
{
    uint32_t size = 0;
    uint32_t anchor = 0;          // lowest-pressure cell, ties by lowest index
    float    minPressure = 1.0f;
    float    centroidCol = 0.0f;
    float    centroidRow = 0.0f;
};

// One connected region of cells with pressure < stormPressure (hex neighbours).
struct StormInfo
{
    uint32_t id = 0;              // per world, from 1, never reused; 0 = invalid
    uint32_t anchor = 0;          // lowest-pressure cell, ties by lowest index
    uint32_t size = 0;            // cell count
    float    minPressure = 1.0f;  // pressure at the anchor
    float    centroidCol = 0.0f;  // mean offset column (cell % width)
    float    centroidRow = 0.0f;  // mean offset row (cell / width)
    float    centroidQ = 0.0f;    // mean hex axial q (odd-q layout: q = col); what weather.storm_track reports
    float    centroidR = 0.0f;    // mean hex axial r (r = row - (col - (col & 1)) / 2), averaged in axial space
    bool     isNew = false;       // first week of this id (a new storm or the smaller part of a split)
};

// Finds the storms of one committed week and carries ids across weeks:
// - a region keeps the id of last week's storm it overlaps; when it overlaps several (a merge) it keeps the oldest;
// - when several regions claim one id (a split) the largest overlap keeps it (ties: larger region, then lower index)
//   and the others get new ids;
// - a region with no overlap gets a new id; an id whose region has no successor is over and never reused.
// Last week's per-cell ids live here on SimPU (not saved). Deterministic: everything iterates in cell-index order.
class StormDetector
{
public:
    StormDetector(uint32_t cellCount, uint32_t width, uint32_t height);

    // `pressure` has cellCount entries; `neighbours` has cellCount * 6 (Dia::Geometry2D::kNoCell off the grid).
    // `out` is cleared and grown as needed (cell-index order of each region's first cell). Regions smaller than
    // `minSize` are not storms: they get no id and are not carried to next week. Advances the week: this call's
    // regions are next call's "last week".
    void Detect(Dia::Core::Containers::DynamicArray<StormInfo>& out, const float* pressure, const uint32_t* neighbours,
                float stormPressure = 0.3f, uint32_t minSize = 1);

    // Stateless read: the connected regions with pressure < stormPressure, largest first (ties: lowest anchor). Touches
    // no detector state, so it never advances ids; Detect keeps its own copy of the flood fill (unchanged).
    static void FindRegions(std::vector<StormRegion>& out, const float* pressure, const uint32_t* neighbours,
                            uint32_t cellCount, uint32_t width, float stormPressure = 0.3f);

    // World change or state import: ids restart from 1 and last week is forgotten.
    void Reset();

    uint32_t CellCount() const { return mCellCount; }
    uint32_t NextId() const { return mNextId; }

private:
    static constexpr uint32_t kNone = 0xFFFFFFFFu;
    static constexpr uint32_t kSmall = 0xFFFFFFFEu;   // visited cell of a region below minSize

    uint32_t mCellCount;
    uint32_t mWidth;
    uint32_t mHeight;
    uint32_t mNextId = 1;

    Dia::Core::Containers::DynamicArray<uint32_t> mPrevId;      // per cell: last week's storm id, 0 = none
    Dia::Core::Containers::DynamicArray<uint32_t> mComp;        // per cell: this week's region index, kNone = none
    Dia::Core::Containers::DynamicArray<uint32_t> mCompCells;   // region cells, grouped by region (BFS order)
    Dia::Core::Containers::DynamicArray<uint32_t> mCompStart;   // per region: first entry in mCompCells
    Dia::Core::Containers::DynamicArray<uint32_t> mCompSize;    // per region: cell count
    Dia::Core::Containers::DynamicArray<uint32_t> mCandId;      // per region: claimed previous id, 0 = none
    Dia::Core::Containers::DynamicArray<uint32_t> mCandOverlap; // per region: cells overlapping mCandId
    Dia::Core::Containers::DynamicArray<uint32_t> mAssigned;    // per region: final id
    Dia::Core::Containers::DynamicArray<uint32_t> mScratchIds;  // per-region overlap tally
    Dia::Core::Containers::DynamicArray<uint32_t> mScratchCounts;
};

}  // namespace Weather
}  // namespace CoW
