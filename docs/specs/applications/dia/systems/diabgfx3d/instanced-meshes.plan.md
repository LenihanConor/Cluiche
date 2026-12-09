**Spec:** @docs/specs/applications/dia/systems/diabgfx3d/instanced-meshes.md
**Status:** In Progress

Prereqs verified 2026-12-09: B task 11 (`InstanceBuffer`, `kMaxInstances` 65536) and F (`RenderPipeline` layers) are built. Pattern to follow: `SpriteInstanceRenderer` (CPU part unit tested, GPU part proven in the `render_target3d` E2E stage). Tasks 1-4 are the spec's; 5 (E2E) and 6 (gap audit) are added because AC 3, 5 and 7 are pixel claims that unit tests cannot cover. Verification: narrow `--filter` per task, one E2E run at task 5, one full suite at close-out (Phase 4).

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | `MeshInstance` (32 B, static asserts), submit/limit validation, static set per mesh id, variant colour-override table (caller-set, small fixed cap) | RED-GREEN: AC 1, 6 | Done | sonnet | 14 tests green (RED was a link failure on the missing .cpp). Spec fields total 28 B not 32: added trailing zero uint32 reserved at offset 28; spec wording to be amended by the user. 64 mesh ids and 64 variants caps; raw new[] copy per id; CPU only, GPU upload in task 3 |
| 2 | Instanced variant of the mesh shader pair (`vs_mesh_instanced` reading `i_data0..1`: pos+scale, yaw+tint+variant; same varyings and `fs_mesh`), CPU reference transform (yaw about up, uniform scale) as the unit-tested twin, shader cook entry | RED-GREEN: AC 3 (CPU reference), 4 (tint multiply, out-of-range variant -> base, log once) | Pending | sonnet | |
| 3 | `InstancedMeshRenderer`: static + dynamic sets via `InstanceBuffer`, one draw per mesh and layer, layer via `RenderPipeline::ViewIdForLayer`, depth test/write on for opaque, `MeshGpuCache` mesh + `MaterialRegistry` material, `MeshPassLighting` | RED-GREEN: AC 2 (draw count independent of N), 7 (layer) | Pending | sonnet | |
| 4 | `SubmitDynamic`, metrics `bgfx.mesh_instances_drawn` / `bgfx.mesh_instance_draws`, `BGFX` logs, Canvas3D ownership/accessor, module doc + vcxproj + registry | AC 8 | Pending | haiku | |
| 5 | `render_target3d` E2E scene: instanced mesh vs the same mesh drawn through `MeshRenderer` (position/scale/yaw corners, lighting within 2/255, tint, variant, 1,000+ instances one draw per layer) | E2E: pytest cases for AC 2, 3, 4, 5, 7 | Pending | sonnet | solo verify (E2E) |
| 6 | Gap audit + edge tests (zero count, replace vs previous set on failure, dynamic + static together, unknown mesh id, 65536 boundary); Observation Opportunity Scan | gap audit, no mutation checks | Pending | sonnet | |
