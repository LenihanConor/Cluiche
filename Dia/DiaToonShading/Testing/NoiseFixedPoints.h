#pragma once

// Fixed point set with expected noise values, generated once from the algorithm in NoiseReference.h
// (independent double-precision evaluation). Shared by the CPU unit tests and the later dx11 readback
// check of toon/noise.sh (AC 2: match within 1e-4). fbm/ridged use kNoiseFixed* parameters.

namespace Dia::ToonShading::Reference
{
    struct NoiseFixedPoint
    {
        float x, y;
        float hash;   // toonHash(vec2(x, y))
        float value;  // toonValueNoise
        float fbm;    // toonFbm(p, kNoiseFixedOctaves, kNoiseFixedLacunarity, kNoiseFixedGain)
        float ridged; // toonRidged(p, same parameters)
    };

    constexpr int kNoiseFixedOctaves = 4;
    constexpr float kNoiseFixedLacunarity = 2.0f;
    constexpr float kNoiseFixedGain = 0.5f;

    constexpr NoiseFixedPoint kNoiseFixedPoints[] = {
        { 0.0f, 0.0f, 0.190399349f, 0.190399349f, 0.260025459f, 0.440815691f },
        { 0.5f, 0.5f, 0.190399349f, 0.540883794f, 0.449060108f, 0.698474192f },
        { 1.25f, 3.75f, 0.647668362f, 0.340803442f, 0.36201711f, 0.59781656f },
        { -2.3f, 4.1f, 0.848940432f, 0.967702947f, 0.60225439f, 0.206742493f },
        { 10.7f, -5.2f, 0.786119044f, 0.43816564f, 0.578014738f, 0.671955302f },
        { 123.456f, 78.9f, 0.771121383f, 0.543431474f, 0.525243958f, 0.830723892f },
        { -0.001f, 0.001f, 0.511707425f, 0.190399359f, 0.260382534f, 0.44155397f },
        { 3.0f, 3.0f, 0.0517411232f, 0.0517411232f, 0.337303227f, 0.346093562f },
        { -17.5f, -17.5f, 0.875416517f, 0.621773973f, 0.517667071f, 0.70889277f },
        { 0.999f, 0.001f, 0.190399349f, 0.368698181f, 0.398894159f, 0.721615258f },
        { 42.42f, -13.37f, 0.155392647f, 0.674605423f, 0.602585667f, 0.741494913f },
        { 1000.25f, 2000.75f, 0.991045356f, 0.190443729f, 0.29388156f, 0.436377655f },
    };
}
