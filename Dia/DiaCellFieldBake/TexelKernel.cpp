#include "TexelKernel.h"

#include <cmath>

namespace Dia::CellFieldBake::Detail
{
    namespace { constexpr float kTinySum = 1e-20f; }

    void ComputeWeights(const ITexelOwner& owner, const RingTable& ring, uint16_t centreCell,
                        float wx, float wy, float sigma2, RingWeights& out)
    {
        out.count = 0;
        out.sum = 0.0f;
        const uint32_t n = ring.Count(centreCell);
        const uint16_t* cells = ring.Cells(centreCell);
        if (n == 0 || cells == nullptr || !(sigma2 > 0.0f))
            return;

        for (uint32_t i = 0; i < n; ++i)
        {
            float cx = 0.0f, cy = 0.0f;
            owner.CellCentre(cells[i], cx, cy);
            const float dx = cx - wx;
            const float dy = cy - wy;
            const float w = std::exp(-(dx * dx + dy * dy) / sigma2);
            out.cells[i] = cells[i];
            out.w[i] = w;
            out.sum += w;
        }
        out.count = n;
    }

    float SmoothScalar(const RingWeights& weights, const float* layer)
    {
        if (weights.count == 0 || layer == nullptr)
            return 0.0f;
        if (!(weights.sum > kTinySum))
            return layer[weights.cells[0]];

        float acc = 0.0f;
        for (uint32_t i = 0; i < weights.count; ++i)
            acc += weights.w[i] * layer[weights.cells[i]];
        return acc / weights.sum;
    }

    float OutsideScalar(const BakeInputs& inputs, uint32_t scalarIndex)
    {
        if (inputs.outsideScalars == nullptr || scalarIndex >= inputs.scalarCount)
            return 0.0f;
        return inputs.outsideScalars[scalarIndex];
    }
}
