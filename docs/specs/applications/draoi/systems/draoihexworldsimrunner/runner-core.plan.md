# Plan: DraoiHexWorldSimRunner Runner Core (Feature 3)

**Spec:** @docs/specs/applications/draoi/systems/draoihexworldsimrunner/runner-core.md
**Status:** Done

Adds file pairs to `Draoi/HexWorld/DraoiHexWorldSimRunner/`: `BakedWorld.h`, `WorldSimAdapter.h`, `RunPlan.h/.cpp`, `RecordingTrace.h/.cpp`, `VerdictRule.h/.cpp`, `PerformanceBlock.h/.cpp`, `CheckRegistry.h/.cpp`, `SimRunner.h/.cpp`, plus `Testing/StubWorldSource.h`, `Testing/ScriptedAdapter.h`, `Testing/ScriptedCheck.h`. Rows run in order (shared vcxproj and `DraoiTests` wiring). Nothing is committed by this session; the user commits.

## Implementation Patterns

- Namespace `Draoi::HexWorld::SimRunner`; follow `CheckTypes.h`, `BaselineStore.h` and `RunReport.h` for style. Ids `Dia::Core::StringCRC`, text `String*`, errors as `struct XError { String256 message; }` out-parameters returning `bool`; no exceptions, no logging.
- Reuse Feature 1 and 2 types (`CheckResult`, `ICheck`, `CheckInputs`, `WorldInfo`, `IWorldSimTrace`, `EvaluateWithGuards`, `BaselineStore`, `NameLookup`, `AtomicWrite`, `EdgeCaseTable`, `RunReport`, `Verdict`, `PerformanceLabel`). Additive changes to `RunReport` only (`ReportCheck.runs`, `ReportRun.error`, emitted only when non-empty).
- `DynamicArray` of elements holding a heap `DynamicArray` is unsafe: plan elements use fixed `DynamicArrayC`. STL only in `Testing/` and `.cpp` private implementation.
- Tests in `Draoi/Tests/DraoiTests/`, suite prefix `SimRunner`. Verify scoped: `dia run googletest --layer draoi --filter="SimRunner*" --shards 2`.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Types and seams: `BakedWorld`, `IBakedWorldSource`, `IWorldSimAdapter`, `RunPlan` with validation | RED-GREEN: AC 1 (plan validation), AC 6 (types carry plan data to Start, tested with the scripted adapter in row 5) | Done | sonnet | RED was link failure (7 unresolved CheckRegistry/RunPlan); GREEN 7 SimRunnerRunPlan tests, 14 ran across 2 shards; AC 6 covered in row 5; added plan rules: recordTrace=false run may not feed or be a comparison, no self comparison |
| 2 | `RecordingTrace` | AC 7, 8 prerequisites: append, Has, Cell, WeekCount, regions | Done | sonnet | 7 SimRunnerRecordingTrace tests pass (2 shards); week 1-based; absent reads 0; AppendLayer rejects no open week, wrong count, duplicate layer in week |
| 3 | `VerdictRule::Derive` | RED-GREEN: AC 11, 12 | Done | sonnet | RED was link failure (VerdictRule::Derive unresolved); 12 SimRunnerVerdictRule tests (2 shards x6) pass; Default+Fail counts as a miss; precedence and never-Cancelled swept |
| 4 | `PerformanceBlock` and labelling | AC 13 (label, never in verdict) | Done | sonnet | 10 SimRunnerPerformance tests pass (2 shards); step budget compares p95 step CPU (spec left statistic open); IsDebugBuild via DIA_DEBUG/_DEBUG, Debug always NotMeasured |
| 5 | `CheckRegistry`, `SimRunner::Run` over scripted adapter and stub source, test doubles | AC 2-8, 9, 10, 14, 15 | Done | sonnet | 36 SimRunnerRunner tests (2 shards x18) pass incl. AC 2-10, 14, 15; decisions: world block = first selected run's world; reports/aggregate perf over all completed runs (incl recordTrace=false); check fed by several runs reports worst result by rank InvalidWorld>Fail>Pending>MagnitudeMiss>Pass; Compare only for Default Pass/MagnitudeMiss; verdict name in JSON is lowercase 'pass'; options use pointers for source/adapter, ReportEnvironment reused as BuildInfo |
| 6 | Report fill and atomic write over Feature 2 `RunReport` and `AtomicWrite` | AC 16, 17 | Done | sonnet | Report fill and AtomicWrite covered by SimRunnerRunner tests (AC 16, 17); additive RunReport fields ReportRun.error and ReportCheck.runs emitted only when non-empty; write failure returns writeError and verdict; plan/options errors return executed=false and write nothing |
| 7 | Trace export option and `ITraceSink` seam | RED-GREEN: AC 19 | Done | sonnet | RED was compile failure (ITraceSink, TraceExportMode undefined); 6 SimRunnerTraceExport tests (2 shards x3) pass; export happens at trace release; failed runs never exported; null sink with mode on = options error |
| 8 | Gap audit of AC 1-19 and edge tests (no mutation checks) | Edge tests pass | Done | sonnet | AC 1-19 each have a test; audit found a vacuous Pass when a world filter matched no run: now Incomplete; 13 edge tests (TestSimRunnerRunnerEdge); no mutation checks; 238 SimRunner tests pass (2 shards x119) |
| 9 | Observation Opportunity Scan, implement High findings only | Scan result | Done | sonnet | No High findings: load, Start, step, baseline-record and write failures are all surfaced in the report or RunOutcome (no log in a plain Draoi library). Low: no per-run performance rows in the report (aggregate only), no IHealthReporter (not a service) |
| 10 | Scoped verification: `dia run googletest --layer draoi --filter="SimRunner*" --shards 2`, `dia check deps`, `dia check arch`, `dia docs precommit` | All clean | Done | haiku | SimRunner* 238 ran 238 passed (2 shards); dia check deps OK (170 modules); dia check arch 0 violations; dia docs precommit PASS; no CoW or DraoiHexWorldWeather include in new files |
