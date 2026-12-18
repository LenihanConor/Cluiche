# Plan: HydrologyTestbed Headless Runner & Report (HydrologyTestbed Feature 3)

**Spec:** @docs/specs/applications/cow/systems/hydrologytestbed/headless-runner.md
**Status:** Not Started
**System plan:** @docs/specs/applications/cow/systems/hydrologytestbed/hydrologytestbed.plan.md (row 3)

Adds to `Draoi/HexWorld/DraoiHexWorldSimRunner/`: `Adapters/Hydrology/` (`HydrologyAdapter.h/.cpp`, `HydrologyRunData.h` with `IHydrologyWeekObserver`, `HydrologyLayerIds.h`) and the new `ExecutorKind` values. Adds to CoW (`Cluiche/CoW/Testbeds/HydrologyTestbed/`): `HydrologyTestbedRunTable`, `HydrologyTestbedSummariser`, `ScaledWaterInput`, `TailedWaterInput`, `Testing/HydrologyTestbedStubWorlds.h`. Nothing is committed by this session; the user commits.

**Starts after Feature 2 rows 1 to 9** (types, `SummariseWeek`, `RegisterChecks`). The Draoi adapter rows (1-8) need only built Hydrology pieces (F2 pipeline, F3 `HydrologyRunner`, `HydrologyTerrainBuilder`) and can start in parallel with Feature 2.

## Dependency tags used in Notes

- **[Hydro F5]** typed `HydrologyCommand`, `ParseHydrologyCommand`, `DirectSink` (`hydrology-debug.plan.md` rows 6-8). Not built.
- **[Hydro F6]** `ScriptedWaterInput`, preset files and `ApplyHydrologyPreset`, `ReachCycleScript`, goldens (`hydrology-presets-and-regression.plan.md` rows 9-12, 10, 19, 22, 24). Not built.
- **[Hydro F3 module]** `HydrologyModule` / stage, needed only for the live-vs-runner test (`hydrology-module.plan.md` rows 8-22).
- **[Bake row 6]** user-gated first bake of `coast_range` and `dry_interior` (`bake-test-worlds.plan.md` row 6, Not Started). Only the real-world verdict rows carry it; every other verdict test runs on stub worlds.
- **[WG amendment 8]** World Generation basin table and bed elevation (consumer-amendments row 14). Needed for Test 3 and `dry_and_lake_basin` on **real** worlds only.

## Implementation Patterns

- Draoi namespace `Draoi::HexWorld::SimRunner::Hydrology`; inside it qualify the sim package as `::Draoi::HexWorld::Hydrology::` (same leaf-name collision as Weather). No RTTI: sim data goes out through `IWorldView::SimData(kind)`, runs through the `RunData` seam (pattern: `Adapters/Weather/WeatherRunData.h`). No modules, no logging except where WeatherAdapter logs a rejected run (`DIA_LOG_WARNING` on a rejected setup list, `StepWeek` before `Start`). Errors as `AdapterError`, no exceptions.
- Mirror `Adapters/Weather/WeatherAdapter.h/.cpp` structure; copy its Start/StepWeek/CommittedLayers/GetLastProfile layout and its tests (`TestSimRunnerWeatherAdapter.cpp`).
- Setup travels as the runner's `SetupList` (`SetupCommand{week, name, args}`); the adapter applies it through DraoiHexWorldHydrology's **direct sink** bound to its own `HydrologySimulation` (validate first, mutate after).
- `ExecutorKind` today is `{ Capped, ReverseOrder7 }` in `Draoi/HexWorld/DraoiHexWorldSimRunner/WorldSimAdapter.h`; `SimRunner.cpp`'s `ExecutorName` maps only those two. Spec asks for range counts 1, 2, 7, 16 plus serial. Proposed new values `Fixed1`, `Fixed2`, `Fixed7`, `Fixed16`, `Serial` (names to confirm; the spec does not name them). `ReverseOrder7` stays. The Weather adapter must reject or ignore the new values cleanly. `Testing/HydrologyTestExecutors.h` (Hydrology) already re-exports Weather's `FixedRangeExecutor`.
- Tests: Draoi `Draoi/Tests/DraoiTests/TestSimRunnerHydrologyAdapter.cpp` (suite `SimRunnerHydrology*`); CoW `Cluiche/CoW/Tests/Hydrology/TestHydrologyTestbedRunTable.cpp` and `TestHydrologyTestbedVerdict.cpp` (the spec lists these under `Cluiche/CoW/Tests/Hydrology/`). The `dia check arch` rule forbids a `Cluiche/` path in Draoi tests: layer-id schema tests that read CoW assets live in CoW (`TestSimRunnerHydrologyAdapterTables.cpp`).
- Scoped runs: `dia run googletest --layer draoi --filter="SimRunnerHydrology*" --shards 2`; `--layer cow --filter="HydrologyTestbedRunTable*:HydrologyTestbedVerdict*"`. SLOW_ tests run only in rows 20, 21 and 23 and once in the system close-out; each SLOW row runs its test once, not per task.
- Hand-built terrain for CoW stub worlds: `Draoi/HexWorld/DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h` (and Hydrology F6's three new grids when they exist).

## Tasks

### Draoi: adapter

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | **Scaffold.** Empty `Adapters/Hydrology/` files, test files (Draoi and CoW), `dia docs vcxproj-add` to `DraoiHexWorldSimRunner`, `DraoiTests`, `CoW`, `CoWTests`. Package reference to `DraoiHexWorldHydrology` is done by Feature 2 row 1 | Build compiles | Not Started | haiku | |
| 1 | **Read-only header confirmation.** Real signatures of `HydrologyRunner`, `FixedWaterInput`, `WaterInput`, `HydrologySimulation` (`Initialise`, spin-up, committed fields), `BuildHydrologyTerrain` / `HydrologyTerrainBuilder`, `IWorldSimAdapter` (`WorldSimAdapter.h`), `RunData` seam, `BakedWorld.h`, `BaselineStore` keying, `WeatherRunner` and weather's published `waterToGround` | Findings in Notes | Not Started | sonnet | Record anything that differs from the spec |
| 2 | **Layer ids and observer types.** `HydrologyLayerIds.h` (the eight base layers), `HydrologyRunData.h` (`IHydrologyWeekObserver::OnWeek(const HydrologySimulation&, uint32_t week)`), `kHydrologySimKind` for `RunData` | Compile; layer table test in CoW (`TestSimRunnerHydrologyAdapterTables.cpp`) matches the table | Not Started | sonnet | Table written before its test is acceptable (constant data), as Weather did |
| 3 | **RED then GREEN: `HydrologyAdapter` Scripted `Start` / `StepWeek` / `CommittedLayers` / `GetLastProfile`.** Builds `HydrologyTerrain` from `BakedWorld`, initialises through `HydrologyRunner` with the same initialise and spin-up sequence `HydrologyModule` uses; water from a fixed or scripted source set in `SimParams`/`RunConfig` | AC 1 (committed fields byte-identical to a direct `HydrologyRunner` loop over the same input and weeks), AC 3 (no layer list appends nothing; a list appends exactly those layers every week) | Not Started | sonnet | RED = missing header. Use `FixedWaterInput` for the test now; the `ScriptedWaterInput` wrap lands in row 5 |
| 4 | **RED then GREEN: observer hook and `RunData`.** Hook called once per committed week, in order; `RunData` returns the observer's data or null when no observer is set | AC 4 | Not Started | sonnet | |
| 5 | **RED then GREEN: Scripted water source** `ScriptedWaterInput` selection and wrapping (scale, base-weather tail) through `RunConfig` | AC 1 (preset-driven input equals a direct loop with the same `ScriptedWaterInput`) | Not Started | sonnet | **[Hydro F6]** needs `ScriptedWaterInput` (hydrology-presets row 10). Until then rows 3-4 run on `FixedWaterInput` and this row is Blocked |
| 6 | **RED then GREEN: setup through the direct sink.** The `SetupList` is applied by the adapter's own direct sink; validate first, mutate after; rejected list logs a Warning and leaves state unchanged | AC 2 (same state as the live module's queued sink for the same lines: the sink-equivalence test, with Hydrology F5's AC 26) | Not Started | sonnet | **[Hydro F5]** needs `HydrologyCommand`, `ParseHydrologyCommand`, `DirectSink`, `QueuedSink` (hydrology-debug rows 6-8). Blocked until then. Presets are applied as setup lines (`cow.hydro.preset name=...`), so this row also needs **[Hydro F6]** `ApplyHydrologyPreset` for the real preset names |
| 7 | **RED then GREEN: Coupled mode.** The adapter owns a `WeatherRunner`, steps it first each week and feeds `waterToGround` and temperature into hydrology in World Step order | AC 5 (hydrology input equals the weather runner's published `waterToGround` every week) | Not Started | sonnet | Weather is built. Hand-built grid. Coupled spin-up convergence is Hydrology's row 11, not this row |
| 8 | **RED then GREEN: new `ExecutorKind` values and selection.** Add `Fixed1`, `Fixed2`, `Fixed7`, `Fixed16`, `Serial`, extend `ExecutorName`, make `HydrologyAdapter` honour them, and make `WeatherAdapter` handle them (reject or fall back, with a test) | AC 6 (each new kind is bit-identical to serial on a hand-built grid) | Not Started | sonnet | Additive Draoi change, covered by the user's 2026-12-14 confirmation. Check `dia check arch` and that the existing `SimRunner*` tests still pass |

### CoW: inputs, summariser, stub worlds

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 9 | **RED then GREEN: `ScaledWaterInput` and `TailedWaterInput`.** Scale rain only (1.0 bit-identical to the wrapped input); tail repeats the preset's base-week values to exactly 1,300 weeks | AC 8 | Not Started | sonnet | **[Hydro F6]** wraps `ScriptedWaterInput`; test on `FixedWaterInput` or a small local `IWaterInput` fake until then, then re-run on `ScriptedWaterInput`. Feature-local (CoW) |
| 10 | **`HydrologyTestbedSummariser : IHydrologyWeekObserver`** calling Feature 2's `SummariseWeek`, accumulating a `HydrologyTestbedSeries` for `RunData` | AC 4 (CoW half: observer feeds the series, one summary per week), AC 10 (two runs, identical series) | Not Started | sonnet | Needs Feature 2 row 8 |
| 11 | **`Testing/HydrologyTestbedStubWorlds.h`.** Hand-built `coast` and `dry` worlds served as `BakedWorld` (over `HydrologyTestGrids.h`): a long river of >= 20 cells from elevation >= 0.6, a crossing with upstream >= 6, a dry basin and a lake basin, >= 20 cold high cells, corridor and site guarantees | A test asserts each world passes the five hydrology prechecks (Feature 2 rows 3-4) and its declared shape | Not Started | sonnet | Mirrors `WeatherTestbedStubWorlds.h` (`Testing/`). `dry` has far-from-water interior. Basin table present, so Test 3 runs on stubs without WG amendment 8 |

### CoW: run table

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 12 | **RED then GREEN: Scripted run table, H1-H5.** `BuildRunPlan(Scripted)` holding H1 melt, H2 dry year (scaled 0.2x), H3 dry interior, H4 wet then dry (~572 weeks), H5 ice (~1,300 weeks); setup lines `cow.hydro.preset name=...`; run lengths from the preset data; feeds per the table | AC 7 (partial: plan contains exactly these runs, feeds named) | Not Started | sonnet | Built against fakes: plan composition needs only preset names and lengths from data. Preset lengths **[Hydro F6]**; use a small local table until preset files exist |
| 13 | **RED then GREEN: Scripted run table, H6-H9, D1-D5, G.** H6 cold winter (104), H7 ford (22), H8 balance for each world and preset with a base-weather tail to 1,300 weeks, H9 reach (`ReachCycleScript` cut to 25 years, validator each year, 1,300), D1-D5 determinism (`melt_pulse`, `flash_flood_fords` at ranges 1, 2, 7, 16, serial; 104 weeks), G goldens (4 presets x seeds 1-3, 52 weeks) | AC 7 (plan contains exactly the table's runs; every registered Scripted check is fed by a Scripted run; no Coupled check in the Scripted registry) | Not Started | sonnet | H9 and G **[Hydro F6]** (`ReachCycleScript` row 19/22, goldens row 24); H6's "scripted cold winter, low-flow river" is a run-table script, not a preset (hydrology readiness). If the Open Design Question 1 run time is over about 10 minutes in Debug, H8 drops to one world (decide at row 20) |
| 14 | **RED then GREEN: Coupled run table, C1-C4.** C1 oscillation (`oscillation_4y` + `spring_melt`, 8 x 52), C2 ice (`ice_age_40y`), C3 reach (1,300), C4 determinism (104 weeks Sync vs Deferred) | AC 7 (Coupled plan has exactly C1-C4; every Coupled check is fed; Coupled registry only in Coupled plan) | Not Started | sonnet | Weather presets are built. C3 **[Hydro F6]** `ReachCycleScript`. C4 needs the World Step Sync and Deferred paths in the adapter's Coupled mode |
| 15 | **Plan and registry agreement test.** Registry-versus-plan test per mode; same plan run twice gives identical `measured` for every check on a small hand-built world | AC 7, AC 10 | Not Started | sonnet | Uses stub worlds (row 11) at short week counts via a test-only plan trim |
| 16 | **Binding the checks to real run data.** Point Feature 2's `GetSeries` at the adapter's `RunData(kHydrologySimKind)`; point `t10.goldens_match` at Hydrology F6's golden file | Feature 2 checks run through `SimRunner::Run` on one short stub run | Not Started | sonnet | Golden file wiring **[Hydro F6]** (row 24 there); until then `goldens_match` stays on the scripted golden list and the `G` run is trimmed |

### CoW: live agreement, SLOW tests, proof

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 17 | **Live-vs-runner agreement test.** The stage's live `HydrologyModule` (Feature 1) and `HydrologyAdapter` on the same hand-built world and preset give identical weekly summaries for weeks 1-52 | AC 9 | Not Started | sonnet | **[Hydro F3 module] [Hydro F6]**, and Feature 1 rows 14 and 19 (module and stage). Also covers the Test Strategy "runner vs live module for 52 weeks" |
| 18 | **RED then GREEN: `SLOW_HydrologyTestbedVerdict.StubWorldsSmall` and `SLOW_HydrologyTestbedCoupled.StubWorldsSmall`** via `SR::Testing::RunPlanForSlowTest` (as `TestWeatherTestbedVerdict.cpp`). Fail on `HardFail`, `InvalidWorld`, `Incomplete`; warn on `MagnitudeMisses`; reports to `out/CoW/hydrology_testbed/report_hydrology_testbed.json` and `report_hydrology_testbed_coupled.json` with a same-name archive copy; per-check `runs[]`; performance block (`StepProfile` step ms max and mean, largest river-tree size) report-only; baseline recording behind an explicit flag, absent entries only | AC 11, AC 12 (the report carries each check's feeding `runs[]` and the performance numbers; performance never changes the verdict), AC 13 | Not Started | sonnet | Tests are strict: no known-failures list. Write the test shell and the verdict-gating unit tests (using `ExpectSlowVerdict` seam as `SimRunnerSlowVerdict` does) now; running them on real presets is row 20. **[Hydro F6]** for the run on real presets |
| 19 | **Scoped verification of the non-SLOW part.** `dia run googletest --layer draoi --filter="SimRunnerHydrology*:SimRunnerBake*:SimRunnerSlowVerdict*" --shards 2`; `--layer cow --filter="HydrologyTestbedRunTable*:HydrologyTestbedSummariser*"` | Pass or fail, failing names only | Not Started | haiku | No SLOW_ here |
| 20 | **Proof: first Scripted SLOW run** (`SLOW_HydrologyTestbedVerdict.StubWorldsSmall`) in Debug, once. Record in Notes: wall time (Open Design Question 1: if over about 10 minutes, run H8 on one world), every hard fail by check id with measured values, every MagnitudeMiss. A hard fail is a finding about the definition **or** DraoiHexWorldHydrology, not a bug to fix silently; escalate to the user | Run result and timings quoted; findings list | Not Started | sonnet | **[Hydro F5] [Hydro F6]** (presets, `ScriptedWaterInput`, `ReachCycleScript`, goldens, direct sink) and Feature 2 complete. Default magnitudes are recorded into `baseline.json` only with the user's sign-off. This is the only Scripted SLOW run before the close-out |
| 21 | **Proof: first Coupled SLOW run** (`SLOW_HydrologyTestbedCoupled.StubWorldsSmall`), once. Same recording rules | Run result and timings quoted; findings list | Not Started | sonnet | **[Hydro F5] [Hydro F6]**; weather built. Run after row 20 so a Scripted finding is not mixed with a Coupled one |
| 22 | **GATE: user decision on first-run findings.** Present hard fails, magnitude misses, run time and the baseline proposal; the user decides which definitions change, which are accepted for now (listed by id in the test, noting a known failure hides a regression), and which Default magnitudes are recorded | User decision in conversation, recorded here | Not Started | sonnet | **GATE: user review.** Record the decision so it is not asked again |

### Real worlds (blocked)

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 23 | **Extend the shipped recipes with the hydrology prechecks.** Add `long_river`, `river_crossing`, `corridors_and_sites`, `cold_high_cells` (and `dry_and_lake_basin` where the world has basins) to the `coast_range` and `dry_interior` recipe declarations, and check them on the baked worlds | `HexWorldTestWorlds*` regression test reads the baked `.wld.json` and the declared prechecks pass; if a precheck fails the user decides (re-seed, relax a threshold, or accept) | Not Started | sonnet | **[Bake row 6]** first bake must be approved and committed first; `dry_and_lake_basin` and Test 3 also **[WG amendment 8]**. **GATE: user review.** A re-seed changes the world hash and moves WeatherTestbed's baseline; accepted 2026-12-14 (baseline still empty); show the user the chosen seed. See system plan gap G1 |
| 24 | **Real-world verdict.** A baked-world `WorldSource` (reads `coast_range` and `dry_interior` bundles) and a real-worlds variant of both SLOW tests (proposed `SLOW_HydrologyTestbedVerdict.BakedWorldsSmall` and `SLOW_HydrologyTestbedCoupled.BakedWorldsSmall`; the spec names only `StubWorldsSmall`). Run once, record findings and the baseline per world x preset | Run result and findings quoted | Not Started | sonnet | **[Bake row 6]**; Test 3 on a real world also **[WG amendment 8]**; until then Test 3 stays on stubs and its check returns `InvalidWorld` on a real world with no basin table. Stub-world tests keep running unchanged |

### Close

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 25 | **Exhaustive test pass: gap audit.** Map AC 1-13 to tests; edge pass: zero-week run, run with an unknown world id, setup list rejected mid-list, observer throws no exceptions, a Coupled run with no weather preset, layer list naming an unknown layer, executor kind unsupported by an adapter, summary series of 1,300 weeks memory footprint, report write to a read-only directory. No mutation checks | Gap list in Notes; every AC mapped | Not Started | sonnet | Say per gap: fix now, promote, or drop |
| 26 | **Observation Opportunity Scan** over all touched files. Expected Highs: `DIA_LOG_WARNING` on a rejected run, `StepWeek` before `Start`, an unknown world id (as the weather adapter did); implement High findings only | Scan result in Notes | Not Started | sonnet | Draoi stays log-free except as the weather adapter does; CoW run table and summariser are pure |
| 27 | **Scoped verification.** The commands in row 19 plus `dia check deps`, `dia check arch`, `dia docs precommit`, `dia validate manifest` | Pass or fail, failing names only | Not Started | haiku | No full suite, Release or sanitizer: close-out only |
| 28 | **Feature close-out.** `dia docs plan` rows to Done (rows 23-24 stay Blocked or Skipped with their blocker named if Bake row 6 has not landed). `dia docs spec-done` waits for the system close-out | Rows Done or explicitly Blocked | Not Started | haiku | If rows 23-24 are still blocked, the feature is Done-with-exceptions and the system plan row records it |

## AC coverage

| AC | Row(s) |
|---|---|
| 1 | 3, 5 |
| 2 | 6 |
| 3 | 3 |
| 4 | 4, 10 |
| 5 | 7 |
| 6 | 8 |
| 7 | 12, 13, 14, 15 |
| 8 | 9 |
| 9 | 17 |
| 10 | 10, 15 |
| 11 | 18, 20, 21 |
| 12 | 18, 20 |
| 13 | 18 |

## Speed-ups applied

- Draoi adapter rows 1-8 start before Feature 2 finishes (they need only built Hydrology code); CoW rows 9-16 follow Feature 2 rows 8-16.
- Both SLOW tests run once each (rows 20, 21), in Debug, after every non-SLOW row is green, and the system close-out reruns them once with the full suite. Not per task.
- The run table is tested at short trimmed lengths (row 15); only the proof rows run 1,300-week runs.
- Rows blocked on Hydrology F5/F6 (5, 6, 9 final form, 13/14 partial, 17, 20, 21) sit at the end of their groups so the rest finishes first.
- One `H8` decision point (row 13 note) instead of re-planning if the run time is high.
