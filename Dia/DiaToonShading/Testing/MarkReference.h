#pragma once

// CPU reference of Shaders/toon/marks.sh. Same maths line for line; this is the contract the shader is checked
// against. Header-only.

#include <algorithm>
#include <cmath>

#include <DiaToonShading/MarkParams.h>
#include <DiaToonShading/Testing/NoiseReference.h>

namespace Dia::ToonShading::Reference
{
    constexpr int kToonMarkTicks = 0;
    constexpr int kToonMarkDots = 1;
    constexpr int kToonMarkStrokes = 2;
    constexpr int kToonMarkSpecks = 3;
    constexpr int kToonMarkVeins = 4;
    constexpr float kToonMarksDeg2Rad = 0.017453292519943295f;

    inline float ToonMarksClamp01(float v) { return std::min(std::max(v, 0.0f), 1.0f); }

    inline float ToonMarksCapsule(float fx, float fy, float dx, float dy, float halfLen, float cellSize, float px, float lineWidthPx)
    {
        const float t = std::min(std::max(fx * dx + fy * dy, -halfLen), halfLen);
        const float ox = fx - dx * t, oy = fy - dy * t;
        const float dist = std::sqrt(ox * ox + oy * oy) * cellSize;
        return ToonMarksClamp01(lineWidthPx * 0.5f + 0.5f - dist / px);
    }

    inline float ToonMarks(float wx, float wy, float markId, float density, float pixelScale, const MarkParams& p)
    {
        const float px = std::max(pixelScale, 1e-4f);
        const float s = std::max(p.cellSize, 1e-6f);
        const float cellPx = s / px;
        if (cellPx <= p.minCellPx)
        {
            return 0.0f;
        }
        const float span = std::max(p.fullCellPx - p.minCellPx, 1e-4f);
        float lod = ToonMarksClamp01((cellPx - p.minCellPx) / span);
        lod = lod * lod * (3.0f - 2.0f * lod);
        const float d = ToonMarksClamp01(density);
        const int id = static_cast<int>(std::floor(markId + 0.5f));
        const float gx = wx / s, gy = wy / s;
        if (id == kToonMarkVeins)
        {
            const float n = ToonValueNoise(gx + p.seed, gy + p.seed);
            const float w = d * p.veinWidth;
            const float cov = ToonMarksClamp01((w - std::fabs(n - 0.5f)) / std::max(p.veinSoftness, 1e-4f));
            return cov * lod;
        }
        if (id < kToonMarkTicks || id > kToonMarkSpecks)
        {
            return 0.0f;
        }
        const float cx = std::floor(gx), cy = std::floor(gy);
        float fx = (gx - cx) - 0.5f, fy = (gy - cy) - 0.5f;
        const float sx = cx + p.seed, sy = cy + p.seed;
        const float r = ToonHash(sx, sy);
        if (r >= d)
        {
            return 0.0f;
        }
        const float jx = ToonHash(sx + 3.0f, sy + 7.0f);
        const float jy = ToonHash(sx + 11.0f, sy + 5.0f);
        fx -= (jx - 0.5f) * p.positionJitter;
        fy -= (jy - 0.5f) * p.positionJitter;
        const float a = (p.angle + (ToonHash(sx + 19.0f, sy + 13.0f) - 0.5f) * 2.0f * p.angleJitter) * kToonMarksDeg2Rad;
        const float dx = std::sin(a), dy = std::cos(a);
        float cov = 0.0f;
        if (id == kToonMarkTicks)
        {
            cov = ToonMarksCapsule(fx, fy, dx, dy, p.tickLength, s, px, p.lineWidthPx);
        }
        else if (id == kToonMarkStrokes)
        {
            cov = ToonMarksCapsule(fx, fy, dx, dy, p.strokeLength, s, px, p.lineWidthPx);
        }
        else if (id == kToonMarkDots)
        {
            const float len = std::sqrt(fx * fx + fy * fy);
            cov = ToonMarksClamp01((p.dotRadius * s - len * s) / px + 0.5f);
        }
        else
        {
            const float len = std::sqrt(fx * fx + fy * fy);
            cov = ToonMarksClamp01(p.speckRadiusPx + 0.5f - len * s / px);
        }
        return cov * lod;
    }
}
