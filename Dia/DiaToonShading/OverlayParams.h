#pragma once

// Parameters of the toon masked-overlay technique (toon/overlay.sh: toonOverlay). Every field is a tweakable
// attribute; the sidecar Testing/Data/overlay_params.schema.json owns the range and default of each (a test asserts
// the struct defaults agree). No world vocabulary (TOON-001).
//
// Uniform layout (kSlotCount = 2 vec4 slots, u_toonOverlay[2]; overlay.sh toonOverlayParams(u_toonOverlay[0], u_toonOverlay[1])):
//   slot 0: x = mode (0 replace colour, 1 tint, 2 emissive), y = threshold (effective mask at which coverage starts),
//           z = falloff (width of the soft edge in effective-mask units; 0 = hard step), w = strength (0..1 scale of the overlay)
//   slot 1: x = weightA (how much biasA adds to the mask), y = weightB (same for biasB), z,w = reserved (0)

#include <cstdint>

#include <DiaToonShading/ToonParams.h>

namespace Dia::ToonShading
{
    struct OverlayParams
    {
        static constexpr uint32_t kSlotCount = 2;

        static constexpr float kModeReplace = 0.0f;
        static constexpr float kModeTint = 1.0f;
        static constexpr float kModeEmissive = 2.0f;

        // Mirror the sidecar defaults (a test asserts they agree). Strength 0 makes the default the identity.
        float mode      = kModeReplace;
        float threshold = 0.5f;
        float falloff   = 0.1f;
        float strength  = 0.0f;
        float weightA   = 0.0f;
        float weightB   = 0.0f;

        static void Bind(Dia::Attribute::ParamBinding<OverlayParams>& b)
        {
            using Dia::Core::StringCRC;
            b.Bind(StringCRC("overlay.mode"), &OverlayParams::mode);
            b.Bind(StringCRC("overlay.threshold"), &OverlayParams::threshold);
            b.Bind(StringCRC("overlay.falloff"), &OverlayParams::falloff);
            b.Bind(StringCRC("overlay.strength"), &OverlayParams::strength);
            b.Bind(StringCRC("overlay.weightA"), &OverlayParams::weightA);
            b.Bind(StringCRC("overlay.weightB"), &OverlayParams::weightB);
        }

        void Pack(SlotWriter& out) const
        {
            out.Float(0, 0, mode);
            out.Float(0, 1, threshold);
            out.Float(0, 2, falloff);
            out.Float(0, 3, strength);
            out.Float(1, 0, weightA);
            out.Float(1, 1, weightB);
        }
    };
}
