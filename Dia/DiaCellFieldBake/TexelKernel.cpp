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

    namespace
    {
        // Largest-remainder quantisation so the 8-bit values sum to exactly 255 (lower index wins ties).
        void Quantise(PrimaryResult& r)
        {
            uint32_t total = 0;
            float rem[kMaxPrimary];
            for (uint32_t i = 0; i < kMaxPrimary; ++i)
            {
                const float v = r.fraction[i] * 255.0f;
                const uint32_t fl = static_cast<uint32_t>(v);
                r.fraction8[i] = static_cast<uint8_t>(fl);
                rem[i] = v - static_cast<float>(fl);
                total += fl;
            }
            while (total < 255)
            {
                uint32_t best = 0;
                for (uint32_t i = 1; i < kMaxPrimary; ++i)
                    if (rem[i] > rem[best]) best = i;
                ++r.fraction8[best];
                rem[best] = -1.0f;
                ++total;
            }
        }
    }

    PrimaryResult ClassifyPrimary(const RingWeights& weights, const uint8_t* primaryClass, const BakeParams& params)
    {
        PrimaryResult r;
        const uint32_t majority = params.primaryMajorityClass < kMaxPrimary ? params.primaryMajorityClass : 0u;
        float acc[kMaxPrimary] = {};
        float total = 0.0f;
        if (primaryClass != nullptr)
        {
            for (uint32_t i = 0; i < weights.count; ++i)
            {
                const uint8_t c = primaryClass[weights.cells[i]];
                if (c < kMaxPrimary)
                {
                    acc[c] += weights.w[i];
                    total += weights.w[i];
                }
            }
        }
        if (!(total > kTinySum))
        {
            r.winner = static_cast<uint8_t>(majority);
            r.fraction[majority] = 1.0f;
            Quantise(r);
            return r;
        }
        for (uint32_t i = 0; i < kMaxPrimary; ++i)
            r.fraction[i] = acc[i] / total;

        if (r.fraction[majority] >= 0.5f)
        {
            r.winner = static_cast<uint8_t>(majority);
        }
        else
        {
            int best = -1;
            for (uint32_t i = 0; i < kMaxPrimary; ++i)
            {
                if (i == majority) continue;
                if (best < 0 || acc[i] > acc[best]) best = static_cast<int>(i);
            }
            r.winner = (best >= 0 && acc[best] > 0.0f) ? static_cast<uint8_t>(best) : static_cast<uint8_t>(majority);
        }
        Quantise(r);
        return r;
    }

    PrimaryResult OutsidePrimary(const BakeParams& params)
    {
        PrimaryResult r;
        const uint32_t c = params.outsidePrimary < kMaxPrimary ? params.outsidePrimary : 0u;
        r.winner = static_cast<uint8_t>(c);
        r.fraction[c] = 1.0f;
        r.fraction8[c] = 255;
        return r;
    }

    SecondaryResult ClassifySecondary(const RingWeights& weights, const uint8_t* primaryClass, const uint8_t* secondaryClass,
                                      uint8_t primaryWinner, uint16_t centreCell)
    {
        SecondaryResult r;
        float acc[kMaxSecondary] = {};
        bool any = false;
        if (primaryClass != nullptr && secondaryClass != nullptr)
        {
            for (uint32_t i = 0; i < weights.count; ++i)
            {
                const uint16_t cell = weights.cells[i];
                if (primaryClass[cell] != primaryWinner) continue;
                any = true;
                const uint8_t s = secondaryClass[cell];
                if (s < kMaxSecondary) acc[s] += weights.w[i];
            }
        }
        if (!any)
        {
            r.secondary = (secondaryClass != nullptr && centreCell != kNoOwner) ? secondaryClass[centreCell] : 0;
            r.margin = 255;
            r.owner = centreCell;
            return r;
        }

        uint32_t best = 0;
        for (uint32_t i = 1; i < kMaxSecondary; ++i)
            if (acc[i] > acc[best]) best = i;
        float second = 0.0f;
        for (uint32_t i = 0; i < kMaxSecondary; ++i)
            if (i != best && acc[i] > second) second = acc[i];

        // Margin uses fractions of the ring weight sum, so the 1e-6 epsilon is relative to normalised weights and a
        // small sigma2 (tiny raw weights) does not pin margin near 0. Deliberately deviates from the prototype's
        // unnormalised formula (user-approved 2026-12-11). Selection above still compares raw acc.
        float m = 1.0f;   // no weight at all (underflow): no evidence of a border
        if (weights.sum > 0.0f)
        {
            const float b = acc[best] / weights.sum;
            const float s2 = second / weights.sum;
            m = 2.5f * (b - s2) / (b + s2 + 1e-6f);
            m = m < 0.0f ? 0.0f : (m > 1.0f ? 1.0f : m);
        }
        r.secondary = static_cast<uint8_t>(best);
        r.margin = static_cast<uint8_t>(m * 255.0f + 0.5f);

        r.owner = centreCell;
        float bestW = -1.0f;
        for (uint32_t i = 0; i < weights.count; ++i)
        {
            const uint16_t cell = weights.cells[i];
            if (primaryClass[cell] == primaryWinner && secondaryClass[cell] == best && weights.w[i] > bestW)
            {
                bestW = weights.w[i];
                r.owner = cell;
            }
        }
        return r;
    }

    SecondaryResult OutsideSecondary()
    {
        return SecondaryResult();
    }
}
