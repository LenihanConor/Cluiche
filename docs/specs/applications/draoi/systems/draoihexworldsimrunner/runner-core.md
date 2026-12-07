# Feature Spec: DraoiHexWorldSimRunner Runner Core (Feature 3)

**Parent:** @docs/specs/applications/draoi/systems/draoihexworldsimrunner/draoihexworldsimrunner.md (Feature 3)
**Status:** `Approved` (2026-12-06)
**Gameplay Domains:** world generation, weather
**Depends on:** Feature 1 (check kit, Done): `CheckTypes.h`, `WorldSimTrace.h`, `CheckGuards.h`. Feature 2 (@docs/specs/applications/draoi/systems/draoihexworldsimrunner/baseline-edgecases-report.md): `BaselineStore.h`, `AtomicWrite.h` (built); `EdgeCaseTable` and `RunReport` (rows 4-5 of its plan, **not yet built at drafting time**: Feature 3 tasks that fill the report start after them).
**Consumed by:** Feature 4 (Weather adapter and `SLOW_` hook), HydrologyTestbed and EcologyTestbed adapters later, the editor's in-process run (PD-015, later).
**Requirements source:** WeatherTestbed Feature 3 (@docs/specs/applications/cow/systems/weathertestbed/headless-runner.md), only what survives its 2026-12-04 tool-tier amendment and the system spec decisions 4 and 5.

## Summary

The generic runner. A game supplies a `RunPlan` (data), a set of `ICheck`s, a world source and an adapter; `SimRunner::Run` executes the plan runs sequentially on a synchronous launcher, records each run's committed layers into a trace, evaluates the checks each run feeds, judges Default checks against the baseline, derives one verdict by a stated rule, measures performance (informational), fills Feature 2's `RunReport` and writes it through `AtomicWrite` to a caller-supplied directory. No sim, no stage, no job system, no progress or cancel, no CoW include.

Adds to the package: `IWorldSimAdapter`, `BakedWorld` + `IBakedWorldSource`, `RunPlan`, `RecordingTrace`, `VerdictRule`, `PerformanceBlock`, `SimRunner`. The Weather adapter and the `SLOW_` hook are Feature 4.

## Goals

1. One `SimRunner::Run(plan, checks, baseline, options)` serves any sim that implements `IWorldSimAdapter`; nothing in it names weather.
2. A run is synchronous, stage-free and deterministic: the same plan, world source and adapter give identical check `measured` values and a byte-identical report apart from the `environment` block and timings.
3. One stated verdict rule; performance is reported and never changes the verdict.
4. Baseline recording is an explicit option (`recordBaseline`), never implicit; the runner never decides an output path (PD-009).
5. A missing, failed or empty world is `InvalidWorld`, not a sim fail; the runner never throws and never passes or fails on missing data.
6. The runner holds no global or static state, so the editor can later run it in-process alongside other work (PD-015).

## Non-Goals

- The Weather adapter, the `WeatherLayer` to id table, storm-cell chooser, preset start-week offset and the `SLOW_` hook (Feature 4).
- The real bundle source wrapping DraoiHexWorldAssetBundle (CoW supplies it; the kit has no bundle type, system decision 4). Tests use a stub.
- Checks' content, thresholds and the run-plan tables (game content, stay in CoW).
- Worker jobs, progress, cancel, prechecks, commands, DiaAutomation (dropped by PD-015 and system decision 5).
- Writing `baseline.json` to a shipped location: the runner returns the updated store and writes a file only when the caller passes a path.

## Design

All in `Draoi::HexWorld::SimRunner`; files `WorldSimAdapter.h`, `BakedWorld.h`, `RunPlan.h`, `RecordingTrace.h/.cpp`, `VerdictRule.h/.cpp`, `PerformanceBlock.h/.cpp`, `SimRunner.h/.cpp`; tests in `DraoiTests` (prefix `SimRunner`), test doubles (stub world source, scripted adapter) in `Testing/`. Public API uses Dia containers and `String*` (PD-004). Types reuse `CheckResult`, `ICheck`, `CheckInputs`, `WorldInfo`, `IWorldSimTrace`, `LayerId` from Feature 1 (`CheckTypes.h`, `WorldSimTrace.h`) and `BaselineStore`, `AtomicWrite` from Feature 2; link, do not copy.

### BakedWorld and IBakedWorldSource
- `BakedWorld` (system decision 4): plain struct carrying terrain (an owning `IWorldView`-compatible terrain handle the adapter understands), `id` (`StringCRC` plus name), size, `hash` (content hash of the bake). No bundle or envelope type.
- `IBakedWorldSource::Load(StringCRC worldId, BakedWorld& out, WorldSourceError&)`; failure or an empty terrain makes every run on that world `InvalidWorld` with the reason in the report. Each `(world)` is loaded once per `Run` and reused by every run on it.

### IWorldSimAdapter
- `Start(const BakedWorld&, const SimParams&, const SetupList&, const RunConfig&)`: begins one run (spin-up weeks and executor are in `RunConfig`; the adapter performs spin-up). `SimParams` and `SetupList` are opaque to the kit: a small tagged data bag (`StringCRC` key to double/string) plus an ordered list of `SetupCommand { week, name, args }` the adapter applies between weeks.
- `StepWeek()` advances one published week. `CommittedLayers(RecordingTrace&)` hands the adapter the trace to append the just-committed layers to (adapter-defined `LayerId` names, Decision 1 of the system spec). `GetLastProfile()` returns `StepProfile { cpuMs, rangeCount }`.
- `ExecutorKind { Capped, ReverseOrder7 }` selected per run through `RunConfig`; the adapter maps it to its sim's executor (capped worker count for real parallelism; deterministic reverse-order 7-range for determinism proofs).
- One adapter instance runs one run at a time; the runner calls `Start` per run.

### RunPlan
Data from the game, built in code or loaded by the game; the runner only reads it.
- `RunSpec { id, world, weeks, spinUpWeeks, params, setup, executor, feeds[], exclusive, recordTrace }`. `feeds` lists the check ids the run supplies as primary and, for comparison checks, a `comparisonOf` run id (e.g. base-B compared with base-A).
- Ordering: runs execute in plan order, except `exclusive` runs, which always execute last and alone (nothing else running), so timings are uncontended. `recordTrace = false` records timings only (performance runs).
- Plan validation before any run: unique run ids, every `feeds` check id and `comparisonOf` run exists, every registered check is fed by at least one run (reported as a plan error with the id, run does not start). A world that fails to load invalidates only its dependent runs.

### RecordingTrace
- Implements `IWorldSimTrace` (WeatherTestbed F3's `RecordedTrace`, generalised): per-week, per-layer float arrays keyed by `LayerId`; `Has`, `Cell`, `WeekCount`, `LayerName`, `World()`, `Regions()` per the interface. Memory is bounded by the plan (weeks x layers x cells) and released when the run's checks are done.
- `SimKind()` is supplied by the adapter so checks can downcast to sim-specific views.

### SimRunner::Run
`Run(const RunPlan&, const CheckRegistry&, BaselineStore&, const RunOptions&, RunReport&)` returns a `RunOutcome { verdict, reportPath }`.
- `RunOptions { StringCRC world filter (empty = all), const char* outputDir, bool recordBaseline, bool forceBaseline (reserved, default false), const NameLookup* names, IBakedWorldSource&, IWorldSimAdapter&, BuildInfo environment }`. `outputDir` is mandatory for writing; if null the report is built and returned but nothing is written.
- Sequence: validate plan; load worlds; per run `Start`, spin-up, per week `StepWeek` then `CommittedLayers`; after each run evaluate its fed checks through `EvaluateWithGuards`; Default checks are judged by `BaselineStore::Compare`; when `recordBaseline` is set, `Record` is called once at the end without `force` (only absent entries added); fill `RunReport`; write the report through `AtomicWrite`.
- Synchronous launcher: everything runs on the calling thread; sim-internal parallelism belongs to the adapter's executor.

### Verdict rule
`Cancelled > InvalidWorld > HardFail > Incomplete > MagnitudeMisses > Pass`.

| Verdict | When |
|---|---|
| `Cancelled` | retained in the enum for the editor's later use; **never produced in version 1** (Decision 5) |
| `InvalidWorld` | a world fails to load, is empty, or any check is `InvalidWorld` |
| `HardFail` | any Hard check is `Fail`; each lists its `reopenSection` |
| `Incomplete` | any check is `Pending` |
| `MagnitudeMisses` | no higher row, but at least one Default check is `MagnitudeMiss` |
| `Pass` | every Hard check passes, none is `InvalidWorld` or `Pending`; a Default check with no baseline entry is judged against its own threshold and listed in `baseline.unrecorded[]` without preventing `Pass` |

`VerdictRule::Derive(results, worldFailures)` is a pure function over the results.

### Performance block
Per run with `recordTrace` or exclusive flag: spin-up wall ms, stepping wall ms, per-step CPU max, mean and 95th percentile from `GetLastProfile()`, range count and executor. Each result is compared with a budget supplied by the plan (`PerfBudget { wallMsLimit, stepCpuMsLimit }`, game data) and labelled `Within | Over | NotMeasured (Debug)`; Debug builds are always `NotMeasured`. Environment (build, cores, worker cap, git revision) is written alongside. The block is informational and listed first in the report; it never enters `VerdictRule`.

### Report fill
Feature 2's `RunReport` is filled as designed there (verdict, world, runs, checks in registry order, baseline `{recorded, missed, unrecorded}`, edge cases copied from a validated `EdgeCaseTable` if the options supply one, performance, environment) and serialised by its builder; check entries carry the run ids that fed them.

### Trace export (optional, decided 2026-12-06)
`RunOptions` carries `traceExport { mode: Off | FailingRuns | AllRuns, dir }`, default `Off`. When on, the runner hands each qualifying run's trace to an optional `ITraceSink` supplied by the caller (`FailingRuns` = runs that feed at least one check that did not Pass), before the trace is released. The sink writes a `dia.cell_history` export under `dir` (PD-009: caller-supplied). This feature defines the option and the sink seam and tests them with a recording sink; the concrete `dia.cell_history` writer is a later task (or the Editor Run tab's). A null sink with the option on is an options error reported before any run starts.

## Acceptance Criteria

### Plan and runner
1. `RunPlan` validation rejects a duplicate run id, a `feeds` check or `comparisonOf` run that does not exist, and a registered check fed by no run; each is reported by id and no run starts.
2. With a stub `IBakedWorldSource`, a scripted adapter and the synchronous launcher, a plan run completes and produces a report with every section present (verdict, world, runs, checks, baseline, edge cases when supplied, performance, environment).
3. The runner holds no global or static state: two `Run` calls in one process with identical inputs give identical `measured` values for every check.
4. Exclusive runs execute after all non-exclusive runs, in plan order, regardless of where they appear in the plan.
5. A world that fails to load, or loads empty, makes its dependent runs and checks `InvalidWorld` with the source's reason, while runs on other worlds still execute; the verdict is `InvalidWorld`.
6. `Start` receives the run's world, params, setup list and executor kind exactly as the plan states, and setup commands are handed to the adapter with their week (scripted-adapter test).
7. `recordTrace = false` runs append nothing to a trace but still produce performance numbers.
8. A comparison check receives the `comparisonOf` run's trace as `CheckInputs::comparison`; a check needing a comparison whose run was not planned is `Pending`.

### Determinism
9. The same plan run twice produces identical `measured` values for every check and a byte-identical report apart from timings and the `environment` block.
10. A plan with a capped run and a reverse-order 7-range run on a deterministic scripted adapter passes a comparison check; an adapter that diverges by one value in one cell fails it (proves the executor selection reaches the adapter).

### Verdict and baseline
11. Each verdict row is produced by a scripted check set (all Pass gives `Pass`; one Hard Fail gives `HardFail`; only a MagnitudeMiss gives `MagnitudeMisses`; one `InvalidWorld` gives `InvalidWorld`; one `Pending` gives `Incomplete`), and the precedence order holds when several apply.
12. `Cancelled` is never returned by `Run`; `VerdictRule::Derive` does not take a cancel input.
13. Performance numbers are present in the report and never alter the verdict, including an artificially over-budget run; a Debug build labels the block `NotMeasured (Debug)`.
14. With `recordBaseline = false` the baseline store is unchanged byte-for-byte; with `true` only absent entries are recorded and existing ones stay byte-identical; the report lists `recorded`, `missed` and `unrecorded` correctly.
15. Default checks with no baseline entry are judged against their own threshold and listed in `baseline.unrecorded[]`; they do not prevent `Pass`.

### Report and output
16. The report is written to `<outputDir>` through `AtomicWrite`; with a null `outputDir` nothing is written; an injected write failure leaves no partial file and `Run` returns the verdict with the write error noted in the outcome.
17. Hard-fail report entries carry their `reopenSection`; each check entry lists the run ids that fed it.
18. No file added by this feature includes anything from `Cluiche/` or from `DraoiHexWorldWeather`; `dia check deps` and `dia check arch` are clean; `dia run googletest --layer draoi --filter="SimRunner*" --shards 2` passes.
19. With `traceExport = FailingRuns` a scripted plan with one failing check calls the sink exactly once, for the run feeding it, before that trace is released; `AllRuns` calls it for every recorded run; `Off` never calls it; a null sink with the option on fails option validation before any run executes.

## Binding Decisions

| ID | Decision | Applies because |
|---|---|---|
| PD-004 | No STL in public APIs | Plan, trace, report and options use Dia containers and `String*`; STL only in `Testing/` helpers. |
| PD-009 | Output under `out/<App>/...` | `outputDir` is caller-supplied; the library hard-codes no path. |
| PD-011/012/013 | Plain Draoi library, no modules, scheduler-agnostic | Synchronous launcher; no job system, no CoW include. |
| PD-015 | Editor runs the same code in-process | Stage-free, stateless runner with caller-supplied paths. |
| System decisions 1, 4, 5 | StringCRC layer ids; `BakedWorld` plain struct; no cancel or progress | Trace keys, world seam, `Cancelled` unused. |

## Decisions (resolved 2026-12-06, user: all recommendations accepted)

1. **Check registry.** A minimal `CheckRegistry` lives in this package (add, iterate, `NameOf(StringCRC)`); the game fills it. It supplies the name lookup `BaselineStore::Record` needs and the full check set plan validation needs.
2. **`SimParams` / `SetupList`** are a tagged data bag (key to double or string, ordered commands), validated by the adapter's `Start`; a bad value becomes a run failure. The runner and plan are not templated, so a non-template editor host can use them.
3. **Trace retention and export.** A run's trace is kept only while a later run or check still references it (the plan names the comparison edges), then released. No disk spill in version 1. Separately, an optional **trace export** (below) writes a run's trace to the output directory for later viewing; it is not a memory mechanism.
4. **Performance budgets** are plan data (`PerfBudget` on the run). The kit labels results and never supplies a default budget; an absent budget gives `NotMeasured`.
5. **A run that fails in `Start` or mid-run:** the error is recorded on that run's report entry, every check it feeds is `Pending` (verdict `Incomplete`), and the other runs continue. `InvalidWorld` stays reserved for world and content problems.

## Open Design Questions

None outstanding.

## Tasks

1. Types and seams: `BakedWorld`, `IBakedWorldSource`, `IWorldSimAdapter`, `RunPlan` with validation (AC 1, 6), RED then GREEN. Sonnet.
2. `RecordingTrace` (AC 7, 8 prerequisites). Sonnet.
3. `VerdictRule::Derive` (AC 11, 12), RED then GREEN. Sonnet.
4. `PerformanceBlock` and labelling (AC 13). Sonnet.
5. `CheckRegistry` and `SimRunner::Run` over the scripted adapter and stub source (AC 2-5, 7-10, 14-15). Sonnet.
6. Report fill and atomic write using Feature 2's `RunReport` and `AtomicWrite` (AC 16-17); starts after Feature 2 rows 4-5. Sonnet.
7. Exhaustive pass, observation scan (expect: nothing; the load-failure and adapter-error paths are surfaced in the report, no log), scoped verification (`dia check deps`, `dia check arch`, `dia docs precommit`).
8. Trace export option and `ITraceSink` seam (AC 19), RED then GREEN, with a recording sink. The concrete `dia.cell_history` writer is not part of this feature. Sonnet.
