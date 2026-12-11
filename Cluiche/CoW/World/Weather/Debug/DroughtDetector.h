// A4 weather debug: drought detection over DiaCellHistory (pure, SimPU).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md ("Droughts", gap-pass amendment 4).
#pragma once

#include "IPrecipitationHistory.h"

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorld/CellVocabulary.h>

#include <cstdint>

namespace CoW {
namespace Weather {

enum class DroughtError : uint8_t
{
    None = 0,
    NotTracked,       // weather.precipitation is not tracked by DiaCellHistory
    WindowTooShort,   // fewer retained weeks than asked for (RetainedWeeks() says how many)
    BadWeeks,         // weeks == 0
};

// One S-1 region's dry cells: entries [first, first + count) of DryCells().
struct DroughtRegion
{
    Draoi::HexWorld::RegionId region = Draoi::HexWorld::kNoRegion;
    uint32_t first = 0;
    uint32_t count = 0;
};

// Finds the cells whose precipitation was below dryThreshold in every one of the last `weeks` weeks, grouped by S-1
// region (ascending region id, cells ascending). Cells with no region (kNoRegion: ocean, unassigned) are not
// reported. Results live in the detector until the next Detect. Deterministic.
class DroughtDetector
{
public:
    explicit DroughtDetector(uint32_t cellCount);

    // `regionIds` has cellCount entries. On an error the previous results are cleared.
    DroughtError Detect(const IPrecipitationHistory& history, const Draoi::HexWorld::RegionId* regionIds,
                        uint32_t weeks, float dryThreshold = 0.02f);

    uint32_t             RetainedWeeks() const { return mRetainedWeeks; }   // from the last Detect
    uint32_t             RegionCount() const { return mRegions.Size(); }
    const DroughtRegion& Region(uint32_t i) const { return mRegions[i]; }
    const uint32_t*      RegionCells(uint32_t i) const { return mDryCells.Size() ? &mDryCells[mRegions[i].first] : nullptr; }
    uint32_t             DryCellCount() const { return mDryCells.Size(); }
    const Dia::Core::Containers::DynamicArray<uint32_t>& DryCells() const { return mDryCells; }

    static const char* ErrorText(DroughtError e);

private:
    static constexpr uint32_t kRegionSlots = 256;   // RegionId is uint8_t

    uint32_t mCellCount;
    uint32_t mRetainedWeeks = 0;
    Dia::Core::Containers::DynamicArray<float>         mWeek;       // one week's values
    Dia::Core::Containers::DynamicArray<uint8_t>       mDry;        // per cell: dry in every week read so far
    Dia::Core::Containers::DynamicArray<uint32_t>      mDryCells;   // grouped by region
    Dia::Core::Containers::DynamicArray<DroughtRegion> mRegions;
    Dia::Core::Containers::DynamicArray<uint32_t>      mRegionCount;   // kRegionSlots tally
};

}  // namespace Weather
}  // namespace CoW
