**Spec:** @docs/specs/applications/dia/systems/diabgfx3d/post-process-stack.md
**Status:** In Progress

Context: Feature F (render-pipeline) already shipped `PostPassRunner`, `PostPlan`, `fs_post_composite.sc` (identity + exposure) and views 15-21. Feature D's composite should build on that runner (programs registered by name, `u_postParams`) rather than a second view/ping-pong mechanism; reconcile with the spec's `PostProcessStack` surface at task 1.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Composite shader skeleton, view order, identity, viewport rect | RED-GREEN: AC 1, 10, 11 | Done | sonnet | solo (RED-GREEN); 8 tests (4+4 across 2 shards, 0 skipped); regression 79 pass; deps+arch clean. Composite draws on view 9 (scene-present view; canvas must SetPresentSceneTarget(false)); NOT wired into Canvas3D; own draw not via PostPassRunner (no viewport rect there); reuses cooked fs_post_composite; tasks 2-5 need new shader + cook step |
| 7 | Depth convention from caps, `CompositeParams` sidecar and clamping | RED-GREEN: AC 15, 16 | Done | sonnet | 11 tests; 122 pass (*PostProcess*:*CompositeParam*:*Camera3D*, 2 shards); regression 110 pass; deps clean. Camera3D::SetOrthographic now sets fovYDeg=0 + caches near/far (ortho flag; sole other reader is Coord3D stats). LinearizeDepth uses one stable perspective form (spec D3D literal was off 1.5e-3). u_depthParams uniform plumbed; cooked shader not yet reading it (tasks 2-5). Sidecar Data/composite_params.schema.json, 18 clamped float fields |
| 8 | Effect shader includes (`post/tiltshift.sh`, `haze.sh`, `sky.sh`, `silhouette.sh`, `vignette.sh`); composite built from them | include-only pass equals composite; AC 1-9 | Done | sonnet | 21 tests pass (2 shards), regression 75 pass, deps clean. Includes under Shaders/3d/post/ (params, tiltshift, haze, sky, silhouette, vignette) with off-path identity + TODO task N markers; fs_post_stack.sc default composite; fs_post_includes_test.sc test-only. Cook: `dia pipeline --target cluichetest --stage compile-code` (googletest does not cook shaders). DiaCLI cook hash now rglob *.sh. Canvas3D still loads fs_post_composite for PostPassRunner (untouched). Module doc update deferred to task 6 |
| 2 | Tilt-shift | RED-GREEN: AC 2 | Pending | sonnet | |
| 3 | Haze and sky | RED-GREEN: AC 3, 4 | Pending | sonnet | |
| 4 | Silhouettes (1/z second difference) and wobble | RED-GREEN: AC 5, 6, 7, 8 | Pending | sonnet | false-line regression test is mandatory |
| 5 | Vignette, `IPostPass`, ordering | RED-GREEN: AC 9, 12 | Pending | sonnet | |
| 6 | Module doc revision, metrics, cost note | AC 13, 14 | Pending | haiku | AD-001 signed off 2026-11-24 |
| 9 | Pipeline-file pass listing (composite or custom passes by name) | AC 12 | Pending | sonnet | Feature F task 3 is Done, so unblocked |
