#pragma once

// Test helper: W x H square grid, cell size 1, centres at (col + 0.5, row + 0.5), cell = row * W + col.
// Header-only. Proves the topology seam: no hex code involved.
// Neighbour table: CellGridDesc needs 6 slots per cell. The 4 edge neighbours (N, E, S, W) are packed in the
// first four slots and the last two are -1 (none).

#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaGraphics/CellField/CellGridDesc.h>

#include <cmath>
#include <cstdint>
#include <vector>

namespace Dia::CellFieldBake::Testing
{
    class SquareTestOwner : public ITexelOwner
    {
    public:
        SquareTestOwner(uint32_t width, uint32_t height) : mWidth(width), mHeight(height) {}

        void Bounds(float& extentX, float& extentY) const override
        {
            extentX = static_cast<float>(mWidth);
            extentY = static_cast<float>(mHeight);
        }

        uint16_t OwnerOf(float x, float y) const override
        {
            if (x < 0.0f || y < 0.0f) return kNoOwner;
            const uint32_t c = static_cast<uint32_t>(std::floor(x));
            const uint32_t r = static_cast<uint32_t>(std::floor(y));
            if (c >= mWidth || r >= mHeight) return kNoOwner;
            return static_cast<uint16_t>(r * mWidth + c);
        }

        void CellCentre(uint16_t cell, float& x, float& y) const override
        {
            x = static_cast<float>(cell % mWidth) + 0.5f;
            y = static_cast<float>(cell / mWidth) + 0.5f;
        }

    private:
        uint32_t mWidth;
        uint32_t mHeight;
    };

    struct SquareTestGrid
    {
        std::vector<float>   centres;
        std::vector<int32_t> neighbours;
        Dia::Graphics::CellGridDesc desc;

        SquareTestGrid(uint32_t width, uint32_t height)
        {
            centres.resize(static_cast<size_t>(width) * height * 2);
            neighbours.assign(static_cast<size_t>(width) * height * 6, -1);
            for (uint32_t r = 0; r < height; ++r)
            {
                for (uint32_t c = 0; c < width; ++c)
                {
                    const size_t i = static_cast<size_t>(r) * width + c;
                    centres[i * 2] = static_cast<float>(c) + 0.5f;
                    centres[i * 2 + 1] = static_cast<float>(r) + 0.5f;
                    const int offs[4][2] = { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } };   // N, E, S, W
                    for (int s = 0; s < 4; ++s)
                    {
                        const int nc = static_cast<int>(c) + offs[s][0], nr = static_cast<int>(r) + offs[s][1];
                        const bool in = nc >= 0 && nr >= 0 && nc < static_cast<int>(width) && nr < static_cast<int>(height);
                        neighbours[i * 6 + s] = in ? nr * static_cast<int>(width) + nc : -1;
                    }
                }
            }
            desc.width = static_cast<uint16_t>(width);
            desc.height = static_cast<uint16_t>(height);
            desc.cellSize = 0.5f;
            desc.centresXY = centres.data();
            desc.neighbours = neighbours.data();
        }
        SquareTestGrid(const SquareTestGrid&) = delete;
        SquareTestGrid& operator=(const SquareTestGrid&) = delete;
    };
}
