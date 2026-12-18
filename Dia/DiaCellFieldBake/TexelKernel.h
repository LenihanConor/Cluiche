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

    // Primary class decision for one texel.
    struct PrimaryResult
    {
        uint8_t winner = 0;
        float   fraction[kMaxPrimary] = {};    // 0..1, sums to ~1
        uint8_t fraction8[kMaxPrimary] = {};   // 0..255, sums to exactly 255
    };

    // fraction[c] = weight share of ring cells with primaryClass == c. primaryMajorityClass wins when its share
    // is >= 0.5, otherwise the largest other share (ties to the lower id; all-zero falls back to the majority
    // class). Class ids >= kMaxPrimary are ignored.
    PrimaryResult ClassifyPrimary(const RingWeights& weights, const uint8_t* primaryClass, const BakeParams& params);

    // The outside texel: winner = outsidePrimary (clamped to a valid id), fraction 1 there.
    PrimaryResult OutsidePrimary(const BakeParams& params);

    // Secondary class decision for one texel.
    struct SecondaryResult
    {
        uint8_t  secondary = 0;
        uint8_t  margin = 255;
        uint16_t owner = kNoOwner;
    };

    // Secondary id = largest weight sum among ring cells whose primary class == primaryWinner (ties to the lower
    // id; ids >= kMaxSecondary ignored). margin = clamp(2.5 * (best - second) / (best + second + 1e-6), 0, 1) as
    // 0..255. owner = highest-weight ring cell with the winning primary and secondary (ties to the earlier ring
    // entry), else centreCell. With no ring cell of the winning primary: secondaryClass[centreCell], 255, centreCell.
    SecondaryResult ClassifySecondary(const RingWeights& weights, const uint8_t* primaryClass, const uint8_t* secondaryClass,
                                      uint8_t primaryWinner, uint16_t centreCell);

    // The outside texel: secondary 0, margin 255, no owner.
    SecondaryResult OutsideSecondary();
}
