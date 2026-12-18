#include <World/Hydrology/Debug/LakeRecordTracker.h>

namespace CoW {
namespace Hydrology {

void LakeRecordTracker::Reset()
{
    mBasinCount = 0;
    mWeeksSeen = 0;
    mHigh.RemoveAll();
    mLow.RemoveAll();
    mTracked.RemoveAll();
}

void LakeRecordTracker::Detect(Dia::Core::Containers::DynamicArray<LakeRecord>& records, const float* level,
                               const float* capacity, uint32_t basinCount, const LakeRecordConfig& config)
{
    records.RemoveAll();
    if (records.Capacity() < basinCount) records.Reserve(basinCount);
    if (basinCount != mBasinCount)
    {
        Reset();
        mBasinCount = basinCount;
        mHigh.Reserve(basinCount);
        mLow.Reserve(basinCount);
        mTracked.Reserve(basinCount);
        for (uint32_t i = 0; i < basinCount; ++i)
        {
            mHigh.Add(0.0f);
            mLow.Add(0.0f);
            mTracked.Add(0);
        }
    }

    const bool emitting = mWeeksSeen > config.recordWarmupWeeks;
    for (uint32_t b = 0; b < basinCount; ++b)
    {
        if (!(capacity[b] > 0.0f)) continue;   // no volume: not a lake, nothing to record
        const float v = level[b];
        if (!mTracked[b])
        {
            mTracked[b] = 1;
            mHigh[b] = v;
            mLow[b] = v;
            continue;
        }
        if (v > mHigh[b] && v - mHigh[b] >= config.recordMargin)
        {
            if (emitting) records.Add(LakeRecord{b, v, LakeRecordKind::High, mHigh[b]});
            mHigh[b] = v;
        }
        else if (v < mLow[b] && mLow[b] - v >= config.recordMargin)
        {
            if (emitting) records.Add(LakeRecord{b, v, LakeRecordKind::Low, mLow[b]});
            mLow[b] = v;
        }
    }
    ++mWeeksSeen;
}

}  // namespace Hydrology
}  // namespace CoW
