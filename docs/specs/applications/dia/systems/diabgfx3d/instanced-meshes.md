# Feature Spec: DiaBgfx3D Instanced Meshes (Feature G)

## Parent System
@docs/specs/applications/dia/systems/diabgfx3d/diabgfx3d.md (Amendment 2026-11-24)

**Gameplay Domains:** rendering
**Depends on:** Instanced Sprites (B) task 11 (shared `InstanceBuffer`), Render Pipeline (F) for the layer
**Research:** docs/research/tile_renderin_art_pipeline/summary.md

## Status
`Done` (2026-12-09, user). Plan: [instanced-meshes.plan.md](instanced-meshes.plan.md). **AD-001 signed off 2026-12-09 (user)** for `InstancedMeshRenderer` and `MeshInstance` in DiaBgfx3D. ODQ 1 and 2 resolved as proposed (yaw-only v1; `variant` indexes a caller-set colour-override table). Was Draft 2026-11-24. Requested in the 2026-11-24 review: `MeshRenderer` has no instancing and a 4,096 draw cap, so repeated meshes (trees, rocks, buildings) cannot scale. 

## Summary

Draw many copies of one static mesh in one draw call, each with its own transform and tint, using the same instance-buffer code as Instanced Sprites.

## Problem

- `kMaxMeshDraws` is 4,096 and every mesh is its own draw. A forest or a field of rocks needs thousands of one mesh.
- Feature B solves this for flat sprites only.

## Goals

1. `MeshInstance`: compact per-instance data (position, uniform scale, yaw, tint colour, optional material variant index).
2. `InstancedMeshRenderer::Draw(meshId, instances, count, layer)` using the existing `MeshGpuCache` mesh and `MaterialRegistry` material, one draw per mesh and layer.
3. Static and per-frame instance sets through the shared `InstanceBuffer`.
4. Lit by `MeshPassLighting` like a normal mesh. Shadow casting is a stated option, off by default (the map has no mesh casters yet).

## Non-Goals

- Skeletal animation, LOD, per-instance culling (the caller supplies only visible instances, as in B).
- Per-instance full matrices (v1 is position, uniform scale and yaw only; ODQ 1).
- Replacing `MeshRenderer` for one-off meshes.

## Design

```cpp
namespace Dia::Bgfx3D {
    struct MeshInstance {                 // 32 bytes
        float x, y, z, scale;
        float yaw;                        // radians about world up
        uint32_t tint;                    // RGBA8 multiplier
        uint16_t variant; uint16_t flags; // variant selects a material variant (0 = base)
        uint32_t reserved;                // zero; pads the 28 bytes of fields to 32 (amended 2026-12-09, found in task 1)
    };
    class InstancedMeshRenderer {
    public:
        bool SetStaticInstances(Dia::Core::StringCRC meshId, const MeshInstance*, uint32_t count);
        void SubmitDynamic(Dia::Core::StringCRC meshId, const MeshInstance*, uint32_t count);
        void Draw(const Camera3D&);       // one draw per mesh and layer
    };
}
```

## Acceptance Criteria

1. **Layout.** `sizeof(MeshInstance) == 32` (static assert).
2. **Draw count.** N instances of one mesh submit one draw per layer regardless of N (counter), up to `kMaxInstances` (shared with B).
3. **Transform.** An instance renders at its position, scale and yaw (pixel/corner check against a reference mesh draw through `MeshRenderer`).
4. **Tint and variant.** Tint multiplies the material colour; an out-of-range variant draws the base material and logs once.
5. **Lighting.** Instanced and non-instanced draws of the same mesh and light give pixels within 2/255.
6. **Limits.** Over-limit or null-with-count returns false and logs; the previous set stays (same rule as B).
7. **Layer.** Draws into the pipeline layer it is given (Feature F), depth test and write on for opaque.
8. **Observability.** Metrics `bgfx.mesh_instances_drawn`, `bgfx.mesh_instance_draws`; log channel `BGFX`.

## Binding Decisions

| ID | Decision | How this feature complies |
|---|---|---|
| RB-001 | bgfx abstraction | Hardware instancing via bgfx |
| RB-006 | No backend types in DiaGraphics public surface | Lives in DiaBgfx3D |
| AD-001 | Engine API changes need sign-off | Signed off 2026-12-09 |
| PD-004 | No STL in public APIs | Raw pointers and counts |

## Open Design Questions

1. **Resolved 2026-12-09 (yaw only).** Full matrix versus position/scale/yaw. Trees and rocks need only yaw. Buildings on slopes may need pitch/roll. Proposed: v1 yaw only; add an optional 3×4 matrix instance variant if a consumer needs it.
2. **Resolved 2026-12-09 (colour-override table).** Variant materials. A palette-style variant (as in B) versus swapping whole materials. Proposed: `variant` indexes a small caller-set table of colour overrides, no new materials.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | `MeshInstance`, layout, limits, static set | AC 1, 6 | Not Started | sonnet | needs B task 11 |
| 2 | Instanced shader variant of the mesh shader, transform and tint | AC 3, 4, 5 | Not Started | sonnet | |
| 3 | Renderer, draw counts, layer | AC 2, 7 | Not Started | sonnet | needs F task 2 |
| 4 | Dynamic set, metrics, docs | AC 8 | Not Started | haiku | |
