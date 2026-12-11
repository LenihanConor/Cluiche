# Feature Spec: DiaBgfx3D Heightfield Mesh (Feature E)

## Parent System
@docs/specs/applications/dia/systems/diabgfx3d/diabgfx3d.md (Amendment 2026-11-20, Feature E added 2026-11-23)

**Gameplay Domains:** rendering
**Needed by:** DraoiHexWorldRender3D Hex Terrain Surface (@docs/specs/applications/draoi/systems/draoihexworldrender3d/hex-terrain-surface.md)
**Depends on:** DiaBgfx3D Feature A (dynamic textures)
**Research:** docs/research/tile_renderin_art_pipeline/summary.md
**Prototype:** `docs/research/tile_renderin_art_pipeline/lookdev/js/app.js` (`buildWorldGPU`, `GROUND_VS`, sea skirt)

## Status
`Done` (2026-12-07; plan: [heightfield-mesh.plan.md](heightfield-mesh.plan.md)). Was `Approved` (2026-11-25, user sign-off, including the 2026-11-24 picking and shadows amendment). The geometry half of the former DiaTerrainMap3D Heightfield Terrain feature (Approved 2026-11-22). The content is carried over unchanged from that approval, with terrain vocabulary removed; placement re-confirmed 2026-11-23 (user). **AD-001 signed off 2026-11-23 (user):** `HeightfieldMesh`, `heightfield.sh`.

## Summary

Draw a large heightfield from a height texture: a chunked vertex grid that fits 16-bit indices, displaced in the vertex shader, frustum-culled per chunk, with an optional horizon skirt so a tilted camera never sees the void. The consumer supplies the height texture and the material. Any game with terrain can use it.

## Problem

- `Mesh3DAsset` allows at most 65,535 vertices with 16-bit indices. A 157 × 112 unit world at four vertices per unit is about 280,000 vertices, so it must be chunked (about 20 chunks of 128 × 128).
- A tilted camera sees past the edge of the heightfield.
- `Vertex3D` (52 bytes) is wasteful when height and normal come from a texture.

## Goals

1. **Chunked mesh.** A regular vertex grid over a rectangle, split into chunks that each fit 16-bit indices, with seamless borders. Vertices store `(x, y)` only.
2. **Displacement.** A vertex include (`heightfield.sh`) reads height from a consumer-bound texture and displaces by `heightScale` (a per-frame uniform, so a camera can ease it with zoom).
3. **Horizon skirt.** An optional large quad around the rectangle at a base height, drawn with the consumer's material.
4. **Per-chunk frustum culling** using bounds inflated by `heightScale`.
5. **CPU height** helper: `HeightAt(x, y)` from a consumer-supplied CPU height array, bilinear, matching the GPU displacement.
6. **Default flat-lit material**, so the geometry can be checked with no consumer material.

## Non-Goals

- What the height means, and any texture other than height (consumer).
- LOD (ODQ 1). Collision. Runtime editing.

## Design

- Units are the consumer's world units. Grid spacing is `1 / vertsPerUnit` (default 4).
- A chunk is `chunkVerts × chunkVerts` (default 128 × 128 = 16,384 verts, 32,258 triangles). Adjacent chunks share their border rows, generated from the same texture, so the border is identical. Edge chunks may be partial.
- One shared vertex buffer per chunk shape, the chunk offset as a uniform, one shared index buffer. Dedicated bgfx static buffers, not `MeshGpuCache`.
- Winding and handedness follow `Camera3D`.

```cpp
namespace Dia::Bgfx3D {
    struct HeightfieldParams { uint32_t chunkVerts = 128; float vertsPerUnit = 4.0f; float skirtMargin = 400.0f; bool skirt = true; };
    struct HeightfieldExtent { float extentX, extentY; };

    class HeightfieldMesh {
    public:
        bool Build(const HeightfieldExtent&, const HeightfieldParams&);
        uint32_t ChunkCount() const;
        void Cull(const Camera3D&, float heightScale, uint32_t* outChunkIds, uint32_t& count) const;
        void Draw(const uint32_t* chunkIds, uint32_t count, const Material&, bool drawSkirt);
    };
    float HeightAt(const float* heights, uint32_t texW, uint32_t texH, float texelsPerUnit, float x, float y);
}
```

## Acceptance Criteria

1. **Chunk limits.** No chunk exceeds 65,535 vertices or 16-bit indices, including at 157 × 112 units.
2. **Coverage.** The chunks cover the rectangle exactly (no gaps, no overlap except shared border rows), including sizes that do not divide evenly.
3. **Seamless.** Adjacent chunks give identical displaced positions along their shared border (CPU check, 1e−5).
4. **Displacement.** A vertex's displaced height equals `heightScale × height` read from the texture at its `(x, y)` (CPU reference).
5. **Skirt.** At 70° tilt looking at the horizon, every pixel below the horizon line is skirt or heightfield, never clear colour.
6. **Culling.** A camera on one corner culls the opposite chunks (counter). Culling never removes a visible chunk at maximum height scale.
7. **HeightAt** matches texel centres within half precision and is bilinear in between; returns 0 outside.
8. **Default material.** A capture with the flat-lit material shows no holes or cracks at chunk borders (user taste check).
9. **Observability.** Profile scopes `Heightfield.Cull`, `Heightfield.Draw`; metric `bgfx3d.heightfield_chunks_drawn`.

## Binding Decisions

| ID | Decision | How this feature complies |
|---|---|---|
| RB-006 | No backend types in DiaGraphics | Lives in DiaBgfx3D |
| PD-004 | No STL in public APIs | Fixed chunk table, raw arrays |
| AD-001 | Engine changes need sign-off | Feature E signed off 2026-11-23 |

## Amendment 2026-11-24: picking base and shadows

- **Picking base (Dia).** `Camera3D::ScreenToRay(px, py, viewport) -> Ray {origin, dir}` (Camera3D has none today) and `bool RayHitHeightfield(const Ray&, const float* heights, ..., float heightScale, Vec3& hit)` (marching plus bisection against `HeightAt`). Hex cell lookup from the hit point is a Draoi function in DraoiHexWorld, not here. AC: a ray from a known screen point hits the expected world point within 1e-3 on a flat field and within one grid step on a ramp; a ray that misses returns false.
- **World to screen (Dia).** `bool Camera3D::WorldToScreen(const Vec3& world, viewport, float& px, float& py)`, the inverse of `ScreenToRay`, returning false for points behind the camera or outside the clip volume. For UI labels, tooltips and token badges anchored to map points (UI draws on the backbuffer after post). AC: `WorldToScreen(hit of ScreenToRay(p))` returns `p` within 0.5 px for a grid of screen points under tilt; a point behind the camera returns false.
- **Placement decision (2026-12-07, user; AD-001 signed off).** `ScreenToRay` and `WorldToScreen` are not added as `Camera3D` methods. `Dia::Camera3D::ViewportTransform3D` already provides `WorldToScreen` and `ScreenToWorldRay`; it gains a constructor taking a `Graphics3D::Camera3D` and the viewport size, so there is one implementation. The ACs above apply to `ViewportTransform3D`. `RayHitHeightfield` takes a ray (origin, direction), not a camera.
- **Shadows.** The dragon is a 2D sprite for now, so the heightfield does not receive shadow-map shadows. The default and consumer materials need no `MeshPassLighting` shadow sampling. Revisit if the dragon becomes a mesh. A blob shadow is a `groundAligned` sprite instance (Feature B task 13) in the `decal` layer, not part of E.
- Draws into the pipeline's `opaque` layer (Feature F). Tasks in the table below.

## Open Design Questions

1. **LOD.** At strategic zoom, far chunks of a large map are sub-pixel. A simple LOD (every other vertex, with the border handled) fits the same chunk table later. Measure first.
2. **Axis convention.** The prototype's world is y-down with negative z up. Pin it in task 1 with one test that a known world point lands where `Camera3D` expects, so consumers' picking inherits it.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Chunk table, shared buffers, axis test | AC 1, 2, 3 | Done | sonnet | AD-001 signed off 2026-11-23 |
| 2 | `heightfield.sh` displacement + default flat-lit material | AC 4, 8 | Done | sonnet | |
| 3 | Skirt | AC 5 | Done | sonnet | |
| 4 | Frustum culling | AC 6 | Done | sonnet | |
| 5 | `HeightAt` | AC 7 | Done | sonnet | |
| 6 | Observability | AC 9 | Done | haiku | |
| 7 | `Camera3D::ScreenToRay` and `Camera3D::WorldToScreen` (amendment 2026-11-24) | ray and round-trip ACs in the amendment | Done | sonnet | Draoi `HexWorldRenderer3D::ScreenToWorld` builds on this; `WorldToScreen` is for UI anchoring |
| 8 | `RayHitHeightfield` over `HeightAt` (amendment 2026-11-24) | ray AC in the amendment, ramp and miss | Done | sonnet | after task 5 |
