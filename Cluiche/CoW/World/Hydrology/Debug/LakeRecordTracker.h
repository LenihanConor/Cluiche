// A5 Hydrology debug: basin level records, one event per new all-time high or low (pure, SimPU).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-debug.md ("History events", AC 14).
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>

#include <cstdint>

namespace CoW {
namespace Hydrology {

// Thresholds come from the event config (HydroEventConfig, task 13); none are constants here.
struct LakeRecordConfig
{
    float    recordMargin = 0.0f;       // `record_margin`: a record must beat the previous one by at least this (level units)
    uint32_t recordWarmupWeeks = 0;     // `record_warmup_weeks`: weeks after reset that only establish the baseline
};

enum class LakeRecordKind : uint8_t { High, Low };

// Payload of `hydro.lake_record`.
struct LakeRecord
{
    uint32_t       basin = 0;       // index into the per-week arrays (working basin position)
    float          level = 0.0f;    // the new record
    LakeRecordKind kind = LakeRecordKind::High;
    float          previous = 0.0f; // the record it replaced
};

// Tracks each basin's all-time high and low since the last Reset(). A new level at least `recordMargin` above the
// high (or below the low) emits one LakeRecord and becomes the new record. The first week after Reset() only sets the
// baseline; the next `recordWarmupWeeks` weeks still update records but emit nothing. Basins with capacity <= 0 are not
// tracked. A change of basin count resets automatically.
class LakeRecordTracker
{
public:
    // `level` and `capacity` have `basinCount` entries. `records` is cleared and filled in basin order. Advances the week.
    void Detect(Dia::Core::Containers::DynamicArray<LakeRecord>& records, const float* level, const float* capacity,
                uint32_t basinCount, const LakeRecordConfig& config);

    // World change or state import: records and warm-up restart.
    void Reset();

    uint32_t BasinCount() const { return mBasinCount; }
    uint32_t WeeksSeen() const { return mWeeksSeen; }
    bool     HasRecord(uint32_t basin) const { return basin < mBasinCount && mTracked[basin] != 0; }
    float    High(uint32_t basin) const { return mHigh[basin]; }
    float    Low(uint32_t basin) const { return mLow[basin]; }

private:
    uint32_t mBasinCount = 0;
    uint32_t mWeeksSeen = 0;   // weeks since reset, including the baseline week
    Dia::Core::Containers::DynamicArray<float>   mHigh;
    Dia::Core::Containers::DynamicArray<float>   mLow;
    Dia::Core::Containers::DynamicArray<uint8_t> mTracked;
};

}  // namespace Hydrology
}  // namespace CoW
