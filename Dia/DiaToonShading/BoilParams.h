#pragma once

// Parameters of the toon line boil (toon/boil.sh: toonBoilOffset). Every field is a tweakable attribute; the sidecar
// Testing/Data/boil_params.schema.json owns the range and default of each (a test asserts the struct defaults agree).
// Boil is off by default (TOON-005). No world vocabulary (TOON-001).
//
// Uniform layout (kSlotCount = 1 vec4 slot, u_toonBoil[1] in the consumer shader; boil.sh toonBoilParams(u_toonBoil[0])):
//   slot 0: x = on (0 or 1), y = amplitude (offset magnitude in noise-uv units), z = frequency (noise cells per uv unit),
//           w = unused

#include <cstdint>

#include <DiaToonShading/ToonParams.h>

namespace Dia::ToonShading
{
    struct BoilParams
    {
        static constexpr uint32_t kSlotCount = 1;

        // Mirror the sidecar defaults (a test asserts they agree).
        bool  on        = false;
        float amplitude = 0.01f;
        float frequency = 6.0f;

        static void Bind(Dia::Attribute::ParamBinding<BoilParams>& b)
        {
            using Dia::Core::StringCRC;
            b.Bind(StringCRC("boil.on"), &BoilParams::on);
            b.Bind(StringCRC("boil.amplitude"), &BoilParams::amplitude);
            b.Bind(StringCRC("boil.frequency"), &BoilParams::frequency);
        }

        void Pack(SlotWriter& out) const
        {
            out.Bool(0, 0, on);
            out.Float(0, 1, amplitude);
            out.Float(0, 2, frequency);
        }
    };
}
