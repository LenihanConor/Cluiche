# Feature Spec: DiaBgfx3D Render Pipeline (Feature F)

## Parent System
@docs/specs/applications/dia/systems/diabgfx3d/diabgfx3d.md (Amendment 2026-11-24)

**Gameplay Domains:** rendering
**Depends on:** Render Targets (A). Consumed by Instanced Sprites (B), Particles (C), Post-Process Stack (D), Heightfield Mesh (E), Instanced Meshes (G).
**Research:** docs/research/tile_renderin_art_pipeline/summary.md

## Status
`Done` (2026-12-07). Built and verified 2026-12-07; plan: render-pipeline.plan.md. Approved 2026-12-07. Written 2026-11-24 from the user's review decisions: layer order and pass order are data, and every DiaBgfx3D feature uses it. ODQs resolved and AD-001 signed off 2026-12-07 (see Binding Decisions and Resolved Design Questions).

## Summary

One small data file says **what draws in which order**. It replaces view ids and draw order hardcoded in each renderer, so a game can reorder layers or swap a post pass without touching engine code.

It is a linear ordered list, **not a render graph**: no dependency solving, no resource aliasing, no automatic barriers.

## Problem

- `Canvas3D` fixes view ids (0 clear, 1 shadow, 2 mesh, 3 debug, 4–7 UI, 8 CellField). Features A–E and G each need a place in that order, and today each would invent its own.
- Translucent sprites, particles and mesh water all need a defined relative order (Feature B and C both said "unsorted translucent").
- A game that wants different post effects, or none, has no data-driven way to say so.

## Goals

1. **Layers.** An ordered list of named layers. Defaults: `shadow`, `opaque`, `decal`, `cutout`, `particles`, `translucent`, `post`, `debug3d`, `ui`. Features submit into a layer by name. The default order matches DraoiHexWorldRender3D Map Assembly (props, then particles, then translucent sprites over them, then post). `decal` holds ground-aligned sprites (blob shadows, selection rings) after the terrain and before upright props.
2. **Passes.** An ordered list of full-screen passes in the `post` layer, each naming a shader program, its inputs (`scene.colour`, `scene.depth`, `prev`) and an optional parameter set.
3. **One file, loaded and live-reloadable**, with a built-in default so a game with no file renders as today.
4. **Tweakable.** Pass parameters are plain structs held by the pipeline and uploaded as uniforms every frame. The application binds them to an `AttributeSet` through `ParamBinding` and pushes them in (amended 2026-12-07, see Resolved Design Questions 5).
5. **Existing behaviour unchanged.** With no pipeline file and no scene target, view ids and output are identical to now.

## Non-Goals

- Render-graph features: dependency analysis, transient resource aliasing, async compute.
- Per-object sorting inside a layer (v1 draws in submission order; see ODQ 1).
- Runtime shader compilation. Shaders are cooked; the file refers to cooked programs.
- A cook-time shader fuser (fusing a pass's include list into one fragment shader). Possible v2.

## Design

```jsonc
// <game>.renderpipeline.json
{
  "layers": ["shadow", "opaque", "decal", "cutout", "particles", "translucent", "post", "debug3d", "ui"],
  "sceneTarget": { "hdr": false, "sampleDepth": true },
  "passes": [
    { "id": "composite", "program": "post/composite", "inputs": ["scene.colour", "scene.depth"], "params": "composite" }
  ]
}
```

```cpp
namespace Dia::Bgfx3D {
    class RenderPipeline {
    public:
        bool LoadFromFile(const char* assetPath);   // false + log on a bad file; keeps the previous pipeline
        void SetDefault();
        uint8_t ViewIdForLayer(Dia::Core::StringCRC layer) const;   // renderers call this once per frame
        void Draw(Canvas3D&, const Camera3D&, float timeSeconds);   // runs the post passes after the scene layers
        bool SetPassEnabled(Dia::Core::StringCRC passId, bool enabled);
    };
}
```

- **Built on existing Dia capability, nothing new for loading or reload:** the file is read with DiaCore Json; pass parameters are plain structs (`PostCompositeParams` etc.) set through `SetPassParams`; the application owns the `ParameterFile`, DiaValueSchema sidecar and `ParamBinding` (DiaAttribute sits in `assets/core` since the 2026-12-14 retag, so DiaBgfx3D could use it, but pass parameters stay plain structs); live reload uses `FileWatcher` (DiaCore).
- Every renderer already takes its view id in its constructor (`MeshRenderer`, `ShadowRenderer`, `DebugGeometry3DRenderer`); only `Canvas3D` hardcodes the ids. The pipeline replaces those constants. Layers map to bgfx view ids through `setViewOrder`, so reordering needs no renderer change.
- **Who decides what.** The pipeline owns *order*. A consumer owns *whether* it submits (DraoiHexWorldRender3D's `layers.*` toggles stay and simply skip submission).
- The scene target comes from Feature A; layers before `post` render into it, `post` reads it, `debug3d` and `ui` draw on the backbuffer.
- Unknown layer names in a renderer's request log once and fall back to `opaque`; unknown pass programs fail the load.

## Acceptance Criteria

1. **Default unchanged.** With no file, view ids, order and output match the current `Canvas3D` (existing golden tests pass).
1a. **Default order.** The default layer order equals the DraoiHexWorldRender3D Map Assembly order (AC 4 there passes against the default pipeline).
2. **Reorder.** Swapping `particles` and `translucent` in the file changes draw order with no code change (captured test).
3. **Bad file.** Invalid JSON, an unknown program or a duplicate layer name fails the load, logs the reason and keeps the previous pipeline.
4. **Pass control.** A pass can be disabled and re-enabled at runtime; disabled with no other passes gives the scene colour unchanged.
5. **Params bind.** A pass parameter changed through its `AttributeSet` takes effect next frame with no reload.
6. **Reload.** Editing the file at run time swaps the pipeline on the next frame with no leak (resource counters equal).
7. **Lookup cost.** `ViewIdForLayer` is O(1) after load (checked by call count, no hashing per draw).
8. **Observability.** Log channel `BGFX`; profile scope per pass; metric `bgfx.pipeline_passes`.

**Amendment 2026-12-08 (Feature D, post-process stack):** the reserved program `post/stack` lists the Feature D composite in the pipeline file. The loader accepts it and `BuildPostPlan` skips it (`PostProcessStack` is the executor, not `PostPassRunner`). `RenderPipeline::IsPostStackEnabled()` is true when no stack pass is listed, otherwise while at least one listed stack pass is enabled; the caller checks it before `PostProcessStack::Draw`.

## Binding Decisions

| ID | Decision | How this feature complies |
|---|---|---|
| RB-001 | bgfx abstraction | Views and framebuffers through bgfx |
| RB-006 | No backend types in DiaGraphics public surface | Pipeline lives in DiaBgfx3D |
| AD-001 | Engine API changes need sign-off | Signed off 2026-12-07 (`RenderPipeline`, `Canvas3D` view ids moving to it) |
| PD-004 | No STL in public APIs | StringCRC ids, raw arrays |

## Resolved Design Questions (2026-12-07)

1. **Sorting inside translucent.** v1 is submission order. A per-layer camera-distance sort key is the later extension point.
2. **File placement.** Standalone file, not in `.diaapp`. The manifest describes how the app runs (PUs, modules, stages, channels); the pipeline is art-direction content that live-reloads, has a sidecar, and is shared across many per-stage manifests. The stage or module creating `Canvas3D` names it by asset path; no reference means the built-in default.
3. **Pass inputs.** v1 accepts only `scene.colour`, `scene.depth` and `prev`. Each pass declares a list of named inputs resolved by name; an unknown input fails the load. New input kinds (e.g. a mask texture from Feature A) are added later as new names in the resolver with no file-format change. No speculative inputs now.
4. **Build order.** Task 2 (in-code default layer map) lands first so B, C, D, E and G build against named layers while the loader finishes.
5. **Param binding layer (2026-12-07, user).** `ParamBinding`/`ParameterFile`/`AttributeSet` are DiaAttribute (`domain/gameplay/core`); DiaBgfx3D is `domain/visual/core` and `dia check arch` forbids the cross-domain dependency. Decision: DiaBgfx3D has no DiaAttribute dependency. Dia holds plain per-pass param structs, `RenderPipeline::SetPassParams(setName, params)`, and `PostPassRunner` uploads them each frame (AC 5 next frame, no reload). The application owns the file, sidecar and `ParamBinding` and pushes snapshots each frame. A pass's `params` name must resolve to a declared set or the load fails. If several games repeat the binding code, a bridge module above both layers is the follow-up.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Pipeline file schema, loader, default pipeline | AC 1, 3 | Not Started | sonnet | |
| 2 | Layer → view id mapping; migrate `Canvas3D` renderers onto it | AC 1, 1a, 2, 7 | Not Started | sonnet | land the in-code default first (ODQ 4) so B/C/D/E can build against named layers |
| 3 | Pass list, scene-target wiring, enable/disable | AC 4 | Not Started | sonnet | needs Feature A |
| 4 | Pass param structs + `SetPassParams` + per-frame uniform upload (application binds via `ParamBinding`); live reload (`FileWatcher`) | AC 5, 6 | Not Started | sonnet | amended 2026-12-07 (RDQ 5); no DiaAttribute dependency |
| 5 | Metrics, profile, module docs | AC 8 | Not Started | haiku | |
