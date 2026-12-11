#include "DroughtDetector.h"

namespace CoW {
namespace Weather {

DroughtDetector::DroughtDetector(uint32_t cellCount)
    : mCellCount(cellCount)
{
    const uint32_t cap = cellCount > 0 ? cellCount : 1;
    mWeek.Reserve(cap);
    mDry.Reserve(cap);
    mDryCells.Reserve(cap);
    for (uint32_t i = 0; i < cellCount; ++i) { mWeek.Add(0.0f); mDry.Add(0); }
    mRegions.Reserve(kRegionSlots);
    mRegionCount.Reserve(kRegionSlots);
    for (uint32_t i = 0; i < kRegionSlots; ++i) { mRegionCount.Add(0); }
}

const char* DroughtDetector::ErrorText(DroughtError e)
{
    switch (e)
    {
    case DroughtError::None:           return "ok";
    case DroughtError::NotTracked:     return "weather.precipitation is not tracked by the history recorder";
    case DroughtError::WindowTooShort: return "the history retains fewer weeks than asked for";
    case DroughtError::BadWeeks:       return "weeks must be at least 1";
    }
    return "unknown";
}

DroughtError DroughtDetector::Detect(const IPrecipitationHistory& history, const Draoi::HexWorld::RegionId* regionIds,
                                     uint32_t weeks, float dryThreshold)
{
    mDryCells.RemoveAll();
    mRegions.RemoveAll();
    mRetainedWeeks = history.IsTracked() ? history.RetainedWeeks() : 0;

    if (!history.IsTracked())                { return DroughtError::NotTracked; }
    if (weeks == 0)                          { return DroughtError::BadWeeks; }
    if (mRetainedWeeks < weeks)              { return DroughtError::WindowTooShort; }

    for (uint32_t c = 0; c < mCellCount; ++c) { mDry[c] = 1; }
    for (uint32_t w = 0; w < weeks; ++w)
    {
        if (!history.ReadWeek(w, mWeek.Size() ? &mWeek[0] : nullptr, mCellCount)) { return DroughtError::WindowTooShort; }
        for (uint32_t c = 0; c < mCellCount; ++c)
        {
            if (!(mWeek[c] < dryThreshold)) { mDry[c] = 0; }
        }
    }

    // Counting sort by region id: ascending regions, ascending cells within each.
    for (uint32_t r = 0; r < kRegionSlots; ++r) { mRegionCount[r] = 0; }
    for (uint32_t c = 0; c < mCellCount; ++c)
    {
        if (mDry[c] && regionIds[c] != Draoi::HexWorld::kNoRegion) { ++mRegionCount[regionIds[c]]; }
    }
    uint32_t next = 0;
    for (uint32_t r = 1; r < kRegionSlots; ++r)
    {
        if (mRegionCount[r] == 0) { continue; }
        DroughtRegion region;
        region.region = static_cast<Draoi::HexWorld::RegionId>(r);
        region.first = next;
        region.count = 0;
        mRegions.Add(region);
        next += mRegionCount[r];
        mRegionCount[r] = mRegions.Size() - 1;   // reuse the slot as the region's index
    }
    for (uint32_t i = 0; i < next; ++i) { mDryCells.Add(0); }
    for (uint32_t c = 0; c < mCellCount; ++c)
    {
        if (!mDry[c] || regionIds[c] == Draoi::HexWorld::kNoRegion) { continue; }
        DroughtRegion& region = mRegions[mRegionCount[regionIds[c]]];
        mDryCells[region.first + region.count++] = c;
    }
    return DroughtError::None;
}

}  // namespace Weather
}  // namespace CoW
