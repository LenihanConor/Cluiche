// Test helper: an IWorldView with a settable cell count.
#pragma once

#include <DraoiHexWorldSimRunner/WorldSimTrace.h>

namespace Draoi::HexWorld::SimRunner::Testing
{
    class InMemoryWorldView final : public IWorldView
    {
    public:
        explicit InMemoryWorldView(uint32_t cellCount = 0) : mCellCount(cellCount) {}
        void     SetCellCount(uint32_t cellCount) { mCellCount = cellCount; }
        uint32_t CellCount() const override { return mCellCount; }
    private:
        uint32_t mCellCount;
    };
}
