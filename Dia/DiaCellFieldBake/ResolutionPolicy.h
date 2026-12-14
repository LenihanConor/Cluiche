#pragma once

#include <cstddef>
#include "TilePostPass.h"

#include <cstdint>

namespace Dia::CellFieldBake
{
    // Resolution policy for choosing texels per unit based on grid extent and memory budget.
    struct ResolutionPolicy
    {
        float tMin = 4.0f;
        float tMax = 14.0f;
        size_t budgetBytes = 80u << 20;  // 80 MiB default
    };

    // Chooses texels per unit to fit within budget.
    // T = clamp(sqrt(budgetBytes / (bytesPerTexel * extentX * extentY)), tMin, tMax)
    // where bytesPerTexel = 2 * scalarCount + 4 + 3 + 2 + extraBytesPerTexel
    // Returns tMax if extents are non-positive or NaN (or the budget is 0). An inverted range (tMin > tMax) is treated as
    // swapped. Byte arithmetic is 64-bit, so huge scalarCount / extraBytesPerTexel cannot overflow.
    float ChooseTexelsPerUnit(float extentX, float extentY, uint32_t scalarCount,
                              uint32_t extraBytesPerTexel, const ResolutionPolicy& policy);

    // As above with extraBytesPerTexel = passes.TotalExtraBytesPerTexel().
    float ChooseTexelsPerUnit(float extentX, float extentY, uint32_t scalarCount,
                              const PostPassList& passes, const ResolutionPolicy& policy);
}
