**Spec:** @docs/specs/applications/dia/systems/diabgfx3d/post-process-stack.md (follow-up: wire Feature D into the `render_target3d` E2E stage; no spec change)
**Status:** In Progress

Goal: first real consumer of `PostProcessStack`. Extend `RenderTarget3DRenderModule` (Cluiche/CluicheTest/Modules/TestStages/) with post-stack phases after `Heightfield`, probe results through the existing probes file, assertions in `Cluiche/Tests/E2E/scenarios/cluichetest/render_target3d/test_render_target3d.py`. Covers what unit tests cannot: real frame path (Canvas3D + SceneTargetPresent + view order), real heightfield geometry, cooked shaders, `post/stack` pipeline toggle, `bgfx.post_ms` metric and an AC 13 cost reading.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | `PostStack` phase: create stack on render thread, Init from cooked `fs_post_stack`, draw heightfield scene through it with `SetPresentSceneTarget(false)`; probes: identity (all effects off equals scene), flat terrain zero ink, ridge/sky outline, haze monotonic with distance, vignette corners | E2E: new pytest cases fail first (RED), then pass | Pending | sonnet | Canvas3D integration decided here (who calls Draw) |
| 2 | Code-side `IPostPass` after composite + pipeline file listing `post/stack` with `SetPassEnabled` toggle (`IsPostStackEnabled`) | E2E probes: pass ran after composite; disabled stack = scene colour | Pending | sonnet | |
| 3 | `bgfx.post_ms` gauge registered and wired (KernelModule or stage-local registry) + log the value; record AC 13 cost (Debug, 1080p if the stage can run it) in notes | E2E: metric present and > 0 in the session log | Pending | sonnet | |
