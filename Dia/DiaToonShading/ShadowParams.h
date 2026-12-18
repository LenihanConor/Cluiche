#pragma once

// Parameters of the toon shadow-tint technique (toon/light.sh: toonShadowTint). Every field is a tweakable attribute;
// the sidecar Testing/Data/shadow_params.schema.json owns the range and default of each (a test asserts the struct
// defaults agree). No world vocabulary (TOON-001).
//
// Uniform layout (kSlotCount = 2 vec4 slots, u_toonShadow[2]; light.sh toonShadowParams(u_toonShadow[0], u_toonShadow[1])):
//   slot 0: x,y,z = colour (the tint of the dark side, 0..1 per channel), w = tint (0 = none .. 1 = full shadow colour)
//   slot 1: x = lift (0 = the dark side stays dark .. 1 = the dark side is lifted to full light), y,z,w = reserved (0)

#include <cstdint>

#include <DiaToonShading/ToonParams.h>

namespace Dia::ToonShading
{
    struct ShadowParams
    {
        static constexpr uint32_t kSlotCount = 2;

        // Mirror the sidecar defaults (a test asserts they agree). Tint 0 and lift 0 are neutral: the light ramp is
        // returned unchanged (the colour is unused at tint 0).
        float colourR = 0.45f;
        float colourG = 0.52f;
        float colourB = 0.75f;
        float tint    = 0.0f;
        float lift    = 0.0f;

        static void Bind(Dia::Attribute::ParamBinding<ShadowParams>& b)
        {
            using Dia::Core::StringCRC;
            b.Bind(StringCRC("shadow.colourR"), &ShadowParams::colourR);
            b.Bind(StringCRC("shadow.colourG"), &ShadowParams::colourG);
            b.Bind(StringCRC("shadow.colourB"), &ShadowParams::colourB);
            b.Bind(StringCRC("shadow.tint"), &ShadowParams::tint);
            b.Bind(StringCRC("shadow.lift"), &ShadowParams::lift);
        }

        void Pack(SlotWriter& out) const
        {
            out.Float(0, 0, colourR);
            out.Float(0, 1, colourG);
            out.Float(0, 2, colourB);
            out.Float(0, 3, tint);
            out.Float(1, 0, lift);
        }
    };
}
