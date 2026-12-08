# Plan: WeatherTestbed Headless Runner & Report (WeatherTestbed Feature 3)

Re-planned 2026-12-08 over the built `DraoiHexWorldSimRunner` (F1-F4 Done 2026-12-08). The earlier 28-row plan (written 2026-11-16, re-audited 2026-12-06) is superseded: the runner, plan validation, verdict rule, report, atomic write, baseline store, edge-case table, performance block, `RecordingTrace` and the `SLOW_` decision helper all exist in Draoi. What is left is the CoW side.

**Spec:** @docs/specs/applications/cow/systems/weathertestbed/headless-runner.md
**Status:** Done
**System plan:** @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.plan.md (row 3)

## Scope

In: the CoW run table over `SimRunner::RunPlan`, the storm-cell chooser, wiring the 31 weather checks, stub world source and preset resolver (until a real bundle source exists), `SLOW_WeatherTestbedVerdict`.

Out (user, 2026-12-08): the card (old rows 14a, 15, 18) and row 35; performance runs P1/P2 (the spec's `SLOW_` test has none); edge-case table authoring; worker job, progress, cancel, `cow.weathertestbed.*` run/report/baseline commands, DiaAutomation (dropped by the PD-015 amendment); live smoke (Open Question A); live-vs-runner agreement (AC 12, needs the stage).

## Facts (verified 2026-12-08)

- Checks: `CoW::WeatherTestbed::WeatherTestbedWeatherChecks::AllChecks()` / `RegisterAll` (31 checks; ids `weather_testbed.t<N>.<name>`); they read terrain, parameters and setup through `IWorldSimTrace::RunData(WeatherSimKind())` (commit 4037b5fcc).
- Runner: `SimRunner::Run(plan, checks, baseline, options, report)`; `WeatherAdapter(params, registry, capped, presetResolver)`; setup builders in `WeatherSetup.h`; `Testing/WeatherStubWorldSource.h`; `Testing/SlowVerdictHelper.h` (`RunPlanForSlowTest`, `ExpectSlowVerdict`).
- Parameters: the shipped sidecar through `CoW::Weather::WeatherParameterStore` + `FileSidecarSource` (no compiled fallback).
- `kMaxRunFeeds` was 12; R1 feeds 18 checks. **Raised to 24 in `Draoi/DraoiHexWorldSimRunner/RunPlan.h` with user approval (2026-12-08).**
- Storm cell chooser did not exist. `WeatherTestbedDistance.h` (`ComputeDistance`, `MapEdge`) is the building block.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | RED then GREEN: storm-cell chooser (ocean cell nearest the map centre, at least 6 steps from the edge, lowest index on ties; `false` when none) | AC 8 | Done | sonnet | Pure, `WeatherTestbedStorms`-style free function in a new `WeatherTestbedStormCell.h/.cpp`. Exact-tie fixture; Built and tested 2026-12-08 (commits 83b804c6c, 5a829349a) |
| 2 | RED then GREEN: run table `BuildRunPlan(stormCell)` for R1-R7 (spin-ups, weeks, setups, executors, feeds computed from each check's test number and `needsComparison`) + `RegisterChecks` | AC 1, AC 25 (feed mapping), AC 9, AC 10 (setup content), plan `Validate` passes | Done | sonnet | R1 52+65; R2 reverse 7; R3 `boundary.edge_inflow=0` from start; R4 storm 52 + 3 hold + 20 = 23; R5a/b preset `rain_shadow` 13 wk no spin-up; R6 `drought` 52 no spin-up; R7 52 + 208; Built and tested 2026-12-08 (commits 83b804c6c, 5a829349a) |
| 3 | Stub worlds + preset resolver + sidecar params as `Testing/` helpers: two hand-built worlds (`coast_range`, `dry_interior`) over `WeatherStubWorldSource`, shipped preset files over each world's `WorldCellFields` | Resolver finds a shipped preset and resolves selectors; unknown preset fails with a named error | Done | sonnet | Replaced by a bundle source when DraoiHexWorldAssetBundle serves these ids. Never copies the sidecar; Built and tested 2026-12-08 (commits 83b804c6c, 5a829349a) |
| 4 | RED then GREEN: `SLOW_WeatherTestbedVerdict.CuratedWorldsSmall` over the stub worlds: whole table through `RunPlanForSlowTest`, report + archive under `out/CoW/weather_testbed/`, `ExpectSlowVerdict` | AC 24 (the scripted fail/warn behaviour is proven by Draoi's `SlowVerdictHelper` tests); AC 2, AC 11, AC 13 via the run | Done | sonnet | Hard fails here are findings, not task failures: do not tune weather, thresholds or checks. Strict (no known-failures list). No `recordBaseline`; Test and wiring built (b607255b2). Verdict is HardFail on the stub worlds: findings in Proof results, not tuned |
| 5 | Gap audit and scoped verification: AC map, `dia check deps`, `dia docs precommit` | Gap list in notes | Done | sonnet | Gaps end as fix / promote / drop; deps and precommit pass; 488 scoped CoW tests pass. Out of scope by user decision: edge-case table, perf runs, baseline recording, AC 12 |
| 6 | Close-out: plan and spec Done only if the SLOW verdict is green or the findings are recorded and accepted by the user |  | Done | haiku | Do not run `spec-done` on a red verdict without the user; User asked to close 2026-12-08 with the verdict red; findings promoted to BACKLOG row 9 (re-run on baked bundles). Full draoi (1630) and cow (3945) layers pass; SLOW_ excluded from default runs |

**AC coverage:** 1 (2), 2 (4), 3 (runner holds no state, Draoi), 8 (1), 9/10 (2 setup content, Draoi adapter tests for behaviour), 11/13 (4 via R1/R2 and T9), 14, 15, 17, 18, 26 (Draoi runner-core and baseline-edgecases-report), 24 (Draoi helper + 4). 4-7, 12, 16, 19-23, 27 are removed by the PD-015 amendment, owned by Draoi, or out of scope above.

## Proof results

Run 2026-12-08, Debug, over the **hand-built stub worlds** (`coast_range` 40x24 and `dry_interior` 48x24, both the Draoi coast-and-ridge test terrain), shipped sidecar, shipped presets, no baseline recorded. Verdict **HardFail**. 31 checks: 23 Pass, 3 Hard Fail, 3 MagnitudeMiss warnings (after the fix below). These are findings; nothing was tuned.

| Check | State | Detail | Reopen |
|---|---|---|---|
| t3.centre_moves | Fail | storm gone in the first week after release (0 weeks tracked) | A4 §2 |
| t3.wind_converges | Fail | storm gone in every week after release (release week 3) | A4 §2 |
| t4.melt_crossing | Fail | mountain temperature peaks at 0.1496, just under the 0.15 melt threshold | A4 §3 |
| t5.snow_falls_spring | Fail | mountain snow 0.0880 at week 65 vs 0.0808 at week 52 | A4 §7 |
| t5.flood_follows_melt | Fail | peak week 57, snow 0.0843 not below week 52's 0.0808 | A4 §7 |
| t1.ocean_moisture, t1.coast_moisture, t3.travel_5_cells | MagnitudeMiss (warn) | ocean 0.72 vs 0.8, coast 0.38 vs 0.6, travel 0 vs 5 cells | |

(Five hard fails listed; the first run before the fix showed T3 Pending, the T3 row above is after it.) Not a verdict on the real curated worlds: they need baked bundles (DraoiHexWorldAssetBundle) and the stub terrain is flat in latitude bands. Decision for the user: whether to treat the stub run as the baseline for tuning, or wait for the bundles.

**Fixed on the way:** the weather adapter reports `stormReleaseWeek` in committed sim weeks (spin-up end + hold) but the trace holds published weeks only, so all five Test 3 checks were Pending. `WeatherTestbedTrace.cpp` now converts to a trace week (commit after b607255b2).

**Report:** `out/CoW/weather_testbed/report_weather_testbed.json` (under the CoWTests working directory) and the archive copy.
**Draoi edit with approval:** `kMaxRunFeeds` 12 to 24 (R1 feeds 18 checks).
