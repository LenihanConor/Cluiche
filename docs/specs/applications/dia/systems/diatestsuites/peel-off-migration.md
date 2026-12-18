# Feature Spec: Shared Main and Peel-Off Migration

**Parent:** @docs/specs/applications/dia/systems/diatestsuites/diatestsuites.md (Feature 2)
**Status:** `Done` (2026-12-05)
**Depends on:** Feature 1 (suite table, `--layer`). Step 4 (the rename to `DiaTests`) also needs Feature 3 (Dia-owned fixtures).

## Summary

Create the `GoogleTestsMain` static lib, then move tests out of `GoogleTests.vcxproj` one layer at a time:

1. `DraoiTests`
2. `CoWTests`
3. `CluicheTests` (CluicheTest plus the CluicheGameBaseline module tests)
4. The remainder is renamed `DiaTests` and moved to `Dia/Tests/DiaTests/`.

Which file goes where is fixed in [placement.md](placement.md).

Each step is one commit. After each commit the tree builds, `dia run googletest` runs every test, and the total test count is unchanged.

## Problem

1,123 test sources sit in one project. A one-shot move is a huge diff that's hard to verify or bisect. The cross-folder helpers and hardcoded repo paths break whenever a test moves away from them.

## Design

### Final layout

| Project | Folder | Takes |
|---|---|---|
| `GoogleTestsMain` (static lib) | `Dia/Tests/GoogleTestsMain/` | `Main.cpp`, `pch.h/.cpp` (gtest only, unchanged), `Fixtures/FakeCanvas.h`, `Fixtures/FakeInputSource.h`, the `DIA_*_DEATH` macros, `TestPaths.h` |
| `DraoiTests` | `Draoi/Tests/DraoiTests/` | `Draoi/` (59 files, including 13 moved down from `CoW/`) |
| `CoWTests` | `Cluiche/CoW/Tests/` | `CoW/` (148 files), plus the 46 CoW sources compiled in today (`CoW/Modules`, `CoW/Shared`) |
| `CluicheTests` | `Cluiche/Tests/CluicheTests/` | `CluicheTest/` and the CluicheGameBaseline module tests (55 files, 28 of them from Dia-named folders), plus the 13 CluicheTest, CluicheEditor and CluicheGameBaseline sources compiled in today |
| `DiaTests` | `Dia/Tests/DiaTests/` | Everything else (916 files): Core, Maths, Dia systems, VisualDebuggers, Inspectors, Editor, PipelineEditor, DebugServer, ApplicationFlow, Python, UI, Integration, plus 18 files moved down from app-named folders |

- Each exe keeps the per-module subfolders exactly as they are today. Files move with `git mv` so history follows.
- Exes link `GoogleTestsMain` and only the project references their tests need.
- Compiled-in sources go with the suite that owns them. Task 1 assigns the 5 `../Dia` sources and the 1 `../Cluiche` source.

### `TestPaths.h` (in GoogleTestsMain)

```cpp
namespace Dia::Testing
{
    // Repo root: the first ancestor of the exe dir that contains pipeline.toml. Asserts if not found.
    const std::filesystem::path& RepoRoot();
    // RepoRoot() / relative. Used for every committed fixture, golden or contract.
    std::filesystem::path RepoPath(std::string_view relative);
}
```

- This replaces the local `FindRepoRoot` copies (`Draoi/TestWeatherRegression.cpp` and others), the `__FILE__`-ancestor walk in `TestPanelContract.cpp`, and absolute literals such as `C:/GitHub/Cluiche/pipeline.toml` in `TestBuildTrigger.cpp`.
- Relative paths into a folder that moves are rewritten to the new location, for example `Cluiche/Tests/GoogleTests/CoW/Golden/*.json` becomes `Cluiche/CoW/Tests/Golden/*.json`.
- Std types are fine here: this is test-only code and not a Dia public API.

### Cross-folder helpers

These helpers are shared across folders or exes and move to their module's `Testing/` folder (standing rule), included as `<Module/Testing/X.h>`:

- `ValueSchemaTestSupport.h` and `RampTestSupport.h` to `Dia/DiaValueSchema/Testing/`
- `HistoryTestRig.h` to `Dia/DiaCellHistory/Testing/`
- `WeatherTestWorld.h` to `Draoi/HexWorld/DraoiHexWorldWeather/Testing/`
- `HexTopologyToCellGridDesc.h` to its module's `Testing/`
- `WorldStepTestRig.h`, `WorldStepSaveRig.h` and `WeatherParamTestKit.h` need CoW code, so they go to CoW's own `Testing/` folder (`Cluiche/CoW/Testing/`) and the Weather and WorldStep tests that use them stay in `CoWTests`

No helper may end up in a test exe that a lower layer's exe would then include.

### Each peel step (one commit)

1. Create the project and its filters. Move the files with `git mv`. Move the matching compiled-in app sources and project references.
2. Fix the includes, helpers and paths those files use.
3. Add `suites.<Exe>` to `pipeline.toml` with its own `deploy` list (only the assets its tests use). Remove its layer from `GoogleTests.layers`, and remove the moved assets from `GoogleTests.deploy` once no remaining test needs them.
4. Run `dia check sln-sync`, filing the project under Tests.
5. Prove it, per AC 2 below.

The last step renames `GoogleTests` to `DiaTests`, moves it to `Dia/Tests/DiaTests/` and updates its suite entry. Before that move, every Dia test reading app assets must be on Dia-owned fixtures (Feature 3), and the 28 Dia-named files that need Baseline or CluicheTest modules have already moved to `CluicheTests`.

## Acceptance Criteria

1. Before step 1, record the baseline: `--gtest_list_tests` count (Debug) and the list of test names, saved to `Cluiche/out/GoogleTests/baseline-tests.txt`, plus the timings from the system spec's baseline section.
2. After each step:
   - `dia run googletest --shards 4` passes;
   - the union of `--gtest_list_tests` across all suites equals the baseline set, plus any tests added since (none missing, none duplicated);
   - `dia run googletest --layer <new layer>` builds and runs only the new exe.
3. No test is disabled, skipped or deleted by the migration. The `dia docs precommit` test-hygiene check stays clean on every step.
4. `GoogleTestsMain` is the only place that defines `main`, the PCH and the shared fixtures. No exe has its own copy.
5. No test source contains an absolute path. Every committed-data path goes through `Dia::Testing::RepoPath`. *Amended at close-out:* the `__FILE__` upward walks inside the lib-owned `Dia/*/Testing/` helpers (`FindUpwards`, `ReadShippedRampsText`, `FindStageCatalogueFixtures`) stay. They are location-independent, and a Dia module's helper cannot depend on `GoogleTestsMain`. Test sources hold no absolute path (`test.path-literal` is clean).
6. Cross-folder helpers live in `<Module>/Testing/`. No test includes `"../<OtherFolder>/..."`.
7. A test-only edit in one exe rebuilds only that exe. Prove it on one file per exe with the MSBuild summary.
8. A Draoi test-file edit followed by `dia run googletest --layer dia` compiles nothing.
9. After the last step, `GoogleTests.vcxproj` no longer exists and no `suites` entry points to it.
10. Release builds of all four exes succeed. Run once at the end via the Release full suite.

## Tasks

| # | Task | Description |
|---|------|-------------|
| 0 | Baseline and placement | Land the in-flight work touching `GoogleTests.vcxproj`. Record the test list and build timings (AC 1). Re-run the include classification on the tree as it is that day and diff it against placement.md; place any new files by the same rules |
| 1 | GoogleTestsMain | Create the lib with `TestPaths.h` and move `Main.cpp`, the pch and the fixtures. `GoogleTests` links it. Assign the stray compiled-in sources. Full run, count unchanged |
| 2 | Peel DraoiTests | Includes the 13 files from `CoW/`, `TestWorldGenSchema` and its fixture path, `WeatherTestWorld.h` and `HexTopologyToCellGridDesc.h` helper lifts, and the Draoi golden paths. `TestFieldContributions.cpp` goes the other way, to `CoWTests` |
| 3 | Peel CoWTests | 46 compiled-in CoW sources, `WorldStep*` rigs and `WeatherParamTestKit.h` to `Cluiche/CoW/Testing/`, CoW golden and fixture paths |
| 4 | Peel CluicheTests | CluicheTest, the 40 CluicheGameBaseline module tests (18 own folder plus 22 from Dia-named folders, split by file), the 6 CluicheTest-module tests, the `HistoryTestRig.h`, `ValueSchemaTestSupport.h` and `RampTestSupport.h` lifts, and the CluicheTest, CluicheEditor and Baseline compiled-in sources |
| 5 | Rename to DiaTests | Needs Feature 3 Done. Move the 18 Dia-only files from app-named folders in first, then rename, move to `Dia/Tests/DiaTests/` and update the suite entry |
| 6 | Close-out | AC 7, 8 and 10. Measure the timings again against task 0 and record them in the plan |

## Binding Decisions

| ID | Constraint |
|---|---|
| PD-006 | Every project and filters file is hand-maintained, and `dia docs vcxproj-add` is used for additions |
| PD-008 | New projects take OutDir and IntDir from `Directory.Build.props` and never override them |
| PD-011 | Each exe references only its own layer and those below it |
| Test utilities rule | Shared helpers go in `<Module>/Testing/` |
| Migration decision (2026-12-05) | Peel off one exe per commit. No atomic move |

## Open Design Questions

1. **A moved-down file that won't link.** A file placed lower by its includes may still need an app source that was compiled into the old exe (for example the 3 CluicheEditor sources, which no test includes directly). It stays one layer up and is noted in the plan. If a test needs an app source only for a fixture, prefer a Dia-side stub so it stays in `DiaTests`.

## Resolved (2026-12-05)

- `Editor/` and `PipelineEditor/` include only Dia headers, so they go to `DiaTests` (verified at build, see Open Design Question 1).
- `DiaCoreTests` is not built. Core, Maths and DiaMaths stay in `DiaTests`.
