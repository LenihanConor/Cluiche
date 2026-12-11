$input a_position, i_data0, i_data1, i_data2
$output v_texcoord0, v_color0, v_paletteSecondary, v_paletteAccent

// Instanced Sprites vertex shader (Feature B). Mirrors Dia/DiaBgfx3D/SpriteMath.cpp exactly;
// the CPU reference is the unit-tested twin of this file. No look number is a literal here.
//
// Vertex input: a_position = unit-quad corner, x in [-0.5, 0.5] (foot at bottom centre),
// y in [0, 1] (0 = foot, 1 = top). UV is derived: u = x + 0.5, v = 1 - y (atlas origin top-left).
//
// Instance record (SpriteInstance, 48 bytes) = three vec4 lanes (16 B each), a straight copy:
//   i_data0 = (x, y, z, scale)                  foot position (world) and world units tall
//   i_data1 = (atlasIndex|flags<<16, phaseSeed, primary, secondary)
//             lane.x holds two uint16 in one 32-bit word: atlasIndex = low 16 bits, flags = high
//             16 bits (little-endian, matches the struct). Unpacked with floatBitsToUint
//             (bgfx_shader.sh maps it to asuint on HLSL; native in GLSL/SPIR-V), which is
//             portable across dx11, dx12 and vulkan. primary/secondary are RGBA8 words, same unpack.
//   i_data2 = (accent, reserved0, reserved1, reserved2)
//   RGBA8 word: r = bits 0-7, g = 8-15, b = 16-23, a = 24-31 (ABGR as a little-endian uint32).
//   flags: bit0 rigid, bit1 flipX, bit2 usePaletteTable (task 8), bit3 groundAligned (task 13),
//          bit4 directColour (task 14).
//
// Uniforms (all vec4 unless noted; set per frame by the renderer, task 4):
//   u_spriteCamRight = (camera right xyz, 0)
//   u_spriteCamUp    = (camera up xyz, 0)
//   u_spriteWorldUp  = (world up xyz, groundDepthBias)   bias: world units toward the camera, groundAligned only
//   u_spriteSway0    = (time, swayFreq, swayBaseAmp, swayGustAmp)
//   u_spriteSway1    = (swayPhaseScale, swayFalloffPower, swayMode, uprightBlend)
//                      swayMode: 0 = Draw had no SwayParams (sway0.yzw/sway1.xy are 0, sway and gust skipped),
//                      1 = sway, 2 = sway + gust texture bound
//   u_spriteAtlas    = (cols, rows, cutoff, alpha)      cutoff/alpha are read by the fragment shader
//   u_spriteInk      = (ink rgba, 0..1)                  fragment shader
//   u_spriteGust     = (scaleX, scaleY, offsetX, offsetY): foot (world x, z) -> gust uv
//   u_spritePalette  = (entryCount, 0, 0, 0)             palette table, see below
//   s_spriteGust     = sampler stage 1, gust in the r channel; read here by vertex texture fetch
// swayMode 2 needs SpriteInstanceRenderer::SetGustTexture to be set and a SwayParams passed to Draw;
// otherwise gust = 0 and sway uses swayBaseAmp only. Sway frequency is one fixed value, so a changing gust
// only changes amplitude (TMAP-006).

#include <bgfx_shader.sh>

SAMPLER2D(s_spriteGust, 1);
uniform vec4 u_spriteGust;

// Palette table (task 8): u_spritePalette.x = entry count (0 = none); s_spritePalette = stage 2,
// 3 x 256 RGBA8, point sampled (rows = entries, columns = primary/secondary/accent). The row count is the
// texture height kMaxPaletteEntries in SpriteInstanceRenderer.h.
SAMPLER2D(s_spritePalette, 2);
uniform vec4 u_spritePalette;
uniform vec4 u_spriteInk;
#define kPaletteTextureRows 256

uniform vec4 u_spriteCamRight;
uniform vec4 u_spriteCamUp;
uniform vec4 u_spriteWorldUp;
uniform vec4 u_spriteSway0;
uniform vec4 u_spriteSway1;
uniform vec4 u_spriteAtlas;

vec4 unpackRgba8(float lane)
{
    uint bits = floatBitsToUint(lane);
    return vec4(float(bits & 0xFFu),
                float((bits >> 8u) & 0xFFu),
                float((bits >> 16u) & 0xFFu),
                float((bits >> 24u) & 0xFFu)) * (1.0 / 255.0);
}

void main()
{
    uint packedIdxFlags = floatBitsToUint(i_data1.x);
    uint atlasIndex = packedIdxFlags & 0xFFFFu;
    uint flags      = packedIdxFlags >> 16u;
    bool rigid = (flags & 1u) != 0u;
    bool flipX = (flags & 2u) != 0u;
    bool groundAligned = (flags & 8u) != 0u;

    vec3 foot   = i_data0.xyz;
    float scale = i_data0.w;
    float phaseSeed = i_data1.y;

    vec3 right = u_spriteCamRight.xyz;
    vec3 up    = normalize(mix(u_spriteCamUp.xyz, u_spriteWorldUp.xyz, u_spriteSway1.w));

    float qx = a_position.x;
    float qy = a_position.y;

    float sway = 0.0;
    // u_spriteSway1.z = sway mode: 0 = no SwayParams (skip all sway maths and the gust sample), >0.5 = sway.
    if (!rigid && !groundAligned && u_spriteSway1.z > 0.5)
    {
        float gust = 0.0;
        if (u_spriteSway1.z > 1.5)
        {
            vec2 gustUv = foot.xz * u_spriteGust.xy + u_spriteGust.zw;
            gust = texture2DLod(s_spriteGust, gustUv, 0.0).r;
        }
        float amp = u_spriteSway0.z + gust * u_spriteSway0.w;
        sway = sin(u_spriteSway0.x * u_spriteSway0.y + phaseSeed * u_spriteSway1.x) * amp * pow(qy, u_spriteSway1.y);
    }

    vec3 worldPos = foot + right * ((qx + sway) * scale) + up * (qy * scale);
    if (groundAligned)
    {
        // Flat on the xz ground plane, centred on the foot, rotated about world up by phaseSeed * 2pi, never
        // swaying, then pulled toward the camera by u_spriteWorldUp.w world units (groundDepthBias) so it is not
        // z-fought by terrain. back = cross(right, up) = -forward (view rows are right, up, -forward).
        float ang = phaseSeed * 6.28318530718;
        float ca = cos(ang);
        float sa = sin(ang);
        float lx = qx * scale;
        float lz = (qy - 0.5) * scale;
        vec3 back = cross(u_spriteCamRight.xyz, u_spriteCamUp.xyz);
        worldPos = vec3(foot.x + lx * ca + lz * sa, foot.y, foot.z - lx * sa + lz * ca) + back * u_spriteWorldUp.w;
    }
    gl_Position = mul(u_viewProj, vec4(worldPos, 1.0));

    float cols = u_spriteAtlas.x;
    float rows = u_spriteAtlas.y;
    // Unknown atlas index (>= cols*rows): park every vertex outside the clip volume so the instance
    // draws nothing. The renderer logs the condition once on the CPU side (SpriteInstanceRenderer::Draw).
    if (float(atlasIndex) >= cols * rows) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); }
    float cell = float(atlasIndex);
    float col  = cell - floor(cell / cols) * cols;
    float row  = floor(cell / cols);
    float u = qx + 0.5;
    if (flipX) { u = 1.0 - u; }
    float v = 1.0 - qy;
    v_texcoord0 = vec2((col + u) / cols, (row + v) / rows);

    v_color0 = unpackRgba8(i_data1.z);
    v_paletteSecondary = unpackRgba8(i_data1.w);
    v_paletteAccent = unpackRgba8(i_data2.x);

    // usePaletteTable (flag bit2): primary is the table index; secondary/accent are ignored. The table
    // is a 3 x N point-sampled texture (u = slot, v = entry). An index >= entryCount (or no table)
    // resolves all three slots to the ink colour. Mirrors SpriteMath.cpp ResolvePaletteSlots.
    bool directColour = (flags & 16u) != 0u;
    if ((flags & 4u) != 0u && !directColour)
    {
        uint palIndex = floatBitsToUint(i_data1.z);
        float entries = u_spritePalette.x;
        if (float(palIndex) >= entries)
        {
            v_color0 = u_spriteInk;
            v_paletteSecondary = u_spriteInk;
            v_paletteAccent = u_spriteInk;
        }
        else
        {
            float pv = (float(palIndex) + 0.5) / float(kPaletteTextureRows);
            v_color0 = texture2DLod(s_spritePalette, vec2(0.5 / 3.0, pv), 0.0);
            v_paletteSecondary = texture2DLod(s_spritePalette, vec2(1.5 / 3.0, pv), 0.0);
            v_paletteAccent = texture2DLod(s_spritePalette, vec2(2.5 / 3.0, pv), 0.0);
        }
    }

    // directColour (flag bit4, task 14): v_color0 is the RGBA8 tint; the fragment shader reads the flag from
    // v_paletteSecondary.a (unused otherwise, since secondary.a never feeds the decode): 1 = direct, 0 = masked.
    v_paletteSecondary.a = directColour ? 1.0 : 0.0;
}
