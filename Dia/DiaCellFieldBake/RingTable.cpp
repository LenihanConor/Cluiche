#include "RingTable.h"

#include <DiaGraphics/CellField/CellGridDesc.h>

namespace Dia::CellFieldBake::Detail
{
    RingTable::~RingTable()
    {
        delete[] mCells;
        delete[] mCounts;
    }

    uint32_t RingTable::Count(uint32_t cell) const
    {
        return cell < mCellCount ? mCounts[cell] : 0;
    }

    const uint16_t* RingTable::Cells(uint32_t cell) const
    {
        return cell < mCellCount ? mCells + static_cast<size_t>(cell) * kMaxRing : nullptr;
    }

    bool RingTable::Build(const Dia::Graphics::CellGridDesc& grid)
    {
        delete[] mCells;  mCells = nullptr;
        delete[] mCounts; mCounts = nullptr;
        mCellCount = 0;

        const uint32_t n = static_cast<uint32_t>(grid.width) * grid.height;
        if (grid.neighbours == nullptr || n == 0 || n > 65536u) return false;

        mCells = new uint16_t[static_cast<size_t>(n) * kMaxRing];
        mCounts = new uint8_t[n];
        mCellCount = n;

        auto contains = [](const uint16_t* list, uint32_t count, uint16_t v)
        {
            for (uint32_t i = 0; i < count; ++i) if (list[i] == v) return true;
            return false;
        };

        for (uint32_t c = 0; c < n; ++c)
        {
            uint16_t* list = mCells + static_cast<size_t>(c) * kMaxRing;
            uint32_t count = 0;
            list[count++] = static_cast<uint16_t>(c);

            // BFS in layers: ring 1 from the cell, ring 2 from each ring-1 cell in list order.
            uint32_t layerBegin = 0;
            for (uint32_t depth = 0; depth < 2; ++depth)
            {
                const uint32_t layerEnd = count;
                for (uint32_t i = layerBegin; i < layerEnd; ++i)
                {
                    const int32_t* nb = grid.neighbours + static_cast<size_t>(list[i]) * 6;
                    for (uint32_t s = 0; s < 6; ++s)
                    {
                        const int32_t v = nb[s];
                        if (v < 0 || static_cast<uint32_t>(v) >= n) continue;
                        if (count >= kMaxRing) continue;
                        if (contains(list, count, static_cast<uint16_t>(v))) continue;
                        list[count++] = static_cast<uint16_t>(v);
                    }
                }
                layerBegin = layerEnd;
            }
            mCounts[c] = static_cast<uint8_t>(count);
        }
        return true;
    }
}
