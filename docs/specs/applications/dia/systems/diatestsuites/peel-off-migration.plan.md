# Plan: Shared Main and Peel-Off Migration (DiaTestSuites Feature 2)

**Spec:** @docs/specs/applications/dia/systems/diatestsuites/peel-off-migration.md
**Status:** In Progress

Serial: each peel touches `GoogleTests.vcxproj`, so no two rows run in parallel and no other work may touch that project meanwhile. One commit per row. Placement is fixed in [placement.md](placement.md).

## Implementation Patterns

- **Moves** use `git mv` driven by a committed-nowhere script reading `temp/cls/dest.json` (re-run by Task 0); the script writes a move list into the commit message, not the repo.
- **Projects** are cloned from `GoogleTests.vcxproj` (same props, include dirs, Link lists trimmed to what the moved tests include), then hand-checked. `OutDir`/`IntDir` come from `Directory.Build.props` (PD-008). `dia docs vcxproj-add` is used for additions (PD-006).
- **Per-file conditional metadata** (`ExcludedFromBuild` for Release, `DIA_DEBUG`, `ObjectFileName`) moves with the file's `<ClCompile>` element verbatim.
- **Repo paths** in tests go through `Dia::Testing::RepoPath(...)` from `GoogleTestsMain/TestPaths.h`; no absolute literal and no `__FILE__` walk.
- **Helpers** shared across exes live in `<Module>/Testing/` and are included as `<Module/Testing/X.h>`.
- **Suite entries** in `pipeline.toml` follow the F1 shape: `[targets.googletest.suites.<Exe>]` with `project`, `exe`, `layers`, `tests_dir`, `owns`, and a deploy sub-table.
- **Proof per step:** `GoogleTests.exe`-style list is taken from the XML of one sharded full run (`dia run googletest --shards 4`), compared with `Cluiche/out/GoogleTests/baseline-tests.txt` by a small script (none missing, none duplicated).

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | Baseline and placement. Gate: no uncommitted vcxproj work (checked clean 2026-12-05). Record test names to `Cluiche/out/GoogleTests/baseline-tests.txt`. Re-run classification, diff vs placement.md | list saved; classification diff empty or reviewed | Done | sonnet | Baseline: 19,356 tests (19,344 run + 12 disabled), all unique. Build-time baseline still to take; Baseline 19,356 tests (19,344 run + 12 disabled), unique; classification re-run: only new file CoW/History/TestHistoryDriverHealth.cpp (to CoWTests); build-time baseline not taken (timings recorded at close-out from run time 580s sharded x4 Debug) |
| 1 | `GoogleTestsMain` static lib: `Main.cpp`, `pch.*`, `Fixtures/`, DEATH macros, `TestPaths.h` (+ unit test for it). `GoogleTests` links it. Assign stray compiled-in sources | Full run, list equals baseline | Done | sonnet | TDD for TestPaths; GoogleTestsMain lib (Main, TestPaths, gtest-all, pch+Fixtures shared); full run 19,348 run, 0 missing, 4 new TestPaths tests added to baseline (19,360). Stray compiled-in sources go with their owners in tasks 2-4 |
| 2 | Peel `DraoiTests`: 59 files incl. 13 from `CoW/`; lift `WeatherTestWorld.h`, `HexTopologyToCellGridDesc.h`; fix fixture/golden paths; `TestFieldContributions.cpp` to CoW | Full run, list equals baseline; `--layer draoi` runs only new exe | Done | sonnet | DraoiTests: 19 files (341 tests; 3 more moved to CoWTests when the F4 test.path-literal rule found them reading CoW assets). 37 Draoi-folder tests moved to CoWTests instead: they read CoW shipped data/config injected by CoWTestAssetPaths.cpp (BiomeTestRegistry/TerrainTestHost, incl. via WeatherTestTerrains.cpp), so not pure Draoi. WeatherTestWorld.h stays with CoW (no DraoiTests user), no lift needed. Full run 19,348 = baseline |
| 3 | Peel `CoWTests`: 148 files + 46 compiled-in CoW sources; `WorldStep*` rigs and `WeatherParamTestKit.h` to `Cluiche/CoW/Testing/`; golden/fixture paths | same | Done | sonnet | CoWTests: 190 test files + 70 compiled-in CoW sources at Cluiche/CoW/Tests (3,437 tests); includes the 37 CoW-coupled Draoi tests (see draoi-cow-coupling.md). Golden/fixture literals repointed. WorldStep rigs and WeatherParamTestKit stay beside their only users (no lift needed). Full run 19,360 = baseline. Fixed BiomeLiterals scan to exempt CoW/Tests. sln-add now accepts a project directly under --root |
| 4a | Lift `CellLayersPointerQueue.h` and `CellLayersHoverOverride.h` to `Dia/DiaCellLayers/Testing/`; repoint `CellLayersViewerTestStageModule.h` and users (carried task) | build + filtered run | Done | sonnet | Lifted to Dia/DiaCellLayers/Testing/; CellLayersHoverOverrideTests, CellLayersPointerQueueTests and TestCellLayersIntegrationWire now place in DiaTests (CluicheTests 55 to 52). CellLayers* 97 tests pass |
| 4 | Peel `CluicheTests`: 55 (54 after 4a) files, `HistoryTestRig.h`, `ValueSchemaTestSupport.h`, `RampTestSupport.h` lifts, compiled-in CluicheTest/Editor/Baseline sources | same | Done | sonnet | CluicheTests peeled (1064 tests); 19,366 unique, 0 missing, +6 DiaEntityIntegration tests that a duplicate IntegrationTests.obj name had silently dropped. Fixed latent ODR: component TUs without serializer headers emitted a no-op ReadValue that won at link (ComponentMacros.h now includes DiaCoreSerializers.h, SpatialComponent.cpp DiaMathsSerializers.h). Per-process fixture dirs; helper lifts to Dia/*/Testing |
| 5 | Rename remainder to `DiaTests` at `Dia/Tests/DiaTests/`; move the 18 Dia-only files in; update suite entry; delete `GoogleTests.vcxproj` | same; AC 9 | Not Started | sonnet | Needs Feature 3 Done |
| 6 | Close-out: AC 7 (per-exe rebuild), AC 8, AC 10 (Release of all four), re-measure timings, gap audit | MSBuild summaries; Release suite | Not Started | sonnet | |
