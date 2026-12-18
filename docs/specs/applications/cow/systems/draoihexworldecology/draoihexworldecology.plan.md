# Plan: DraoiHexWorldEcology (system)

**Spec:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md
**Status:** Not Started

System-level tracker. Each row is a feature spec with its own plan, and the detailed tasks live there. A feature is Done only when its own plan's final task is Done. Gaps found before planning, and their decisions, are in @docs/specs/applications/cow/systems/draoihexworldecology/ecology-readiness-audit.md (U1–U8, A1–A19, S1–S16, R1–R12).

## Build order and parallelism

```
Dia:   curve-kind (DiaAttribute) ─┐      counter-rules (DiaRules) ─┐
                                  ▼                                ▼
Eco:   F1 ─► F2 ─► F3 ─► F5 ─► F4 ─► F6 ─► F10 ─► F11 ─► F12 ─► F7 ─► F8 ─► F9
                                        (all package work on hand-built grids, null/fake inputs)
Succ:                          F1 ─► F2 ─► F3 (after Eco F5 + F4)      F4 (after Eco F7, F8) ─► F5 (after Eco F9)
```

**What can start early:**
- **Eco F1:** schema, loaders, `CompiledFlowGraph`, `CompositeCellFields`, the hydro slot extension and the WorldAssetKinds fix need nothing new. Only its curve rows wait on Dia curve-kind, and its rule loader waits on Dia counter-rules.
- **Eco F2–F5:** pure package work. F5's rule evaluation waits on Dia counter-rules.
- **Eco F7–F9:** need F1–F6, F10 and F11. Weather and Hydrology are built, so every input array is real from F7.
- **Succession F1–F3:** pure package work after Eco F5 (the seam) and Eco F4 (the scheduler).

**Approvals and edits outside the packages:**
- Draoi edits pre-approved by the user 2026-12-18 (U4): the two packages, `CompositeCellFields`, the Hydrology `hydro` slot extension. U7 adds `WorldCellFields::kMaxFields` 128 → 256 and a `%.9g` writer in `HexWorldSaveCodec`.
- Dia edits approved 2026-12-18 (U7): `Bus::kMaxTypes` 32 → 64. The two Dia feature specs (curve-kind, counter-rules) need their own approval, and that approval covers their code.

## Features

| # | Feature | Spec | Plan | Status | Model | Notes |
|---|---------|------|------|--------|-------|-------|
| D1 | DiaAttribute Curve kind (Dia) | @docs/specs/applications/dia/systems/diaattribute/curve-kind.md | @docs/specs/applications/dia/systems/diaattribute/curve-kind.plan.md | Done | sonnet | U2. Built 2026-12-18; Eco F1 curve rows unblocked |
| D2 | DiaRules counter rules (Dia) | @docs/specs/applications/dia/systems/diarules/counter-rules.md | @docs/specs/applications/dia/systems/diarules/counter-rules.plan.md | Built | sonnet | U6. Code and tests Done 2026-12-18 (tasks 0-12, 14); spec not Done: task 13 (observation) needs a user decision on a `dia.observation` dependency. Eco F1 rule loader and F5 evaluation unblocked |
| 1 | Data & Flow Graph | ecology-data.md | ecology-data.plan.md | Not Started | sonnet | First tasks: hydro slot extension (A1), WorldAssetKinds (A7) |
| 2 | Cell State & Initialise | ecology-cell-state.md | ecology-cell-state.plan.md | Not Started | sonnet | Owns `EcologyBand`, `EcologyView`, `kMaxFields` raise (U7) |
| 3 | Cell Equations | ecology-cell-equations.md | ecology-cell-equations.plan.md | Not Started | sonnet | Steps 5–7 every Season (U5) |
| 4 | Grid Passes & Scheduler | ecology-grid-passes.md | ecology-grid-passes.plan.md | Not Started | sonnet | Scheduler, Layer 2 hooks, DiaScalarField (U8), perf gates |
| 5 | Ecology State & Succession | ecology-state-and-succession.md | ecology-state-and-succession.plan.md | Not Started | sonnet | Seam per R5; DiaRules counters (U6) |
| 6 | Event Detection | ecology-events.md | ecology-events.plan.md | Not Started | sonnet | `event_catalogue.json` records (R7) |
| 10 | Nutrient Cycle | ecology-nutrient-cycle.md | ecology-nutrient-cycle.plan.md | Not Started | sonnet | `receives_ash` pool (R1) |
| 11 | Seasonal Presence | ecology-seasonal-presence.md | ecology-seasonal-presence.plan.md | Not Started | sonnet | |
| 12 | Presets & Regression | ecology-presets-and-regression.md | ecology-presets-and-regression.plan.md | Not Started | sonnet | Before F9 (F9's edits reuse its primitives) |
| 7 | EcologyModule & Stage | ecology-module.md | ecology-module.plan.md | Not Started | sonnet | `Bus::kMaxTypes` raise (U7); kit `StepCaptured()` |
| 8 | Save/Load | ecology-save.md | ecology-save.plan.md | Not Started | sonnet | `%.9g` writer (U7) |
| 9 | Debug & Tools | ecology-debug.md | ecology-debug.plan.md | Not Started | sonnet | HTML card mockup gate before the card build |

**Close-out (after row 9):** one full `googletest` run, Release perf ballpark, `SLOW_` suites, GDD fold-back text for deviations 24+ (U5 and the readiness defaults) handed to the GDD session, then EcologyTestbed re-approval.
