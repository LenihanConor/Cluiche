# Plan: DiaTestSuites (system)

**Spec:** @docs/specs/applications/dia/systems/diatestsuites/diatestsuites.md
**Status:** In Progress

System-level tracker. Each row is a feature spec with its own plan; the detailed tasks live there. A feature is Done only when its own plan's final task is Done. Feature plans are written when each feature starts. Feature 1's plan exists now.

## Build order

```
F1 multi-suite runner ──► F2 tasks 0-5 (baseline, main lib, peel Core/Draoi/CoW/Cluiche) ──► F3 Dia-owned fixtures ──► F2 tasks 6-7 (rename → DiaTests, close-out)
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

## Features

| # | Feature | Plan | Status | Model | Notes |
|---|---------|------|--------|-------|-------|
| 1 | Multi-suite runner and `--layer` | [multi-suite-runner.plan.md](multi-suite-runner.plan.md) | Not Started | sonnet | Python only; starts now |
| 2 | Shared main and peel-off migration | written at start | Not Started | sonnet | Gate: vcxproj-touching work landed. Tasks 6-7 wait for F3 |
| 3 | Dia-owned fixtures and contracts | written at start | Not Started | sonnet | After F2 task 5 |
| 4 | Boundary enforcement | written at start | Not Started | sonnet | Tasks 1-4 after F1; task 5 (Dia-only proof) after F2 + F3 |
| 5 | Filter auto-routing | written at start | Not Started | sonnet | After F2 task 2 |
| 6 | Workflow text migration | written at start | Not Started | haiku | Last; memories updated by the main session |
| 7 | System close-out | — | Not Started | sonnet | Gap audit and edge tests across F1-F6; one full suite plus one Release full suite; `dia docs spec-done --archive-plan` |
