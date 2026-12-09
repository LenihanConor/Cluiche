#include "StormDetector.h"

#include <DiaCore/Core/Assert.h>

#include <algorithm>

namespace CoW {
namespace Weather {

namespace
{
    // Default-constructed DynamicArrays have capacity 0: size every scratch array once, filled with `value`.
    void SizeTo(Dia::Core::Containers::DynamicArray<uint32_t>& a, uint32_t n, uint32_t value)
    {
        a.Reserve(n > 0 ? n : 1);
        for (uint32_t i = 0; i < n; ++i) { a.Add(value); }
    }
}

StormDetector::StormDetector(uint32_t cellCount, uint32_t width, uint32_t height)
    : mCellCount(cellCount), mWidth(width), mHeight(height)
{
    DIA_ASSERT(width * height == cellCount, "StormDetector: width * height must equal the cell count");
    SizeTo(mPrevId, cellCount, 0);
    SizeTo(mComp, cellCount, kNone);
    SizeTo(mCompCells, cellCount, 0);
    SizeTo(mCompStart, cellCount, 0);
    SizeTo(mCompSize, cellCount, 0);
    SizeTo(mCandId, cellCount, 0);
    SizeTo(mCandOverlap, cellCount, 0);
    SizeTo(mAssigned, cellCount, 0);
    mScratchIds.Reserve(cellCount > 0 ? cellCount : 1);
    mScratchCounts.Reserve(cellCount > 0 ? cellCount : 1);
}

void StormDetector::FindRegions(std::vector<StormRegion>& out, const float* pressure, const uint32_t* neighbours,
                                uint32_t cellCount, uint32_t width, float stormPressure)
{
    out.clear();
    if (width == 0) { return; }
    std::vector<uint8_t> seen(cellCount, 0);
    std::vector<uint32_t> queue;
    queue.reserve(cellCount);
    for (uint32_t seed = 0; seed < cellCount; ++seed)
    {
        if (seen[seed] || !(pressure[seed] < stormPressure)) { continue; }
        queue.clear();
        queue.push_back(seed);
        seen[seed] = 1;
        StormRegion region;
        region.anchor = seed;
        region.minPressure = pressure[seed];
        double sumCol = 0.0;
        double sumRow = 0.0;
        for (size_t head = 0; head < queue.size(); ++head)
        {
            const uint32_t cell = queue[head];
            if (pressure[cell] < region.minPressure || (pressure[cell] == region.minPressure && cell < region.anchor))
            {
                region.minPressure = pressure[cell];
                region.anchor = cell;
            }
            sumCol += static_cast<double>(cell % width);
            sumRow += static_cast<double>(cell / width);
            for (uint32_t d = 0; d < 6; ++d)
            {
                const uint32_t nb = neighbours[cell * 6 + d];
                if (nb >= cellCount || seen[nb] || !(pressure[nb] < stormPressure)) { continue; }
                seen[nb] = 1;
                queue.push_back(nb);
            }
        }
        region.size = static_cast<uint32_t>(queue.size());
        region.centroidCol = static_cast<float>(sumCol / region.size);
        region.centroidRow = static_cast<float>(sumRow / region.size);
        out.push_back(region);
    }
    std::stable_sort(out.begin(), out.end(), [](const StormRegion& a, const StormRegion& b)
    {
        return a.size != b.size ? a.size > b.size : a.anchor < b.anchor;
    });
}

void StormDetector::Reset()
{
    mNextId = 1;
    for (uint32_t i = 0; i < mCellCount; ++i) { mPrevId[i] = 0; }
}

void StormDetector::Detect(Dia::Core::Containers::DynamicArray<StormInfo>& out, const float* pressure,
                           const uint32_t* neighbours, float stormPressure, uint32_t minSize)
{
    const uint32_t n = mCellCount;
    for (uint32_t i = 0; i < n; ++i) { mComp[i] = kNone; }

    // 1. Connected components of low-pressure cells, seeded in cell-index order; mCompCells doubles as the BFS queue.
    uint32_t compCount = 0;
    uint32_t used = 0;
    for (uint32_t seed = 0; seed < n; ++seed)
    {
        if (mComp[seed] != kNone || !(pressure[seed] < stormPressure)) { continue; }
        const uint32_t start = used;
        mComp[seed] = compCount;
        mCompCells[used++] = seed;
        for (uint32_t head = start; head < used; ++head)
        {
            const uint32_t cell = mCompCells[head];
            for (uint32_t d = 0; d < 6; ++d)
            {
                const uint32_t nb = neighbours[cell * 6 + d];
                if (nb >= n || mComp[nb] != kNone || !(pressure[nb] < stormPressure)) { continue; }
                mComp[nb] = compCount;
                mCompCells[used++] = nb;
            }
        }
        if (used - start < minSize)
        {
            // Too small to be a storm: keep the cells marked (so they are not re-seeded) but give them no region.
            for (uint32_t k = start; k < used; ++k) { mComp[mCompCells[k]] = kSmall; }
            used = start;
            continue;
        }
        mCompStart[compCount] = start;
        mCompSize[compCount] = used - start;
        ++compCount;
    }

    // 2. Each region claims the oldest previous id it overlaps (a merge keeps the older id).
    for (uint32_t c = 0; c < compCount; ++c)
    {
        mScratchIds.RemoveAll();
        mScratchCounts.RemoveAll();
        for (uint32_t k = 0; k < mCompSize[c]; ++k)
        {
            const uint32_t prev = mPrevId[mCompCells[mCompStart[c] + k]];
            if (prev == 0) { continue; }
            uint32_t s = 0;
            while (s < mScratchIds.Size() && mScratchIds[s] != prev) { ++s; }
            if (s == mScratchIds.Size()) { mScratchIds.Add(prev); mScratchCounts.Add(0); }
            ++mScratchCounts[s];
        }
        mCandId[c] = 0;
        mCandOverlap[c] = 0;
        for (uint32_t s = 0; s < mScratchIds.Size(); ++s)
        {
            if (mCandId[c] == 0 || mScratchIds[s] < mCandId[c])
            {
                mCandId[c] = mScratchIds[s];
                mCandOverlap[c] = mScratchCounts[s];
            }
        }
    }

    // 3. A split: several regions claim one id; the largest overlap keeps it (ties: larger region, lower index).
    //    New ids are handed out in region order, so the result is deterministic.
    for (uint32_t c = 0; c < compCount; ++c)
    {
        bool keeps = mCandId[c] != 0;
        for (uint32_t o = 0; keeps && o < compCount; ++o)
        {
            if (o == c || mCandId[o] != mCandId[c]) { continue; }
            const bool otherWins = mCandOverlap[o] > mCandOverlap[c]
                || (mCandOverlap[o] == mCandOverlap[c] && mCompSize[o] > mCompSize[c])
                || (mCandOverlap[o] == mCandOverlap[c] && mCompSize[o] == mCompSize[c] && o < c);
            if (otherWins) { keeps = false; }
        }
        mAssigned[c] = keeps ? mCandId[c] : 0;
    }
    for (uint32_t c = 0; c < compCount; ++c)
    {
        if (mAssigned[c] == 0) { mAssigned[c] = mNextId++; }
    }

    // 4. Results, and this week's ids become last week's.
    out.RemoveAll();
    if (out.Capacity() < compCount) { out.Reserve(compCount); }
    for (uint32_t i = 0; i < n; ++i) { mPrevId[i] = 0; }
    for (uint32_t c = 0; c < compCount; ++c)
    {
        StormInfo info;
        info.id = mAssigned[c];
        info.isNew = mAssigned[c] != mCandId[c];
        info.size = mCompSize[c];
        info.anchor = mCompCells[mCompStart[c]];
        info.minPressure = pressure[info.anchor];
        double sumCol = 0.0;
        double sumRow = 0.0;
        double sumR = 0.0;
        for (uint32_t k = 0; k < mCompSize[c]; ++k)
        {
            const uint32_t cell = mCompCells[mCompStart[c] + k];
            const int32_t col = static_cast<int32_t>(cell % mWidth);
            const int32_t row = static_cast<int32_t>(cell / mWidth);
            sumR += static_cast<double>(row - (col - (col & 1)) / 2);
            mPrevId[cell] = info.id;
            if (pressure[cell] < info.minPressure || (pressure[cell] == info.minPressure && cell < info.anchor))
            {
                info.minPressure = pressure[cell];
                info.anchor = cell;
            }
            sumCol += static_cast<double>(cell % mWidth);
            sumRow += static_cast<double>(cell / mWidth);
        }
        info.centroidCol = static_cast<float>(sumCol / mCompSize[c]);
        info.centroidRow = static_cast<float>(sumRow / mCompSize[c]);
        info.centroidQ = info.centroidCol;
        info.centroidR = static_cast<float>(sumR / mCompSize[c]);
        out.Add(info);
    }
}

}  // namespace Weather
}  // namespace CoW
