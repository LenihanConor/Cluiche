# System Spec: DraoiHexWorldSimRunner

**Parent:** @docs/specs/applications/draoi/draoi.md
**Status:** `Approved` (2026-12-06)
**Origin:** Tool tiers programme C2 (@docs/research/tool_tiers_hexworld_worldsim/summary.md, PD-015). Requirements drawn from WeatherTestbed Features 2 and 3 and HydrologyTestbed's headless-runner and checks specs, which all name this system.
**Gameplay Domains:** world generation, weather, hydrology, ecology

## Summary

The shared, headless verdict machine for the hex-world sims. A plain Draoi library that loads a baked world, drives a sim through a small per-sim adapter on a synchronous launcher, records the committed fields week by week into a trace, evaluates a registered set of checks, derives one verdict by a stated rule, compares magnitudes against a baseline store, and writes a report. It owns the generic **check kit** (result model, `ICheck` and guard harness, trace interface, `BaselineStore`, `ScriptedTrace`, edge-case table, verdict rule, report writer). Each sim's checks, run plan and thresholds stay with the game that owns the GDD. Weather is the first adapter.

The same code runs three ways: a `SLOW_` GoogleTest on every sim change, the editor's in-process run (PD-015, later), and any future tool. No stage, bus, module, command or rendering.

## Problem

WeatherTestbed F2/F3, HydrologyTestbed and EcologyTestbed each specify their own result model, trace, runner, baseline store, verdict rule and report. PD-015 moved the verdict out of the stage into `SLOW_` GoogleTests over baked bundles, which makes the three runners the same machine with different checks. Building it three times in CoW would duplicate about a dozen types and keep the editor from using the same code the tests use.

## Goals

1. One runner and one kit serve every hex-world sim; a sim plugs in through an adapter, a game plugs in its checks and run plan.
2. A run is synchronous, deterministic and stage-free; the same plan on the same bundle gives a byte-identical report apart from the environment block.
3. One stated verdict rule, with performance reported but never changing the verdict.
4. `baseline.json` is owned here: recording is an explicit flag, never implicit, and only ever adds absent entries unless forced.
5. The editor can later run the same plan in-process with the same seeds and bundles (parity with the `SLOW_` verdict).
6. WeatherTestbed F2's already-built types move here with no behaviour change.

## Non-Goals

1. The checks' content, thresholds and the run plan tables: they are game content (GDD) and stay in CoW (`WeatherTestbedWeatherChecks`, `WeatherTestbedTestPlan`).
2. ~~Baking test worlds and the bake-time prechecks (HexWorldTestWorlds task).~~ Now Feature 5 ([bake-test-worlds.md](bake-test-worlds.md), Draft 2026-12-10); the baked worlds themselves and the CoW bake command stay CoW content.
3. The editor's in-process sim host and run UI (T-2 / World Tooling).
4. Stages, modules, commands, DiaAutomation, cards, graphs (WeatherTestbed F1, F4, F5).
5. Equation correctness of any sim (each sim's own tests).
6. Hydrology and Ecology adapters: each adds its adapter in its own spec after Weather proves the seam.

## Layer and placement (confirmed with the user 2026-12-06)

Draoi plain library (PD-011, PD-012, PD-013): no module, no processing-unit affinity, no bus, no singleton. It depends on Dia and on `DraoiHexWorld` core; the Weather adapter depends on `DraoiHexWorldWeather`. Nothing here includes CoW. The kit has three real consumers (Weather, Hydrology, Ecology testbeds), which satisfies the admission test. **Moves in from CoW:** F2's `CheckTypes.h`, `WeatherTrace.h` (generalised, see below), `Testing/ScriptedTrace.h`, `EvaluateWithGuards`, and later `BaselineStore`. **Stays in CoW:** `WeatherLayer`-specific checks, the run table, thresholds, `baseline.json` contents and the `SLOW_` test files.

## Design

### Kit (generic)
- `CheckKind { Hard, Default }`, `CheckState { Pass, Fail, MagnitudeMiss, Pending, InvalidWorld }`, `CheckResult` (as built in F2: id, test, kind, state, double measured/threshold, detail, reopenSection).
- `ICheck`: id, test number, kind, `Requirements()` (layers bitmask, minWeeks, firstWeek, needsComparison), `Evaluate(CheckInputs)`. `EvaluateWithGuards` returns `Pending` for missing layers or weeks and for a missing comparison run.
- `IWorldSimTrace`: week count, `Has(layer, week)`, `Cell(layer, week, cell)`, terrain and region views, parameters. **Layers are adapter-defined ids** (a small integer plus a name table the adapter supplies) so Weather's 10 layers and Hydrology's layers share one interface. `ScriptedTrace` builds one for tests.
- `BaselineStore`: load/lookup/compare (+-10% relative, +-0.01 under 0.1)/record/serialize, atomic load, stable bytes. Envelope `draoi.simrunner_baseline` v1 (sim-qualified keys).
- `VerdictRule`: `Cancelled > InvalidWorld > HardFail > Incomplete > MagnitudeMisses > Pass` (kept from WeatherTestbed F3; `Cancelled` is retained for the editor's later use).
- `EdgeCaseTable` loader/validator and the report model + JSON builder; atomic writer (temp file then rename).

### Runner
- `IWorldSimAdapter`: `Start(const BakedWorld&, SimParams, SetupList)`, `StepWeek()`, `CommittedLayers(trace&)`, `GetLastProfile()`, executor selection (capped, reverse-order 7-range for determinism proofs).
- `RunPlan` (data from the game): runs with world, weeks, spin-up, setup commands, executor, and which checks each feeds; exclusive performance runs last.
- `SimRunner::Run(plan, checks, baseline, options)` on a **synchronous launcher**; options include `recordBaseline` (explicit) and an output directory supplied by the caller (PD-009 `out/<App>/...`). No job system, progress or cancel in version 1.
- Worlds enter through `IBakedWorldSource` (bundle id to terrain). The real source wraps DraoiHexWorldAssetBundle F1-F2; tests use a stub.
- Performance block: per-step CPU max/mean/p95, wall ms, labelled `Within | Over | NotMeasured (Debug)`; informational only.
- Report envelope `draoi.simrunner_report` v1: verdict, world, runs, checks, baseline `{recorded, missed, unrecorded}`, edge cases, performance, environment.

### Weather adapter (first)
Wraps `WeatherRunner` and the direct command sink, applies preset runs with the start-week offset, records the 10 committed layers. Placement inside this package keeps the dependency one-way (SimRunner depends on Weather, not the reverse).

### The `SLOW_` hook
A small test helper in `DraoiHexWorldSimRunner/Testing/` runs a plan and fails on `HardFail`, `InvalidWorld`, `Incomplete`, prints `MagnitudeMisses` as warnings and writes the report. CoW's `SLOW_WeatherTestbedVerdict` is a thin file that supplies the checks, plan and bundles.

## Features

| Feature | Spec | Status |
|---------|------|--------|
| 1. Kit move and generalisation (types, trace, harness, ScriptedTrace) | @docs/specs/applications/draoi/systems/draoihexworldsimrunner/check-kit.md | Done (2026-12-06) |
| 2. BaselineStore, EdgeCaseTable, report model and atomic writer | @docs/specs/applications/draoi/systems/draoihexworldsimrunner/baseline-edgecases-report.md | Done (2026-12-06) |
| 3. Runner core (adapter seam, plan, synchronous launcher, verdict, performance) | @docs/specs/applications/draoi/systems/draoihexworldsimrunner/runner-core.md | Done (2026-12-08) |
| 4. Weather adapter and `SLOW_` hook | @docs/specs/applications/draoi/systems/draoihexworldsimrunner/weather-adapter.md | Done (2026-12-08) |
| 5. Bake test worlds (recipes, bake-time prechecks, recorded hash) | @docs/specs/applications/draoi/systems/draoihexworldsimrunner/bake-test-worlds.md | Approved (2026-12-10) |

Feature specs are written on demand. WeatherTestbed F2 rows 4-16 (helpers and the nine checks) continue in CoW meanwhile; F2 rows 17-20 (baseline) wait for Feature 2 here.

## Impact on existing plans
- WeatherTestbed F2: tasks 1-2 types and harness move in Feature 1 here (mechanical move plus rename of namespace); rows 17-20 become consumers of Feature 2 here.
- WeatherTestbed F3: shrinks to the CoW run table, checks wiring and the `SLOW_` file; `RecordedTrace` becomes the Weather adapter's trace recorder.
- HydrologyTestbed headless-runner and Ecology: re-pointed at this system when they are built.

## Binding Decisions

| ID | Decision | Applies because |
|---|---|---|
| PD-004 | No STL containers in public APIs | Public kit types use Dia containers and `String*`; STL only inside `Testing/` helpers and private implementation (F2 `ScriptedTrace` already does). |
| PD-009 | Generated output under `Cluiche/out/<AppName>/` | Reports and baselines the runner writes go to a caller-supplied path under `out/`; the library hard-codes none. |
| PD-011 / PD-012 / PD-013 | Layers point down; Draoi has no modules; sims are scheduler-agnostic | The runner is a plain synchronous library with no CoW include. |
| PD-015 | Editor runs sims in-process through the same runner code | Drives the synchronous, stage-free, caller-supplied-paths design. |

## Decisions (resolved 2026-12-06, user)

1. **Layer ids are `StringCRC` names** declared by each adapter (e.g. `weather.precipitation`), not integers and not one shared enum, so coupled runs can hold weather and hydrology layers in one trace without coupling the packages. `CheckRequirements.layers` becomes a short list of ids (replacing F2's built `uint32_t` bitmask and `LayerBit()`); Weather's 10-value `WeatherLayer` enum maps to names in its adapter.
2. **The Weather adapter lives in this package** under `Adapters/Weather` (one-way dependency: SimRunner depends on `DraoiHexWorldWeather`). If the package grows a dependency on every sim, split per sim later (mechanical).
3. **The kit types move immediately after approval**, before WeatherTestbed F2 rows 7-16 are written, so the nine checks are written once against the Draoi types. F2 rows 4-6 (distance, aggregates, storm tracker) do not use the kit types and proceed in parallel. Approving this spec is the escalation-rule sign-off for the new Draoi package.
4. **Bundle seam:** `IBakedWorldSource` returns a plain `BakedWorld` struct defined here (terrain, id, size, hash). CoW's DraoiHexWorldAssetBundle adapter fills it; no bundle or envelope type enters the kit, so this package never depends on DraoiHexWorldAssetBundle.
5. **Cancel and progress are dropped** for version 1 (PD-015 removed the in-stage job). The editor can add an optional callback later without changing the interface.

## Open Design Questions

None outstanding. Feature specs surface their own questions.
