# Feature Spec: Shadow Tint, Warped Noise and Palette by Value

## Parent System
@docs/specs/applications/dia/systems/diatoonshading/diatoonshading.md

**Gameplay Domains:** rendering
**Depends on:** Shader Library Foundation (F1), Light and Hatch (F3), Colour and Surface (F4), E2E Showcase (proving ground)

## Status
`Approved` (2026-12-10, user: "Approve as proposed"). Three techniques first built in the ToonShading showcase stage (commit 3bf60159f) move into the library so any consumer (the V-1 3D map is the expected second one) can use them.

## Summary

Three small additions to DiaToonShading, each with neutral defaults so no existing golden changes:

1. **Shadow tint.** `toonShadowTint` lifts the dark side of the light ramp toward full light (an ambient floor) and tints it toward a shadow colour, instead of only darkening. New `ShadowParams` group.
2. **Warped noise.** `toonWarp` offsets a sample point by low-octave fbm so the value-noise lattice does not show as straight edges.
3. **Palette by value.** `toonPaletteByValue` picks the primary, secondary and accent slots by any scalar (height, slope, moisture) with the existing `PaletteParams` thresholds, alongside the noise-driven `toonPaletteSlots`.

## Design

- **`ShadowParams`** (`Dia/DiaToonShading/ShadowParams.h`, sidecar `Testing/Data/shadow_params.schema.json`), keys `shadow.colourR/G/B`, `shadow.tint`, `shadow.lift`. Defaults neutral: tint 0, lift 0 (colour default mid-cool, unused at tint 0). Packs into 2 vec4 slots: slot 0 = (colour.rgb, tint), slot 1 = (lift, 0, 0, 0). `light.sh` gains `toonShadowParams(slot0, slot1)` and `vec3 toonShadowTint(float lit, ShadowParams p)` returning a colour multiplier: `(lit + (1 - lit) * lift) * mix(1, colour, tint * (1 - lit))`. At the neutral defaults it returns `vec3(lit)`.
- **`toonWarp`** (`noise.sh`): `vec2 toonWarp(vec2 p, float strength, int octaves, float lacunarity, float gain)` returns `p + strength * (2 * vec2(fbm(p + a), fbm(p + b)) - 1)`. `a` and `b` are fixed lattice-decorrelation offsets inside the library (not look values). Strength 0 returns `p` exactly. Arguments only, following `toonFbm`; no parameter group.
- **`toonPaletteByValue`** (`palette.sh`): `vec3 toonPaletteByValue(vec3 primary, vec3 secondary, vec3 accent, float value, PaletteParams p)`: primary, secondary where `value` passes `secondaryThreshold`, accent where it passes `accentThreshold`, edges by `edgeSoftness` (same `toonPaletteBand` as `toonPaletteSlots`). At the default thresholds (1) it returns `primary`.
- Each function gets a C++ reference in `Testing/` mirroring the shader maths (as `LightReference.h`, `NoiseReference.h`, `PaletteReference.h` do) and a golden through `ToonGoldenHarness`.
- **Stage switch-over.** The ToonShading stage calls the three library functions; its `stage.shadowR/G/B`, `stage.shadowTint`, `stage.shadowLift` become the library `shadow.*` group (sidecar copy plus the existing drift test, look pack `look_shadow.json` keeps the current look). Water, sea level, warp strength and the height-palette blend stay stage attributes. The stage golden must not change beyond the flip allowance.

## Acceptance Criteria

1. `ShadowParams` struct defaults match its sidecar (test), and it binds and packs every key.
2. `toonShadowTint` at the neutral defaults returns `lit` exactly (reference test and golden); with tint and lift set it matches the C++ reference.
3. `toonWarp` at strength 0 returns `p` exactly; otherwise it matches the C++ reference.
4. `toonPaletteByValue` at the default thresholds returns `primary`; across a value ramp it matches the C++ reference.
5. All existing DiaToonShading goldens and reference tests still pass unchanged.
6. The three new shader functions cook for dx11, dx12 and vulkan with no warnings.
7. The ToonShading stage uses the library functions; its E2E scenario passes against the current golden (within the flip allowance).
8. No world vocabulary in any new name (TOON-001).

## Binding Decisions

| ID | Decision | How this feature complies |
|---|---|---|
| TOON-001 | No world vocabulary | "value", "shadow", "warp"; no terrain or water names in the library |
| TOON-003 | Includes plus parameter groups | Plain include functions and one parameter group |
| TOON-006 | Every parameter live-tweakable | `shadow.*` sidecar; warp and value inputs are caller arguments |

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Library: `ShadowParams` + sidecar + `toonShadowTint`, `toonWarp`, `toonPaletteByValue`, C++ references, reference tests, goldens | AC 1-6, 8 | Not Started | sonnet | Neutral defaults; existing goldens unchanged |
| 2 | Stage switch-over to the library functions and the `shadow.*` group | AC 7 | Not Started | sonnet | Golden unchanged within the flip allowance |
