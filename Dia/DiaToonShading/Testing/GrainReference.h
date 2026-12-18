#pragma once

// CPU reference of Shaders/toon/grain.sh. Same maths line for line; this is the contract the shader is checked
// against. Header-only.

#include <DiaToonShading/GrainParams.h>
#include <DiaToonShading/Testing/LightReference.h>
#include <DiaToonShading/Testing/NoiseReference.h>

namespace Dia::ToonShading::Reference
{
    inline ToonVec3 ToonGrain(ToonVec3 base, float uvx, float uvy, const GrainParams& p)
    {
        const float n = ToonHash(uvx * p.cellsPerUv + p.seed, uvy * p.cellsPerUv + p.seed) - 0.5f;
        return { base.x + n * p.strength, base.y + n * p.strength, base.z + n * p.strength };
    }
}
