#pragma once

#include "CellFieldBake.h"

#include <cstdint>

namespace Dia::CellFieldBake
{
    // Texel rectangle (clipped to the texel grid of owner + params) that can differ when the given cells change
    // class or scalar inputs. Each changed cell's centre is dilated by
    //   r = 2*sqrt(3) + 1 + 1.35 * params.warpAmplitude + margin + extraRadius   (cell units)
    // (two rings of neighbours, one unit of cell radius, the largest possible warp displacement, a safety margin,
    // and the largest ITilePostPass::InfluenceRadius). The result is the bounding rect of the union.
    // |warpAmplitude| is used (the warp is symmetric). A non-finite radius (NaN / infinite amplitude, extraRadius or margin)
    // gives the whole texel grid when any cell is valid (conservative); cells with a non-finite centre are ignored.
    // count 0 (or no valid cell, or an invalid texel grid) gives the empty rect {0,0,0,0}.
    // Out-of-range cell ids (ownerless centre, or id >= cells the owner knows) are ignored: cells whose centre lies
    // outside the owner's bounds by more than r contribute nothing after clipping.
    TexelRect AffectedRect(const ITexelOwner& owner, const BakeParams& params, const uint16_t* cells, uint32_t count,
                           float extraRadius = 0.0f, float margin = 1.0f);
}
