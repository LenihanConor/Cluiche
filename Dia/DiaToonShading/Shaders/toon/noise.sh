// toon/noise.sh - deterministic 2D noise for DiaToonShading. Include as #include <toon/noise.sh>.
// Integer (PCG) lattice hash, so values are identical on dx11, dx12 and vulkan (no fract(sin()) hash).
// Pure functions: every tunable is an argument, no uniforms are read. The CPU reference in
// Testing/NoiseReference.h reproduces this algorithm exactly and is the contract.
#ifndef DIA_TOON_NOISE_SH
#define DIA_TOON_NOISE_SH

// Compile-time octave ceiling: loops need constant bounds. The octaves argument early-outs.
#define TOON_FBM_MAX_OCTAVES 8

// PCG output hash of one 32-bit value.
uint toonPcg(uint v)
{
    uint state = v * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

// Hash of the lattice cell containing p (floor of each component). Returns [0, 1).
float toonHash(vec2 p)
{
    int ix = int(floor(p.x));
    int iy = int(floor(p.y));
    uint h = toonPcg(uint(ix) + toonPcg(uint(iy)));
    return float(h >> 8u) * (1.0 / 16777216.0);
}

// Smooth value noise in [0, 1]: quintic-faded bilinear blend of the four surrounding lattice hashes.
float toonValueNoise(vec2 p)
{
    vec2 cell = floor(p);
    vec2 f = p - cell;
    vec2 t = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float a = toonHash(cell);
    float b = toonHash(cell + vec2(1.0, 0.0));
    float c = toonHash(cell + vec2(0.0, 1.0));
    float d = toonHash(cell + vec2(1.0, 1.0));
    float ab = a + (b - a) * t.x;
    float cd = c + (d - c) * t.x;
    return ab + (cd - ab) * t.y;
}

// Fractal Brownian motion in [0, 1] (amplitude-normalised). octaves is clamped to TOON_FBM_MAX_OCTAVES;
// octaves <= 0 returns 0.5. One octave equals toonValueNoise(p).
float toonFbm(vec2 p, int octaves, float lacunarity, float gain)
{
    float sum = 0.0;
    float norm = 0.0;
    float amp = 1.0;
    for (int i = 0; i < TOON_FBM_MAX_OCTAVES; ++i)
    {
        if (i >= octaves)
        {
            break;
        }
        sum += amp * toonValueNoise(p);
        norm += amp;
        amp *= gain;
        p = p * lacunarity + vec2(31.7, 17.3);
    }
    if (norm <= 0.0)
    {
        return 0.5;
    }
    return sum / norm;
}

// Ridged multifractal-style noise in [0, 1]: each octave is 1 - |2n - 1| (sharp creases at n = 0.5),
// amplitude-normalised so the result stays in [0, 1]. octaves <= 0 returns 0.
float toonRidged(vec2 p, int octaves, float lacunarity, float gain)
{
    float sum = 0.0;
    float norm = 0.0;
    float amp = 1.0;
    for (int i = 0; i < TOON_FBM_MAX_OCTAVES; ++i)
    {
        if (i >= octaves)
        {
            break;
        }
        float n = toonValueNoise(p);
        sum += amp * (1.0 - abs(2.0 * n - 1.0));
        norm += amp;
        amp *= gain;
        p = p * lacunarity + vec2(31.7, 17.3);
    }
    if (norm <= 0.0)
    {
        return 0.0;
    }
    return clamp(sum / norm, 0.0, 1.0);
}

// Offsets the sample point p by fbm noise so the value-noise lattice does not show as straight edges:
// p + strength * (2 * (fbm(p + a), fbm(p + b)) - 1). The offsets a = (5.2, 1.3) and b = (1.7, 9.2) only decorrelate the
// two fbm lattices (they are not look values). strength 0 returns p exactly.
vec2 toonWarp(vec2 p, float strength, int octaves, float lacunarity, float gain)
{
    if (strength == 0.0)
    {
        return p;
    }
    vec2 w = vec2(toonFbm(p + vec2(5.2, 1.3), octaves, lacunarity, gain),
                  toonFbm(p + vec2(1.7, 9.2), octaves, lacunarity, gain));
    return p + strength * (2.0 * w - 1.0);
}

#endif // DIA_TOON_NOISE_SH
