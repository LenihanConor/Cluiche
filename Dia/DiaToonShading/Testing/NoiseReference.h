#pragma once

// CPU reference of Shaders/toon/noise.sh. Same algorithm, same constants: this is the contract the
// shader is checked against. Header-only; no engine dependencies.

#include <cmath>
#include <cstdint>

namespace Dia::ToonShading::Reference
{
    constexpr int kToonFbmMaxOctaves = 8;

    inline uint32_t ToonPcg(uint32_t v)
    {
        const uint32_t state = v * 747796405u + 2891336453u;
        const uint32_t word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
        return (word >> 22u) ^ word;
    }

    // Hash of the lattice cell containing (x, y). Returns [0, 1).
    inline float ToonHash(float x, float y)
    {
        const int32_t ix = static_cast<int32_t>(std::floor(x));
        const int32_t iy = static_cast<int32_t>(std::floor(y));
        const uint32_t h = ToonPcg(static_cast<uint32_t>(ix) + ToonPcg(static_cast<uint32_t>(iy)));
        return static_cast<float>(h >> 8u) * (1.0f / 16777216.0f);
    }

    inline float ToonValueNoise(float x, float y)
    {
        const float cx = std::floor(x), cy = std::floor(y);
        const float fx = x - cx, fy = y - cy;
        const float tx = fx * fx * fx * (fx * (fx * 6.0f - 15.0f) + 10.0f);
        const float ty = fy * fy * fy * (fy * (fy * 6.0f - 15.0f) + 10.0f);
        const float a = ToonHash(cx, cy);
        const float b = ToonHash(cx + 1.0f, cy);
        const float c = ToonHash(cx, cy + 1.0f);
        const float d = ToonHash(cx + 1.0f, cy + 1.0f);
        const float ab = a + (b - a) * tx;
        const float cd = c + (d - c) * tx;
        return ab + (cd - ab) * ty;
    }

    inline float ToonFbm(float x, float y, int octaves, float lacunarity, float gain)
    {
        float sum = 0.0f, norm = 0.0f, amp = 1.0f;
        for (int i = 0; i < kToonFbmMaxOctaves; ++i)
        {
            if (i >= octaves)
            {
                break;
            }
            sum += amp * ToonValueNoise(x, y);
            norm += amp;
            amp *= gain;
            x = x * lacunarity + 31.7f;
            y = y * lacunarity + 17.3f;
        }
        if (norm <= 0.0f)
        {
            return 0.5f;
        }
        return sum / norm;
    }

    inline float ToonRidged(float x, float y, int octaves, float lacunarity, float gain)
    {
        float sum = 0.0f, norm = 0.0f, amp = 1.0f;
        for (int i = 0; i < kToonFbmMaxOctaves; ++i)
        {
            if (i >= octaves)
            {
                break;
            }
            const float n = ToonValueNoise(x, y);
            sum += amp * (1.0f - std::fabs(2.0f * n - 1.0f));
            norm += amp;
            amp *= gain;
            x = x * lacunarity + 31.7f;
            y = y * lacunarity + 17.3f;
        }
        if (norm <= 0.0f)
        {
            return 0.0f;
        }
        const float r = sum / norm;
        return r < 0.0f ? 0.0f : (r > 1.0f ? 1.0f : r);
    }


    struct ToonWarpPoint { float x, y; };

    // Mirrors toonWarp: p + strength * (2 * (fbm(p + a), fbm(p + b)) - 1); strength 0 returns p exactly.
    inline ToonWarpPoint ToonWarp(float x, float y, float strength, int octaves, float lacunarity, float gain)
    {
        if (strength == 0.0f)
        {
            return { x, y };
        }
        const float wx = ToonFbm(x + 5.2f, y + 1.3f, octaves, lacunarity, gain);
        const float wy = ToonFbm(x + 1.7f, y + 9.2f, octaves, lacunarity, gain);
        return { x + strength * (2.0f * wx - 1.0f), y + strength * (2.0f * wy - 1.0f) };
    }
}
