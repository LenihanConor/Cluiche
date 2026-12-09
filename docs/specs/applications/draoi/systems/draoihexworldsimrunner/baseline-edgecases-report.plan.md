# Plan: DraoiHexWorldSimRunner Baseline, Edge Cases and Report (Feature 2)

**Spec:** @docs/specs/applications/draoi/systems/draoihexworldsimrunner/baseline-edgecases-report.md
**Status:** Done

Adds four file pairs to `Draoi/HexWorld/DraoiHexWorldSimRunner/`. Rows run in order (shared vcxproj and `DraoiTests` wiring), one commit per row.

## Implementation Patterns

- Namespace `Draoi::HexWorld::SimRunner`; files `AtomicWrite.h/.cpp`, `BaselineStore.h/.cpp`, `EdgeCaseTable.h/.cpp`, `RunReport.h/.cpp` in the package root; follow `CheckTypes.h` / `CheckGuards.h` for style (ids `Dia::Core::StringCRC`, text `String*`, `DynamicArray` needs `Reserve(n)` before `Add`, empty with `RemoveAll()`).
- Public API uses Dia containers and `String*` (PD-004); jsoncpp (`DiaCore/Json/`) only in `.cpp` and in the `Json::Value` entry points; STL only in `Testing/` and private implementation.
- Add new files with `dia docs vcxproj-add DraoiHexWorldSimRunner <file> --filter ...` and the test files with `dia docs vcxproj-add DraoiTests`; tests in `Draoi/Tests/DraoiTests/`, suite prefix `SimRunner`, one test file per feature piece (`TestSimRunnerAtomicWrite.cpp`, `TestSimRunnerBaseline.cpp`, `TestSimRunnerEdgeCases.cpp`, `TestSimRunnerReport.cpp`).
- Errors: small `struct XError { String256 message; }` out-parameters returning `bool`, as in the check kit; no exceptions, no logging.
- Verify scoped: `dia run googletest --layer draoi --filter="SimRunner*" --shards 2`.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | Plan check: confirm the jsoncpp include path used by Draoi packages (`DiaCore/Json/`), whether `DraoiHexWorldSimRunner.vcxproj` already references DiaCore json, and a failure-injection seam for `AtomicWrite` | Notes only | Done | haiku | Read-only; Done; 47 SimRunner tests pass (2 shards); deps/arch clean |
| 1 | `AtomicWrite(path, bytes, AtomicWriteError&)` with an injectable write hook for failure tests | AC 8 | Done | sonnet | Temp file beside target, flush, rename over; failure leaves original and no temp file; Done; 47 SimRunner tests pass (2 shards); deps/arch clean |
| 2 | `BaselineStore` Load / Lookup / Compare, RED then GREEN | AC 1, 2, 3 | Done | sonnet | Failed Load leaves store unchanged; boundaries exactly 10% and 0.01 inclusive; NaN is MagnitudeMiss; Hard not compared; Compare exposes `recorded`; RED was link-failure only at build time; retroactive RED 2026-12-06 against an inert stub: 38 of 40 tests FAIL, 2 pass vacuously (pure rejection tests, now also assert err.message is set); 22 tests, 69 SimRunner pass; Compare has 1e-9 relative slack on boundaries; DynamicArray::Swap heap corruption noticed (Dia bug, untouched) |
| 3 | `BaselineStore` Record / Serialize, RED then GREEN | AC 4, 5 | Done | sonnet | `Record` takes a name lookup; unknown id fails naming it; compare serialized bytes for byte-identical claims; insertion-order independence; Record stages all entries first: unknown name fails and changes nothing even with force; zero-entry world not preserved by Serialize; NameLookup is fn pointer + context |
| 4 | `EdgeCaseTable` loader and validator, RED then GREEN | AC 6 | Done | sonnet | Envelope `draoi.simrunner_edge_cases` v1; 19 tests; Parse atomic; EdgeCaseEntry.runs is DynamicArrayC<String64,8> (nested DynamicArray in DynamicArray loses contents) |
| 5 | `RunReport` model and `BuildReportJson`, RED then GREEN | AC 7 | Done | sonnet | Fixed key order; free-form optional `sim` block; `environment` excluded from the determinism comparison; 9 tests; runtime RED; non-finite measured serialized as null; fill RunReport in place with AppendTo, never assign whole reports (DynamicArray copy is memcpy) |
| 6 | CoW side: delete the empty `WeatherTestbed/BaselineStore.h/.cpp` scaffold (and both vcxprojs), add thin consumer tests in CoW over the Draoi store with weather check results; satisfy F2 plan rows 17-20 | AC 10 | Done | sonnet | Check layer rule: Draoi may not include CoW; `dia docs plan` rows 17-20 of weather-checks.plan.md; CoW scaffold deleted; NameOf derived from registry (StringCRC keeps its string); 9 consumer tests; baseline.json + catalogue entry; 305 CoW weather + 97 SimRunner pass |
| 7 | Exhaustive pass (gap audit of AC 1-10, edge tests), observation scan, scoped verification (`dia check deps`, `dia check arch`, `dia docs precommit`) | All pass | Done | sonnet | No mutation checks. Observation scan expected: nothing; No AC without a test; 43 edge tests, no source bugs; 140 SimRunner pass; deps/arch/precommit clean; observation scan: nothing |
| 8 | Close-out: plan Done, `dia docs spec-done` for this spec (system spec has more features: keep system spec status), system spec Features row 2 Done; then WeatherTestbed F2 row 25 close-out | Docs updated | Done | haiku | Spec Done, system spec Features row 2 Done |
