#pragma once

#include <cstdint>

namespace Dia::Graphics { struct CellGridDesc; }

namespace Dia::CellFieldBake::Detail
{
    // Per-cell neighbourhood: the cell itself, then ring 1 (neighbour slot order), then ring 2.
    // Built by BFS to graph depth 2 over CellGridDesc::neighbours; edges are truncated.
    struct RingTable
    {
        static constexpr uint32_t kMaxRing = 19;

        RingTable() = default;
        ~RingTable();
        RingTable(const RingTable&) = delete;
        RingTable& operator=(const RingTable&) = delete;
        RingTable(RingTable&&) = delete;
        RingTable& operator=(RingTable&&) = delete;

        bool Build(const Dia::Graphics::CellGridDesc& grid);   // false on null grid/neighbours or zero size
        uint32_t CellCount() const { return mCellCount; }
        uint32_t Count(uint32_t cell) const;
        const uint16_t* Cells(uint32_t cell) const;            // Count(cell) entries, cell itself first

    private:
        uint16_t* mCells = nullptr;   // cell * kMaxRing
        uint8_t*  mCounts = nullptr;
        uint32_t  mCellCount = 0;
    };
}
