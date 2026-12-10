// toon/light.sh - toon light ramp, normal from a gradient, and slope factor. Include as #include <toon/light.sh>.
// Inputs are plain normals / gradients / values (no world vocabulary). "Up" is +z of the normal's frame.
// Light is a direction parameter (no dynamic lights, no shadows). The CPU reference in Testing/LightReference.h
// reproduces this maths line for line; parameter layout: LightParams.h.
#ifndef DIA_TOON_LIGHT_SH
#define DIA_TOON_LIGHT_SH

#include <toon/params.sh>

// Degrees to radians (a mathematical constant, not a look value).
#define TOON_LIGHT_DEG2RAD 0.017453292519943295

struct LightParams
{
    float bandCount;
    float banding;
    float slopeMax;
};

// Build LightParams from slot 0 of the consumer's `uniform vec4 u_toonLight[1];` (layout in LightParams.h):
//   LightParams p = toonLightParams(u_toonLight[0]);
LightParams toonLightParams(vec4 slot0)
{
    LightParams p;
    p.bandCount = toonSlotFloat(slot0, 0);
    p.banding   = toonSlotFloat(slot0, 1);
    p.slopeMax  = toonSlotFloat(slot0, 2);
    return p;
}

// Unit vector, or +z when v has no length.
vec3 toonLightSafeNormalize(vec3 v)
{
    float len = length(v);
    if (len <= 1e-12)
    {
        return vec3(0.0, 0.0, 1.0);
    }
    return v / len;
}

// Diffuse light quantised into bandCount bands (band value at the band centre), mixed with smooth Lambert by banding
// (0 smooth, 1 hard bands). normal and lightDir need not be unit length. lightDir points from the surface to the light.
float toonRamp(vec3 normal, vec3 lightDir, LightParams p)
{
    vec3 n = toonLightSafeNormalize(normal);
    vec3 l = toonLightSafeNormalize(lightDir);
    float d = clamp(dot(n, l), 0.0, 1.0);
    float bands = max(floor(p.bandCount + 0.5), 1.0);
    float band = min(floor(d * bands), bands - 1.0);
    float q = (band + 0.5) / bands;
    float banding = clamp(p.banding, 0.0, 1.0);
    return d * (1.0 - banding) + q * banding;   // exact q at banding 1
}

// Unit normal of the surface z = height whose screen/uv gradient is `gradient` (d height / d x, d height / d y),
// heights scaled by heightScale: normalize(-gx * s, -gy * s, 1).
vec3 toonNormalFromGradient(vec2 gradient, float heightScale)
{
    return normalize(vec3(-gradient.x * heightScale, -gradient.y * heightScale, 1.0));
}

// 0 on flat ground (normal along +z) rising linearly with the tilt angle to 1 at p.slopeMax degrees (and beyond).
float toonSlope(vec3 normal, LightParams p)
{
    vec3 n = toonLightSafeNormalize(normal);
    float angle = acos(clamp(n.z, -1.0, 1.0));
    return clamp(angle / (max(p.slopeMax, 1e-4) * TOON_LIGHT_DEG2RAD), 0.0, 1.0);
}

struct ShadowParams
{
    vec3  colour;
    float tint;
    float lift;
};

// Build ShadowParams from the consumer's `uniform vec4 u_toonShadow[2];` (layout in ShadowParams.h):
//   ShadowParams p = toonShadowParams(u_toonShadow[0], u_toonShadow[1]);
ShadowParams toonShadowParams(vec4 slot0, vec4 slot1)
{
    ShadowParams p;
    p.colour = vec3(toonSlotFloat(slot0, 0), toonSlotFloat(slot0, 1), toonSlotFloat(slot0, 2));
    p.tint   = toonSlotFloat(slot0, 3);
    p.lift   = toonSlotFloat(slot1, 0);
    return p;
}

// Colour multiplier for a light value `lit` in [0, 1]: the dark side is lifted toward full light by p.lift (an ambient
// floor) and tinted toward p.colour by p.tint, scaled by how dark it is. At tint 0 and lift 0 (the defaults) it is
// exactly vec3(lit).
vec3 toonShadowTint(float lit, ShadowParams p)
{
    float shade = lit + (1.0 - lit) * p.lift;
    return shade * mix(vec3(1.0, 1.0, 1.0), p.colour, p.tint * (1.0 - lit));
}

#endif // DIA_TOON_LIGHT_SH
