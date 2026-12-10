**Spec:** @docs/specs/applications/dia/systems/diatoonshading/ink-and-lines.md
**Status:** In Progress

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | `toonIsoInk`, `toonEdgeInk`, weight and noise width (`toon/ink.sh`, `InkParams` sidecar + attribute set + Pack, CPU reference) | RED-GREEN: AC 1, 2, 3, 4 (CPU reference on a pixel grid with finite differences) | Done | sonnet | 15 ToonInk tests pass (2 shards, orchestrator re-run). RED was a missing-header compile failure. fs_toon_ink.sc cooks dx11/dx12/vulkan, deps OK. Helper is toonInkParams(vec4 slot0), consumer declares u_toonInk[1]. fwidth is L1 so a diagonal ramp is up to 1.41x wider (open question: switch to length(vec2(dFdx,dFdy))) |
| 2 | Form lines and contours (`toon/lines.sh`, `LineParams`, CPU reference) | RED-GREEN: AC 5 | Done | sonnet | 15 ToonLine tests pass (2 shards, orchestrator re-run). RED was behavioural (stubbed reference). fs_toon_lines.sc cooks, deps OK |
| 3 | Boil (`toon/boil.sh`, `BoilParams`, `on` defaults 0, CPU reference) | RED-GREEN: AC 6 | Done | sonnet | 12 ToonBoil tests pass (2 shards, orchestrator re-run). RED behavioural (stubbed reference). fs_toon_boil.sc cooks, deps OK |
| 4 | Goldens: one per function on its synthetic input (test fragment shaders + Foundation golden harness) | AC 7 | Done | sonnet | 6 golden tests pass (orchestrator re-run, 48 toon tests with tasks 1-3); harness catches a width change (163 levels diff). Batch-eligible; golden TGAs under `Dia/DiaToonShading/Testing/Data/golden/` |
