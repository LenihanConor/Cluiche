# DiaTestSuites: Test Placement

**Parent:** @docs/specs/applications/dia/systems/diatestsuites/diatestsuites.md
**Status:** `Approved` (2026-12-05)

Where every existing test file lands. The rule is by **what a file includes, transitively**, not by the folder name. Four exes:

| Exe | `--layer` | Files | Holds |
|---|---|---|---|
| `DiaTests` | `dia` | 916 | All Dia tests, including Core, Maths and DiaMaths (the former `DiaCoreTests`, folded in) |
| `DraoiTests` | `draoi` | 59 | `Draoi/` plus 13 files that sat under `CoW/` but use only Draoi or Dia code |
| `CoWTests` | `cow` | 148 | `CoW/`, including the WorldStep and Weather tests |
| `CluicheTests` | `cluiche` | 55 | CluicheTest tests (15) plus the CluicheGameBaseline module tests (40) |
| shared main lib | | 5 | `Main.cpp`, `pch.h/.cpp`, `Fixtures/` |

Total 1,183 files, measured 2026-12-05 from the include graph (the earlier figure of 1,123 counted only `.cpp` files).

`CluicheGameBaseline` is shared gameplay infrastructure that CoW and CluicheTest both build on, so it is not a layer of its own for tests. Its module tests live in `CluicheTests`. `CoWTests` and `CluicheTests` may both link the Baseline lib, and neither may reference the other.

## Placement rules

1. **Highest layer wins.** A file goes in the lowest exe that can see everything it includes. Core, Dia, Draoi, Baseline and the app layers are ranked in that order, with `CoW` and `CluicheTest` as siblings.
2. **Local helper headers count.** A file that includes a helper header takes the helper's layer too (transitive closure over `"..."` and relative includes).
3. **Folders move down only when named in the table below.** A Dia-named folder is never moved wholesale. Its files that need Baseline or CluicheTest code move up to `CluicheTests`, and the rest stay (split by file, folder name kept in both exes).
4. **A move down is conditional.** A file moves to a lower exe only if it builds, links and passes there. If it fails to link, for example because it needs a source compiled into the old exe, it stays one layer up and is noted in the plan.
5. **Shared helpers lift to `<Module>/Testing/`** when users sit in more than one exe (standing test-utilities rule).

## Folder to exe

| Folder(s) | Exe | Notes |
|---|---|---|
| `Core`, `Maths`, `DiaMaths`, and every other Dia-named or Dia-system folder | `DiaTests` | Includes `Editor`, `PipelineEditor`, `Python`, `UI`, `UICEF`, `WebSocket`, `CLI`, `CaptureTest`, `Animation2D`, `ApplicationFlow`, `DebugServer`, `Geometry2D/3D`, `IK`, `Input`, `Rig`, `RigidBody2D`, `SoftBody2D`, `StateMachine` and the rest: they include only Dia headers |
| `Draoi` | `DraoiTests` | Except `TestFieldContributions.cpp` (see Exceptions) |
| `CoW` | `CoWTests` | Except the 13 files below, which move to `DraoiTests` |
| `CluicheTest` | `CluicheTests` | |
| `CluicheGameBaseline` | `CluicheTests` | The 18 module tests. The 12 files that include only Dia headers move to `DiaTests` |
| `Integration` | `DiaTests` | All 5 files include only Dia headers (the first spec put this folder in `CluicheTests`) |
| `Automation` | split | `TestMetricCommand.cpp` to `DiaTests`, the other file to `CluicheTests` |
| `Fixtures`, `Main.cpp`, `pch.*` | `GoogleTestsMain` | |

## Files that change exe from their folder's natural home

**To `DraoiTests` from `CoW/` (13 files, Draoi or Dia includes only):** `TestBiomeLiterals`, `TestWorldGenSchema`, `TestWorldShapePreset`, `TestClimateCyclesEval`, `TestClimateCyclesPattern`, `TestClimateCyclesPipeline`, `TestClimateCyclesSave`, `TestClimateCyclesStart`, `TestClimateCyclesWave`, `TestWeatherInfluenceHandoff`, `TestWeatherRunner`, `TestWeatherSidecar`, and the `WeatherTestWorld.h` helper (which lifts to `Draoi/HexWorld/DraoiHexWorldWeather/Testing/`, see below).

**To `DiaTests` from app-named folders (18 files):** 12 `CluicheGameBaseline/` tests (`TestDebugConsoleEvents`, `TestPerf*Commands`, `TestPerfTimingJobs`, `TestPerfTimingPublisher`, `TestPerfTripPublisher`, `TestSimAnnounceTracker`, `TestSimRegistrationHelp`, `TestSimRegistrationMessage`), the 5 `Integration/` tests, and `Automation/TestMetricCommand.cpp`.

**To `CluicheTests` from Dia-named folders (28 files):**
- Baseline modules (22): `DiaValueSchema` 7, `DiaMessageBus` 3, `DiaCellLayers` 2, `DiaDeferredStep` 5 (the module test plus the three that use `DeferredStepModuleHarness.h`, plus the harness), `DiaSimTime` 2, `DiaAIBudget` 1, `DiaCellHistory` 1, `DiaSensor` 1.
- CluicheTest modules (6): `DiaCellLayers` 3 (they use `CellLayersPointerQueue.h` from a CluicheTest stage folder), `DiaEntitySpawner` 2, `DiaTriggerScript` 1.

## Helpers that lift to `<Module>/Testing/`

Their own layer is lower than some of their users, so they can't stay beside the tests:

| Helper | Own layer | Users | Lifts to |
|---|---|---|---|
| `WeatherTestWorld.h` | Draoi | 16 CoW weather tests | `Draoi/HexWorld/DraoiHexWorldWeather/Testing/` |
| `HistoryTestRig.h` | Dia | 27 (Baseline-module tests) | `Dia/DiaCellHistory/Testing/` |
| `ValueSchemaTestSupport.h` | Dia | 12 | `Dia/DiaValueSchema/Testing/` |
| `RampTestSupport.h` | Dia | 8 | `Dia/DiaValueSchema/Testing/` |

Already in the system spec's list: `HexTopologyToCellGridDesc.h` (to its module's `Testing/`). `WorldStepTestRig.h`, `WorldStepSaveRig.h` and `WeatherParamTestKit.h` need CoW code, so they stay with the CoW tests (`CoWTests`), along with the 9 Weather and WorldStep tests that use them, which a direct-include scan would have misread as Draoi-only.

## Exceptions to review at build time

1. `Draoi/TestFieldContributions.cpp` is the only Draoi test that reaches a CoW header. It moves to `CoWTests` unless the dependency turns out to be removable (a Draoi feature tested through CoW code is a smell).
2. `Core/Threading/TestJobSystem.cpp` needs a Dia header, so it is the one Core test that is not core tier. Moot after the fold, kept for the record.
3. Three `DiaCellLayers` tests use `CellLayersPointerQueue.h`, but only `TestCellLayersIntegrationWire.cpp` depends on it alone: `TestCellLayersIntegrationStreams.cpp` also needs Baseline modules and `TestCommandHelp.cpp` also needs the CluicheTest-only `SimEchoTestModule`. Lifting the helper (with `CellLayersHoverOverride.h`) to `Dia/DiaCellLayers/Testing/` is a carried task in the system plan and keeps that one file in `DiaTests`. The other two stay in `CluicheTests`.
4. `CoW/TestWorldGenSchema.cpp` reads `Cluiche/Tests/GoogleTests/CoW/Fixtures/biomes_extra.json`. It moves to `DraoiTests`, so the fixture moves with it and the path goes through `Dia::Testing::RepoPath`.
5. The 31 files moving down (13 to `DraoiTests`, 18 to `DiaTests`) are placed from includes only. Any that fails to link without a compiled-in app source stays up one layer (rule 4).

## Method

A read-only script classified each of the 1,183 files by its `#include` lines (first path segment resolved against `Dia/`, `Draoi/` and each app folder), then closed over local helper includes until stable. The script lives in `temp/` and is not committed. Feature 2 task 0 re-runs the classification (include graph only, no build) on the tree as it is on the day, so new test files since 2026-12-05 are placed by the same rules.

## Close-out amendment (2026-12-05)

Placement by includes was the starting rule; the migration found four kinds of coupling it cannot see, and each moved a test up one layer:

1. **CoW-injected hosts.** `CoWTestAssetPaths.cpp` and similar files inject app asset paths at runtime. The 37 Draoi tests that read them, plus 3 more found by `test.path-literal`, went to `CoWTests` (see [draoi-cow-coupling.md](draoi-cow-coupling.md) for the recovery options).
2. **Short-path app includes.** CluicheEditor and Baseline headers included through short paths. 15 Baseline-header tests and 5 Editor tests/fixtures went to `CluicheTests`.
3. **Compiled-in app or Dia sources.** `DiaEntity/Testing/TestDescribedComponent.cpp` is the shared fixture definition, compiled into each exe that uses it (distinct object name in `DiaTests`). `PluginBrowserEditorPlugin.cpp` is compiled into `CluicheTests`.
4. **Shared working-directory fixtures.** Fixed scratch folders collide when shards run in parallel. `GameScopedPluginFixtures`, `TestGameScopeDiscovery`, the FileDiscoverer test and `SchemaTempDirectory` are now per process or create their parents.

Final counts (Debug, 4 shards): `DiaTests` 14,455, `DraoiTests` 341, `CoWTests` 3,494, `CluicheTests` 1,064; 19,366 unique names against the 19,360 baseline, 0 missing. The extra 6 are `DiaEntityIntegration.*`, which a duplicate `IntegrationTests.obj` name had silently dropped before the split (both `IntegrationTests.cpp` files now get their own object folder).

Helper lifts done: `CellLayersPointerQueue.h` and `CellLayersHoverOverride.h` to `Dia/DiaCellLayers/Testing/`, `HistoryTestRig.h` to `Dia/DiaCellHistory/Testing/`, `ValueSchemaTestSupport.h` and `RampTestSupport.h` to `Dia/DiaValueSchema/Testing/`. `WeatherTestWorld.h` stays with the CoW weather tests, which live in `CoWTests`.

One linker finding worth keeping: a component `.cpp` that does not see its field types' `serialize` overloads compiles a silent no-op `JsonReadArchive::ReadValue`, and the linker can pick that copy over a good one in another object. `ComponentMacros.h` now includes `DiaCoreSerializers.h` and `SpatialComponent.cpp` includes `DiaMathsSerializers.h`.
