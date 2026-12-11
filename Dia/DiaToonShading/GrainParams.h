#pragma once

// Parameters of the toon paper-grain technique (toon/grain.sh: toonGrain). Every field is a tweakable attribute; the
// sidecar Testing/Data/grain_params.schema.json owns the range and default of each (a test asserts the struct defaults
// agree). No world vocabulary (TOON-001).
//
// Uniform layout (kSlotCount = 1 vec4 slot, u_toonGrain; grain.sh toonGrainParams(u_toonGrain)):
//   slot 0: x = strength (0..1; the grain offset is bounded by +/- strength / 2; 0 = identity), y = cellsPerUv (grain cells
//           per screen uv unit), z = seed (offsets the lattice; the same seed gives the same grain), w = reserved (0)

#include <cstdint>

#include <DiaToonShading/ToonParams.h>

namespace Dia::ToonShading
{
    struct GrainParams
    {
        static constexpr uint32_t kSlotCount = 1;

        // Mirror the sidecar defaults (a test asserts they agree). Strength 0 makes the default the identity.
        float strength   = 0.0f;
        float cellsPerUv = 512.0f;
        float seed       = 0.0f;

        static void Bind(Dia::Attribute::ParamBinding<GrainParams>& b)
        {
            using Dia::Core::StringCRC;
            b.Bind(StringCRC("grain.strength"), &GrainParams::strength);
            b.Bind(StringCRC("grain.cellsPerUv"), &GrainParams::cellsPerUv);
            b.Bind(StringCRC("grain.seed"), &GrainParams::seed);
        }

        void Pack(SlotWriter& out) const
        {
            out.Float(0, 0, strength);
            out.Float(0, 1, cellsPerUv);
            out.Float(0, 2, seed);
        }
    };
}
