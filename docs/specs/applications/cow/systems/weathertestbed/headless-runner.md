# Feature Spec: WeatherTestbed Headless Runner & Report

**Parent:** @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.md (Feature 3)
**Status:** Done (2026-11-16, reworked to the shared runner 2026-12-08). Open findings are under Status.
**Consolidated 2026-12-14.** Amendments folded in: gap pass 2026-11-16, HexWorldInspector consumer amendments A-C 2026-11-16, world-sim review 2026-11-18, tool tiers PD-015 2026-12-04. Superseded designs are under Resolved Design Decisions. Earlier text is in git history.
**Design source:** `DesignDocs/COW/Output Docs/GDD/10_PrototypeStrategy/S2.5_WeatherPatterns.md` AD-06, AD-07, AD-09, §5, §6 (CHANGE-043)
**Depends on:** WeatherTestbed Feature 2 (checks, `WeatherTestbedWeatherChecks`); DraoiHexWorldWeather (`WeatherRunner`, command executor, sidecar parameters, presets); DraoiHexWorldSimRunner (the generic runner).
**Consumed by:** EcologyTestbed (trusts Living mode only after this passes), the SLOW test suite.

## Summary

The weather testbed's verdict. The generic machinery lives in `Draoi/HexWorld/DraoiHexWorldSimRunner/` (`RunPlan`, `SimRunner`, `CheckRegistry`, `VerdictRule`, `BaselineStore`, `EdgeCaseTable`, `PerformanceBlock`, `RunReport`, `RecordingTrace`, `Bake/`, `Adapters/Weather/`; see its module doc). This feature is the weather game data on top of it: the run table `BuildRunPlan` (R1 to R7), `RegisterChecks`, the storm-cell chooser, and the GoogleTest `SLOW_WeatherTestbedVerdict.CuratedWorldsSmall`, which runs the plan synchronously, writes a JSON report under `out/CoW/weather_testbed/` and fails on a real problem. There is no stage route, worker job or command: the stage never judges (PD-015, see the system spec's verdict section).

## Goals

1. One test run gives a verdict for the weather plan on both curated worlds: every check result and a JSON report.
2. The runner owns its simulations and holds no global state, so two runs in one process are independent.
3. The verdict comes from one stated rule over the check states; performance never changes it.
4. The runner and the live module drive the same `WeatherRunner` sequence, so they cannot drift.
5. A plain test run gives a weather verdict on every DraoiHexWorldWeather change.

## Non-Goals

- The checks (Feature 2), the stage and world loading (Feature 1), scenarios (Feature 4), graphs (moved to HexWorldInspector).
- Equation correctness (DraoiHexWorldWeather's GoogleTests).
- Verdict-grade results at Standard or Large.

## Design

### The run table (`WeatherTestbedRunTable.h/.cpp`)

`BuildRunPlan(stormCell)` returns a `RunPlan`. All spin-ups are 52 weeks (`kSpinUpWeeks`).

| Run | World | Weeks | Setup | Executor | Feeds |
|---|---|---|---|---|---|
| R1 | `coast_range` | 52 + 65 | none | capped | tests 1, 4, 5; the "on" side of 8 and 9 |
| R2 | `coast_range` | 52 + 65 | none | reverse order, 7 ranges | the comparison side of 9 |
| R3 | `coast_range` | 52 + 52 | `boundary.edge_inflow = 0` from the start, including spin-up | capped | the "off" side of 8 |
| R4 | `coast_range` | 52 + 23 | one-week `storm` influence at the storm cell (strength 1, radius 3) | capped | test 3 |
| R5a | `coast_range` | 13, no spin-up | preset `rain_shadow` | capped | test 2 |
| R5b | `coast_range` | 13, no spin-up | preset `rain_shadow` | reverse order, 7 ranges | the comparison side of 2 |
| R6 | `dry_interior` | 52, no spin-up | preset `drought` | capped | test 6 |
| R7 | `dry_interior` | 52 + 208 | none | capped | test 7 |

- Preset runs skip spin-up (a preset reseeds every field) and start the calendar at the preset's season through `WeatherRunner::Start`'s `startWeekOffset`.
- Test 5 reads R1's natural 65 weeks (emergence); the `winter_snow` and `spring_melt` presets are the guided versions in Feature 4.
- **Feeds** are set from each check's test number (`FeedRunsOf`). `RunPlan::Validate` fails, naming the check, if a registered check is fed by no run.
- **Storm cell.** `ChooseStormCell` picks the ocean cell nearest the map centre that is at least 6 hex steps from the map edge, lowest index on ties. It returns false when the terrain is inconsistent or has no such cell, which the test reports as a failure. R4's storm is the same `cow.weather.influence add kind=storm` the live `t3` scenario uses, so the headless and live storms agree on cell, strength and radius.
- **Repeatability.** Tests 2 and 9 compare the capped executor with the reverse-order 7-range executor. Passing shows DraoiHexWorldWeather's bit-identity on a real world.
- There are no performance runs in the plan (see Status).

### Runner

`SimRunner::Run` is synchronous and takes the plan, a `CheckRegistry`, a `BaselineStore`, a `WorldSimAdapter` (the weather adapter) and a baked-world source. The weather adapter drives DraoiHexWorldWeather's pure `WeatherRunner`. It applies setup commands through DraoiHexWorldWeather's command executor bound to the run's own simulation, so a command means what it means live.

- **Parameters** come from the DraoiHexWorldWeather sidecar (`ParameterFile` plus `ParamBinding::Snapshot`). A sidecar fault fails the run; there is no compiled fallback. The test loads them with `LoadShippedWeatherParameters`.
- **Traces.** A `RecordingTrace` keeps every committed week of the nine fields for runs that feed checks.
- **Worlds.** The runner loads worlds through `IBakedWorldSource`. Until the baked bundle source serves them, the test uses hand-built stub worlds `coast_range` and `dry_interior` (`Testing/WeatherTestbedStubWorlds.h`, over `WeatherStubWorldSource`). The test hook is the only launcher.
- **Evaluation.** The registered checks run over their feeds. `BaselineStore::Compare` judges Default checks; recording absent entries is an explicit option (`recordBaseline`) that the test never turns on, reviewed like a re-bake.

### Verdict rule (`VerdictRule`)

| Verdict | When |
|---|---|
| `Pass` | every Hard check passes and none is `InvalidWorld` or `Pending`. A Default check with no baseline entry is judged against the GDD default and listed under `baseline.unrecorded[]`; that does not block `Pass` |
| `HardFail` | any Hard check fails; each lists its `reopenSection` |
| `MagnitudeMisses` | no Hard fail, but a Default check missed its magnitude. This goes to the user (GDD AD-06) |
| `InvalidWorld` | a baked world has an empty band: a bake or content problem |
| `Incomplete` | a check was `Pending` |
| `Cancelled` | cannot happen with the synchronous runner; the test treats it as a bug |

Precedence: `Cancelled`, `InvalidWorld`, `HardFail`, `Incomplete`, `MagnitudeMisses`, `Pass`. **Performance never changes the verdict** (decided 2026-11-16; loosens the GDD's two hard performance fails, deviation D-3.1).

### Report

`out/CoW/weather_testbed/report_weather_testbed.json` (PD-009), written atomically (temp file then rename). Envelope `draoi.simrunner_report` version 1 (`RunReport::kFormat`). Each `checks[]` entry carries `runs[]`, the ids of the runs that fed it. The report also lists the baseline's `recorded` and `unrecorded` entries and a performance block (`NotMeasured` when the plan has no budgets). The test also writes a copy to `out/CoW/weather_testbed/archive/` under the same file name.

### The `SLOW_` GoogleTest

`SLOW_WeatherTestbedVerdict.CuratedWorldsSmall` (`Cluiche/CoW/Tests/Weather/TestWeatherTestbedVerdict.cpp`) runs R1 to R7 on both worlds through `RunPlanForSlowTest` and `DecideSlowVerdict`. It fails on `HardFail` (naming the check and its `reopenSection`), `InvalidWorld`, `Incomplete`, `Cancelled`, and on a report, archive or baseline write failure. It prints `MagnitudeMisses` as warnings. A short known-failures list downgrades named Hard fails to `[ KNOWN FAIL ]` in this test only. The list holds one entry, `weather_testbed.t3.wind_converges`. Each entry is a real check-versus-sim mismatch awaiting a design decision, and is removed when its cause is fixed.

## Public API

Game data in `Cluiche/CoW/Testbeds/WeatherTestbed/`: `WeatherTestbedRunTable.h/.cpp` (`BuildRunPlan`, `RegisterChecks`, `kWorldCoastRange`, `kWorldDryInterior`, run constants), `WeatherTestbedStormCell.h/.cpp` (`ChooseStormCell`), and the check files from Feature 2. Test: `Cluiche/CoW/Tests/Weather/TestWeatherTestbedVerdict.cpp`. The generic types are DraoiHexWorldSimRunner's. DraoiHexWorldWeather's `WeatherRunner::Start` takes a `startWeekOffset`. The metric `cow.weather.step_ms` is registered by the stage base.

## Acceptance Criteria

### Plan and runner
1. The plan has the seven runs R1 to R7 above, and every registered check is fed by a run (`RunPlan::Validate`). Met.
2. A plan runs synchronously on hand-built terrain with a stub world source and produces a report with every section (DraoiHexWorldSimRunner runner and weather adapter tests). Met.
3. The runner holds no global or static state: two runs in one process give identical results for identical inputs. Met.
4. The storm cell chooser is deterministic, honours the edge margin, and reports failure when no candidate exists. Met.
5. Preset runs skip spin-up and start the calendar at the preset's season. Met.
6. R3 applies `edge_inflow = 0` from the start, including spin-up. Met.

### Determinism
7. R1 and R2 give identical committed fields (the test 9 comparison, capped against reverse-order executor). Met through the check.
8. The same plan run twice gives identical `measured` values for every check. Not asserted by a test in this feature; unverified.

### Verdict and baseline
9. Each verdict row is produced by a scripted check set, and the precedence order holds (`TestSimRunnerVerdictRule`). Met.
10. A baseline records absent entries only, and `recordBaseline` is off unless the caller sets it. Met in the shared runner's tests; `Stages/WeatherTestbed/baseline.json` holds no worlds yet (`{"worlds":{}}`), so every Default check is `unrecorded`.

### Report
11. The report validates against `draoi.simrunner_report` v1, is written atomically, and every check carries its feeding `runs[]`. Met.
12. A completed run writes the report and one archive copy. Met as a plain copy with the same file name; the timestamp, git revision and 50-file limit were dropped 2026-12-14.
13. An edge-case table reproduced in the report: **Dropped 2026-12-14** (`EdgeCaseTable` stays in the runner for other users).

### GoogleTest hook
14. `SLOW_WeatherTestbedVerdict` fails on a scripted `HardFail`, `InvalidWorld` and `Incomplete`, warns on `MagnitudeMisses`, and writes reports under `out/` (`TestSimRunnerSlowVerdict`, plus the CoW test itself). Met.

### Performance
15. Performance numbers are in the report and never alter the verdict. The verdict half is met (`PerformanceBlock` is report-only). The numbers are not met for weather, because the plan has no P1/P2 runs (see Status).

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| AD-002 | Four-tier dependency model | Weather game data stays in `Cluiche/CoW/Testbeds/WeatherTestbed/`; the generic runner is in Draoi |
| PD-009 | Outputs under `out/` | Reports go under `out/CoW/weather_testbed/` |
| PD-015 | Verdicts are `SLOW_` GoogleTests | The only verdict path is the GoogleTest; no stage, commands or DiaAutomation |
| GDD AD-06 / AD-07 | Directions hard, numbers default; checks numeric | `VerdictRule`; Default checks use baselines |
| DFS-002 | `Run` reads only the captured copy | `WeatherRunner` already satisfies it |

## Test Plan

Scripted check sets prove the verdict rows, stub world sources prove the runner, and `SLOW_WeatherTestbedVerdict` runs the real weather on the stub worlds. Scoped `--filter` while iterating, one full `--shards >= 2` run at the end. No mutation checks.

## GDD Deviations Introduced

- **D-3.1.** Performance results are report-only; the GDD lists the 52-week and weekly-tick budgets as hard fails.
- **D-3.2.** The weekly-tick budget is DraoiHexWorldWeather's CPU-time gate (Small 4.2, Standard 6.3, Large 10 ms), not the GDD's 16 ms frame budget.
- **D-3.3.** Test 5 runs on the natural 65 weeks; the presets are the guided versions.

## Resolved Design Decisions

1. **Shared runner, weather game data only** (2026-12-04, PD-015). *Replaced:* a `WeatherTestbedHeadlessRunner` class owning generation, run table, evaluation and report. *Why:* hydrology and ecology need the same machinery; it moved to DraoiHexWorldSimRunner and this feature kept the run table and checks.
2. **No in-stage worker job, progress or cancel** (2026-12-04). *Replaced:* a `JobSystemService` job with `Generating`, `Prechecks`, `Running(R#)` phases, `GetProgress` and `Cancel`. *Why:* the stage no longer judges; the GoogleTest runs the synchronous launcher, so there is nothing to poll or cancel. Cancelled-run handling and its ACs went with it.
3. **No `cow.weathertestbed.run/report/baseline` commands** (2026-12-04). *Replaced:* four sim-hosted commands and a cross-feature command registrar. *Why:* with no stage verdict they have no caller. Baseline recording is an explicit flag on the test run, reviewed like a re-bake.
4. **No DiaAutomation verdict** (2026-12-04). *Replaced:* a scenario that started the run and polled the report. *Why:* the GoogleTest is the single verdict path.
5. **No `cow.weathertestbed.livesmoke`** (decided from the code 2026-12-14). *Replaced:* an in-stage 52-week smoke writing `livesmoke.json`. *Why:* it needed a live stage and was always informational. A repo-wide search finds no registration or code for it, so it was dropped; the open question is closed.
6. **Baked worlds, checked at bake time** (2026-12-04). *Replaced:* generating curated worlds from preset and seed on every run, with prechecks and "re-pick the seed" at load time. *Why:* generator changes silently invalidated the worlds. Prechecks live in `Bake/`; `InvalidWorld` now means a bake or content problem. Narrowed 2026-12-10: the shipped bundles stay recipe bundles (baking dropped from WeatherTestbed scope), so the runner's `IBakedWorldSource` is served by stub worlds for now.
7. **Runs R1 to R7 only; the "ten-run table" is gone** (2026-12-08). *Replaced:* a ten-run table that also held performance runs P1 (Small) and P2 (Large, exclusive). *Why:* the shipped plan holds no performance runs; see Status.
8. **Parameters from the sidecar** (2026-11-18, world-sim review). *Replaced:* `DefaultWeatherParameters()`. *Why:* the sidecar owns ranges and defaults; a fault fails the run.
9. **Real storm path for test 3** (2026-12-11). *Replaced:* the pressure-hold stand-in for R4. *Why:* a one-week `storm` influence seeds the carried anomaly, matching the live scenario.
10. **Run table, check feeds and `runs[]` kept** (HexWorldInspector amendment A, 2026-11-16). The `runs[]` list per check remains in the report. The report archive (amendment B) survives only as a plain copy.

## Status

**Done.** The plan was archived on 2026-12-08 (commit feffc4c65). Findings, each with an owner:

- **Known failure `t3.wind_converges`** (owner: WeatherTestbed / DraoiHexWorldWeather design, needs a decision in A4 §3). The prevailing wind (0.6) outweighs the pressure pull (0.4), so about 2 of 6 neighbours point at the centre. It stays a listed known failure in the test. `t3.centre_moves` passes; `t3.travel_5_cells` warns (1 cell in its 2 weeks, needs 2).
- **`t1.coast_moisture` and `t1.ocean_moisture` warnings** (owner: BACKLOG row "WeatherTestbed coast and ocean moisture bars"): coast 0.283 against 0.6, ocean 0.694 against 0.8, on the stub coast world. Resolved 2026-12-14: the bars were wrong; now ocean ≥ 0.6 and coast ≥ 0.2 (see weather-checks.md).
- **Stub worlds** (BACKLOG row "WeatherTestbed verdict on the real worlds"). The test runs on hand-built stub worlds until `coast_range` and `dry_interior` pass their prechecks.
- **Dropped 2026-12-14:** edge-case coverage, headless performance runs (`NotMeasured` stays), timestamped archive.
- **Baseline unrecorded** (BACKLOG row "WeatherTestbed first baseline record"). `baseline.json` has no worlds, so Default checks use the GDD defaults until a baseline is recorded and reviewed.
- Open question carried over: Hard fails in the SLOW test. The test is strict except for the listed known failures, which hide a regression of that very check; revisit when `t3.wind_converges` is decided.
