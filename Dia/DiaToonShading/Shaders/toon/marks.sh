// toon/marks.sh - procedural marks (ticks, dots, strokes, specks, veins) chosen by id and density. Include as
// #include <toon/marks.sh>. Returns coverage 0..1. No world vocabulary. The CPU reference in Testing/MarkReference.h
// reproduces this maths line for line; parameter layout: MarkParams.h.
#ifndef DIA_TOON_MARKS_SH
#define DIA_TOON_MARKS_SH

#include <toon/params.sh>
#include <toon/noise.sh>

// Mark ids (passed as float).
#define TOON_MARK_TICKS   0
#define TOON_MARK_DOTS    1
#define TOON_MARK_STROKES 2
#define TOON_MARK_SPECKS  3
#define TOON_MARK_VEINS   4

// Degrees to radians (a mathematical constant, not a look value).
#define TOON_MARKS_DEG2RAD 0.017453292519943295

struct MarkParams
{
    float cellSize;
    float positionJitter;
    float angle;
    float angleJitter;
    float tickLength;
    float strokeLength;
    float dotRadius;
    float speckRadiusPx;
    float lineWidthPx;
    float veinWidth;
    float veinSoftness;
    float minCellPx;
    float fullCellPx;
    float seed;
};

// Build MarkParams from the consumer's `uniform vec4 u_toonMarks[4];` (layout in MarkParams.h).
MarkParams toonMarkParams(vec4 s0, vec4 s1, vec4 s2, vec4 s3)
{
    MarkParams p;
    p.cellSize       = toonSlotFloat(s0, 0);
    p.positionJitter = toonSlotFloat(s0, 1);
    p.angle          = toonSlotFloat(s0, 2);
    p.angleJitter    = toonSlotFloat(s0, 3);
    p.tickLength     = toonSlotFloat(s1, 0);
    p.strokeLength   = toonSlotFloat(s1, 1);
    p.dotRadius      = toonSlotFloat(s1, 2);
    p.speckRadiusPx  = toonSlotFloat(s1, 3);
    p.lineWidthPx    = toonSlotFloat(s2, 0);
    p.veinWidth      = toonSlotFloat(s2, 1);
    p.veinSoftness   = toonSlotFloat(s2, 2);
    p.minCellPx      = toonSlotFloat(s2, 3);
    p.fullCellPx     = toonSlotFloat(s3, 0);
    p.seed           = toonSlotFloat(s3, 1);
    return p;
}

// Coverage of a capsule from the origin, half length halfLen along unit direction d, at offset f (cell units).
float toonMarksCapsule(vec2 f, vec2 d, float halfLen, float cellSize, float px, float lineWidthPx)
{
    float t = clamp(dot(f, d), -halfLen, halfLen);
    float dist = length(f - d * t) * cellSize;
    return clamp(lineWidthPx * 0.5 + 0.5 - dist / px, 0.0, 1.0);
}

// Procedural mark coverage 0..1 at worldUv. markId: 0 ticks, 1 dots, 2 strokes, 3 specks, 4 veins (others draw
// nothing). density 0..1: the share of cells holding a mark (veins: scales the crease width). pixelScale: world
// units per screen pixel; marks fade out as a cell shrinks below minCellPx and are full at fullCellPx.
float toonMarks(vec2 worldUv, float markId, float density, float pixelScale, MarkParams p)
{
    float px = max(pixelScale, 1e-4);
    float s = max(p.cellSize, 1e-6);
    float cellPx = s / px;
    if (cellPx <= p.minCellPx)
    {
        return 0.0;
    }
    float span = max(p.fullCellPx - p.minCellPx, 1e-4);
    float lod = clamp((cellPx - p.minCellPx) / span, 0.0, 1.0);
    lod = lod * lod * (3.0 - 2.0 * lod);
    float d = clamp(density, 0.0, 1.0);
    int id = int(floor(markId + 0.5));
    vec2 g = worldUv / s;
    if (id == TOON_MARK_VEINS)
    {
        float n = toonValueNoise(g + vec2(p.seed, p.seed));
        float w = d * p.veinWidth;
        float cov = clamp((w - abs(n - 0.5)) / max(p.veinSoftness, 1e-4), 0.0, 1.0);
        return cov * lod;
    }
    if (id < TOON_MARK_TICKS || id > TOON_MARK_SPECKS)
    {
        return 0.0;
    }
    vec2 cell = floor(g);
    vec2 f = fract(g) - vec2(0.5, 0.5);
    vec2 sd = vec2(p.seed, p.seed);
    float r = toonHash(cell + sd);
    if (r >= d)
    {
        return 0.0;
    }
    vec2 jit = vec2(toonHash(cell + sd + vec2(3.0, 7.0)), toonHash(cell + sd + vec2(11.0, 5.0)));
    f -= (jit - vec2(0.5, 0.5)) * p.positionJitter;
    float a = (p.angle + (toonHash(cell + sd + vec2(19.0, 13.0)) - 0.5) * 2.0 * p.angleJitter) * TOON_MARKS_DEG2RAD;
    vec2 dir = vec2(sin(a), cos(a));
    float cov = 0.0;
    if (id == TOON_MARK_TICKS)
    {
        cov = toonMarksCapsule(f, dir, p.tickLength, s, px, p.lineWidthPx);
    }
    else if (id == TOON_MARK_STROKES)
    {
        cov = toonMarksCapsule(f, dir, p.strokeLength, s, px, p.lineWidthPx);
    }
    else if (id == TOON_MARK_DOTS)
    {
        cov = clamp((p.dotRadius * s - length(f) * s) / px + 0.5, 0.0, 1.0);
    }
    else
    {
        cov = clamp(p.speckRadiusPx + 0.5 - length(f) * s / px, 0.0, 1.0);
    }
    return cov * lod;
}

#endif // DIA_TOON_MARKS_SH
