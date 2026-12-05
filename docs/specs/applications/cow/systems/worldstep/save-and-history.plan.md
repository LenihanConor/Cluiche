# Plan: World Step Save & History Signal (World Step Feature 3)

**Spec:** @docs/specs/applications/cow/systems/worldstep/save-and-history.md
**Status:** Not Started
**System plan:** @docs/specs/applications/cow/systems/worldstep/worldstep.plan.md (row 3)

**Start condition:** World Step Feature 2 (`module-and-cadence.plan.md`) is Done, and DiaDeferredStep Feature 3
(`DeferredStepSaveParticipant`, `RestorePending`, drain on `OnSaveStarted`, discard on `OnLoadStarted`) is built.
The stages' own `SerializePending` (DraoiHexWorldWeather Feature 4, DraoiHexWorldEcology Feature 8) are **not** required: this feature is tested with
fake stages that serialize a small checksum.

**This feature contains two Dia edits (tasks 1 and 11).** `IDeferredStep::ValidatePending(LoadContext&) const` is an
Approved amendment: **AD-001 sign-off was GIVEN 2026-11-16**. The spec text for it is already in DiaDeferredStep's
`scheduler-core.md` and `save-load.md` (AC 12a); only the code and its tests remain. It is an additive, defaulted
virtual (returns true), so no existing step changes behaviour. Task 1 is deliberately its own row, gated on the
DiaDeferredStep Feature 3 code existing, and is the first task that edits `Dia/`. Task 11 (lazy attach of the save participant, Gap-pass amendment 5) is the second Dia edit and needs a fresh AD-001 confirmation with the user before it is built. Every other task is CoW code.

The chain amendment `RestoreRan` is built by Feature 1 task 12; this plan only exercises it (task 9).

## Implementation Patterns

### Files
```
Dia/DiaDeferredStep/IStepChainListener.h        new: StepChainApplied, IStepChainListener
Cluiche/CoW/Modules/WorldStep/WorldStepModule.h/.cpp               edited: Serialize/Deserialize/ValidatePending, listeners, Apply
Dia/DiaDeferredStep/Testing/FakeStepStage.h edited: checksum Serialize/DeserializePending, listener fake
Tests/GoogleTests/CoW/WorldStep/TestWorldStepSave.cpp
Tests/GoogleTests/CoW/WorldStep/TestWorldStepHistorySignal.cpp
Dia (task 1 only): IDeferredStep.h, the DeferredStepSaveParticipant Validate path, and their existing test files
```
New files added with `dia docs vcxproj-add`.

### Record format (spec "Pending record")
```json
{ "world_version":1, "step_day":412, "pending_day":-1, "latest_day":412, "stage_count":2,
  "stage_0":{"id":3471002234, ...}, "stage_1":{...} }
```
- `SaveContext` has no `uint64_t` and no array writer, so stage ids are `int64_t` (the participant's existing
  convention) and stages are numbered objects `stage_N`. Study `SaveContext`/`LoadContext` and the
  `DeferredStepSaveParticipant` writer first and reuse its helpers; do not invent a new serialization style.
- Written in `chain.StageAt(i)` order, enabled stages only; `step_day = mStepDay`, `pending_day = mPendingDay` (or -1).
- Each stage's data is wrapped by the module in `ctx.BeginObject("stage_N")` / `EndObject()` before `SerializePending`/`DeserializePending` (amendment 4); the module writes `id` first, the stage writes and reads at the current node.
- `latest_day` (`int64_t`, amendment 1) is saved from `mLatestDay` and restored on load so the key source is correct on the first frame.
- `world_version = 1`, a `constexpr`.

### Validate (pure, no mutation)
`ValidatePending(LoadContext&) const` reads and checks only. It returns false and logs **one** Error naming the first
offending key and, where relevant, the stage id for: `world_version > 1`, missing or wrong-typed field,
`stage_count` != number of `stage_N` objects, duplicate stage id, **a stage that is registered and in `order` at load time (the enabled set, amendment 2) with no blob**.
A blob for a stage not in `order` passes; a stage in `order` but not registered then needs no blob. Test AC 10 by snapshotting `mStepDay`, `mPendingDay`, the chain phase and
the fake stages' committed state before and after a failing validate and comparing.

### Deserialize
Order is fixed by the spec: per-stage `DeserializePending` in declared order (blobs for non-`order` stages skipped
with **exactly one** Warning naming the id) -> `mStepDay`/`mPendingDay`/`mLatestDay` -> `chain.RestoreRan(step_day)` (Error log
if false). The scheduler's `RestorePending` is called by the participant afterwards, not by the module. A stage
whose `DeserializePending` fails after Validate logs an Error, marks health **Degraded** (Feature 2 amendment 9; Failing is only for a missing configured stage), and its own `IsReady()` goes
false; the load is not rolled back.

### Apply tolerance
`Apply()` calls `chain.Commit()`; if it returns false (restored channel whose chain stayed Idle) log once, raise
no signal, update no metric, and leave the next kick acceptable.

### Listener
`IStepChainListener` as the spec, `StepChainApplied { StepKey applyKey; StepKey stepKey; uint32_t stageCount; }`.
The module keeps a fixed array of 4 raw non-owning pointers (PD-004; no STL). Raised from `Apply()` after
`chain.Commit()` returns, in registration order; the synchronous-mode path calls the same private
`RaiseApplied(applyKey, stepDay)` with `applyKey == stepDay`. A re-entrancy guard (`mRaising` flag) makes
`RegisterListener`, `UnregisterListener`, `RegisterStage` and a kick from inside a listener a
`DIA_ASSERT` in debug and a no-op returning false in release. No allocation in the no-listener path.
No listener or sampling logic lives in the module beyond this.

### Test rig
Real `DeferredStepScheduler` over DiaDeferredStep's synchronous test launcher, a real `DeferredStepSaveParticipant`
attached to a real `SaveManager`/`SaveRegistry` on a temp slot, two `FakeStepStage` that serialize their
working copy as a checksum, one real jsoncpp text round trip (the `int64`/key conventions are the risk). The
Feature 2 `WorldStepTestRig.h` is reused and extended.

### Verification cadence
- Per task: narrow `--filter` on the suite under work (e.g. `WorldStepSave*`) with `--shards 2`. The feature-wide filter `WorldStepSave*:WorldStepHistory*:WorldStepModule*:WorldStepCadence*:WorldStepLifecycle*` runs only in task 18 (2026-11-17, speed-ups).
- Tasks 1 and 11 additionally run the DiaDeferredStep suites: `dia run googletest --filter="DeferredStep*" --shards 2`.
- Full suite runs once, in the Weather-stack close-out (worldstep.plan.md row 6). Sanitizer: on request only (user, 2026-11-17). `SLOW_` tests run once in task 18 and once in the close-out; perf is Debug ballpark only (2026-11-17, speed-ups).

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | Confirm start conditions (Feature 2 Done; DiaDeferredStep Feature 3 built: `DeferredStepSaveParticipant`, `RestorePending`; Feature 1 task 12 `RestoreRan` Done). Create the listener header and the two test files; add with `dia docs vcxproj-add`; build `dia run googletest --filter="WorldStep*" --shards 2` | Builds; no new tests | Done | haiku | Mechanical, TDD-exempt. BLOCKED if DiaDeferredStep Feature 3 code is absent; b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 1 | **Dia amendment, AD-001 signed off 2026-11-16, edits Dia code.** In DiaDeferredStep: add `virtual bool ValidatePending(Dia::SaveGame::LoadContext&) const { return true; }` to `IDeferredStep.h`; make `DeferredStepSaveParticipant::Validate` call it for every saved channel whose step is registered, returning false (aborting the load, mutating nothing) when any returns false. Add the tests to the existing DiaDeferredStep save/load test file. RED first: a step overriding it to false must make `Validate` fail | DiaDeferredStep `save-load.md` AC 12a (and AC 13: `Validate` mutates nothing); default-returns-true leaves every existing DeferredStep test green | Done | sonnet; ask before escalating | **Dia edit. AD-001: SIGNED OFF 2026-11-16 (the amendment is already written into scheduler-core.md and save-load.md).** Touch only `ValidatePending` and the one call site. Run the whole `DeferredStep*` filter, not only the new test. Tag the commit as a Dia change. If the code diverges from the spec text (e.g. const-ness), STOP and flag rather than adapt; b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 2 | RED then GREEN: extend `FakeStepStage` with checksum `SerializePending`/`DeserializePending` and a `FakeStepChainListener` that records `StepChainApplied` and, from inside the callback, reads each stage's committed value and optionally calls back into the module | Support for AC 15, 20; the fake round-trips its checksum through a real `SaveContext`/`LoadContext` | Done | sonnet | Test support ships with the library (`Testing/`). Prove RED with the compile failure; b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 3 | RED then GREEN: `IStepChainListener` + `RegisterListener`/`UnregisterListener` (capacity 4, no duplicates), no-op and no allocation with zero listeners | AC 19 (four in registration order, fifth false, duplicate false, no listener: no-op, no allocation) | Done | sonnet | Allocation proof by capacity/pointer stability or the project's allocation hook, as in Feature 1 AC 20; b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 4 | RED then GREEN: the signal raised from `Apply()` after `chain.Commit()` in deferred mode and from the inline path in synchronous mode | AC 14 (`stepDay`, `applyKey`, `stageCount`), 15 (listener reads every stage's committed value inside the signal), 17 (retried week carries the **missed** `stepDay` and the later `applyKey`), 18 (synchronous: `applyKey == stepDay`) | Done | sonnet | Reuses Feature 2's retry machinery; do not reimplement it; b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 5 | RED then GREEN: signal suppression and `Apply` tolerance: never raised on abandon, unregister-mid-step discard, a save drain, `DoStop` or a failed load; `Apply` tolerates `chain.Commit()` returning false (log once, no signal, no metric, next kick accepted) | AC 16 (all five suppression cases; the restored-step-raises half is added in task 10), 20a | Done | sonnet | A drain does not apply (DiaDeferredStep Feature 1 AC 26), so a drain test must show zero signals; b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 6 | RED then GREEN: listener re-entrancy guard: a listener calling `RegisterListener`, `UnregisterListener`, `RegisterStage` or a kick from inside the signal trips the debug assert and is a no-op returning false in release | AC 20 | Done | sonnet | Test the release path with the assert compiled out or with the project's assert-capture hook, whichever Feature 1 task 8 used. Release-path run moved to the Weather-stack close-out (2026-11-17, speed-ups); b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 7 | RED then GREEN: `SerializePending` record writer | AC 1 (all six fields including `latest_day`, and one `stage_N` sub-object per enabled stage in declared order via `BeginObject`/`EndObject`, each with its id), 2 (`pending_day` set vs -1), 3 (registered-but-not-in-`order` stage and retired stage write no blob) | Done | sonnet | Parse the produced text with jsoncpp in the test and assert on keys and `int64` ids, not on string compares; b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 8 | RED then GREEN: `ValidatePending` on the module (uses the Dia hook from task 1) | AC 8 (missing blob for a registered, in-`order` stage fails, names it, no participant state changed; amendment 2: a configured-but-unregistered stage needs no blob and the load proceeds), 9 (`world_version` 2; missing `step_day`; non-integer `stage_count`; `stage_count` mismatch; duplicate id; each names the key), 10 (nothing mutated, before/after comparison), plus a blob for a non-`order` stage passes | Done | sonnet | Table-driven fault rows. Depends on task 1; if task 1 is blocked, STOP, do not implement the fallback (AD-001 was granted); b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 9 | RED then GREEN: `DeserializePending` + `RestoreRan` use: per-stage delegation in declared order, one Warning for each non-`order` blob, `mStepDay`/`mPendingDay`, `chain.RestoreRan`, Error and Degraded on a post-Validate stage failure; restores `mLatestDay` | AC 21 (a save writes `latest_day`; a load restores it before the first `GetCurrentKey()`), 22 (a pending step whose apply key is `<= latest_day` applies on the first tick after the load), AC 6 (`["weather","ecology"]` save loads on `["weather"]`, exactly one Warning naming ecology), 7 (phase `Ran`, `Apply` commits, next kick accepted), 13 (`RestoreRan` false when not Idle, not ready, or already captured; no stage method called) | Done | sonnet | AC 13 is mostly Feature 1 AC 27; here it is asserted again through the module. Warning count asserted exactly. `latest_day` round trip goes through real jsoncpp text; b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 10 | RED then GREEN: restored-step signal and pending week: a restored step applied after a successful load raises the signal once; a restored `pending_day` kicks on the first free tick with the same represented day | AC 5, AC 16 (restored step raises once) | Done | sonnet | The driver's own discard of post-load signals is FullWorldTestbed's job, not tested here; b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 11 | **Dia edit, AD-001 SIGNED OFF 2026-11-16 (design change to the unbuilt DiaDeferredStep Feature 4 area).** RED then GREEN: lazy attach of the save participant (amendment 5): `DeferredStepModule` calls `DeferredStepSaveParticipant::Attach` on its **first `DoUpdate`** (after every module's `DoStart`), not in `DoStart`; nothing is attached when no `SaveLoadModule`/registry is injected (unchanged). Add the test to DiaDeferredStep's module test file | Participant registered after every stage participant whatever the manifest order; absent registry attaches nothing; a second `DoUpdate` does not attach twice | Done | sonnet; ask before escalating | **Dia code in DiaDeferredStep Feature 4 area, AD-001 confirm first.** Spec text is in `module-and-observability.md` Gap-pass amendment 2. Also covers its amendment 1 (`SetKeySource` any time before the first `DoUpdate`) if Feature 4's plan has not already built it. Run the whole `DeferredStep*` filter. Tag the commit as a Dia change. STOP and ask if not yet confirmed; b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 12 | RED then GREEN: participant ordering contract: with the DeferredStep participant attached **before** the stage's state participant a fake stage's committed-state check fails; with the correct order it passes; with lazy attach (task 11) the participant follows every stage participant whatever the manifest order | AC 12 | Done | sonnet | Depends on task 11. If the test cannot be made to pass with the Feature 2 manifest order, stop and report; b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 13 | RED then GREEN: the primary DFS-005 test: save mid-step with two fake stages through real `SaveManager`/`SaveRegistry` and jsoncpp text, load into a fresh module with the same config, run N further weeks, compare stage state byte for byte with an uninterrupted run; also the restored step applies at its original apply key | AC 4 | Done | sonnet | Covered once, here, for the coordinator's delegation (spec Test Plan). Include a save taken with a retried week pending; b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 14 | Spec housekeeping owed on approval (verify first, apply only what is missing): FullWorldTestbed `stage-and-run-mode.md` AC8 and the line near 119 (label by `stepDay`, register as a listener); the system spec's public interface, History sampling section, pending-record format, and replacement of `HistoryDriverModule::OnStepChainApplied(key)` with the listener; confirm DiaDeferredStep `scheduler-core.md`/`save-load.md` carry `ValidatePending` | Spec text diff reviewed; no code | Done | haiku | Docs only. Use `dia docs` commands where applicable. Never edit the DesignDocs GDD (feedback_gdd_edits_via_gdd_session). Anything beyond these edits goes to Open items; Spec housekeeping owed on approval: FullWorldTestbed stage-and-run-mode.md AC8 and line 118 already correct (auto-detect listener mode, label by stepDay); system spec updated with listener interface, ValidatePending amendment, pending record format, and stage ID corrections (hydro not hydrology). DiaDeferredStep scheduler-core.md and save-load.md already carry ValidatePending text. |
| 15 | Exhaustive test pass: gap audit of AC 1-10 and 12-22 (and 20a; AC 11 is not applicable) against test names, plus edge cases: a save with zero stages enabled; `pending_day` set on a step with `step_day` earlier; a load into a module whose stage is not ready (`RestoreRan` false path end to end, Apply tolerance); load twice in a row; save taken with no step in flight (participant writes nothing for the channel); a listener unregistering after the raise; stage ids near the `int64` boundary (high-bit `StringCRC`) | Gap list in Notes; edge tests green | Done | sonnet | No mutation check. AC 11 is not applicable (Gap-pass amendment 3); no task for it; b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 16 | Removed 2026-11-17 (sanitizer on request only) | n/a | Not Started | haiku | Row kept so numbering stays stable (2026-11-17, speed-ups) |
| 17 | Observation Opportunity Scan across all touched files and the five DiaObservation pillars (logs, traces, profiling, metrics, health). Suggestions only | Suggestions recorded in Notes | Done | sonnet | Candidates: a trace zone around Serialize/Deserialize, a counter for signals raised, health on validate refusals. Does not block; b1c7d3825/3a905762c/b4566f4c0/b9c994482 |
| 18 | Feature verification run: `dia run googletest --filter="WorldStepSave*:WorldStepHistory*:WorldStepModule*:WorldStepCadence*:WorldStepLifecycle*:DeferredStep*" --shards 2` (any `SLOW_` test once), `dia check deps`; report pass/fail and failing names only. Debug perf ballpark only; Release check moved to the Weather-stack close-out (2026-11-17, speed-ups) | All green, including every `DeferredStep*` test | Done | haiku | Full suite moved to Weather-stack close-out (worldstep.plan.md row 6); Debug 607/610 and Release 606/606 pass, unsharded |
| 19 | Close-out (do **not** run now): `dia docs plan docs/specs/applications/cow/systems/worldstep/save-and-history.plan.md <n> --status Done` per row; `dia docs spec-done docs/specs/applications/cow/systems/worldstep/save-and-history.md`; update system plan row 3; add a line to DiaDeferredStep's plan notes that `ValidatePending` and the lazy participant attach landed; commit with Dia changes in a separate, labelled commit | Spec Done, plan Done, system plan updated | Not Started | haiku | Listed for the implementer; executes only after task 18 is green |

## Open items

Spec silences and tensions. Resolved items cite the Gap-pass amendments (2026-11-16).

1. **Participant order vs manifest order.** Resolved by amendment 5 (2026-11-16): lazy attach on `DeferredStepModule`'s first `DoUpdate` (task 11). It is a design change to an unbuilt Dia feature: AD-001, confirm with the user before task 11. Open Design Question 2 is resolved by it.
2. **AC 11 (fallback if the amendment is declined).** Resolved by amendment 3 (2026-11-16): not applicable, not planned.
3. **`latestDay` in the pending record.** Resolved by amendment 1 (2026-11-16): `latest_day` is saved and restored (AC 21, 22); Open Design Question 3 is yes.
4. **Validate's "stage currently in `order`" vs "enabled".** Resolved by amendment 2 (2026-11-16): the registered and in-`order` set at load time; a configured-but-unregistered stage needs no blob.
5. **`SaveContext` nesting API.** Resolved by amendment 4 (2026-11-16): the module wraps each stage in `BeginObject("stage_N")` / `EndObject()`.
6. **Stage failure after Validate.** Resolved by amendment 6 and Feature 2 amendment 9 (2026-11-16): Degraded, not Failing.
7. **Edits to Dia specs:** the spec's Files Touched says `ValidatePending` is added to `scheduler-core.md`/`save-load.md`
   "once signed off". Both files already contain it, so task 14 is verification only.
8. **AC numbering:** 20a precedes 20 in the spec; ids are stable.
9. **Restored `pending_day` with no in-flight step after load.** After a load the channel is complete-not-applied;
   whether the retry fires before or after that apply is implied (on the next free tick) but not tested by an AC;
   task 10 asserts the literal reading.
