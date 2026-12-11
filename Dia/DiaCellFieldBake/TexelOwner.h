#pragma once

#include <cstdint>

namespace Dia::CellFieldBake
{
    // Topology seam: maps texel-space points (cell units, hex edge length 1) to owning cells.
    class ITexelOwner
    {
    public:
        virtual ~ITexelOwner() {}
        virtual void     Bounds(float& extentX, float& extentY) const = 0;       // cell units
        virtual uint16_t OwnerOf(float x, float y) const = 0;                    // kNoOwner outside the grid
        virtual void     CellCentre(uint16_t cell, float& x, float& y) const = 0;
    };

    // Flat-top, odd-q (odd columns shifted down), y down, cell = row * width + col.
    // Centre of (col, row) = (col * 1.5 + 1, row * sqrt(3) + (col & 1) * sqrt(3) / 2 + sqrt(3) / 2).
    class HexFlatTopOddQOwner : public ITexelOwner
    {
    public:
        HexFlatTopOddQOwner(uint32_t width, uint32_t height);

        void     Bounds(float& extentX, float& extentY) const override;
        uint16_t OwnerOf(float x, float y) const override;
        void     CellCentre(uint16_t cell, float& x, float& y) const override;

    private:
        uint32_t mWidth;
        uint32_t mHeight;
    };
}
