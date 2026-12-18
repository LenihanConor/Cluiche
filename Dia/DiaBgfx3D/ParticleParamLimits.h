////////////////////////////////////////////////////////////////////////////////
// Filename: ParticleParamLimits.h
//
// Ranges and defaults of ParticleKindParams and ParticleLook, and the clamp helpers
// that Configure and SetLook apply. These constants mirror the shipped sidecars
// Data/particle_kind.schema.json and Data/particle_look.schema.json (a unit test
// cross-checks them); DiaBgfx3D has no DiaAttribute dependency, so the application
// binds the sidecar with ParamBinding and passes the plain structs to Configure/SetLook
// each frame.
// colourStart/colourEnd are packed RGBA8, so the sidecar carries them as four int
// channels each (colourStartR/G/B/A, colourEndR/G/B/A, 0-255); any 32-bit word is
// valid, so they are never clamped.
// No bgfx types (RB-006); no STL (PD-004).
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <cstdint>

#include "DiaBgfx3D/AmbientParticles.h"

namespace Dia
{
    namespace Bgfx3D
    {
        struct ParticleFieldRange
        {
            const char* key;      // sidecar key (equals the struct member name)
            float       minValue;
            float       maxValue;
            float       defaultValue;
        };

        // ParticleKindParams float fields, in sidecar order.
        constexpr ParticleFieldRange kParticleKindRanges[] =
        {
            { "maxLive",           0.0f, 200000.0f, 4096.0f },
            { "spawnPerStep",      0.0f, 1e6f, 64.0f },
            { "spawnRate",         0.0f, 1e9f, 8.0f },
            { "spawnHeightMin",    -100.0f, 100.0f, 2.0f },
            { "spawnHeightMax",    -100.0f, 100.0f, 6.0f },
            { "spawnAbsolute",     0.0f, 1.0f, 0.0f },
            { "wobbleAmount",      0.0f, 10.0f, 0.15f },
            { "fallSpeed",         -50.0f, 50.0f, 9.0f },
            { "riseSpeed",         -50.0f, 50.0f, 0.0f },
            { "windScale",         -10.0f, 10.0f, 1.0f },
            { "sizeStart",         0.001f, 100.0f, 0.05f },
            { "sizeEnd",           0.001f, 100.0f, 0.05f },
            { "lifeMax",           0.01f, 1000.0f, 8.0f },
            { "streakLength",      0.0f, 100.0f, 0.45f },
            { "shape",             0.0f, 2.0f, 0.0f },
        };
        constexpr uint32_t kParticleKindRangeCount = sizeof(kParticleKindRanges) / sizeof(kParticleKindRanges[0]);

        // ParticleLook float fields, in sidecar order.
        constexpr ParticleFieldRange kParticleLookRanges[] =
        {
            { "ringWidth",    0.0f, 1.0f, 0.25f },
            { "softEdge",     0.0f, 1.0f, 0.15f },
            { "puffFalloff",  0.1f, 10.0f, 1.5f },
            { "alpha",        0.0f, 1.0f, 1.0f },
            { "cullMargin",   -10.0f, 10.0f, 0.5f },
        };
        constexpr uint32_t kParticleLookRangeCount = sizeof(kParticleLookRanges) / sizeof(kParticleLookRanges[0]);

        // Clamps one value into [range.minValue, range.maxValue]; NaN becomes the default. Returns true if it changed.
        bool ClampToRange(float& value, const ParticleFieldRange& range);

        // Clamp every field in ParticleKindParams; return how many fields were out of range (0 = untouched).
        // colourStart and colourEnd are never clamped (any 32-bit word is valid).
        uint32_t ClampParticleKindParams(ParticleKindParams& params);

        // Clamp every field in ParticleLook; return how many fields were out of range (0 = untouched).
        // inkColour is never clamped (any 32-bit word is valid).
        uint32_t ClampParticleLook(ParticleLook& look);
    } // namespace Bgfx3D
} // namespace Dia
