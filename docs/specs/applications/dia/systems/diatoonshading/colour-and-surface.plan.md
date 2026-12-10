**Spec:** @docs/specs/applications/dia/systems/diatoonshading/colour-and-surface.md
**Status:** In Progress

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Palette slots and marks (`toon/palette.sh`, `toon/marks.sh`, `PaletteParams`/`MarkParams` sidecars + Pack, CPU references, test fragment shaders) | RED-GREEN: AC 1, 2 (+ AC 7 identity for both) | Done | sonnet | 28 tests pass (ToonPalette 12, ToonMarks 11, ToonMarkParams 5; orchestrator re-run, 2 shards). RED = missing headers. AC1 shares measured against the noise own fraction at threshold (±3pp). AC7 marks: density arg 0 with default MarkParams. Cooks dx11/dx12/vulkan |
| 2 | Masked overlay (`toon/overlay.sh`, `OverlayParams`, CPU reference) | RED-GREEN: AC 3 (+ AC 7) | Done | sonnet | 14 ToonOverlay tests; Toon* 179/179 pass (2 shards); cooks dx11/dx12/vulkan. RED NOT captured (impl written before tests). Default strength 0 gives identity; bias weights default 0 |
| 3 | Band grade and grade cross-fade (`toon/grade.sh`, `BandGradeParams`, `GradePresetsParams`, CPU references) | RED-GREEN: AC 4, 5 (+ AC 7) | Done | sonnet | Cross-fade weights used as given, not normalised; Toon*Grade* 28 pass (orchestrator re-run, 2 shards); Toon* 207 pass. RED = missing BandGradeParams.h. Per-band changes absolute; bare blend after saturation; cross-fade un-normalised. Cooks dx11/dx12/vulkan |
| 4 | Grain, neutral-default sweep, goldens (`toon/grain.sh`, `GrainParams`; one golden per function) | AC 6, 7, 8 | Done | sonnet | Goldens use Foundation harness; Toon* 225 pass (orchestrator re-run, 2 shards); 6 goldens; AC7 sweep. RED not captured (impl before tests). grade test shader got a view selector for separate goldens |
