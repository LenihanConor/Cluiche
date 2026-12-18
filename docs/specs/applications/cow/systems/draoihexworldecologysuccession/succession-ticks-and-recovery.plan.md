# Plan: DraoiHexWorldEcologySuccession Ticks & Recovery (DraoiHexWorldEcologySuccession Feature 3)

**Spec:** @docs/specs/applications/cow/systems/draoihexworldecologysuccession/succession-ticks-and-recovery.md
**Status:** Not Started
**System plan:** @docs/specs/applications/cow/systems/draoihexworldecologysuccession/draoihexworldecologysuccession.plan.md (row 3)

## Start conditions

- Succession Feature 2 (Resolver) Done: `SuccessionFields`, `SuccessionSimulation` with `OnYear`/`OnSeason`/`SetAcceleration`/`GetRecoveryMultiplier` stubs, `Resolve`, `Commit`, `Testing/SuccessionTestRig.h`.
- Succession Feature 1 Done: `SuccessionParameters`, the acceleration table, the shipped rules (the asymmetry run reads their increments).
- DraoiHexWorldEcology Feature 5 Done: `EcologyView::GetSuccessionProgress` and `GetRecoveryProgress`, the recovery-multiplier hook in rule evaluation (`increment x GetRecoveryMultiplier`), a way to run the Year-band rule pass alone. Ecology Feature 4 (scheduler) only if Task 0 finds no rule-only seam.

## Layer placement

Draoi package `Draoi/HexWorld/DraoiHexWorldEcologySuccession/`, namespace `Draoi::HexWorld::Ecology::Succession`. Tests `Draoi/Tests/DraoiTests/EcologySuccession/`, `--layer draoi`. Draoi edits pre-approved by the user 2026-12-18 (U4). No CoW, Dia or Ecology file.

## Implementation Patterns

- **Tick loops are single index-order passes** over the working `SuccessionFields` arrays, no allocation, no per-cell virtual call. Copy the loop shape of `Draoi/HexWorld/DraoiHexWorldHydrology/HydrologyDerive.cpp` (derived-field passes) and `WeatherSimulation` per-cell passes.
- **Read through the view.** `OnYear(const EcologyView&, SuccessionOutput&)` reads progress and `CellCount()` only through `EcologyView`; it never holds a pointer into ecology state. A fake view (a small struct implementing the accessors from arrays) drives the unit tests; the real view drives the integration tests.
- **Records append, the caller clears.** Same convention as `Resolve` (Feature 2). Never `RemoveAll` on `out`.
- **Stage logic is a pure function** `NextStages(stage, progress, params, outStages[2])` so the jump case (0.2 to 0.8) is tested without a simulation.
- **Acceleration state** is `acceleration` (saved) plus `accelerationRefreshed` (derived, not saved; Feature 2's `SuccessionFields` already reserves it). Saved state round-trips `acceleration` only; after a load the first `OnYear` lapses an unrefreshed bonus (documented, tested).
- **Asymmetry rig** in `Testing/SuccessionTestRig.h`: `PinFieldsForYear(ecologySim, cells, fn)`, `RunYears(ecologySim, succ, n, onYear)`, `PrintAsymmetryReport(degradeYears, recoverYears)`. The run uses Ecology's rule pass and the shipped rules (`Testing/Data` copy of `succession_rules.json` and `succession_data.json`), so a retuned increment shows up as a test failure, not a silent drift.
- **Named GDD cases.** Tests named `EC2_1_...`, `EC2_2_...`, `PrototypeTest1_...`, `PrototypeTest5_...`.
- **Test data**: `Testing/Data` copies and the neutral 13-biome registry only.

### Verification cadence

Per task: `dia run googletest --layer draoi --filter="<Suite>*" --shards 2`. Feature-wide `--filter="Succession*"` once in the verification task. If the asymmetry suite had to become `SLOW_` (see Task 8), the verification task also runs `--filter="SLOW_SuccessionAsymmetry*"` once. No full suite, no sanitizer, no mutation checks. Perf is a printed ballpark; no Release rig. Cell data compared from arrays, never screenshots.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | Read-only inventory: confirm Feature 2's stubs and `accelerationRefreshed`, `EcologyView` accessors (`GetSuccessionProgress`, `GetRecoveryProgress`, `CellCount`), where the recovery multiplier is applied in Ecology's rule evaluation, whether a rule-pass-only seam exists (or the full Year band is the only way), float accumulation behaviour of counters (for the 200 and 25 year expectations), Ecology Feature 2 pinning helpers; list Blocked tasks | Inventory in notes; no code | Not Started | haiku | Decides whether the asymmetry suite is plain or `SLOW_`: rule-pass-only means plain (about 250 years on a few cells), full Year band means `SLOW_SuccessionAsymmetry`. Missing `GetRecoveryProgress` goes to Ecology Feature 5's plan |
| 1 | Scaffold: empty `SuccessionTick.cpp` (or sections in `SuccessionSimulation.cpp`), four test files, rig additions; `dia docs vcxproj-add`; `dia check deps`, `dia check arch` | Solution builds | Not Started | haiku | Mechanical, TDD-exempt |
| 2 | RED then GREEN: `OnSeason` and the visual state half of `OnYear` (Stressed threshold, Normal return, PostTransition rule, Transitioning untouched, guards) | AC1, AC2, AC4, AC20: 0.49 vs 0.50; thresholds 0.3 and 0.8; seasons 1, 2, 4; marker versus none at animation end; stress beats scar; wrong-sized view and uninitialised are no-ops with `LastTickRejected` | Not Started | sonnet | Write the group's tests together, prove RED once with quoted output. `OnYear` order: marker countdown, then visual state (Task 3 adds the countdown; stub it as decrement here only if needed, then finish in Task 3) |
| 3 | RED then GREEN: marker countdown and expiry | AC3, AC5: N-1 after the setting year, expiry at the OnYear of Y+N-1, visual state back to Normal, ecology fields byte-equal before and after, held dry-riverbed marker reads 4 each year and expires 4 years after the triggers stop | Not Started | sonnet | Uses `Resolve` from Feature 2 to set the marker, so the integration is real. Never writes ecology |
| 4 | RED then GREEN: recovery stages (`NextStages`, `OnYear` stage half, `Complete` clearing) | AC6, AC7, AC8, AC9, AC11: thresholds 0.29/0.30/0.70, no repeats, jump emits both in order, thresholds from params, stage never lowers, Complete cleared with and without marker, record order and append semantics | Not Started | sonnet | Fake view for the unit cases. No record on Complete clear. Stage reset to `None` on transition is Feature 2's (asserted in AC10) |
| 5 | RED then GREEN: acceleration (`SetAcceleration`, `GetRecoveryMultiplier`, lapse) | AC12, AC16, AC17: three bonuses from the data table, no-bonus pairs inactive, a changed table row honoured, `active=false` clears now, refresh-per-year persists, single set lapses at the next OnYear, accumulated progress kept, out-of-range cell 1.0, never below 1.0, transition resets | Not Started | sonnet | `cellBiome` is a parameter (GDD difference 6). The lapse is the refreshed-flag design from the spec; do not add a dragon-presence query |
| 6 | RED then GREEN: acceleration and recovery with real counters | AC13, AC14, AC15 (and AC10, EdgeCase 2.1 / Prototype Test 5): Verdant on Scrub 14 years vs 25, Farmer 0.04 x 1.6, stalled counter with 1.8 does not move for 50 years, no threshold skipped (records at 0.3 and 0.7), forward transition resets the stage and the restarted recovery needs 0.3 again | Not Started | sonnet | Drives Ecology's rule pass on a hand-built simulation with pinned fields. Float accumulation: assert years with the tolerance Task 0 found, not exact equality of counters |
| 7 | RED then GREEN: determinism and perf | AC19, AC21: 100-cell 100-year runs byte-identical; ballpark timing for `OnYear` plus `OnSeason` on 6,656 cells, printed | Not Started | sonnet | One `std::chrono` measurement; Debug-safe bound only; no Release rig |
| 8 | RED then GREEN: the asymmetry test | AC18: degrade in [26, 44] (expect 34), recover in [150, 500] (expect about 225), ratio >= 5, report printed, Verdant variant 14 years on the Scrub phase, Prototype Test 1 (no skip) | Not Started | sonnet | Decision recorded here: plain suite when a rule-pass seam exists (Task 0), otherwise `SLOW_SuccessionAsymmetry` with the same assertions. If the measured degrade or recover figure falls outside the band, do not widen the band: report it (the shipped provisional increments may need retuning; Succession Feature 1 owns the file) |
| 9 | Exhaustive pass: gap audit of AC1 to AC21 and of the GDD cases (EdgeCase 2.1, 2.2, 6.1, 6.2; Prototype Tests 1, 2, 5) against the written tests, then edges: `OnYear` with zero cells, a cell that is `Stressed` and `Transitioning`, stage1 equal progress exactly, a marker of 1 year, acceleration set on a cell that then transitions in the same band, `OnSeason` called twice with `transitionSeasonsRemaining` 0, a 65535-year marker clamp, acceleration set after load | Gap list in notes; added tests pass | Not Started | sonnet | No mutation check. Add only what the audit shows missing. Prototype Test 2's wave-front and Test 3, 4 are EcologyTestbed scenarios, not unit tests: note them as routed |
| 10 | Observation scan over touched files (5 pillars); implement High findings | Scan list in notes | Not Started | haiku | Expected: no logging, traces or health in the package by design; `DIA_PROFILE_SCOPE` and metrics for the ticks belong to the module (Feature 4) and debug (Feature 5). A High finding needing a design decision is reported |
| 11 | Scoped verification and checks: `dia run googletest --layer draoi --filter="Succession*" --shards 2` (plus the `SLOW_SuccessionAsymmetry*` filter if Task 8 chose it); `dia check deps`; `dia check arch`; `dia docs precommit` | Pass/fail and failing test names only; the printed asymmetry figures copied into the notes | Not Started | haiku | Full suite runs at the ecology close-out |

**AC coverage.** AC1, AC2, AC4, AC20: Task 2. AC3, AC5: Task 3. AC6 to AC9, AC11: Task 4. AC12, AC16, AC17: Task 5. AC10, AC13 to AC15: Task 6. AC19, AC21: Task 7. AC18: Task 8. Task 9 audits all.

## Open items

1. **`EcologyView::GetRecoveryProgress`** and a rule-pass-only test seam are Ecology Feature 5's; Task 0 confirms or files the gap.
2. **`SLOW_` decision** is made in Task 8 from Task 0's finding; the spec's default is a plain suite.
3. **Provisional increments** for the forest, wetland, tundra and rainforest rules do not affect this feature's tests (only the three recovery rules and two degradation rules do).
