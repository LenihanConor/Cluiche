# Feature Spec: HydrologyTestbed Headless Runner & Report

**Parent:** @docs/specs/applications/cow/systems/hydrologytestbed/hydrologytestbed.md (Feature 3)  
**Status:** Approved (2026-12-14, user; rewritten the same day)  
**Design source:** `S2.6_RiversFloods.md` AD-03, AD-05, AD-07, AD-09, §5, §6  
**Pattern source:** @docs/specs/applications/cow/systems/weathertestbed/headless-runner.md  
**Depends on:**
- This system's Feature 2 (checks, summary, `RegisterChecks`).
- DraoiHexWorldSimRunner (built: `SimRunner`, `RunPlan`, `IWorldSimAdapter`, `RecordingTrace`, `VerdictRule`, `BaselineStore`, `RunReport`, `Testing/SlowVerdictHelper`).
- DraoiHexWorldHydrology Feature 2 (`HydrologySimulation`, `WaterInput`), Feature 3 (`HydrologyRunner`, `BuildHydrologyTerrain`), Feature 5 (the typed `HydrologyCommand` and its direct sink) and Feature 6 (presets, `ScriptedWaterInput`, `ReachCycleScript`, goldens).
- DraoiHexWorldWeather's runner and `WeatherAdapter` (built; Coupled runs only).

**Consumed by:** EcologyTestbed and FullWorldTestbed (they trust hydrology water once this passes), the `SLOW_` suite.

**Rewritten 2026-12-14.** This version replaces the 2026-11-24 design and its 2026-12-04 tool-tier amendment. Superseded designs are under Resolved Design Decisions; earlier text is in git history.

## Summary

The water testbed's verdict path is a table of runs over the shared Draoi runner, like WeatherTestbed's R1–R7. It has three parts:
- A generic **`HydrologyAdapter`** in Draoi, which drives DraoiHexWorldHydrology's pure `HydrologyRunner`.
- A CoW **run table** (`HydrologyTestbedRunTable`).
- **Two `SLOW_` GoogleTests**: Scripted, with no weather, and Coupled, with weather feeding hydrology.

There's no stage, rendering, bus, worker job or stage command.

## Goals

1. One SLOW test produces the complete Scripted verdict: every Scripted check, one report, and the runner's verdict rule. It never depends on DraoiHexWorldWeather.
2. A second SLOW test produces the Coupled verdict from the same runner and adapter.
3. The runner and the live module agree: the same world and weeks give identical weekly summaries.
4. Long runs stay small: the 1,300-week (25-year) runs record the weekly summary only.
5. Performance is reported, never a gate.

## Non-Goals

- The checks and summary (Feature 2), scenarios (Feature 4), the stage (Feature 1).
- Verdicts at Standard or Large.
- A run table over real worlds before the precheck fix is baked (Bake Test Worlds row 6), or for Test 3 before World Generation amendment 8. Until then the table runs on stub worlds.

## Design

### `HydrologyAdapter` (Draoi, `Adapters/Hydrology/`)

The user confirmed this Draoi addition on 2026-12-14. It implements `IWorldSimAdapter` like `WeatherAdapter`, and it's generic: no CoW content and no testbed names.

- **`Start`** builds `HydrologyTerrain` from the `BakedWorld`, initialises `HydrologySimulation` through `HydrologyRunner` (the same initialise and spin-up sequence `HydrologyModule` uses), and applies the `SetupList` through DraoiHexWorldHydrology's **direct command sink** bound to its own simulation.
- **Water source**, set in `RunConfig`/`SimParams`:
  - **Scripted** uses the preset's `ScriptedWaterInput`, optionally wrapped by a scale (Test 2's dry year) or a base-weather tail (Test 5).
  - **Coupled** steps an owned `WeatherRunner` first each week and feeds its published `waterToGround` and temperature into hydrology, in World Step order.
- **`StepWeek`** runs one week. After it commits, the adapter calls an optional **summariser hook**, `IHydrologyWeekObserver::OnWeek(const HydrologySimulation&, uint32_t week)`, which the game supplies.
- **`CommittedLayers`** appends the eight base layers only when the run asks for them (`recordTrace` and a layer list). Otherwise it appends nothing.
- **`RunData`** exposes the observer's accumulated data, which for HydrologyTestbed is the `HydrologyTestbedSeries`.

The CoW side supplies `HydrologyTestbedSummariser : IHydrologyWeekObserver`, which calls Feature 2's `SummariseWeek`.

### The run table (`HydrologyTestbedRunTable`, CoW)

`BuildRunPlan(mode)` returns a `RunPlan`. Presets and wet/dry scaling are applied as setup lines (`cow.hydro.preset name=…`) through the adapter's direct sink, so a run setup means the same thing live and headless. Run lengths come from the preset data.

| Run | Mode | World | Script | Weeks | Feeds |
|---|---|---|---|---|---|
| H1 melt | Scripted | coast | `melt_pulse` | preset length | T1, T9, T10 reference |
| H2 dry year | Scripted | coast | a normal year, then rain scaled 0.2×, then a normal year | 3 × 52 | T2 dry year |
| H3 dry interior | Scripted | dry | as H2 | 3 × 52 | T2 (drought world) |
| H4 wet then dry | Scripted | the world with both basin kinds | `wet_then_dry` | ~572 | T2 dry decade, T3, T9 |
| H5 ice | Scripted | coast | `ice_age` | ~1,300+ | T4, T9 |
| H6 cold winter | Scripted | coast | scripted cold winter, low-flow river | 104 | T2 frozen weeks |
| H7 ford | Scripted | coast | `flash_flood_fords` | 22 | T7, T10 reference |
| H8 balance | Scripted | each world | each preset, then a base-weather tail | 1,300 each (or the preset's length if longer) | T5 |
| H9 reach | Scripted | dry | `ReachCycleScript` cut to 25 years, reachability validator each year | 1,300 | T6 |
| D1–D5 determinism | Scripted | coast | `melt_pulse` and `flash_flood_fords` at ranges 1, 2, 7, 16 and serial | 104 | T10 `ranges_identical` |
| G golden | Scripted | hand-built preset × seeds 1–3 | Feature 6's golden set | 52 | T10 `goldens_match` |
| C1 oscillation | Coupled | coast | weather `oscillation_4y` + `spring_melt` | 8 × 52 | T8 |
| C2 ice | Coupled | coast | weather `ice_age_40y` | as needed | `t4c.*` |
| C3 reach | Coupled | dry | reach cycle, weather live | 1,300 | `t6c.*` |
| C4 determinism | Coupled | coast | 104 weeks Sync vs Deferred | 104 | `t10c.*` |

Notes:
- The Scripted plan holds H1 to H9, D1 to D5 and G. The Coupled plan holds C1 to C4.
- A registry-versus-plan test proves that every registered check in a mode is fed by at least one run of that mode.
- **H2's dry year** uses a feature-local `ScaledWaterInput`. It scales rain only, and at scale 1.0 it equals the wrapped input bit for bit. This is the only place a scale is applied; the live stage uses presets.
- **H8's base-weather tail** (`TailedWaterInput`, feature-local) repeats the preset's base-week values until week 1,300.
- **Executors.** D1–D5 need range counts 1, 2, 7 and 16 plus serial. The runner's `ExecutorKind` has `Capped` and `ReverseOrder7` today. The new kinds are `Fixed1`, `Fixed2`, `Fixed7`, `Fixed16` and `Serial` (named 2026-12-14). Adding them is an **additive Draoi change**, covered by the user's 2026-12-14 confirmation of the Draoi runner work. It should be implemented with the adapter.
- **Worlds.** Until the real bundles pass their prechecks, `Testing/HydrologyTestbedStubWorlds` serves hand-built `coast` and `dry` worlds (built over `HydrologyTestGrids.h`), with a long river, a crossing, a dry basin, a lake basin and cold high cells. This is the same arrangement as WeatherTestbed's stub worlds. When the hydrology prechecks are added to the shipped recipes, a re-seed is accepted if one is needed. It moves WeatherTestbed's baseline, which is still empty (2026-12-14); the seed is reviewed at the Bake row 6 gate.

### The two SLOW tests

Both go through `SR::Testing::RunPlanForSlowTest`, as `SLOW_WeatherTestbedVerdict` does.

| Test | Plan | Fails on | Warns on |
|---|---|---|---|
| `SLOW_HydrologyTestbedVerdict.StubWorldsSmall` | Scripted | `HardFail`, `InvalidWorld`, `Incomplete` | `MagnitudeMisses` |
| `SLOW_HydrologyTestbedCoupled.StubWorldsSmall` | Coupled | same | same |

- **Reports** go to `out/CoW/hydrology_testbed/report_hydrology_testbed.json` and `report_hydrology_testbed_coupled.json` (runner envelope `draoi.simrunner_report` v1), with a same-name archive copy.
- **Baseline.** Recording is an explicit flag on the test, reviewed like a re-bake. The baseline is keyed by world × preset (Feature 2).
- **Known failures.** The tests are strict. A first-run hard fail is a finding for you (definition or model), and it is listed by id in the test only if you decide to accept it for now. That has the same trade-off as WeatherTestbed: a listed known failure hides a regression of that same check.

### Performance

This is report-only (DECISION-130, A5 §9). The test records the adapter's `StepProfile` (step ms max and mean) and the largest river-tree size into the report. There are no exclusive performance runs and no budgets. Live step time is shown by the stage against DraoiHexWorldHydrology's budget.

## Public API

New in Draoi (`DraoiHexWorldSimRunner/Adapters/Hydrology/`): `HydrologyAdapter.h/.cpp`, `HydrologyRunData.h` (`IHydrologyWeekObserver`), `HydrologyLayerIds.h`, plus the new `ExecutorKind` values.

New in CoW (`Cluiche/CoW/Testbeds/HydrologyTestbed/`): `HydrologyTestbedRunTable.h/.cpp`, `HydrologyTestbedSummariser.h/.cpp`, `ScaledWaterInput.h/.cpp`, `TailedWaterInput.h/.cpp`, `Testing/HydrologyTestbedStubWorlds.h`.

Tests: `Draoi/Tests/DraoiTests/TestSimRunnerHydrologyAdapter.cpp`, `Cluiche/CoW/Tests/Hydrology/TestHydrologyTestbedRunTable.cpp`, `TestHydrologyTestbedVerdict.cpp`.

## Acceptance Criteria

### Adapter (Draoi)
1. On a hand-built grid, `HydrologyAdapter` in Scripted mode gives committed fields byte-identical to a direct `HydrologyRunner` loop over the same input and weeks.
2. Setup lines through the direct sink give the same state as the live module's queued sink for the same lines (the sink-equivalence test, with DraoiHexWorldHydrology Feature 5's AC 26).
3. With no layer list the adapter appends no layers. With one, it appends exactly those layers every week.
4. The observer hook is called once per committed week, in order. `RunData` returns its data, or null when no observer is set.
5. In Coupled mode the adapter's hydrology input equals the owned weather runner's published `waterToGround` every week.
6. Each new `ExecutorKind` gives a bit-identical result to serial on a hand-built grid.

### Run table and agreement
7. The Scripted and Coupled plans contain exactly the runs in the table. Every registered check of a mode is fed by a run of that mode, and no Coupled check is in the Scripted registry.
8. `ScaledWaterInput` scales only rain (at 1.0 it is bit-identical). `TailedWaterInput` reaches exactly 1,300 weeks and repeats the preset's base values.
9. **Live vs runner:** the stage's live module (Feature 1) and the adapter on the same world and preset give identical weekly summaries for weeks 1 to 52.
10. The same plan run twice gives identical `measured` for every check.

### SLOW tests and report
11. Both SLOW tests fail on a scripted `HardFail`, `InvalidWorld` and `Incomplete`, warn on `MagnitudeMisses`, and write their reports under `out/CoW/hydrology_testbed/`.
12. The report carries each check's feeding `runs[]` and the performance numbers, and performance never changes the verdict.
13. The baseline records absent entries only, and only when the flag is set.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| PD-012 | No modules in Draoi | `HydrologyAdapter` is a plain class; the run table and summariser are CoW |
| PD-009 | Outputs under `out/` | Reports under `out/CoW/hydrology_testbed/` |
| PD-015 | Verdicts are `SLOW_` GoogleTests | Two SLOW tests, no stage path |
| GDD AD-03 / AD-05 | Verdict runs Scripted; checks numeric | The Scripted plan has no weather and no Coupled checks |
| GDD AD-07 | Performance report-only | No budgets in the verdict |
| DFS-002 | `Run` reads only the captured copy | Uses `HydrologyRunner` |

## Test Plan

- **Adapter first** (Draoi, hand-built grids): equivalence to a direct runner loop, sinks, observer hook, executors, Coupled hand-off.
- **Then the run table** against fakes: plan composition, scaled and tailed inputs.
- **Then live-vs-runner** on hand-built terrain.
- **Then the two SLOW tests** on stub worlds.

Iterate with `--layer draoi` and `--layer cow` filters, with one full run at the end. The gap audit is the last plan task. **Proof task:** the first SLOW runs. Their results, including any hard fails, go in the plan, and each Default magnitude is recorded only with your sign-off.

## Open Design Questions

1. **Run time.** At 25 years the Scripted plan is about 14,000 weekly steps (it was about 57,000 at 100 years). Measure it on the first run and report it. If it's still over about 10 minutes in Debug, run H8 on one world only.
2. **Does `BaselineStore` key by preset?** If not, fold the preset into the world key (`coast/melt_pulse`). That needs no runner change.

## Resolved Design Decisions

1. **Generic Draoi adapter plus a CoW run table** (2026-12-14, user confirmed the Draoi part). *Replaced:* a CoW `HydrologyTestbedHeadlessRunner` with its own test plan, report, verdict rule and launcher. *Why:* the shared runner already has all of these. Weather proved the split.
2. **Two SLOW tests, no `CoupledOnly`** (2026-12-14). *Replaced:* a Scripted report listing Coupled checks under `coupledOnly[]`, with the Coupled runs "blocked on weather". *Why:* weather is built, and a separate plan keeps the Scripted verdict weather-free with no new state.
3. **No stage path** (PD-015, 2026-12-04). *Replaced:* a worker job with progress and cancel, `cow.hydrologytestbed.run/report/baseline/livesmoke`, DiaAutomation, and in-stage `Generating`/`Prechecks` phases.
4. **No world generation in the runner** (2026-12-04, narrowed 2026-12-10). *Replaced:* generating curated preset + seed worlds with prechecks at run time. Worlds come from a baked-world source, stub worlds for now.
5. **25-year long runs** (user, 2026-12-14). *Replaced:* 5,200-week (100-year) H8, H9 and C3 runs. *Why:* the run time. The 100-year reachability proof stays with DraoiHexWorldHydrology Feature 6's R-Reach `SLOW_` test.
6. **Dropped with WeatherTestbed (2026-12-14):** the edge-case coverage table, exclusive performance runs (P1–P3), and the timestamped report archive.

## Status

**Status:** `Approved` (2026-12-14, user). Rewritten the same day from the 2026-11-24 design. No code. Plan: headless-runner.plan.md. Next: implement (see the plan for the build order).
