# Feature Spec: DraoiHexWorldSimRunner Baseline, Edge Cases and Report (Feature 2)

**Parent:** @docs/specs/applications/draoi/systems/draoihexworldsimrunner/draoihexworldsimrunner.md (Feature 2)
**Status:** `Approved` (2026-12-06)
**Gameplay Domains:** world generation, weather
**Depends on:** Feature 1 (check kit, Done): `CheckResult`, `CheckState`, `CheckKind`, `ICheck`.
**Consumed by:** Feature 3 (runner core fills the report and calls the store), WeatherTestbed F2 rows 17-20 (thin consumers), HydrologyTestbed and EcologyTestbed later.

## Summary

Three generic, I/O-light pieces the runner and every sim's checks need, added to the `DraoiHexWorldSimRunner` package:

1. **`BaselineStore`**: frozen magnitudes for Default checks, per world, with load, lookup, compare, record and serialize. Moved in from WeatherTestbed F2's spec (rows 17-20) and generalised.
2. **`EdgeCaseTable`**: a loader and validator for a sim's edge-case coverage file (`covered` with run ids, or `untested` with a reason), checked against the sim's own expected id list and run ids.
3. **Report model, JSON builder and atomic writer**: the typed run report (verdict, world, runs, checks, baseline outcome, edge cases, performance, environment) and `AtomicWrite`, shared by the report and any baseline file write.

No runner, plan, verdict rule or adapter here (Features 3-4). The report is a data model plus a builder; Feature 3 fills it.

## Goals

1. `BaselineStore` behaves exactly as WeatherTestbed F2's spec describes (±10% relative, ±0.01 absolute when the baseline is under 0.1, first-run rule, no-force record adds only absent entries) and is the only baseline code in the repo.
2. `Load` is all-or-nothing and `Serialize` is byte-stable, so a recorded baseline diffs cleanly in review.
3. `EdgeCaseTable` makes a silently skipped edge case impossible: every expected id appears exactly once with a reason or a covering run.
4. The report is deterministic: the same results give byte-identical JSON apart from the `environment` block; writes are atomic.
5. Public API uses Dia containers and `String*` (PD-004); jsoncpp only at the serialization edge; no CoW or sim-specific include.

## Non-Goals

- The verdict rule and performance block logic (Feature 3). The report model carries the fields only.
- Authoring any sim's `edge_cases.json` or `baseline.json` content (game content; Weather's stays in CoW).
- Deciding where a shipped baseline file lives or its path: callers pass paths (PD-009).
- Reading or writing files in the store itself: `Load`/`Serialize` work on `Json::Value`; only `AtomicWrite` touches disk.

## Design

All in namespace `Draoi::HexWorld::SimRunner`; files `BaselineStore.h/.cpp`, `EdgeCaseTable.h/.cpp`, `RunReport.h/.cpp`, `AtomicWrite.h/.cpp`, tests in `DraoiTests` (suite prefix `SimRunner`). Types follow `CheckTypes.h` (ids are `StringCRC`, text is `String*`).

### BaselineStore
- Envelope `draoi.simrunner_baseline` version 1: `{ format, version, worlds: { <world>: { <checkId>: { value, thresholdsOnly? } } } }`. Check ids already carry their sim prefix (`weather_testbed.t1.*`), so no extra sim level is needed.
- `Load(const Json::Value&, BaselineError&)`: atomic (a failed load leaves the store unchanged); rejects an unknown key, a non-finite value, a wrong `format` or `version`.
- `Lookup(world, check, double&)`, and `Compare(const CheckResult& defaultCheck, world)` returning the state **and** whether an entry existed (`recorded`), so the runner can list `baseline.unrecorded[]`.
- Compare rules: no entry -> judge against the check's own threshold (`Pass` if the check already passed, else `MagnitudeMiss`); entry -> `Pass` when `measured` is within ±10% relative of the entry, or ±0.01 absolute when the entry is under 0.1, boundaries inclusive; otherwise `MagnitudeMiss`. A non-finite `measured` is `MagnitudeMiss`. Only `kind == Default` results are compared.
- `Record(world, results, force, BaselineError&)`: records Default results whose state is `Pass` or `MagnitudeMiss` with a finite `measured`; without `force` only absent entries are added and existing ones stay byte-identical; with `force` all of that world's entries are replaced. Never implicit: the caller passes the flag.
- `Serialize(Json::Value&)`: keys in sorted order, doubles with 17 significant digits, round-trips with `Load`.

### EdgeCaseTable
- Envelope `draoi.simrunner_edge_cases` version 1: `{ format, version, sim, cases: [{ id, status: "covered"|"untested", runs?: [...], reason? }] }`.
- `Validate(table, expectedIds, knownRunIds, EdgeCaseError&)`: fails on a missing, extra or duplicate id, an `untested` entry with no reason, a `covered` entry with no runs, and a `covered` run id not in `knownRunIds`. The sim supplies `expectedIds` (for Weather: EC-01 to EC-20) and the plan supplies `knownRunIds`.
- The validated table is copied into the report unchanged.

### Report model and writer
- `RunReport` (Dia containers) with sections `verdict`, `world {id, preset, seed, size, revision}`, `runs[{id, weeks, executor, elapsedMs}]`, `checks[CheckResult]`, `baseline {recorded[], missed[], unrecorded[]}`, `edgeCases[...]`, `performance` (optional, informational), `environment`. `verdict` is a plain enum here (`Pass`, `MagnitudeMisses`, `Incomplete`, `HardFail`, `InvalidWorld`, `Cancelled`); the rule that picks it is Feature 3's.
- `BuildReportJson(const RunReport&, Json::Value&)`: envelope `draoi.simrunner_report` version 1, fixed key order, checks in the order given, hard-fail entries carry `reopenSection`.
- `AtomicWrite(path, bytes, error)`: write to a temp file beside the target, flush, then rename over it; an interrupted write leaves the previous file or none, never a half file.

## Acceptance Criteria

1. `BaselineStore::Load` rejects an unknown key, a non-finite value, a wrong `format` and a wrong `version`; after any failed `Load` the store is exactly as before (serialize before/after is byte-identical).
2. `Compare` with no entry gives `Pass` for a check that met its threshold and `MagnitudeMiss` otherwise, and reports `recorded == false`.
3. `Compare` with an entry: exactly +10% and -10% of the baseline pass, just beyond them miss; for an entry under 0.1, exactly ±0.01 pass and just beyond miss; a non-finite `measured` is a miss; a Hard result is not compared.
4. `Record` without `force` adds only absent entries and leaves every existing entry byte-identical; with `force` it replaces that world's entries and leaves other worlds untouched; Pending, InvalidWorld, Hard and non-finite results are never recorded; record-then-compare passes.
5. `Serialize` emits sorted keys and 17-digit doubles, round-trips through `Load`, and two stores built in different insertion orders serialize identically.
6. `EdgeCaseTable::Validate` rejects a missing, an extra, a duplicate and a reason-less entry, a `covered` entry with no runs, and a `covered` run id outside `knownRunIds`; a correct table passes and is reproduced in the report.
7. `BuildReportJson` carries every section, the same `RunReport` gives byte-identical JSON on repeat (ignoring `environment`), and a Hard fail entry carries its `reopenSection`.
8. `AtomicWrite` replaces an existing file whole; a write forced to fail midway (injected) leaves the original file intact and no temp file behind.
9. No file in the new code includes anything from `Cluiche/` or a sim package; `dia check deps` and `dia check arch` are clean; `dia run googletest --layer draoi --filter="SimRunner*" --shards 2` passes.
10. WeatherTestbed F2's `BaselineStore` scaffold in CoW is deleted and its rows 17-20 are satisfied by tests in CoW that exercise the Draoi store with weather check results (thin consumer tests, not a second implementation).

## Binding Decisions

PD-004 (Dia containers in public API; jsoncpp at the edge), PD-009 (no hard-coded output paths; caller supplies them), PD-011/012/013 (plain library, no CoW include), system decisions 1 and 4.

## Decisions (resolved 2026-12-06, user: proposals accepted)

1. **Baseline key names.** `Record` takes a name lookup supplied by the registry (`NameOf(StringCRC)`); the store keeps the names it records or loads; `Load` hashes each name to a `StringCRC`; a result whose id has no known name makes `Record` fail with the id named. `ICheck` is not changed.
2. **NaN under Compare** is `MagnitudeMiss`, not `Pending`.
3. **Report model breadth.** Weather's sections plus one optional free-form per-sim JSON block; no typed extension point until a second sim needs one.

## Open Design Questions

None outstanding.

## Tasks

1. `AtomicWrite` (and its failure-injection seam). Mechanical, sonnet.
2. `BaselineStore`: Load/Lookup/Compare, RED then GREEN.
3. `BaselineStore`: Record/Serialize, RED then GREEN.
4. `EdgeCaseTable` loader and validator, RED then GREEN.
5. `RunReport`, `BuildReportJson`, RED then GREEN.
6. CoW side: delete the empty `BaselineStore` scaffold; thin consumer tests for WeatherTestbed F2 rows 17-20; plan and spec updates.
7. Exhaustive pass, observation scan (expect: nothing, pure; `AtomicWrite` failure path returns an error, no log), scoped verification (`dia check deps`, `dia check arch`, `dia docs precommit`).
