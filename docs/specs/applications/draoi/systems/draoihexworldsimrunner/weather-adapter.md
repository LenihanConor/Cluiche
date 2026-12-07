# Feature Spec: DraoiHexWorldSimRunner Weather Adapter and SLOW_ Hook (Feature 4)

**Parent:** @docs/specs/applications/draoi/systems/draoihexworldsimrunner/draoihexworldsimrunner.md (Feature 4)
**Status:** `Draft` (2026-12-06)
**Gameplay Domains:** world generation, weather
**Depends on:** Feature 1 (check kit, Done): `IWorldSimTrace`, `LayerId`, `ICheck`, `CheckResult`. Feature 2 (baseline, edge cases, report, Approved): `BaselineStore`, `RunReport`, `AtomicWrite`. Feature 3 (runner core, being drafted): this spec names only the system-spec interfaces `IWorldSimAdapter`, `RunPlan`, `IBakedWorldSource` and `BakedWorld`; their exact signatures are Feature 3's and this spec follows them. DraoiHexWorldWeather (built): `WeatherRunner` (start-week offset, built), `WeatherSimulation`, `WeatherStepProfile`, `WeatherPreset`/`ApplyPreset`.
**Consumed by:** WeatherTestbed Feature 2 rows 17-20 and Feature 3 (thin CoW consumers: `WeatherTestbedWeatherChecks`, `WeatherTestbedTestPlan`, `SLOW_WeatherTestbedVerdict`).

## Summary

The first adapter and the test hook. Two additions to the `DraoiHexWorldSimRunner` package:

1. **`Adapters/Weather`**: an `IWorldSimAdapter` that wraps DraoiHexWorldWeather's `WeatherRunner`, applies a run's setup (start-week offset, preset, storm hold and release, `edge_inflow` toggle, executor choice) and records the ten committed weather layers into a recording trace under `StringCRC` layer ids.
2. **`Testing/SlowVerdictHelper`**: the `SLOW_` hook. Given a plan, checks, a baseline and a world source it runs the plan and turns the verdict into test failures and warnings, and writes the report.

CoW then supplies only content: the checks, the run table, the bundles and `baseline.json`. No check content, no runner core and no real bundle baking here.

## Goals

1. `WeatherAdapter` is the only code in the repo that drives `WeatherRunner` for a verdict run; WeatherTestbed F3's own runner types are not built.
2. The ten layers recorded each week are exactly `WeatherFields`' ten arrays, under ids `weather.<field>` that match both `weather_layers.schema.json` and CoW's `WeatherLayerIds.h` table (`kWeatherLayerNames`).
3. A run's setup means exactly what it means live: a preset run skips spin-up and starts the calendar at the preset's season; storm forcing is applied between weeks through the same forcing path the live commands use.
4. The adapter is deterministic and stateless between runs: two `Start` calls on one adapter instance give results identical to two fresh instances.
5. `SLOW_` hook behaviour is fixed once, in the package, so every sim's `SLOW_` test (Hydrology and Ecology later) fails and warns the same way.
6. CoW consumes all of it through public headers only.

## Non-Goals

1. The runner core, plan model, verdict rule and performance block (Feature 3). This feature implements only the adapter interface Feature 3 defines.
2. Real bundle baking and the real `IBakedWorldSource` over DraoiHexWorldAssetBundle. Until it exists the hook uses a stub source over hand-built terrain.
3. Any check's content, thresholds, the run table, `baseline.json` contents, `edge_cases.json` (CoW).
4. Hydrology and Ecology adapters, and any coupled (weather plus hydrology) run.
5. The Weather performance runs P1 and P2: the adapter exposes `GetLastProfile()` data per step to the runner (Feature 3); the `SLOW_` hook runs no performance runs (WeatherTestbed F3's existing rule).
6. Live-vs-runner agreement against the stage module (a CoW test over the public API, WeatherTestbed F3 AC 12).

## Design

All in namespace `Draoi::HexWorld::SimRunner::Weather`; files under `Draoi/DraoiHexWorldSimRunner/Adapters/Weather/` and `Draoi/DraoiHexWorldSimRunner/Testing/`. The package gains its one-way dependency on `DraoiHexWorldWeather` (system decision 2). Public API uses Dia containers and `String*` (PD-004).

### Layer table
- `WeatherLayerIds.h`: one `constexpr` table of the ten names (`weather.moisture`, `weather.temperature`, `weather.pressure`, `weather.wind_direction`, `weather.wind_speed`, `weather.precipitation`, `weather.cloud_cover`, `weather.water_to_ground`, `weather.snow_pack`, `weather.pressure_anomaly`) in `WeatherFields` declaration order, with `LayerId` per name and a `LayerSet` for the adapter. This table is canonical. CoW's `WeatherLayerIds.h` keeps its enum but a CoW test asserts its `kWeatherLayerNames` equals this table entry for entry (so a rename on either side fails a test; no CoW include in Draoi).
- `weather_layers.schema.json` is the source of the names; the AC below checks the table against it.

### Setup model
Feature 3's `RunPlan` carries a per-run **setup list** whose entries are opaque to the runner and typed per sim. For Weather the entries are a small plain-struct variant (`WeatherSetupStep`): 
- `StartWeekOffset(weeks)` (preset runs: the preset's season start),
- `ApplyPreset(presetId)` before the first step (resolved through a caller-supplied `PresetResolver`, since preset files and `CellSelectorSet` resolution are content),
- `SetParameter(key, value)` applied to the run's `WeatherParameters` before `Start` (covers `boundary.edge_inflow = 0` from the start, including spin-up),
- `StormForcing { cell, intensity, holdWeeks }`, applied from week 1 and released after `holdWeeks`; the adapter reports `stormReleaseWeek`, `stormSpawnCell` and `holdWeeks` back through a `WeatherSetupInfo` so the CoW checks (Test 3) read them from the run, not from duplicated constants,
- `Executor { Capped, ReverseOrder7 }`.

The adapter validates the whole list before `Start`; an unknown preset, key or out-of-range cell fails the run with a named error and nothing is simulated (validate first, mutate after, like `ApplyPreset`).

### Adapter
`WeatherAdapter : IWorldSimAdapter` (shape per Feature 3):
- `Start(BakedWorld, SimParams, SetupList)`: builds the `WeatherTerrain` from `BakedWorld.terrain`, takes parameters from the sidecar-bound `WeatherParameters` supplied by the caller (no compiled fallback, per the 2026-11-18 amendment), applies setup, calls `WeatherRunner::Start(terrain, params, baseline, spinupWeeks, executor, startWeekOffset, climate, freezeDay)`.
- `StepWeek()`: applies any storm forcing due this week, calls `WeatherRunner::StepWeek`, then records.
- `CommittedLayers(trace&)`: copies the ten committed arrays for the week just stepped into a `RecordedWeatherTrace` (an `IWorldSimTrace` whose `SimKind()` is weather, with `Has`, `Cell`, `LayerName`, `World()` and `Regions()`). Trace recording can be switched off per run (performance runs, later).
- `GetLastProfile()`: forwards `WeatherSimulation::GetLastProfile()`.
- Executors: the two required executors (capped real-parallel and the deterministic reverse-order 7-range one) are Weather-package test helpers today. The adapter takes an `IParallelExecutor&` per run from the caller; `ReverseOrder7` is obtained from the existing DraoiHexWorldWeather `Testing/` executor, and DiaDeferredStep's `Testing/` equivalent is used instead when it exists.

### `SLOW_` hook (`Testing/SlowVerdictHelper.h`)
`RunPlanForSlowTest(plan, checks, baseline, worldSource, outputDir, options)` calls `SimRunner::Run` (Feature 3) with the synchronous launcher and returns a `SlowVerdictOutcome`. A second function applies it to GoogleTest: `ExpectSlowVerdict(outcome)`:
- `HardFail`: fails, naming each failed check and its `reopenSection`.
- `InvalidWorld`: fails, naming the world and reason ("bake or content problem").
- `Incomplete`: fails, naming each `Pending` check and what it lacked.
- `MagnitudeMisses`: prints each as a warning (check id, measured, baseline) and passes.
- `Pass` and `Cancelled` handling: `Pass` passes; `Cancelled` fails (cannot occur with the synchronous launcher, so it indicates a bug).
- Always writes the report and, when archiving is wanted by the caller, the same file to the caller's archive path (no hard-coded `out/` path, PD-009; CoW passes `out/CoW/weather_testbed/`).
`recordBaseline` is an explicit option forwarded to the runner; the helper never sets it.

A **stub `IBakedWorldSource`** in `Testing/` serves a hand-built terrain by id so the hook and adapter are provable now.

### CoW side (thin)
`SLOW_WeatherTestbedVerdict.CuratedWorldsSmall` supplies `WeatherTestbedWeatherChecks::AllChecks()`, the `WeatherTestbedTestPlan` table (as `RunPlan` data), a world source (stub now; the bundle source from DraoiHexWorldAssetBundle once it exists) and the `baseline.json` path, then calls the helper. It contains no sim, no verdict and no report code.

## Acceptance Criteria

1. The ten layer ids recorded by the adapter equal, in order, `WeatherFields`' ten arrays, and a test checks every name against `weather_layers.schema.json`; the 10 names form a single table in the package.
2. A CoW test asserts `kWeatherLayerNames` equals the package table entry for entry and in order, so the two tables cannot drift.
3. A plain run on hand-built terrain with spin-up N and W weeks records exactly W trace weeks (spin-up weeks are not recorded) with every layer present for every week; the first recorded week's calendar is week N + 1.
4. A preset run (no spin-up, `StartWeekOffset` at the preset's season) records a first week whose season is the preset's (a `winter_snow` run starts in Winter).
5. `SetParameter("boundary.edge_inflow", 0)` applies from the start including spin-up: the state after spin-up differs from an unset run on the same terrain. An unknown parameter key fails the run with the key named and simulates nothing.
6. A storm setup holds the forcing for exactly `holdWeeks` then releases it; the adapter reports `stormReleaseWeek`, `stormSpawnCell` and `holdWeeks`, and the release week equals spin-up end plus `holdWeeks`.
7. The same setup list on a terrain gives byte-identical recorded layers on two runs, on one reused adapter instance and on two fresh ones.
8. A `Capped` run and a `ReverseOrder7` run on hand-built terrain give byte-identical recorded layers at weeks 13, 26, 39 and 52 (the Test 9 proof, now provable without CoW).
9. An invalid setup list (unknown preset, unknown key, cell out of range, negative hold) is rejected before any week runs and names the offending entry.
10. `GetLastProfile()` returns the profile of the last stepped week, readable by Feature 3's performance block.
11. `ExpectSlowVerdict` fails on a scripted `HardFail` (message names the check and `reopenSection`), an `InvalidWorld` and an `Incomplete`; it prints a warning and passes on `MagnitudeMisses`; it passes on `Pass`. Proven through a failure-capturing seam (the helper's decision is a plain function returning failures and warnings, so no real test failure is needed).
12. The helper writes the report atomically to the caller's path and never sets `recordBaseline`.
13. The stub world source serves a hand-built terrain by id and returns a named error for an unknown id (reported as `InvalidWorld`, never a crash).
14. **Consumer boundary.** WeatherTestbed F2 (rows 17-20) and F3 reach the kit, runner, adapter and hook through public headers of `DraoiHexWorldSimRunner` only; no CoW file includes anything under `Adapters/` private headers, and no CoW file re-implements run, verdict, baseline or report code (a grep gate in the plan's Stage 0).
15. No file under `Draoi/DraoiHexWorldSimRunner/` includes anything from `Cluiche/`; the only sim package it includes is `DraoiHexWorldWeather`; `dia check deps` and `dia check arch` are clean. The package does not depend on DraoiHexWorldAssetBundle.
16. `dia run googletest --layer draoi --filter="SimRunner*" --shards 2` passes with per-shard counts reported; the single real-weather run (AC 3 to 8 share one fixture) keeps the Draoi scoped suite under its normal time.

## Binding Decisions

| ID | Decision | Applies because |
|---|---|---|
| System decision 1 | Layer ids are `StringCRC` names declared by the adapter | The ten `weather.*` ids are the adapter's declaration; CoW matches them by test |
| System decision 2 | Adapter lives in this package under `Adapters/Weather` | One-way dependency SimRunner -> DraoiHexWorldWeather |
| System decision 4 | `IBakedWorldSource` returns a plain `BakedWorld`; this package never depends on DraoiHexWorldAssetBundle | The hook uses a stub until the real source (a CoW or bundle-side adapter) exists |
| PD-004 | Dia containers in public API; STL only in `Testing/` | `RecordedWeatherTrace`, setup list and outcome types |
| PD-009 | Output paths are caller-supplied | The hook writes where CoW says |
| PD-011 / PD-012 / PD-013 | Plain library, no CoW include, no modules, scheduler-agnostic | The adapter is synchronous state-in state-out |
| WeatherTestbed PD-015 amendment | `SLOW_` hook fails on HardFail/InvalidWorld/Incomplete, warns on MagnitudeMisses; baseline recording is an explicit flag | AC 11, 12 |

## Open Design Questions

1. **Where does the "direct command sink" live?** The headless-runner spec says setup goes through DraoiHexWorldWeather's direct sink so commands mean what they mean live. In the repo `IWeatherCommandSink`, `DirectSink` and `WeatherCommand` are in CoW (`Cluiche/CoW/Shared/Weather/Debug/WeatherCommandSink.h`), not in Draoi, and Draoi must not include CoW. Options: (a) the adapter applies setup through `WeatherSimulation`'s own forcing and preset APIs (what `DirectSink` itself calls) and a CoW test proves the adapter's storm setup and the `DirectSink`'s produce identical state (the existing AC 17 pattern); (b) extract `WeatherCommandSink` to `DraoiHexWorldWeather` (escalation rule: new header in a Draoi project, needs your sign-off, and the typed command model would move with it). **Recommendation: (a).** The sink maps commands to `WeatherSimulation` calls and the adapter needs only forcings, a preset and a parameter; an equivalence test in CoW keeps "means what it means live" without moving code now. Revisit (b) if the editor's in-process run (T-2) wants the same typed commands in Draoi.
2. **Typed setup list vs opaque JSON.** Feature 3's `RunPlan` setup could carry JSON commands (reusable by the editor, matches the live console) or typed structs (validated, no parsing in Draoi). **Recommendation: typed `WeatherSetupStep` structs now**, with CoW building them from its plan table; add a JSON-to-steps parser only when the editor needs one. This keeps `jsoncpp` out of the adapter and gives compile-time checking of the plan table.
3. **Stub or real bundles for the first `SLOW_` run.** DraoiHexWorldAssetBundle has specs only. **Recommendation: build the hook and prove it on the stub source over hand-built terrain (small deterministic terrain with a coast and range), and have WeatherTestbed F3 run `CuratedWorldsSmall` against the stub until the bundle source exists.** The swap is one line in the CoW test (stub source to bundle source) and needs no change here, because the seam is `IBakedWorldSource`. The test must be named so it does not claim "curated worlds" while it runs the stub (e.g. `SLOW_WeatherTestbedVerdict.HandBuiltWorld`, renamed on the swap).
4. **Where the canonical layer table lives and who owns the enum.** Draoi owns the ten ids (above) and CoW's enum stays as a CoW-side convenience matched by test. Alternative: move the enum into Draoi and delete CoW's. **Recommendation: keep the CoW enum** (its uses are all check code that indexes arrays by enum), match by test, and delete it only if it becomes unused.
5. **Known failures in the `SLOW_` hook.** WeatherTestbed F3 Open Question 1 (Test 7 may fail by design) asks for a known-failures list that downgrades a listed Hard fail. **Recommendation: not in this feature.** The helper stays strict (fails on every `HardFail`); a downgrade list is a separate, explicit option added when the first real run shows what fails, because it hides regressions of the very checks it lists.

## Tasks

1. Package wiring: reference `DraoiHexWorldWeather`, add `Adapters/Weather/` and filters; `dia check deps`/`arch`. Mechanical, haiku.
2. Layer table and schema test; CoW table-match test. TDD, sonnet.
3. Setup model and validator (`WeatherSetupStep`, validate-before-mutate). TDD, sonnet.
4. `RecordedWeatherTrace` and `WeatherAdapter` `Start`/`StepWeek`/`CommittedLayers`/`GetLastProfile`; spin-up not recorded, preset offset, edge_inflow, storm hold and release. TDD against `IWorldSimAdapter` as Feature 3 defines it (blocked until Feature 3's interface header lands; the table and setup tasks above are not). sonnet.
5. Determinism and executor-agreement tests (AC 7, 8) on hand-built terrain. sonnet.
6. Stub `IBakedWorldSource` and `SlowVerdictHelper` with the failure-capturing seam; AC 11 to 13. TDD, sonnet.
7. CoW consumer: `SLOW_WeatherTestbedVerdict` over the public API, check/plan wiring; equivalence test of adapter storm setup against the CoW `DirectSink` (Open Question 1a); update WeatherTestbed F2/F3 specs and plans. sonnet.
8. Exhaustive pass, observation scan (expect: a `DIA_LOG_*` on a rejected setup list and on an unknown world id; the adapter is otherwise pure), scoped verification (`dia check deps`, `dia check arch`, `dia docs precommit`). No mutation checks, no sanitizer, no Release gates.
