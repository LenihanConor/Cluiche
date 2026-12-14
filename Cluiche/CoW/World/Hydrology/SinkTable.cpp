#include "SinkTable.h"

#include <DiaObservation/Log/DiaLog.h>

#include <cmath>

namespace CoW {
namespace Hydrology {

namespace {

void FillArray(Dia::Core::Containers::DynamicArray<float>& a, uint32_t n, float v)
{
    a.RemoveAll();
    if (n > 0) a.Reserve(n);
    for (uint32_t i = 0; i < n; ++i) a.Add(v);
}

bool Valid(float v) { return std::isfinite(v) && v >= 0.0f; }

} // namespace

bool SinkTable::Register(Dia::Core::StringCRC id, IWaterSinkProvider* provider)
{
    if (provider == nullptr || mCount >= kMaxProviders) return false;

    uint32_t pos = mCount;
    for (uint32_t i = 0; i < mCount; ++i)
    {
        if (mEntries[i].id.Value() == id.Value()) return false;
        if (pos == mCount && id.Value() < mEntries[i].id.Value()) pos = i;
    }
    for (uint32_t i = mCount; i > pos; --i) mEntries[i] = mEntries[i - 1];
    mEntries[pos].id = id;
    mEntries[pos].provider = provider;
    mEntries[pos].errorLogged = false;
    ++mCount;
    return true;
}

bool SinkTable::Unregister(Dia::Core::StringCRC id)
{
    for (uint32_t i = 0; i < mCount; ++i)
    {
        if (mEntries[i].id.Value() != id.Value()) continue;
        for (uint32_t j = i; j + 1 < mCount; ++j) mEntries[j] = mEntries[j + 1];
        --mCount;
        mEntries[mCount] = Entry();
        return true;
    }
    return false;
}

void SinkTable::Fill(uint64_t stepDay, uint32_t cellCount)
{
    if (mCount == 0 || cellCount == 0)
    {
        mEtMultiplier.RemoveAll();
        mDraw.RemoveAll();
        mScratchEt.RemoveAll();
        mScratchDraw.RemoveAll();
        return;
    }

    FillArray(mEtMultiplier, cellCount, 1.0f);
    FillArray(mDraw, cellCount, 0.0f);
    FillArray(mScratchEt, cellCount, 1.0f);
    FillArray(mScratchDraw, cellCount, 0.0f);

    for (uint32_t p = 0; p < mCount; ++p)
    {
        Entry& e = mEntries[p];
        // Snapshot so a bad cell can be restored to its pre-provider value (this provider contributes neutral there).
        for (uint32_t i = 0; i < cellCount; ++i) { mScratchEt[i] = mEtMultiplier[i]; mScratchDraw[i] = mDraw[i]; }

        WaterSinkBuffers buffers;
        buffers.etMultiplier = &mEtMultiplier[0u];
        buffers.draw = &mDraw[0u];
        buffers.cellCount = cellCount;
        e.provider->AddSinks(stepDay, buffers);

        bool bad = false;
        for (uint32_t i = 0; i < cellCount; ++i)
        {
            if (!Valid(mEtMultiplier[i])) { mEtMultiplier[i] = mScratchEt[i]; bad = true; }
            if (!Valid(mDraw[i]))         { mDraw[i] = mScratchDraw[i];       bad = true; }
        }
        if (bad)
        {
            mBadOutput = true;
            if (!e.errorLogged)
            {
                e.errorLogged = true;
                DIA_LOG_ERROR(kLogChannel, "HYD: water sink provider '%s' produced non-finite or negative values; replaced by neutral",
                              e.id.AsChar());
            }
        }
    }
}

Draoi::HexWorld::Hydrology::WaterSinkInputs SinkTable::Inputs() const
{
    Draoi::HexWorld::Hydrology::WaterSinkInputs in;
    if (mCount > 0 && mEtMultiplier.Size() > 0)
    {
        in.etMultiplier = &mEtMultiplier[0u];
        in.draw = &mDraw[0u];
    }
    return in;
}

} // namespace Hydrology
} // namespace CoW
