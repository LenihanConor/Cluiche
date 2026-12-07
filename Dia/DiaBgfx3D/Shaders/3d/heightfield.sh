// heightfield.sh - vertex include of the chunked heightfield (DiaBgfx3D Feature E). The CPU twin is
// DisplacedHeight / DisplacedPosition / DisplacedNormal in HeightfieldMesh.cpp (unit tested), and HeightAt
// for the sampling. Keep them in step. No look number is a literal here: every tunable is a uniform.
//
// AXIS CONVENTION: y-down world, NEGATIVE Z UP. The grid lies in the xy plane; height h displaces to
// z = -heightScale * h.
//
// Uniforms (all vec4, set per draw by HeightfieldMesh::Draw):
//   u_heightParams = (heightScale, texelsPerUnit, texWidth, texHeight)
//   u_heightChunk  = (chunk origin x, chunk origin y, extent x, extent y)   vertex world xy =
//                    min(origin + local xy, extent), so the last row/column lands on the extent
//   u_heightFlat   = (flat mode 0/1, flat z, 0, 0). Flat mode (the horizon skirt) skips the height texture:
//                    z = flat z (= -skirtHeight, negative z is up) and the normal is straight up. The skirt's
//                    vertices are world positions with u_heightChunk = (0, 0, huge, huge). The skirt is FLAT on
//                    purpose: it is never displaced by the texture's edge values.
//   s_heightMap    = sampler stage 0, height in the r channel, clamp-to-edge, linear filtering
//
// Sampling matches HeightAt: u = x * texelsPerUnit / texWidth, texel centres at (i + 0.5) / texelsPerUnit.
// Inside the field the two agree. Past the field edge the GPU clamps to the edge texel while HeightAt
// returns 0 (the mesh never extends past the extent it was built for).
//
// Vertex texture fetch: texture2DLod (explicit level, no derivatives in a vertex shader).

uniform vec4 u_heightParams;
uniform vec4 u_heightChunk;
uniform vec4 u_heightFlat;
SAMPLER2D(s_heightMap, 0);

float heightfieldSample(vec2 worldXY)
{
    vec2 uv = worldXY * u_heightParams.y / u_heightParams.zw;
    return texture2DLod(s_heightMap, uv, 0.0).r;
}

// World xy of a grid vertex from its chunk-local xy (a_position.xy).
vec2 heightfieldWorldXY(vec2 localXY)
{
    return min(u_heightChunk.xy + localXY, u_heightChunk.zw);
}

// Displaced world position (z negative up).
vec3 heightfieldDisplace(vec2 worldXY)
{
    if (u_heightFlat.x > 0.5)
    {
        return vec3(worldXY, u_heightFlat.y);
    }
    return vec3(worldXY, -u_heightParams.x * heightfieldSample(worldXY));
}

// Up-facing unit normal from central differences one texel either side:
// normalize(-s * dh/dx, -s * dh/dy, -1).
vec3 heightfieldNormal(vec2 worldXY)
{
    if (u_heightFlat.x > 0.5)
    {
        return vec3(0.0, 0.0, -1.0);
    }
    float d = 1.0 / u_heightParams.y;
    float hx = (heightfieldSample(worldXY + vec2(d, 0.0)) - heightfieldSample(worldXY - vec2(d, 0.0))) / (2.0 * d);
    float hy = (heightfieldSample(worldXY + vec2(0.0, d)) - heightfieldSample(worldXY - vec2(0.0, d))) / (2.0 * d);
    return normalize(vec3(-u_heightParams.x * hx, -u_heightParams.x * hy, -1.0));
}
