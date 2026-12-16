# Plan: Coupled Weather + Hydrology Spin-up (DraoiHexWorldHydrology system plan row 11)

**Spec:** @docs/specs/applications/cow/systems/draoihexworldhydrology/coupled-spinup.md
**Status:** Not Started
**System plan:** @docs/specs/applications/cow/systems/draoihexworldhydrology/draoihexworldhydrology.plan.md (row 11)

Weather's spin-up job drives both sims. Pattern files: `Cluiche/CoW/World/Weather/WeatherStage.cpp` (`WeatherHooks::InitialiseImpl`, `SpinUpStep`, `tSpinUpExecutor`, `onSpinUpWeekSim`) and `Cluiche/CoW/World/Hydrology/HydrologyStage.cpp` (`HydrologyHooks::InitialiseImpl`, `OnWorldComplete`, `HydrologySpinUpInput`). Test rule: filter while iterating (`dia run googletest --layer cow --filter="..."`), one full run at close-out.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | **Read-only readiness.** Confirm: Weather job's per-week callback and where `mPending` is set in the poll; how Hydrology's `SpinUpSlot` is published; the live `Capture` bulk fill (the function to reuse for spin-up weeks); which Weather module ACs 33-37 are still open (list them in Notes) | Notes list signatures, file and symbol; no code change | Not Started | sonnet | Flag anything that forces a Dia or Draoi header |
| 1 | **RED then GREEN: `IHydrologySpinUpHost` and Weather's job calls.** New `HydrologySpinUpHost.h`; `WeatherStage::SetSpinUpHost`; job calls Begin once, Step per week, Complete at the pending poll, Destroy on stale or cancel; null ticket = alone | AC 1, 2, 3, 9 with a fake host | Not Started | sonnet | Weather's existing spin-up tests unchanged (AC 6) |
| 2 | **RED then GREEN: Hydrology `BeginSpinUp`.** Build the sim from the input published for `rev`; `Initialise`, `ApplyPhaseSeed(start)`; null on no input, parameter fault, or no host attach | AC 2 (real Hydrology side), AC 8 first half | Not Started | sonnet | Thread: job thread reads only the immutable input |
| 3 | **RED then GREEN: Hydrology `Step`.** Fill `WaterInput` from Weather's working view (reuse the live `Capture` fill), step one week, no sinks | Hand-checked single week on a small grid | Not Started | sonnet | |
| 4 | **RED then GREEN: `CompleteSpinUp`, `Destroy`, skip of the alone job.** Result into Hydrology's `SpinUpSlot` at the same poll; stale revision and restore-with-ticket ignore it; alone job launched only on a null ticket | AC 3, 5, 8 | Not Started | sonnet | Health OK, no seed-only Info when coupled |
| 5 | **Wire `HydrologyModule`.** Attach the host in `DoStart`, detach in `DoStop`; Weather absent = no host | Booted-app test in the `StagedBundleApp` fixture | Not Started | sonnet | |
| 6 | **RED then GREEN: equality and determinism.** Coupled result equals a synchronous coupled run; Serial and 1, 3, 17 ranges; twice. Real-pool run for the two Open Design Questions | AC 4 | Not Started | sonnet | Record the publish-order and executor findings in the spec |
| 7 | **Save ACs 18 and 19.** Hydrology absent from a save; Weather restored without Hydrology; Hydrology without Weather; restore during an outstanding ticket | AC 7, 8 | Not Started | sonnet | Moved from hydrology-save.plan.md task 15 |
| 8 | **Exhaustive test pass: gap audit.** Every AC mapped to a test; edges: `spinup_weeks` 0, world replaced mid-spin-up, two worlds in a row | AC 1-9 | Not Started | sonnet | |
| 9 | **Observation Opportunity Scan** over touched files; implement High findings only, commit `chore(HydrologyStage): observation instrumentation` | Scan in Notes | Not Started | haiku | Expect: Info log on coupled start and finish |
| 10 | **Scoped verification.** `dia run googletest --layer cow --filter="*Weather*:*Hydrology*" --shards 2`; `dia check deps`; `dia check arch` | All green | Not Started | haiku | Report pass/fail and failing names only |
| 11 | **Close-out.** Plan rows Done; amend Weather `weather-module.md` and `draoihexworldweather.plan.md` (ACs closed), `hydrology-module.md` "alone only" text, system plan row 11 Done; `dia docs spec-done` on this spec. Say which gap got fix, promote or drop | Specs and plans consistent | Not Started | haiku | |
