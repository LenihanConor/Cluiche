#pragma once

// CPU reference decoder mirroring Shaders/toon/params.sh (toonSlotFloat / toonParamBool / toonParamInt), so the
// fixed uniform layout is verified CPU-side. The GPU read-back half of the round trip belongs to the read-back harness.

#include <cmath>
#include <cstdint>

namespace Dia::ToonShading::Reference
{
    inline float ToonSlotFloat(const float* packed, uint32_t slot, uint32_t comp) { return packed[slot * 4 + comp]; }
    inline bool  ToonParamBool(float v) { return v > 0.5f; }
    inline int   ToonParamInt(float v) { return static_cast<int>(std::floor(v + 0.5f)); }
}
