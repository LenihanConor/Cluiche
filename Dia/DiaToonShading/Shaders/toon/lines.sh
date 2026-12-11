// toon/lines.sh - constant pixel width form lines and contours drawn from values. Include as #include <toon/lines.sh>.
// Fragment shader only: derivatives (fwidth) of the n.l value or the height are taken inside, so the inputs must vary
// continuously across the surface. Returns ink coverage in [0, 1]; the consumer mixes the ink colour by it.
// The CPU reference in Testing/LineReference.h reproduces this maths; parameter layout: LineParams.h. No world vocabulary.
#ifndef DIA_TOON_LINES_SH
#define DIA_TOON_LINES_SH

#include <toon/params.sh>

// Derivative magnitudes at or below this count as a flat value: no ink (no false lines).
#define TOON_LINE_FLAT_EPS 1e-7

struct LineParams
{
    float softness;
    float formLineBias;
    float contourOffset;
};

// Build LineParams from slot 0 of the consumer's `uniform vec4 u_toonLine[1];` (layout in LineParams.h):
//   LineParams p = toonLineParams(u_toonLine[0]);
LineParams toonLineParams(vec4 slot0)
{
    LineParams p;
    p.softness      = toonSlotFloat(slot0, 0);
    p.formLineBias  = toonSlotFloat(slot0, 1);
    p.contourOffset = toonSlotFloat(slot0, 2);
    return p;
}

// Coverage of a line widthPx wide at distPx pixels from its centre (same antialias ramp as toon/ink.sh).
float toonLineCoverage(float distPx, float widthPx, LineParams p)
{
    if (widthPx <= 0.0)
    {
        return 0.0;
    }
    float halfW = 0.5 * widthPx;
    float s = 0.5 * p.softness;
    return 1.0 - smoothstep(halfW - s, halfW + s, distPx);
}

// Ink where dot(normal, lightDir) crosses p.formLineBias (0 = the light terminator). Constant n.l gives exactly 0.
float toonFormLine(vec3 normal, vec3 lightDir, float widthPx, LineParams p)
{
    float d = dot(normal, lightDir) - p.formLineBias;
    float fw = fwidth(d);
    if (fw <= TOON_LINE_FLAT_EPS)
    {
        return 0.0;
    }
    return toonLineCoverage(abs(d) / fw, widthPx, p);
}

// Iso-lines of `height` at every multiple of `interval` (shifted by p.contourOffset). Flat height gives exactly 0.
float toonContour(float height, float interval, float widthPx, LineParams p)
{
    float fw = fwidth(height);
    if (interval <= 0.0 || fw <= TOON_LINE_FLAT_EPS)
    {
        return 0.0;
    }
    float h = height - p.contourOffset;
    float distH = abs(h - interval * floor(h / interval + 0.5));
    return toonLineCoverage(distH / fw, widthPx, p);
}

#endif // DIA_TOON_LINES_SH
