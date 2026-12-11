#pragma once

#include "CellFieldBake.h"
#include "RingTable.h"
#include "TexelOwner.h"

#include <cstdint>

namespace Dia::CellFieldBake::Detail
{
    // Gaussian weights over a cell's ring (cell itself, ring 1, ring 2). Fixed storage, no heap use.
    struct RingWeights
    {
        uint32_t count = 0;
        uint16_t cells[RingTable::kMaxRing];
        float    w[RingTable::kMaxRing];
        float    sum = 0.0f;
    };

    // w_i = exp(-|centre_i - (wx, wy)|^2 / sigma2) over the ring cells of centreCell.
    void ComputeWeights(const ITexelOwner& owner, const RingTable& ring, uint16_t centreCell,
                        float wx, float wy, float sigma2, RingWeights& out);

    // sum_i w_i * layer[cells[i]] / sum. Falls back to the first (centre) cell's value when the sum is ~0.
    float SmoothScalar(const RingWeights& weights, const float* layer);

    // outsideScalars[scalarIndex], or 0 when outsideScalars is null or the index is out of range.
    float OutsideScalar(const BakeInputs& inputs, uint32_t scalarIndex);
}
