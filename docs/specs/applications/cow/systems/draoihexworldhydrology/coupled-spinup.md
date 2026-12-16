# Feature Spec: Coupled Weather + Hydrology Spin-up

**Parent:** @docs/specs/applications/cow/systems/draoihexworldhydrology/draoihexworldhydrology.md (system plan row 11; readiness decision 6, Resolved Design Decision "coupled spin-up")
**Status:** Draft (2026-12-16, design choices from the user's interview the same day)
**Depends on:** DraoiHexWorldHydrology Feature 3 (stage, alone spin-up, seed-only path) and Feature 4 (save); DraoiHexWorldWeather Feature 3 (spin-up job); World Step.
**Closes:** DraoiHexWorldWeather `weather-module.md` AC 37 and the coupled halves of ACs 33-36 (task 0 lists exactly which); Hydrology Save ACs 18 and 19.
**Gameplay Domains:** world-sim

## Summary

Today the two stages spin up on separate jobs: Weather alone, Hydrology alone on its fixed input driver. The first coupled year then drifts, because Hydrology's spin-up never saw Weather's real water. This feature makes **Weather's spin-up job drive both**, week by week, so Hydrology leaves spin-up in the state a coupled run would have reached.

```
world announced
   |-- Hydrology publishes its input for rev  (OnWorldComplete)
   |-- Weather job starts
   |      host.BeginSpinUp(rev, start) --> ticket   (null => both spin up alone)
   |      52 x [ Weather week ; host.Step(ticket, weather working view) ]
   |      host.CompleteSpinUp(ticket, rev)  at the poll that sets Weather's pending
   `-- Hydrology: ticket taken => skip its alone job; result lands in its SpinUpSlot
```

## Goals

1. `IHydrologySpinUpHost` (Weather-owned, CoW layer): `BeginSpinUp(rev, start)`, `Step(ticket, view)`, `CompleteSpinUp(ticket, rev)`, `Destroy(ticket)`. `start` carries the per-cell `StartColdness` and `StartSnowSurvivesSummer` arrays Weather already computes.
2. `HydrologyStage` implements it. `BeginSpinUp` builds the sim from the input published for `rev`, runs `Initialise` and `ApplyPhaseSeed(start)`. `Step` fills `WaterInput` from Weather's working fields and handoff (the same bulk fill as live `Capture`) and steps one week. Sinks are absent in spin-up, as in the alone path.
3. **Fallback is both-alone.** No input for `rev`, a parameter fault, or no host attached: `BeginSpinUp` returns a null ticket; Weather spins up alone; Hydrology runs its existing alone / seed-only path unchanged.
4. A stale revision or a cancel calls `Destroy(ticket)` and never `CompleteSpinUp`.
5. The coupled result is **bit-identical to a synchronous coupled run** (Weather week, then Hydrology week, 52 times), at any executor split, run twice.

## Non-Goals

- No change to live (post spin-up) coupling: `SetHydrologyProvider(IHydrologyInputsProvider*)` and the adapter-filled `WaterInput` stay as built.
- No waiting between jobs (rejected: always-coupled with a bounded wait; adds a cross-thread wait).
- No Hydrology-driven variant (rejected: duplicates Weather's spin-up setup).
- Spin-up stays silent: no `HydrologyUpdated`, no history events, no metrics from spin-up weeks.

## Acceptance Criteria

1. With a fake host, Weather's job calls `BeginSpinUp(rev, start)` once; `start` arrays equal `WeatherRunner::StartColdness` / `StartSnowSurvivesSummer` (all 0 with no cycles); `Step` is called once after each Weather week with that week's working view; `CompleteSpinUp(ticket, rev)` is called at the same poll that sets Weather's `mPending`.
2. A null ticket spins Weather up alone, with no `Step` or `CompleteSpinUp` calls.
3. A stale revision or a cancel mid-run calls `Destroy(ticket)` and never `CompleteSpinUp`.
4. Real host: the coupled result equals the synchronous coupled run bit for bit, at `SerialExecutor` and at 1, 3 and 17 ranges, run twice.
5. Hydrology's alone job is not launched when a ticket was taken, and is launched when the ticket was null. Health after a coupled spin-up is OK with no "seed-only" Info.
6. Weather's own spin-up tests pass unchanged; Weather spun up with no host attached is bit-identical to before.
7. Save AC 18: hydrology absent from a save loads fresh; with a restored Weather it takes the seed-only path, health OK with one Info.
8. Save AC 19: hydrology present and Weather absent restores, and `BeginSpinUp` returns null for that revision; a restore while a coupled ticket is outstanding ignores the later `CompleteSpinUp` for the old ticket.
9. `spinup_weeks` of 0 gives no host calls beyond `BeginSpinUp`/`Destroy` and Hydrology stays seed-only.

## Binding Decisions

- PD-012 / Escalation rule: all of this is CoW adapter code (`Cluiche/CoW/World/Weather`, `.../Hydrology`); no new Dia or Draoi header. The Draoi sims already expose what the host needs (`ApplyPhaseSeed`, `Step`, `GetWorkingFields`, `GetHandoff`).
- Cross-PU rule: the host runs on the spin-up job thread and reads only the revision's immutable input plus Weather's working view; it shares no mutable state with SimPU except the `SpinUpSlot` hand-off.

## Open Design Questions

1. **Publish ordering.** Hydrology's input for `rev` must be published before Weather's job calls `BeginSpinUp`; stage announce order is not guaranteed to match World Step order. If the race shows up in the real-pool test, announce order is fixed here, not by a wait (the fallback stays both-alone).
2. **Executor.** The coupled week runs Hydrology on Weather's capped spin-up executor (one cap, not two). Confirm no deadlock with the shared pool in the real-pool test.

## Files Touched

New: `Cluiche/CoW/World/Weather/HydrologySpinUpHost.h`. Edited: `WeatherStage.h/.cpp` (host pointer, job calls), `HydrologyStage.h/.cpp` (implements host, skips alone job), `HydrologyModule` (attach in `DoStart`, detach in `DoStop`). Tests under `Cluiche/CoW/Tests/Hydrology/` and `.../Weather/`.

## Status

**Status:** Draft. Plan: [coupled-spinup.plan.md](coupled-spinup.plan.md). Awaiting approval.
