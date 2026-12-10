**Spec:** @docs/specs/applications/dia/systems/diatoonshading/light-and-hatch.md
**Status:** In Progress

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Toon ramp, gradient normal, slope (`toon/light.sh`, `LightParams` sidecar + attribute set + Pack, CPU reference) | RED-GREEN: AC 1, 2, 3 | Done | sonnet | 17 ToonLight tests pass (2 shards, orchestrator re-run). RED behavioural (stubbed reference). fs_toon_light.sc cooks dx11/dx12/vulkan. Helper toonLightParams(u_toonLight[0]); slopeMax degrees from +z (1..89, default 45); dark region is band 0 at 0.5/N |
| 2 | Coverage hatching and cross-hatch (`toon/hatch.sh`, `HatchParams`, CPU reference) | RED-GREEN: AC 4, 6 | Done | sonnet | AC 4 risk: if 0.70/0.80 cannot hold +-5, relax to +-8 and tell the user (spec is frozen, user records it); 18 ToonHatch tests pass (orchestrator re-run, 2 shards). RED behavioural. AC 4 held +-5 at all five targets incl 0.70/0.80, no relaxation. fs_toon_hatch.sc cooks dx11/dx12/vulkan. spacingMaxPx packed, unread until task 3 |
| 3 | Zoom-aware spacing (LOD doubling, blended, in `toon/hatch.sh`) | RED-GREEN: AC 5 | Done | sonnet | 5 ToonHatchZoom tests, 40 ToonHatch/Light pass (orchestrator re-run). RED only on LOD-step test (others vacuous vs fixed stub). Dominant layer strictly in [min,2min) range; fading minor layer may exceed range by up to ~1.19x at defaults (one-octave range cannot hold both layers in range). Cooks dx11/dx12/vulkan |
| 4 | Goldens: one per function on its synthetic input (test fragment shaders + Foundation golden harness) | AC 7 | Pending | sonnet | Batch-eligible |
