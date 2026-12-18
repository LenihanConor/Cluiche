# Feature Spec: DiaBgfx3D Instanced Sprites (Feature B)

## Parent System
@docs/specs/applications/dia/systems/diabgfx3d/diabgfx3d.md (Amendment 2026-11-20)

**Gameplay Domains:** rendering
**Depends on:** Render Targets (A) only when a scene target is set; with none, sprites draw to the backbuffer
**Needed by:** DraoiHexWorldRender3D Map Props and Emitters; Particles (C) reuses the quad pipeline
**Research:** docs/research/tile_renderin_art_pipeline/summary.md
**Prototype:** `docs/research/tile_renderin_art_pipeline/lookdev/js/shaders.js` (`PROP_VS`, `PROP_FS`), `js/props.js` (atlas build, palette masks), `js/app.js` (`setPropAttribs`, instance buffers)

## Status
`Done` (2026-12-07; plan: instanced-sprites.plan.md, all 14 rows Done). Was `Approved` (2026-11-24, user, after spec review: palette-table flag, tweakable style with sidecar, no-sRGB atlas). Drafted 2026-11-20 from the approved prototype. **AD-001 signed off 2026-11-24 (user).** **Amended 2026-11-24 (tasks 10-14: `SwayParams` split, shared `InstanceBuffer`, pipeline layers, ground-aligned flag, direct-colour flag): AD-001 re-sign-off 2026-12-07 (user).**

## Summary

Draw thousands of camera-facing, upright sprites from an atlas in a handful of draw calls, each recoloured by its own palette.

- **Palette-masked atlas.** A sprite's pixels encode *which colour slot* they use, not a colour: red = primary, green = secondary, blue = accent, black = ink. Each instance supplies the three slot colours, so one pine sprite becomes forest, alpine or tundra, in every season, with no extra art.
- **Static and dynamic sets.** A static buffer (scattered props) is uploaded once. A per-frame transient buffer (clouds, fauna) is rebuilt every frame.
- **Two layers.** Cutout (alpha tested, depth written, drawn with the opaque scene) and translucent (blended, no depth write, drawn last).
- **Sway.** Fixed-frequency sway whose amplitude is set per instance and scaled by a gust value, with no frequency changes (TMAP-006).

Today `SpriteRenderer` (DiaBgfx, 2D) submits one draw per sprite and `MeshRenderer` is capped at 4,096 draws with no instancing. This feature adds the instanced path.

## Problem

- A Small world needs about 4,000 props, and Large several times that. One draw per prop is too slow, and `kMaxMeshDraws` is 4,096.
- Per-biome and per-season colour variants of the same art would multiply the asset count. Palette masking removes that.
- Props need to stand upright on a tilted, rolling heightfield and face the camera.

## Goals

1. `SpriteAtlas`: a grid atlas of palette-masked sprites, loaded from a PNG, uploaded with a full mip chain.
2. `SpriteInstance` (compact, fixed layout) and two submission paths: static (`SetStaticInstances`) and per-frame (`SubmitDynamic`).
3. A `SpriteInstanceRenderer` in DiaBgfx3D with cutout and translucent layers and correct depth behaviour against the scene.
4. Palette decode and ink in the fragment shader; fixed-frequency sway in the vertex shader; optional gust texture.
5. Billboards that stay upright with a tilt-dependent lean toward the camera.

## Non-Goals

- Sorting translucent sprites by depth. v1 draws them unsorted with depth test and no depth write; the map's translucent use (clouds, haze puffs) tolerates it.
- Skeletal animation, or animated atlas frames. Motion is sway plus whatever the game does by moving instances.
- Lighting, shadows or normal maps on sprites.
- Culling. The caller supplies only the instances to draw (DraoiHexWorldRender3D culls by chunk).

## Design

```cpp
namespace Dia::Bgfx3D {
    struct SpriteInstance {                 // 48 bytes (bgfx instance stride must be a multiple of 16)
        float    x, y, z;                    // foot position, world
        float    scale;                      // world units tall
        uint16_t atlasIndex;                 // cell in the atlas grid
        uint16_t flags;                      // bit0 rigid (no sway), bit1 flipX, bit2 usePaletteTable
        float    phaseSeed;                  // 0..1: sway phase, aux value
        uint32_t primary, secondary, accent; // RGBA8 palette slots; with bit2, `primary` is a palette-table index and the other two are ignored
        uint32_t reserved[3];                // padding to 48, zero; spare for per-instance rotation or tint
    };
    // Palette table: N entries of 3 x RGBA8, set by the caller (for example class x season). Changing it recolours
    // every instance that uses it with no instance re-upload (DraoiHexWorldRender3D stores class ids, not colours).
    // class SpriteInstanceRenderer { void SetPaletteTable(const uint32_t* rgba3PerEntry, uint32_t entryCount); }
    enum class SpriteLayer : uint8_t { Cutout, Translucent };

    struct SpriteAtlasDesc { uint16_t cols, rows; uint16_t cellPx; };
    class SpriteAtlas { bool LoadFromPng(const char* assetPath, const SpriteAtlasDesc&); /* uploads with mips */ };

    struct SpriteStyle {
        uint32_t inkColour = 0xFF20242A; float alpha = 1.0f;
        float swayFreq = 1.6f, swayBaseAmp = 0.0f, swayGustAmp = 0.0f;
        float swayPhaseScale = 40.0f, swayFalloffPower = 2.0f;   // formerly literals in the sway formula
        float uprightBlend = 0.35f;          // lean toward world-up when the camera tilts
        float cutoff = 0.5f;
    };

    class SpriteInstanceRenderer {
    public:
        bool SetStaticInstances(SpriteLayer, const SpriteInstance*, uint32_t count);   // replaces; count <= kMaxInstances
        void SubmitDynamic(SpriteLayer, const SpriteInstance*, uint32_t count);        // this frame only
        void SetGustTexture(unsigned short textureIdx, const float worldToUV[4]);      // optional; r channel = gust
        void Draw(const Camera3D&, const SpriteAtlas&, const SpriteStyle&, float timeSeconds);
    };
    static constexpr uint32_t kMaxInstances = 65536;
}
```

- **Billboard.** A unit quad (width 1, height 1, foot at bottom centre) expanded as `foot + right × x·scale + up × y·scale`. `right` is the camera right vector; `up` is `normalize(mix(cameraUp, worldUp, uprightBlend))`, so props stand up on slopes yet face the viewer.
- **Palette decode.** `m = texel.rgb` (the mask); `ink = clamp(1 − (m.r + m.g + m.b), 0, 1)`; `colour = primary·m.r + secondary·m.g + accent·m.b`; `final = mix(colour, ink, ink)`; alpha from the texel alpha.
- **Atlas mips.** The atlas is uploaded with a generated mip chain (bimg), because the mask must filter correctly when sprites are small. Premultiplied alpha is *not* used, and the atlas is uploaded **without sRGB decode** (no `BGFX_TEXTURE_SRGB`): the mask channels are data, not colour, and must average linearly in the mips.
- **Sway.** `x offset = sin(time × swayFreq + phaseSeed × swayPhaseScale) × (swayBaseAmp + gust × swayGustAmp) × y^swayFalloffPower`, skipped when the rigid flag is set. The frequency is one fixed value for all instances, so a changing gust only changes amplitude.
- **Tweakable style.** `SpriteStyle` is a plain struct (no new DiaAttribute dependency) with a DiaValueSchema sidecar of ranges and defaults shipped with DiaBgfx3D. A consumer binds it with `ParamBinding` from its own `AttributeSet` and passes it to `Draw` each frame (DraoiHexWorldRender3D does this for its live-tweakable style). No look number lives in the shaders.
- **Depth.** Cutout draws with depth test and depth write, after the mesh pass in the scene target. Translucent draws with test and no write, after cutout and before the post pass.
- **Instancing.** Static sets live in a `bgfx` vertex buffer used as instance data; dynamic sets use `allocInstanceDataBuffer` (transient). D3D11 hardware instancing.

## Acceptance Criteria

1. **Layout.** `sizeof(SpriteInstance) == 48` (a multiple of 16, required by bgfx instance data), offsets as specified, the first 36 bytes unchanged (static assert).
2. **Limits.** `SetStaticInstances` with `count > kMaxInstances` returns false, logs a warning and leaves the previous set; a null pointer with a nonzero count returns false.
3. **Draw count.** Drawing N static instances and M dynamic instances in one layer submits at most 2 draws for that layer, however large N and M are (counter exposed for tests).
4. **Atlas indexing.** `atlasIndex` maps to cell `(i % cols, i / cols)`. A test atlas of solid-colour cells renders the matching cell for several indices; an index ≥ cols × rows draws nothing and logs once.
5. **Palette decode.** A test sprite with pure red, green, blue and black regions and three palette colours renders those colours in those regions (pixel check within 2/255), and black regions render as the ink colour.
6. **Same sprite, different palettes.** Two instances of one sprite with different palettes render different colours with the same silhouette (identical alpha coverage).
7. **Upright and facing.** With a 55° tilted camera, a sprite's base stays at its foot position and its top is screen-up within 20° of the camera up; at `uprightBlend = 1` it is world-up exactly.
8. **Cutout and depth.** A cutout sprite behind a mesh is hidden by it; in front it hides it; texels below `cutoff` write no depth.
9. **Translucent.** A translucent instance blends with what is behind it (alpha 0.5 gives the mean) and does not write depth, so an opaque draw after it is not occluded by its quad.
10. **Sway.** Rigid instances do not move; flexible instances move at a fixed frequency, and changing the gust amplitude at runtime changes displacement only, with no phase jump (the displacement at time t is continuous when gust changes between frames, checked numerically).
11. **Dynamic reuse.** Submitting dynamic instances every frame for 1,000 frames leaks nothing and stays within the transient buffer limits (a submit that cannot allocate logs a warning and skips the draw, never asserts).
12. **Atlas mips.** The atlas has a full mip chain and a minified sprite (drawn at 1/8 size) still shows its colour regions without shimmering (mask channels average, not alias).
13. **Observability.** Metrics `bgfx.sprites_drawn` and `bgfx.sprite_draws`; a profile scope per layer; log channel `BGFX`.
14. **Palette table.** An instance with `usePaletteTable` takes its three colours from table entry `primary`; changing the table recolours it on the next draw with no instance upload (counter); an index outside the table draws the ink colour and logs once; instances without the flag are unaffected.
15. **Atlas is linear.** A mask atlas sampled at mip 0 and at a minified mip decodes red, green and blue regions to the same slot shares (no gamma shift beyond 2/255).
16. **Tweakable style.** Every `SpriteStyle` field has a sidecar range and default; out-of-range values are clamped with one warning; changing `swayPhaseScale` or `swayFalloffPower` changes the sway on the next frame with no rebuild.
17. **Ground-aligned (amendment 2026-11-24).** A `groundAligned` instance over a flat plane covers a circle of diameter `scale` in world space (pixel check from a top-down camera); on a gentle slope it is not hidden by the terrain at the default bias; it never sways (task 13).
18. **Direct colour (amendment 2026-11-24).** A `directColour` instance of a test sprite renders its texel colours unchanged (within 2/255) with tint white, and multiplied by `primary` otherwise; black texels stay black (no ink substitution); a masked and a direct-colour instance of different cells in one atlas draw correctly in the same draw call (draw counter unchanged) (task 14).

## Binding Decisions

| ID | Decision | How this feature complies |
|---|---|---|
| TMAP-006 | No boil or frequency-varying sway on props | Fixed `swayFreq`; AC 10 |
| RB-006 | No backend types in DiaGraphics public surface | Renderer, atlas and instance types live in DiaBgfx3D |
| AD-001 | Engine API changes need sign-off | Signed off 2026-11-24 |
| PD-004 | No STL in public APIs | Raw pointers and counts |
| RB-001 | bgfx abstraction | Instanced draws via bgfx |

## Resolved Design Questions (2026-12-07, user)

1. **Atlas source.** The `SpriteAtlas` loader lives in DiaBgfx3D. The SVG to atlas builder is a DiaCLI handler specced separately. B's tests use a hand-made atlas.
2. **Per-instance depth bias.** None for upright sprites in v1; add only if an E2E shows low-tilt clipping. Ground-aligned sprites have their own bias (task 13).
3. **Translucent sorting.** Unsorted in v1. A per-layer sort key is a shared later extension with Feature F.
4. **Direct-colour gamma.** Keep the non-sRGB atlas for v1; a separate sRGB atlas for painted art is a later option.

5. **Instance size (2026-12-07, user).** bgfx requires an instance stride that is a multiple of 16 (`bgfx.h`, `allocInstanceDataBuffer`), so the 36-byte record does not work. `SpriteInstance` is padded to 48 bytes with `reserved[3]`; AC 1 and the struct comment are updated. Found by Feature B task 11 (`InstanceBuffer::Init` rejects other strides).

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | `SpriteInstance`, layouts, limits, static buffer | AC 1, 2 | Not Started | sonnet | |
| 2 | `SpriteAtlas` load + mip chain | AC 4, 12 | Not Started | sonnet | |
| 3 | Shaders: billboard, palette decode, sway; cook entries | AC 5, 6, 7, 10 | Not Started | sonnet | |
| 4 | Renderer: cutout and translucent layers, depth state | AC 8, 9 | Not Started | sonnet | |
| 5 | Dynamic instances (transient buffer) | AC 3, 11 | Not Started | sonnet | |
| 6 | Gust texture binding | AC 10 | Not Started | sonnet | |
| 7 | Metrics, profile, docs | AC 13 | Not Started | haiku | |
| 8 | Palette table (`usePaletteTable`, `SetPaletteTable`) | AC 14, 15 | Not Started | sonnet | |
| 9 | `SpriteStyle` sidecar and clamping | AC 16 | Not Started | haiku | |
| 10 | Amendment 2026-11-24: split sway out of `SpriteStyle` into an optional `SwayParams` (`swayFreq`, `swayBaseAmp`, `swayGustAmp`, `swayPhaseScale`, `swayFalloffPower`, `uprightBlend` stays in `SpriteStyle`); a sprite set with no `SwayParams` has no sway cost. Own sidecar | AC 10, 16 re-run | Not Started | sonnet | non-vegetation sprites (units, decals) need no sway |
| 11 | Amendment 2026-11-24: extract the instance-buffer code (static vertex buffer, transient `allocInstanceDataBuffer`, limits, draw counters) into a shared `InstanceBuffer` helper used by this feature, Particles (C) and Instanced Meshes (G) | AC 2, 3, 11 unchanged | Not Started | sonnet | do with task 1 |
| 12 | Amendment 2026-11-24: draw into the named layers (cutout, translucent, decal) from the pipeline file (Feature F) | AC 8, 9 | Not Started | sonnet | after F task 2 |
| 13 | Amendment 2026-11-24: `flags` bit3 `groundAligned`: the quad lies flat on the world XY plane at the foot position (centred, not foot-at-bottom), rotated by `phaseSeed × 2π`, with a small view-space depth bias (a `SpriteStyle` field with a sidecar range), drawn in the `decal` layer. For blob shadows under a sprite dragon, selection rings and flat markers. AC: a ground-aligned instance over a flat plane covers a circle of diameter `scale` in world space (pixel check from a top-down camera); on a gentle slope it is not hidden by the terrain at the default bias; it never sways | new AC 17 | Not Started | sonnet | the dragon is a 2D sprite (user 2026-11-24); upright billboards cannot be shadows |
| 14 | Amendment 2026-11-24: `flags` bit4 `directColour`: the texel RGB is the final colour (no palette decode, no ink from black); `primary` is an RGBA8 tint multiplier (0xFFFFFFFF = none) and `secondary`/`accent` are ignored; `usePaletteTable` is ignored when set. Mixed in the same atlas and the same draw as masked sprites. For painted art: the dragon, tokens, icons | new AC 18 | Not Started | sonnet | same shader, one branch on the flag |

**Amendment 2026-11-24, use guidance:** `SpriteRenderer` (DiaBgfx) is the 2D path (UI, 2D games, one texture per sprite). `SpriteInstanceRenderer` is for many world-space billboards in a 3D scene.
