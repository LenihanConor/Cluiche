# System Spec: DiaBgfx3D

## Parent Application
@docs/specs/applications/dia/dia.md

**Gameplay Domains:** rendering, lighting

## Amendment 2026-11-20: generic 3D features for the 3D map (user, 3-way split)

**Renamed consumer (2026-11-23, layer split):** DiaTerrainMap3D no longer exists. Its rendering moved to DraoiHexWorldRender3D (@docs/specs/applications/draoi/systems/draoihexworldrender3d/draoihexworldrender3d.md), and its shading techniques to DiaToonShading (@docs/specs/applications/dia/systems/diatoonshading/diatoonshading.md). Feature E (Heightfield Mesh) was added here from the old Heightfield Terrain feature, because any game with terrain needs it.

The 3D map needs these capabilities. Any 3D game needs them too, so they belong here as DiaBgfx3D features, not in the map package. All are proven in the research prototype (`docs/research/tile_renderin_art_pipeline/lookdev/`). Each needed AD-001 sign-off at its feature spec, before build (A to D signed off 2026-11-24, E 2026-11-23). The module doc's "post-processing out of scope" line is revised by the post-process feature.

Prototype references (`docs/research/tile_renderin_art_pipeline/lookdev/js/`):
- **A:** `alive.js` `PostFX.ensure` (colour + depth target).
- **B:** `PROP_VS`/`PROP_FS` in `shaders.js` and `setPropAttribs` in `app.js`.
- **C:** `weather.js` `Precip`.
- **D:** `alive.js` `POST_FS`.
- **E:** `app.js` `buildWorldGPU`, `GROUND_VS`.

| # | Feature | Summary | Spec | Status |
|---|---|---|---|---|
| A | Render Targets and Dynamic Textures | Offscreen colour + depth targets, readback for headless capture; `BgfxTextureHandle::Update` for per-frame CPU-side texture refresh (RGBA8, RGBA16F) | [render-targets-and-textures.md](render-targets-and-textures.md) | Done 2026-12-05 |
| B | Instanced Sprites | Camera-facing sprite instancing from an atlas: per-instance position, scale, atlas index and palette (palette-masked R/G/B + ink channels), static and per-frame instance buffers, cutout depth and a translucent layer | [instanced-sprites.md](instanced-sprites.md) | Done 2026-12-07 |
| C | Particles | CPU-simulated world-space particles with a budget: line streaks, point flakes, soft puffs; emitters fed by a density callback or per-cell texture; viewport culling | [particles.md](particles.md) | Done 2026-12-08 |
| D | Post-Process Stack | Ordered full-screen passes over colour + depth: tilt-shift focus band, distance haze, sky fill above the horizon, depth silhouettes (second difference of 1/z, flat-surface safe), vignette | [post-process-stack.md](post-process-stack.md) | Done 2026-12-09 (E2E-proven in render_target3d) |
| F | Render Pipeline | Data-driven pipeline file: ordered named layers (opaque, cutout, translucent, particles, post, UI) and an ordered pass list over includes; every other feature here draws into a layer it names (added 2026-11-24) | [render-pipeline.md](render-pipeline.md) | Done 2026-12-07 |
| G | Instanced Meshes | Instanced static meshes (trees, rocks) sharing Feature B's instance-buffer code; lifts the 4,096-draw cap for repeated meshes (added 2026-11-24) | [instanced-meshes.md](instanced-meshes.md) | Done 2026-12-09 |
| E | Heightfield Mesh | Chunked vertex grid within 16-bit indices, displacement from a height texture, per-chunk frustum culling, optional horizon skirt, CPU `HeightAt`, default flat-lit material (added 2026-11-23 from the old DiaTerrainMap3D Heightfield Terrain) | [heightfield-mesh.md](heightfield-mesh.md) | Done (2026-12-07) |

**Amendment 2026-11-24 (user review, pending AD-001 sign-off on F and G):**
- **One pipeline (F).** Layer order and pass order live in a data file, not in each feature's code. A, B, C, D and G draw into named layers.
- **Dragon is a 2D sprite** (for now): its shadow is a ground-aligned sprite (B task 13) in the `decal` layer, not shadow-map casting or receiving. E needs no shadow-receive requirement. Revisit if the dragon becomes a mesh.
- **Picking** has a Dia base (`Camera3D::ScreenToRay`, `RayHitHeightfield`, E tasks 7-8). The hex piece (`HexWorldRenderer3D::ScreenToWorld`/`WorldToCell`) is already in DraoiHexWorldRender3D Map Assembly and builds on them.
- **A–D amended**, re-sign-off pending: A (migrate duplicates, MSAA in the spike), B (`SwayParams`, shared `InstanceBuffer`, ground-aligned and direct-colour flags), C (kind table, `AmbientParticles`), D (effect includes, passes in F). E gains picking and `WorldToScreen` tasks. Token readability (constant screen size, a post-free token layer) is decided at the Strategic Map markers mockup (Module and Camera ODQ 6), not here. G has no consumer today: keep Draft, off the build order until a mesh prop exists.
- **Build order:** A → F (in-code layer stub first) → B, E → C, D. G later.
- **Haze stays post-only.** Sprites and particles draw into the scene target before post, so depth-based haze already covers them.

These are planned features under the existing (stub) system spec; they do not change built code until their feature specs are approved.
