**Spec:** @docs/specs/applications/dia/systems/diatoonshading/light-and-hatch.md
**Status:** In Progress

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Toon ramp, gradient normal, slope (`toon/light.sh`, `LightParams` sidecar + attribute set + Pack, CPU reference) | RED-GREEN: AC 1, 2, 3 | Done | sonnet | 17 ToonLight tests pass (2 shards, orchestrator re-run). RED behavioural (stubbed reference). fs_toon_light.sc cooks dx11/dx12/vulkan. Helper toonLightParams(u_toonLight[0]); slopeMax degrees from +z (1..89, default 45); dark region is band 0 at 0.5/N |
| 2 | Coverage hatching and cross-hatch (`toon/hatch.sh`, `HatchParams`, CPU reference) | RED-GREEN: AC 4, 6 | Pending | sonnet | AC 4 risk: if 0.70/0.80 cannot hold +-5, relax to +-8 and tell the user (spec is frozen, user records it) |
| 3 | Zoom-aware spacing (LOD doubling, blended, in `toon/hatch.sh`) | RED-GREEN: AC 5 | Pending | sonnet | |
| 4 | Goldens: one per function on its synthetic input (test fragment shaders + Foundation golden harness) | AC 7 | Pending | sonnet | Batch-eligible |
