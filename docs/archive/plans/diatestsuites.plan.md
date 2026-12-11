# Plan: DiaTestSuites (system)

**Spec:** @docs/specs/applications/dia/systems/diatestsuites/diatestsuites.md
**Status:** Done-level tracker. Each row is a feature spec with its own plan; the detailed tasks live there. A feature is Done only when its own plan's final task is Done. Feature plans are written when each feature starts. Feature 1's plan exists now.

## Build order

```
F1 multi-suite runner ──► F2 tasks 0-4 (baseline, main lib, peel Draoi/CoW/Cluiche) ──► F3 Dia-owned fixtures ──► F2 tasks 5-6 (rename → DiaTests, close-out)
                     └──► F4 boundary rules (tasks 1-4 any time after F1; task 5 proof after F2+F3)
                     └──► F5 filter routing (after F2 task 2, once there are two exes)
F6 workflow text: last
```

- **F1 first.** A peeled exe must be picked up by `dia run googletest` straight away, or its tests silently stop running.
- **F4's rules can be built alongside F2.** Each peel step must leave `dia check arch` clean for the new suite, so F4 tasks 1-3 landing early catches leaks as they are introduced.
- **F2 is serial.** Each peel touches `GoogleTests.vcxproj`, so no two peel steps run in parallel, and no other work may touch that project while F2 is in flight.

## Pre-start gate

- In-flight work touching `GoogleTests.vcxproj` (the uncommitted CoW weather changes) lands before F2 task 0. F1 does not touch the vcxproj and can start now.

## Speed-ups (kept quality)

- F1 is Python: pytest with fake exes and fixture `pipeline.toml` files proves the multi-suite behaviour. There is **one** real full `dia run googletest` at the end of F1, not per task.
- F2's per-step proof is a `--gtest_list_tests` set comparison (seconds) plus one sharded full run per step. Release builds of all exes run once, at F2 close-out.
- No sanitizer run in any plan (it runs only on request). F1 proves the sanitizer loop with pytest only.

## Carried tasks for the Feature 2 plan

Decisions already made that must become rows when the Feature 2 plan is written (placement is in [placement.md](placement.md)). Seeded here so they are not lost; none is started.

| Carried task | Where | Why | Model |
|---|---|---|---|
| **Lift the DiaCellLayers pointer-queue test helpers into Dia.** Move `CellLayersPointerQueue.h` and `CellLayersHoverOverride.h` from `Cluiche/CluicheTest/Modules/TestStages/` to `Dia/DiaCellLayers/Testing/` (both include only Dia headers). Repoint `CellLayersViewerTestStageModule.h` and the CluicheTest tests that use them (`CellLayersHoverOverrideTests`, `CellLayersPointerQueueTests`) | Peel CluicheTests step (F2 task 4), before the Dia-named files are placed | Standing test-utilities rule: helpers ship in `<Module>/Testing/`. Frees `DiaCellLayers/TestCellLayersIntegrationWire.cpp` to stay in `DiaTests` (CluicheTests 55 → 54, DiaTests 916 → 917). Check whether the two CluicheTest-folder tests that cover these helpers then belong in `DiaTests` too | sonnet |
| Decide the other two DiaCellLayers tests that use the queue | Same step | They stay in `CluicheTests` after the lift: `TestCellLayersIntegrationStreams` needs Baseline modules (`DebugServerHostModule`, `DomainStateBridgeModule`), and `TestCommandHelp` needs the CluicheTest-only `SimEchoTestModule`. Only lift `SimEchoTestModule` too if a second consumer appears | — |

## Features

| # | Feature | Plan | Status | Model | Notes |
|---|---------|------|--------|-------|-------|
| 1 | Multi-suite runner and `--layer` | [multi-suite-runner.plan.md](multi-suite-runner.plan.md) | Done | sonnet | Python only; starts now; Merged; see multi-suite-runner.plan.md |
| 2 | Shared main and peel-off migration | [peel-off-migration.plan.md](peel-off-migration.plan.md) | Done | sonnet | Gate: vcxproj-touching work landed. Tasks 6-7 wait for F3; peel-off-migration.plan.md rows 0-6 Done: 19366 tests, 0 missing |
| 3 | Dia-owned fixtures and contracts | - | Done | sonnet | After F2 task 5; Deploy trimmed to the python dll, contracts moved to Dia/Tests/Contracts, scans already in CluicheTests by placement; Dia+Draoi pass with app folders absent |
| 4 | Boundary enforcement | - | Done | sonnet | Tasks 1-4 after F1; task 5 (Dia-only proof) after F2 + F3; Six test.* rules; 0 findings on the real tree; Dia-only proof run 2026-12-05 |
| 5 | Filter auto-routing | - | Done | sonnet | After F2 task 2; suite-index.json + router; a Draoi filter builds only DraoiTests (verified) |
| 6 | Workflow text migration | - | Done | haiku | Last; memories updated by the main session; Guide table, diacli.md, CLAUDE.md, skills, cppcheck patterns, memories |
| 7 | System close-out | — | Not Started | sonnet | Gap audit and edge tests across F1-F6; one full suite plus one Release full suite; `dia docs spec-done --archive-plan` |
