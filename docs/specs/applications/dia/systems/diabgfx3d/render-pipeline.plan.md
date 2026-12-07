**Spec:** @docs/specs/applications/dia/systems/diabgfx3d/render-pipeline.md
**Status:** In Progress

Order: task 2 first (in-code default layer map, ODQ 4) so B/C/D/E/G can build against named layers; then 1, 3, 4, 5.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 2 | Layer → view id mapping (in-code default); migrate `Canvas3D` renderers onto it | RED-GREEN: AC 1, 1a, 2 (order swap via in-code list), 7 | Done | sonnet | 12 tests, 408 pass across 2 shards (Canvas3D+SceneTarget+CellField filters); lands first; default ids must stay 0/1/2/3/4-7/8/9 |
| 1 | Pipeline file schema, loader, default pipeline | RED-GREEN: AC 1, 3 | Done | sonnet | 13 tests; 58 pass (2 shards); deps+arch clean. v1: all nine built-in layers required exactly once, custom names rejected (views 0..14) |
| 3 | Pass list, scene-target wiring, enable/disable | RED-GREEN: AC 4 | Done | sonnet | 11 tests; 70 pass (2 shards); render_target3d E2E 5/5 (no-pass path). GPU one/two-pass submit + composite output NOT exercised at runtime (follow-up: one-pass E2E golden). Views 15-21 added for chained passes; no Draw() wrapper (circular dep) |
| 4 | Pass param structs + `SetPassParams` + per-frame uniform upload (application binds via `ParamBinding`); live reload (`FileWatcher`) | RED-GREEN: AC 5, 6 | Done | sonnet | 8 tests; 78 pass (2 shards); e2e 5/5; deps+arch clean. RDQ 5: no DiaAttribute dep. Uniform upload, exposure shader, Canvas3D Poll are compile/cook-only; real FileWatcher Poll untested (1 s mtime) |
| 5 | Metrics, profile, module docs | AC 8 | Done | haiku | metric bgfx.pipeline_passes (registered in CluicheGameBaseline KernelModule), profile scope per pass, log channel BGFX; 78 pass (2 shards); compile-only otherwise |
