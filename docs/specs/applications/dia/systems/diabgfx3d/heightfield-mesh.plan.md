**Spec:** @docs/specs/applications/dia/systems/diabgfx3d/heightfield-mesh.md
**Status:** In Progress

Task order (dependency order): 1, 5, 2, 3, 4, 6, 7, 8. CPU-side logic (chunk table, `HeightAt`, culling maths, ray maths) is unit-tested; GPU paths are compile-only plus the `render_target3d` E2E stage.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | `HeightfieldMesh::Build`: chunk table, shared buffers, axis test | RED-GREEN: AC 1, 2, 3 | Done | sonnet | AD-001 signed off 2026-11-23. Pin axis convention (ODQ 2) with one test; 16 tests (2 shards, scoped); deps+arch clean; CPU chunk table + thin GPU wrapper (GPU compile-only); axis y-down, negative z up, pinned by HeightfieldAxes tests |
| 5 | `HeightAt` (bilinear, 0 outside) | RED-GREEN: AC 7 | Done | sonnet | Done early: tasks 2 and 8 reuse it as the CPU reference; 6 tests (2 shards, scoped); deps+arch clean; clamp-to-edge inside half-texel border, 0 outside/invalid |
| 2 | `heightfield.sh` displacement + default flat-lit material | RED-GREEN: AC 4 (CPU reference), AC 8 (E2E capture) | Pending | sonnet | Shader text cook-only; follow SpriteInstance shader pattern |
| 3 | Horizon skirt | AC 5 | Pending | sonnet | E2E pixel check at 70 deg tilt |
| 4 | Per-chunk frustum culling (`Cull`) | RED-GREEN: AC 6 | Pending | sonnet | Bounds inflated by `heightScale` |
| 6 | Observability: `Heightfield.Cull`, `Heightfield.Draw`, `bgfx3d.heightfield_chunks_drawn` | AC 9 | Pending | haiku | Follow Canvas3D / SetMetrics injection pattern |
| 7 | `ScreenToRay` and `WorldToScreen` (amendment 2026-11-24) | ray and round-trip ACs | Not Started | sonnet | OPEN: spec says Camera3D has none, but `Dia::Camera3D::ViewportTransform3D` already has both; `Graphics3D::Camera3D` (used by renderers) does not. Needs user decision before dispatch; DECIDED 2026-12-07 (user): no new methods on Graphics3D::Camera3D. Add a ViewportTransform3D constructor from Graphics3D::Camera3D (view+projection) + viewport size; reuse its WorldToScreen/ScreenToWorldRay. AD-001 signed off for the DiaCamera3D ctor. First check matrix convention and DiaBgfx3D->DiaCamera3D dep direction (dia check deps/arch); ACs from the amendment as tests |
| 8 | `RayHitHeightfield` over `HeightAt` (amendment 2026-11-24) | RED-GREEN: flat 1e-3, ramp one grid step, miss | Pending | sonnet | After tasks 5 and 7 |
