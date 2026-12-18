# Plan: DraoiHexWorldEcologySuccession (system)

**Spec:** @docs/specs/applications/cow/systems/draoihexworldecologysuccession/draoihexworldecologysuccession.md
**Status:** Not Started

System-level tracker. Each row is a feature spec with its own plan. Readiness gaps and decisions are in @docs/specs/applications/cow/systems/draoihexworldecology/ecology-readiness-audit.md (S1–S16, R2, R5, R6, R10). The ecology system plan (@docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.plan.md) holds the cross-system order.

## Build order

```
Eco F5 (seam) + Eco F4 (scheduler) ─► F1 ─► F2 ─► F3
Eco F7 + Eco F8 ──────────────────────────────────────► F4 ─► F5 (after Eco F9 card + mockup)
```

The Draoi package `DraoiHexWorldEcologySuccession` is pre-approved by the user 2026-12-18 (U4).

## Features

| # | Feature | Spec | Plan | Status | Model | Notes |
|---|---------|------|------|--------|-------|-------|
| 1 | Succession Data & Rules | succession-data.md | succession-data.plan.md | Not Started | sonnet | Final content of the 18 rules; fire rules at Season (R2); dry riverbed Year (R6) |
| 2 | Resolver | succession-resolver.md | succession-resolver.plan.md | Not Started | sonnet | `SuccessionSites` (R10), `OnCommit` (R5) |
| 3 | Year/Season Ticks & Recovery | succession-ticks-and-recovery.md | succession-ticks-and-recovery.plan.md | Not Started | sonnet | Asymmetry test |
| 4 | SuccessionModule & Save | succession-module-and-save.md | succession-module-and-save.plan.md | Not Started | sonnet | Publishes events; Weather + Hydrology subscribers (A15); records inside `cow.ecology` |
| 5 | Succession Debug | succession-debug.md | succession-debug.plan.md | Not Started | sonnet | Card section in the ecology card mockup |
