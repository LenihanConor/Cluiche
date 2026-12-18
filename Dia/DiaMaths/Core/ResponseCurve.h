#pragma once

#include <DiaCore/Json/external/json/json.h>

namespace Dia
{
    namespace Maths
    {
        enum class CurveShape
        {
            kLinear,
            kQuadratic,
            kExponential,
            kLogistic,
            kSine,
            kStep,
            kBell
        };

        // Maps a normalised float input [0,1] to a score [0,1].
        // Additional parameters (exponent, k, steepness, threshold) are curve-specific.
        // When invert is true, output = 1.0f - computed_output.
        class ResponseCurve
        {
        public:
            ResponseCurve();

            // Evaluate the curve at normalised input [0,1]. Output clamped to [0,1].
            float Evaluate(float normalisedInput) const;

            // JSON format: { "shape": "quadratic", "exponent": 2.0, "invert": false }
            static ResponseCurve LoadFromJson(const Json::Value& node);

            // Direct construction without JSON. Unused members are zeroed per shape;
            // bell width is clamped to at least 0.001. For bell, p is the centre.
            static ResponseCurve FromParts(CurveShape shape, float p, float w, bool invert);

            CurveShape GetShape() const;
            float GetParam() const;
            float GetWidth() const;
            bool GetInvert() const;

        private:
            CurveShape mShape;
            float mParam;    // exponent / k / steepness / threshold (curve-specific)
            float mWidth;    // bell std-dev (input units); 0 for other shapes
            bool  mInvert;
        };

    } // namespace Maths
} // namespace Dia
