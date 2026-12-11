#pragma once

// Test helper: flat-top, odd-q (odd columns shifted down) hex grid description. Header-only.
// Centres match HexFlatTopOddQOwner. Neighbour slot order: N, NE, SE, S, SW, NW.

#include <DiaGraphics/CellField/CellGridDesc.h>

#include <cstdint>
#include <vector>

namespace Dia::CellFieldBake::Testing
{
    struct HexTestGrid
    {
        std::vector<float>   centres;
        std::vector<int32_t> neighbours;
        Dia::Graphics::CellGridDesc desc;

        HexTestGrid(uint32_t width, uint32_t height)
        {
            const float sq3 = 1.7320508075688772f;
            centres.resize(static_cast<size_t>(width) * height * 2);
            neighbours.resize(static_cast<size_t>(width) * height * 6);
            for (uint32_t r = 0; r < height; ++r)
            {
                for (uint32_t c = 0; c < width; ++c)
                {
                    const size_t i = static_cast<size_t>(r) * width + c;
                    const int ci = static_cast<int>(c), ri = static_cast<int>(r);
                    const int odd = ci & 1;
                    centres[i * 2]     = ci * 1.5f + 1.0f;
                    centres[i * 2 + 1] = ri * sq3 + odd * sq3 * 0.5f + sq3 * 0.5f;

                    const int offs[6][2] = {
                        { 0, -1 },                    // N
                        { 1, odd ? 0 : -1 },          // NE
                        { 1, odd ? 1 : 0 },           // SE
                        { 0, 1 },                     // S
                        { -1, odd ? 1 : 0 },          // SW
                        { -1, odd ? 0 : -1 } };       // NW
                    for (int s = 0; s < 6; ++s)
                    {
                        const int nc = ci + offs[s][0], nr = ri + offs[s][1];
                        const bool in = nc >= 0 && nr >= 0 && nc < static_cast<int>(width) && nr < static_cast<int>(height);
                        neighbours[i * 6 + s] = in ? nr * static_cast<int>(width) + nc : -1;
                    }
                }
            }
            desc.width = static_cast<uint16_t>(width);
            desc.height = static_cast<uint16_t>(height);
            desc.cellSize = 1.0f;
            desc.centresXY = centres.data();
            desc.neighbours = neighbours.data();
        }
        HexTestGrid(const HexTestGrid&) = delete;
        HexTestGrid& operator=(const HexTestGrid&) = delete;
    };
}
