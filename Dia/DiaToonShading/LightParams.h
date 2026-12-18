#pragma once

// Parameters of the toon light techniques (toon/light.sh: toonRamp, toonSlope). Every field is a tweakable attribute;
// the sidecar Testing/Data/light_params.schema.json owns the range and default of each (a test asserts the struct
// defaults agree). No world vocabulary (TOON-001).
//
// Uniform layout (kSlotCount = 1 vec4 slot, u_toonLight[1] in the consumer shader; light.sh toonLightParams(u_toonLight[0])):
//   slot 0: x = bandCount (whole bands, as float), y = banding (0 smooth Lambert .. 1 hard bands),
//           z = slopeMax (tilt angle from +z in DEGREES at which toonSlope reaches 1; always > 0), w = reserved (0)

#include <cstdint>

#include <DiaToonShading/ToonParams.h>

namespace Dia::ToonShading
{
    struct LightParams
    {
        static constexpr uint32_t kSlotCount = 1;

        // Mirror the sidecar defaults (a test asserts they agree).
        int32_t bandCount = 3;
        float   banding   = 1.0f;
        float   slopeMax  = 45.0f;

        static void Bind(Dia::Attribute::ParamBinding<LightParams>& b)
        {
            using Dia::Core::StringCRC;
            b.Bind(StringCRC("light.bandCount"), &LightParams::bandCount);
            b.Bind(StringCRC("light.banding"), &LightParams::banding);
            b.Bind(StringCRC("light.slopeMax"), &LightParams::slopeMax);
        }

        void Pack(SlotWriter& out) const
        {
            out.Int(0, 0, bandCount);
            out.Float(0, 1, banding);
            out.Float(0, 2, slopeMax);
        }
    };
}
