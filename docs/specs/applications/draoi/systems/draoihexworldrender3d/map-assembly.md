# Feature Spec: DraoiHexWorldRender3D Map Assembly

## Parent System
@docs/specs/applications/draoi/systems/draoihexworldrender3d/draoihexworldrender3d.md

**Gameplay Domains:** rendering
**Depends on:** Features 1–3; DiaBgfx3D Features A (render targets) and D (post-process stack)
**Research:** docs/research/tile_renderin_art_pipeline/summary.md
**Prototype:** `docs/research/tile_renderin_art_pipeline/lookdev/js/app.js` (frame loop, draw order, state defaults)

## Status
`Approved` (2026-11-24, user, after spec review: live-tweakable style via `AttributeSet`, no `boilFrame` argument, render-thread ownership, optional renderers, `heightScaleFactor`). Drafted 2026-11-23. **Was DiaTerrainMap3D Feature 4 Module, Presentation and Tooling (Draft 2026-11-20, Open Design Questions 4–6 added 2026-11-22).** Draoi packages are plain libraries (TMAP-011), so it is split:
- **Kept here (library):** the `HexWorldRenderer3D` facade, versioned uploads, draw order, layer toggles, data-view switch, post settings hand-off, picking helpers, bake-state query, logs, profile scopes and metrics.
- **Moved to CoW Strategic Map Feature 4 (@docs/specs/applications/cow/systems/strategicmap/module-and-camera.md):** the module, the stream contract and snapshot types, bake jobs and commit timing, all DiaAPI commands, presets, the capture command, the map camera, the health reporter, selection routing, markers and regions, and the World Generation Data | Map view switch (the old Open Design Questions 1, 3, 4, 5 and 6).

## Summary

`HexWorldRenderer3D` is the single object a game's render-side module owns to get a hex map on screen. It holds Features 1–3 and hands DiaBgfx3D its work in the right order each frame. It never reads sim state, registers commands or touches streams: the game calls it with plain data.

## Goals

1. **Facade.** `HexWorldRenderer3D` owns `HexTerrainSurface`, the hex terrain material, `PropScatter`, the dynamic sprite layers and the particle density fields. Its references to the DiaBgfx3D sprite renderer, particle system and post stack come from the caller. **Each renderer pointer may be null and its layer is then skipped**, so the first visible map (surface and material, Features 1 and 2) needs neither Feature 3 nor DiaBgfx3D B, C or D; props, sprites, particles and post light up as those land.
2. **World lifecycle.** `SetWorld` builds the heightfield, textures and scatter from a committed bake. `ApplyRebake(changedRect, changedCells)` uploads the rectangle and rescatters those cells. A new world releases the old resources.
3. **Versioned channel uploads.** `UpdateChannel` and `UpdateCustomSlots` take a version, and an unchanged version is a no-op (counted). A Condition change rescatters affected cells. Weather and Events changes refresh the particle density.
4. **Draw order.** Skirt → terrain → props (cutout) → particles → translucent sprites → post (DiaBgfx3D D, settings from the style) → caller's UI.
5. **Toggles and data views** as style fields (`layers.*`, `dataView`). Switching never rebuilds the world.
5c. **DiaBgfx3D parameters come from the style.** `Draw` snapshots `SpriteStyle`, `ParticleKindParams` and `CompositeParams` from the style `AttributeSet` with `ParamBinding` each frame and hands them to the Dia renderers; the post `wobbleHz` and sprite palette table (class × season, from `HexWorldVisuals`) are set the same way, so Props never bakes colours and the post wobble needs no caller clock.
5a. **Live-tweakable style (TOON-006, TMAP-013).** The map exposes its style as an `AttributeSet` (`GetStyle()`), read once per frame. Any field, including layer toggles and post settings, changes the next frame with no call. `SetStyle` remains as "load a whole parameter file". Scatter-affecting changes follow Feature 3's dirty rule.
5b. **Thread ownership.** `HexWorldRenderer3D` and its style `AttributeSet` are touched only on the render thread. Edits from the Inspector, DiaAPI or a file reload reach it through the game's module (CoW Strategic Map Feature 4), which marshals them over a stream; the library takes no locks.
6. **Picking helpers.** `ScreenToWorld` (ray against the heightfield through `HeightAt`) and `WorldToCell` (through `OwnerAt`).
7. **Bake state query.** `BakeState { Idle, Baking(done, total), Ready }`, set by the caller's progress callback and readable by its status command.
8. **Observability.** Logs on world set, rebake applied and rejected inputs; profile scopes; metrics (below). No health reporter here: the module that owns the map registers one.

### Amendment 2026-11-24: DiaBgfx3D pipeline and API renames (follow-on from the DiaBgfx3D review; re-sign-off pending)

- **Goal 4 (draw order):** the order is now owned by the DiaBgfx3D Render Pipeline (Feature F) file. `HexWorldRenderer3D` submits into named layers: skirt and terrain → `opaque`, props → `cutout`, particles → `particles`, translucent sprites → `translucent`, post → `post`. F's default order equals the order above, so AC 4 is checked against the default pipeline. `layers.*` toggles stay here and skip submission; they do not reorder.
- **Goal 5c:** `SpriteStyle` no longer carries sway. The style snapshots `SpriteStyle` **and** `SwayParams` (DiaBgfx3D B task 10). Particle kinds are slots in a kind table (C task 8): rain, snow and smoke are three kind ids with shapes Streak, Flake and Puff.
- **Design:** `MapRenderers::particles` is `Dia::Bgfx3D::AmbientParticles*` (renamed from `ParticleSystem`).
- **Goal 6 (picking):** `ScreenToWorld` builds on DiaBgfx3D E's `Camera3D::ScreenToRay` + `RayHitHeightfield`; `WorldToCell` stays here.

## Non-Goals

- Modules, streams, snapshots, commands, presets, capture commands, camera, input, selection, markers (CoW Strategic Map Feature 4).
- Running the bake. The caller runs DiaCellFieldBake and DraoiHexWorldTerrainBake on a worker and calls `SetWorld` or `ApplyRebake` after `Commit`.

## Design

```cpp
namespace Draoi::HexWorldRender3D {
    struct MapRenderers { Dia::Bgfx3D::SpriteInstanceRenderer* sprites; Dia::Bgfx3D::AmbientParticles* particles;
                          Dia::Bgfx3D::PostProcessStack* post; };
    enum class BakeStage : uint8_t { Idle, Baking, Ready };
    struct BakeState { BakeStage stage; uint32_t done, total; };

    class HexWorldRenderer3D {
    public:
        bool SetWorld(const Dia::CellFieldBake::BakedWorld&, const HexWorldTerrainBake::ReliefFields&,
                      const HexWorldVisuals&, const MapRenderers&);
        void ApplyRebake(Dia::CellFieldBake::TexelRect changed, const uint16_t* cells, uint32_t count);
        void UpdateChannel(Channel, const float* valuesPerCell, uint32_t version);
        void UpdateCustomSlots(const float* rgbaPerCell, uint32_t version);
        void SetDynamicSprites(SpriteLayer, const DynamicSprite*, uint32_t count);
        Dia::Attribute::AttributeSet& GetStyle();             // live-tweakable; includes layers.* toggles, dataView, post settings
        void SetStyle(const HexWorldStyle&);                 // load a whole style (parameter file); same fields as GetStyle()
        void SetSeasonWeights(const float weights[4]);       // used as given, not normalised; drives the grade cross-fade only
        void SetHighlight(uint16_t hoveredCell, uint16_t selectedCell);   // kNoOwner = none; drawn by the cell outline (Feature 2)
        void SetCellOutline(bool on);                        // forwards to the surface (owner texture)
        void Draw(const Dia::Camera3D&, float heightScaleFactor, float timeSeconds);
        bool ScreenToWorld(const Dia::Camera3D&, float sx, float sy, float& wx, float& wy) const;
        uint16_t WorldToCell(float wx, float wy) const;      // kNoOwner outside
        void SetBakeState(BakeState); BakeState GetBakeState() const;
        void Release();
    };
}
```

The caller owns time and the height-scale easing. `heightScaleFactor` (default 1) multiplies the style's `heightScale`, so the camera can ease relief with zoom without a second competing field. The boil frame is derived inside the material from `timeSeconds` and the style's `boilHz` (Feature 2). With both passed as arguments, captures stay deterministic.

## Acceptance Criteria

1. **World lifecycle.** `SetWorld` with a different grid rebuilds the heightfield, textures and scatter. Resource counters return to baseline after `Release` or a second `SetWorld`.
2. **Rebake.** `ApplyRebake` for K cells uploads only the rectangle and rescatters only those cells (counters); the next frame shows the change.
3. **Versioning.** An `UpdateChannel` with an unchanged version causes no upload (counted). A Condition update rescatters only cells whose condition band changed. Weather and Events updates rewrite the particle density fields only when the version changes.
4. **Draw order.** A capture with every layer on matches the documented order (translucent sprites over particles over props; post last). Each toggle removes exactly its layer.
5. **Data views.** Each view renders its raw value; switching view does not call any world rebuild (counter).
6. **Picking.** `ScreenToWorld` then `WorldToCell` round-trips a grid of screen points through the camera and the grid under tilt and relief (error under half a texel). A ray that misses the world returns false.
7. **Determinism.** The same inputs, camera, time, height-scale factor and style give byte-identical frames (the caller's capture command relies on this).
8. **Lifetime.** 20 cycles of `SetWorld` and `Release` leak nothing.
9. **Optional layers.** With every renderer pointer null, `Draw` renders the terrain alone and does not crash; supplying a renderer later adds its layer on the next frame.
10. **Live tweak.** Setting a layer toggle, a post setting and a material field on `GetStyle()` changes the next frame with no other call. A toggle round trip leaves the capture byte-identical to the original.
11. **Observability.** Log channel `HWR3D` (info on world set and rebake, error on rejected inputs); scopes `HexWorldRenderer3D.Draw`, `HexWorldRenderer3D.ApplyRebake`; metrics `hwr3d.frame_ms`, `hwr3d.channels_uploaded`, `hwr3d.instances`.

## Binding Decisions

| ID | Decision | How this feature complies |
|---|---|---|
| TMAP-011 | Plain library | No module, stream, command or PU affinity; the game calls it |
| TMAP-005 | Per-cell channels | Channel inputs are per-cell arrays |
| PD-012 | Draoi: no modules, wiring or debug domains | Everything wired lives in CoW Strategic Map Feature 4 |
| TOON-006 / TMAP-013 | Live-tweakable attributes, single-thread ownership | AC 10; `GetStyle()`; render-thread-only (goal 5b) |
| PU boundaries are streams | No cross-PU locked reads | The game's module marshals edits; the library takes no locks |
| CFB-004 | Double-buffered rebake committed at a frame boundary | `ApplyRebake` is called after the caller's `Commit` |

## Open Design Questions

1. ~~Hex readability~~ (system ODQ 1). Answered 2026-11-24: the outline and highlight live in Feature 2; `SetHighlight` here passes the hovered and selected cells. CoW owns the selection state.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | `HexWorldRenderer3D` world lifecycle and release | AC 1, 8 | Not Started | sonnet | |
| 2 | `ApplyRebake` and versioned channel updates | AC 2, 3 | Not Started | sonnet | |
| 3 | Draw order, toggles, post hand-off, optional renderers | AC 4, 7, 9 | Not Started | sonnet | post part needs DiaBgfx3D D; the rest does not |
| 7 | `GetStyle()` live-tweak binding | AC 10 | Not Started | sonnet | after Feature 2 task 1 |
| 4 | Data views switch | AC 5 | Not Started | haiku | |
| 5 | `ScreenToWorld` / `WorldToCell` | AC 6 | Not Started | sonnet | |
| 6 | Bake state, observability | AC 11 | Not Started | haiku | |
