# Feature Spec: DraoiHexWorldEcologySuccession Resolver

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecologysuccession/draoihexworldecologysuccession.md (Feature 2)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `Output Docs/GDD/08_SystemsDeepDive/A3_BiomeSuccession/`: `A3_TechnicalSpec.md` §2 (per-cell state), §4 (forward FSM), §5 (legacy), §7 (recovery transition), §10b (hydrology rules); `A3_EdgeCaseMatrix.md` §1 to §7; `A3_PrototypeTestbed.md` Tests 1, 3, 4; GDD `A5_Hydrology/A5_TechnicalSpec.md` §14.4. Audit `ecology-readiness-audit.md` (S2, S3, S9, S14, S15, A15, A16, R5, R10).
**Depends on:** Succession Feature 1 (Data & Rules: `SuccessionData`, `SuccessionParameters`, shipped tables and rules). DraoiHexWorldEcology Feature 5 (State & Succession: `ISuccessionResolver` with `OnCommit()` and `RegisterCellFields(CompositeCellFields&)`, `Trigger{cell, ruleId, to, source}`, `TriggerList`, `SuccessionSource` incl. `Recovery` and `Forced`, `SuccessionOutput` and its record types, `EcologyView`, `ApplyBiomeTransition`, `GetSuccessionProgress`, rule evaluation, `LegacyDelta`), Feature 2 (hand-built grid helpers, `EcologyTestInputs.h`) and Feature 4 (the scheduler, for the hydrology scenarios). Built code: `Draoi/HexWorld/DraoiHexWorld/WorldCellFields.h`, `CellVocabulary.h` (`BiomeIndex`, `kNoBiome`).

## Summary

The resolver: the code that DraoiHexWorldEcology's step 10 calls with a band's triggers. It decides, per trigger, whether the biome changes, applies the change through ecology's API, leaves the legacy behind and records what happened. This feature owns:

- **`SuccessionFields`** (per-cell saved state, SoA) and `SuccessionSimulation::Initialise`.
- **`Resolve`**: duplicates, staging check, marker-only rules, the glaciation memory (`pre_glacial_biome`), `ApplyBiomeTransition`, one-shot legacy deltas, marker years by hash, state updates and output records.
- **Filling ecology's `SuccessionOutput`** records (transition, rejection, marker, recovery stage); the record types are DraoiHexWorldEcology Feature 5's (`SuccessionSeam.h`).
- **The `succession` cell-field slot** (`RegisterCellFields(CompositeCellFields&)`), `IsValidTransition`, `RestoreState`, a committed copy (`Commit`, called through the seam's `OnCommit()`), and a forced-transition helper for the debug command.
- **The eight GDD EdgeCase sections as named tests** and the hydrology rule scenarios against fake hydrology inputs.

`OnYear`, `OnSeason`, recovery stages, acceleration and the asymmetry test are Feature 3. This feature declares them as no-op stubs so the class satisfies `ISuccessionResolver`.

## Goals

1. **Staging enforced.** A transition not in the staging table is rejected and logged. The cell and its counters are untouched (EdgeCase 1.1, 4.1, 4.2).
2. **Same-band, deterministic.** Triggers are processed in the order given (cell-index order from ecology). The same inputs give the same transitions, bit for bit.
3. **One-shot legacy.** Deltas apply once through `ApplyBiomeTransition`. The marker is presentation. Nothing is ever reversed.
4. **Hydrology rules work end to end**: inundation, exposed lakebed, dry riverbed marker, glaciation (two rules) and retreat, with the guards in the GDD (EdgeCase 7.1 to 7.3).
5. **Marker years are a hash**, not an RNG stream, inside each table range.
6. **The resolver is scheduler-agnostic.** State in, state out. No module, bus, save, file or debug wiring.

## Non-Goals

- **Rule evaluation and counters.** DraoiHexWorldEcology Feature 5.
- **`OnYear`, `OnSeason`, recovery stages, acceleration, the asymmetry test.** Feature 3.
- **Publishing events, the module, save records.** Succession Feature 4 (CoW).
- **The debug command and layers.** Succession Feature 5. This feature supplies `ForceTransition`.
- **Tended Cultivated Ground (EdgeCase 2.3).** Tending is declared but unused until ecology step 9 (Layer 2); the case has nothing to test yet.

## Design

### State (`SuccessionFields.h/.cpp`)

One `DynamicArrayC` per field, indexed by cell (SoA, like ecology and weather). `Resize(uint32_t n)` zero/default-fills so a smaller second `Resize` leaves no stale values.

| Field | Type | Saved | Default |
|---|---|---|---|
| `visualState` | `VisualState` u8: Normal, Stressed, Transitioning, PostTransition | yes | Normal |
| `transitionSeasonsRemaining` | u8 | yes | 0 |
| `legacyType` | `LegacyType` u8 | yes | None |
| `legacyYearsRemaining` | u16 | yes | 0 |
| `recoveryStage` | `RecoveryStage` u8: None, Seeding, Establishing, Complete | yes | None |
| `acceleration` | float | yes | 1.0 |
| `lastTransition` | u32 packed: from (8 bits), to (8 bits), year (16 bits) | yes | from and to `kNoBiome`, year 0 |
| `preGlacialBiome` | `BiomeIndex` | yes | `kNoBiome` |

Derived and not saved: `rejectedThisBand` (u8, cleared at the start of every `Resolve`), `transitionedThisBand` (u8, same), `accelerationRefreshed` (u8, Feature 3). Recovery counters live in ecology's `succession_pressure`; there is no `recovery_counter` here.

The simulation keeps a **working** and a **committed** `SuccessionFields`. `Resolve`, `OnYear` and `OnSeason` write the working copy. `Commit()` copies working to committed (a plain assignment per array). `GetView()`, the cell-field slot and layers read committed, so a reader never sees a half-resolved band while an ecology `Run` is in flight (see Open Design Question 1).

### Types

```cpp
namespace Draoi::HexWorld::Ecology::Succession {

struct SuccessionSites { DynamicArray<uint8_t> nexus, hearth; };         // optional, per cell; empty = all false

enum class RejectReason : uint8_t { Staging, Duplicate, NoSavedBiome, MarkerBusy, UnknownRule, InvalidCell };   // stored as u8 in RejectionRecord::reason
}
```

The record and output types are **DraoiHexWorldEcology Feature 5's** (`SuccessionSeam.h`); this feature fills them. The fields it fills:

| Record (ecology type) | Fields filled here |
|---|---|
| `TransitionRecord` | `cell, from, to, ruleId, source, nexusNode, hearthSite` (to `BiomeTransitionComplete`) |
| `RejectionRecord` | `cell, from, to, ruleId, source, reason` (a `RejectReason` value) |
| `MarkerRecord` | `cell, type` (a `LegacyType` value), `years` (marker-only and glaciation bookkeeping) |
| `RecoveryProgressRecord` | `cell, stage` (a `RecoveryStage` value) |

`SuccessionOutput` is cleared by ecology at `Capture`, so `Resolve` only appends. `SuccessionSource` is ecology's enum (`Drought` to `Inundation`, `Recovery`, `Forced`). A `TriggerList` entry is `{cell, ruleId, to, source}`; `to == kNoBiome` means `to: none`.

### `Initialise`

```cpp
bool Initialise(uint32_t cellCount, const SuccessionData& data, const SuccessionParameters& params,
                const BiomeRegistry& biomes, uint64_t worldSeed, const SuccessionSites* sites = nullptr);
```

Returns false (state unchanged, logged by the module) for `cellCount == 0`, a `sites` array whose length is neither 0 nor `cellCount`, or `data` with an empty staging table. Otherwise sizes both field sets to defaults and keeps `data`, `params`, `worldSeed` and the sites. The system spec's three-argument signature gains `params`, `biomes` (staging selectors resolve tags through the registry) and the optional `sites` (nexus and hearth flags have no source in the built terrain code (R10); Succession Feature 4's CoW adapter fills them from a `WorldGenerationModule` site accessor, and `nullptr` means all false). A second `Initialise` equals a fresh simulation (`memcmp` over every array).

### `Resolve(triggers, sim, out)`

Steps for each trigger, in order given. `from` is `sim.GetView().Biome(cell)` read live, so two triggers on one cell see the first one's result.

0. **Reset per call.** `rejectedThisBand` and `transitionedThisBand` are cleared once at the start of `Resolve`.
1. **Cell check.** `cell >= cellCount` is rejected `InvalidCell`, logged, skipped.
2. **Duplicate (EdgeCase 1.2).** If `transitionedThisBand[cell]` or `visualState == Transitioning` (working copy): reject `Duplicate`. The counter is not touched, so a trigger discarded during the two-season animation fires again next band.
3. **Rule effect.** `FindEffect(trigger.ruleId)`. A trigger with `to == kNoBiome` and no effect is rejected `UnknownRule`.
4. **Marker-only effect** (`dry_riverbed_marker`): no staging, no `ApplyBiomeTransition`, ecology counters stay.
   - If `legacyType` is `None` or the same type, set `legacyType`, `legacyYearsRemaining = pick(years)`; emit a `MarkerRecord`. This refreshes a held marker.
   - If a different type is active, reject `MarkerBusy` (a scorch is not overwritten by a dry bed).
5. **Target.** `to = trigger.to`, or for `targetIsPreGlacial` `to = preGlacialBiome[cell]`. If that is `kNoBiome`, reject `NoSavedBiome`.
6. **Already at the target.** If `to == from`:
   - with `recordsPreGlacial` (glaciation of a cell already Alpine or Tundra as required): set `preGlacialBiome = from`; no transition and no output record (the module logs it from the unchanged state);
   - with `targetIsPreGlacial` (retreat to the same biome): clear `preGlacialBiome`, no transition;
   - otherwise reject `Staging` (a no-op transition is never valid).
7. **Staging check** unless `bypassesStaging`. `IsStaged(from, to)` false: reject `Staging`, set `rejectedThisBand`, log at Info (cell, from, to, rule, source). **The counter is not reset** (EdgeCase 1.1, 4.1, 4.2).
8. **Apply.** `row = FindLegacy(from, to)`; build the `LegacyDelta` from `row->deltas` (empty when no row); `sim.ApplyBiomeTransition(cell, to, delta)`. Ecology sets the biome, applies and clamps the deltas, resets every succession counter on the cell (forward and recovery: EdgeCase 3.1, 3.2), and re-initialises the cell on a land and water role change (audit S14, Lake and land pairs have no legacy).
9. **State** (working copy):
   - `visualState = Transitioning`, `transitionSeasonsRemaining = params.transitionAnimationSeasons`;
   - marker: the effect's marker if it has one (retreat), else `row->marker`, else `None`; years = `pick(min, max)`; no row and no effect means type `None`, years 0 (a new transition always replaces the previous marker);
   - `recoveryStage = Complete` when the staging kind is `Recovery`, else `None`; a Recovery transition also emits `RecoveryRecord{cell, Complete}`;
   - `acceleration = 1.0`;
   - `lastTransition = pack(from, to, year)`;
   - `preGlacialBiome`: `recordsPreGlacial` sets it to `from`; `clearsPreGlacial` sets `kNoBiome`; otherwise unchanged (any other transition keeps the record: EdgeCase 7.3);
   - `transitionedThisBand[cell] = 1`.
10. **Output.** `TransitionRecord{cell, from, to, ruleId, source, nexusNode, hearthSite}`. The flags come from `sites`; nothing protects the cell (EdgeCase 5.1, 5.2).

Every rejection also appends a `RejectionRecord` and logs once through the module's logger (the package logs nothing itself; the record carries the reason).

**Marker years.** `pick(min, max)`: `h = Mix64(worldSeed, cell, year)` with `Mix64` a fixed splitmix64-style mixer; `years = min + h % (max - min + 1)`. `year` is `sim.GetView().Year()` (the world year at the band). No RNG stream; independent of call order and thread count.

### `IsValidTransition`, `ForceTransition`, `RestoreState`, `Commit`

- `bool IsValidTransition(BiomeIndex from, BiomeIndex to) const`: the staging check alone (no bypass).
- `void ForceTransition(uint32_t cell, BiomeIndex to, EcologySimulation& sim, SuccessionOutput& out)`: builds a trigger with rule `forced` and source `Forced` and runs steps 1 to 10, so a forced transition is still staging-checked, still deduplicated and still applies legacy (the debug command, Feature 5). A forced transition from the wrong state is rejected exactly like a natural one.
- `bool RestoreState(const SuccessionFields& fields)`: false and unchanged if any array length differs from `cellCount` or any enum or `BiomeIndex` value is out of range (`>= biomes.Count()` and not `kNoBiome`); on success sets working and committed. Clears the per-band flags.
- `void Commit()`: working to committed. `OnCommit()` (the seam hook, R5) is overridden to call it, and ecology's `Commit` calls `OnCommit()`; the synchronous test path calls `Commit()` at the end of each band.

### The `succession` slot (`RegisterCellFields`)

`void RegisterCellFields(CompositeCellFields& composite)` (the seam override, R5) owns a `WorldCellFields` member at a fixed address, registers slot `succession` into it reading the committed copy, and adds it with `composite.Add(mSlotFields, slots, 1)`; ecology calls it once per composite (committed and run) when the resolver is set (audit S15, U1):

| Field | Kind | Meaning |
|---|---|---|
| `visual_state`, `recovery_stage`, `legacy_type` | float (enum value) | |
| `transition_seasons_remaining`, `legacy_years_remaining` | float | |
| `acceleration` | float | |
| `pre_glacial_biome` | float (`BiomeIndex`, 255 = none) | |
| `glaciated` | bool | `preGlacialBiome != kNoBiome` (the rules read this, so no data holds the number 255) |

The system spec reads `succession.pre_glacial_biome == kNoBiome`; the `glaciated` bool is added so rule data stays free of a magic number (Feature 1, correction 5). `pre_glacial_biome` stays registered for tools.

### Hydrology rule behaviour (through the above)

All six rules are ordinary rules plus the effects table; there is no hydrology code in the resolver. The scenarios below prove it.

| Rule | Resolver path |
|---|---|
| `lake_inundation` | land to Lake: staged Water row, no legacy, `clearsPreGlacial`; role change handled by ecology |
| `lakebed_to_wetland` | Lake to Wetland: staged Water row, no legacy |
| `dry_riverbed_marker` | marker-only; refreshes each Year while dry; never changes biome or counters |
| `glaciation_alpine`, `glaciation_tundra` | land to Alpine or Tundra: staged Glaciation row, no legacy, `recordsPreGlacial = from`; a cell already at the target only records |
| `glacial_retreat` | target from `preGlacialBiome`, bypasses staging, BareRoots 10 to 20 years, clears the record; target equal to the current biome only clears |

Glaciation fires once per ice age (rule condition `NOT succession.glaciated`, and the record is set the same band, committed at Commit). Ocean and Lake cannot be a `from` (tag `land`) so they never glaciate or retreat.

## Public API

```cpp
namespace Draoi::HexWorld::Ecology::Succession {
    class SuccessionSimulation final : public Draoi::HexWorld::Ecology::ISuccessionResolver {
    public:
        bool Initialise(uint32_t cellCount, const SuccessionData&, const SuccessionParameters&, const BiomeRegistry&,
                        uint64_t worldSeed, const SuccessionSites* sites = nullptr);
        void Resolve(const TriggerList&, EcologySimulation&, SuccessionOutput&) override;
        void ForceTransition(uint32_t cell, BiomeIndex to, EcologySimulation&, SuccessionOutput&);
        bool IsValidTransition(BiomeIndex from, BiomeIndex to) const;
        void Commit();
        void OnCommit() override;                             // calls Commit() (R5)
        bool RestoreState(const SuccessionFields&);
        SuccessionView GetView() const;                       // committed
        void RegisterCellFields(CompositeCellFields&) override;   // slot `succession`, committed (R5)
        // Feature 3: OnYear, OnSeason, GetRecoveryMultiplier, SetAcceleration (stubs here: no-op, 1.0)
    };
}
// Testing/SuccessionTestRig.h: BuildEcologyWithSuccession(...), RunBand(sim, TimeBand), FakeHydroSlot (settable hydro.* arrays)
```

`SuccessionView` exposes const array access, `Count()`, and `IsRejectedThisBand(cell)`.

## Acceptance Criteria

### State and Initialise
- AC1. `SuccessionFields::Resize` fills every array with the defaults above; a smaller second `Resize` leaves no stale values; `IsConsistent()` is false on any length mismatch.
- AC2. `Initialise` returns false and leaves state unchanged for zero cells, mismatched `sites`, and empty staging; re-`Initialise` on a different size equals a fresh simulation (`memcmp`); the same inputs twice are bit-identical.
- AC3. `RestoreState` accepts a consistent set and returns an identical `GetView()`; it refuses wrong lengths, an out-of-range enum and an out-of-range `BiomeIndex`, leaving state unchanged.
- AC4. `Commit()`: before it `GetView()` and the slot show the old state; after it they show the new; a second `Commit()` is idempotent; the seam's `OnCommit()` does the same as `Commit()`.

### Resolve, staging and duplicates
- AC5. **EdgeCase 1.1:** a Grassland to DesertifiedPlain trigger is rejected `Staging`; the biome, the fields and every ecology counter on the cell are unchanged; the rejection record carries cell, from, to, rule and source; `IsRejectedThisBand` is true until the next `Resolve`.
- AC6. Every staged pair of the 16 staging rows accepts and every other pair of the 13 biomes rejects (table-driven, 169 pairs, with the shipped test data).
- AC7. **EdgeCase 1.2:** two triggers for one cell in one `Resolve` apply the first and reject the second `Duplicate`; a trigger for a `Transitioning` cell in a later band is rejected `Duplicate` and its counter is not reset. After the animation ends (Feature 3 `OnSeason`) the same trigger applies.
- AC8. **EdgeCase 4.1, 4.2:** Volcanic to BurnedAshland (fire) and Desert to DesertifiedPlain (drought) are rejected `Staging`; the cell's ash and `fire_intensity` still change through ecology's own fire code (the resolver does not touch them); the biome does not change.
- AC9. A trigger with an out-of-range cell is rejected `InvalidCell` without touching any array; a `to: none` trigger with no effect row is rejected `UnknownRule`.
- AC10. Triggers are processed in the given order: two cells in index order give records in that order; the result for different cells is identical in either order.

### Apply, legacy and state
- AC11. **Legacy deltas:** for each of the 8 legacy rows, the transition passes exactly that pair's `LegacyDelta` to `ApplyBiomeTransition` (captured through the fake and compared literally), and a real `EcologySimulation` ends with the clamped values ([0, 1]); applied once (a second `Resolve` on the new biome does not re-apply).
- AC12. Pairs with no legacy row (Scrub to Grassland, DesertifiedPlain to Scrub, Tundra to Scrub, Rainforest to Scrub, any land to Lake, Lake to Wetland) pass an empty delta and set `legacyType None`, `legacyYearsRemaining 0` (audit S14).
- AC13. **State updates:** after an accepted forward transition `visualState Transitioning`, `transitionSeasonsRemaining == params.transitionAnimationSeasons` (2, and the parameter value when changed), the legacy marker set, `recoveryStage None`, `acceleration 1.0`, `lastTransition` unpacks to (from, to, year). After a recovery transition `recoveryStage Complete` and a `RecoveryRecord{Complete}`.
- AC14. **EdgeCase 3.1, 3.2:** a transition resets all of the cell's succession counters, forward and recovery; a recovery transition that fires while a drought counter is building leaves the new biome's counters at zero; `GetSuccessionProgress(cell) == 0` afterwards.
- AC15. **EdgeCase 2.1 (resolver half):** a forward transition on a cell in `Establishing` sets `recoveryStage None`; the recovery counter is reset by ecology (Feature 3 proves the restart from 0).
- AC16. **Marker years:** for each range, 1000 cells/years give values inside [min, max] with both ends reached; the same (seed, cell, year) gives the same value; a different seed or year gives a different sequence (not all equal); no `RandomStream` is consumed (ecology streams unchanged).
- AC17. **EdgeCase 5.1, 5.2:** a Nexus cell and a Hearth cell transition normally; the record carries `nexusNode true` / `hearthSite true` from `sites`; with `sites == nullptr` both are false.
- AC18. A new transition replaces the previous marker (a Scorch marker on a cell that transitions again takes the new row's marker, or `None`).

### Hydrology scenarios (fake `hydro` inputs through the real rule evaluation)
- AC19. **Inundation:** land cells with `inundated_weeks` 104 become Lake at the Decade band; 103 does not; a protected cell at 200 never does; Ocean and Lake never trigger; no legacy; inundation clears `preGlacialBiome` (EdgeCase 7.3). A rise and fall between two checks (counter back to 0) never fires (7.1).
- AC20. **Exposed lakebed:** a Lake cell with `exposed_weeks` 52 becomes Wetland; 51 does not; a land cell with `exposed_weeks` 200 does nothing; the next `wetland_drying` can then take the cell to Grassland through its own rule.
- AC21. **Dry riverbed:** a river cell (`ecology.river_overlay`) with `low_flow_weeks` 26 gets marker DryRiverbed for 5 years with the biome, `river_overlay` and every ecology counter unchanged and no `TransitionRecord`; a non-river cell with 200 gets nothing; a second Year with the counter still held refreshes the marker to 5; a cell with an active Scorch marker is rejected `MarkerBusy`.
- AC22. **Glaciation:** `glacier_weeks` 260 with elevation 0.8 gives Alpine and 0.6 gives Tundra (two rules), `preGlacialBiome` = the old biome; a Tundra cell below 0.7 or an Alpine cell at or above 0.7 only records `preGlacialBiome` with no biome change and no `TransitionRecord`; 259 weeks does nothing; Ocean and Lake never glaciate; a glaciated cell does not glaciate again (`glaciated` true).
- AC23. **Retreat:** `glacier_free_weeks` 260 on a glaciated cell returns it to the saved biome with BareRoots 10 to 20 years and clears the record, **bypassing staging** (a saved TemperateForest returned from Tundra is accepted although Tundra to TemperateForest is not a staging row); retreat to the same biome only clears; an unglaciated cell with `glacier_free_weeks` 500 does nothing; a glaciated cell that was inundated into Lake has no record and never retreats.
- AC24. **Record survives other transitions:** a glaciated Tundra cell that the `tundra_cold` rule takes to Scrub keeps `preGlacialBiome`; retreat later returns it to the saved biome.
- AC25. With no hydrology inputs (all week counters 0, or the `hydro` slot absent) none of the six rules fires, and the other 12 rules behave as without them.

### Integration and performance
- AC26a. **Season band (R2):** with the fire rules at band `Season`, a Grassland cell above the fire threshold is transitioned to BurnedAshland by the `Resolve` of the same Season band (Scorch marker set, `visualState Transitioning`); that band's `OnSeason` ran before `Resolve`, so `transitionSeasonsRemaining` still equals `params.transitionAnimationSeasons` after the band and drops by one at the next Season.
- AC26. **Same-band apply:** with the resolver registered on a hand-built `EcologySimulation`, a trigger raised at step 10 changes the biome before the band ends and before the next band starts (assert `GetView().Biome(cell)` after `RunBand`); with `SetSuccessionResolver(nullptr)` the trigger is only counted and the biome does not change.
- AC27. **Determinism:** two identical runs of a 60-cell scenario with ten mixed triggers give byte-identical `SuccessionFields` and output (`memcmp`).
- AC28. **Perf (ballpark, not a gate):** `Resolve` with 100 triggers on a 6,656-cell simulation plus `OnYear` (Feature 3) stays under 1 ms in Release. The Debug-safe test asserts only a generous bound (under 20 ms) and prints the measured value. No Release benchmark rig.

## Files Touched

| Path | Layer | Change |
|---|---|---|
| `Draoi/HexWorld/DraoiHexWorldEcologySuccession/SuccessionFields.h/.cpp`, `SuccessionSimulation.h/.cpp`, `SuccessionOutput.h`, `SuccessionHash.h` | Draoi | New (pre-approved by the user 2026-12-18, U4) |
| `Draoi/HexWorld/DraoiHexWorldEcologySuccession/Testing/SuccessionTestRig.h`, `Testing/FakeHydroSlot.h` | Draoi | New test helpers |
| `Draoi/Tests/DraoiTests/EcologySuccession/TestSuccessionFields.cpp`, `TestSuccessionResolve.cpp`, `TestSuccessionEdgeCases.cpp`, `TestSuccessionHydrologyRules.cpp`, `TestSuccessionDeterminism.cpp` | Tests | New, `--layer draoi` |
| `Draoi/Tests/DraoiTests/DraoiTests.vcxproj` (+ `.filters`) | Tests | Sources |
| `docs/specs/.../draoihexworldecologysuccession/` | Docs | This spec and plan |

No Dia edit. The seam (`OnCommit`, `RegisterCellFields(CompositeCellFields&)`, `Trigger{cell, ruleId, to, source}`, the record types) is DraoiHexWorldEcology Feature 5's file; this feature only implements it.

## Binding Decisions

| ID | Decision | How it applies |
|---|---|---|
| PD-004 | No STL in public APIs | Records and fields use `DynamicArray`/`DynamicArrayC` |
| PD-011 to PD-014 | Draoi layer | Scheduler-agnostic, no module, bus, save or file I/O; logging goes through the caller via records |
| PD-001 | StringCRC ids | Rule ids, archetypes, delta targets |
| Succession Resolved Decisions 14 to 17 | One-shot legacy, hash marker years, recovery counters in ecology, synchronous resolver | Steps 8 and 9 |
| S3, S9, S14, S15 | Audit | `EcologySuccessionTriggered` naming, glaciation staging and retreat bypass, no Lake and land legacy, the slot registered here |
| U1, U4 | Composite context, Draoi pre-approval | Slot registration; package files |

## Test Plan

`dia run googletest --layer draoi --filter="SuccessionFields*:SuccessionResolve*:SuccessionEdgeCases*:SuccessionHydrologyRules*:SuccessionDeterminism*" --shards 2`.

| Test file | ACs |
|---|---|
| `TestSuccessionFields.cpp` | 1 to 4 |
| `TestSuccessionResolve.cpp` | 5 to 7, 9 to 13, 16, 18 |
| `TestSuccessionEdgeCases.cpp` (named `EC1_1_...`, `EC1_2_...`, `EC2_1_...`, `EC3_1_...`, `EC3_2_...`, `EC4_1_...`, `EC4_2_...`, `EC5_1_...`, `EC5_2_...`, `EC7_1_...`, `EC7_2_...`, `EC7_3_...`) | 5, 7, 8, 14, 15, 17, 19, 24 |
| `TestSuccessionHydrologyRules.cpp` | 19 to 25 |
| `TestSuccessionDeterminism.cpp` | 26, 26a, 27, 28 |

EdgeCase mapping: 1.1 AC5; 1.2 AC7; 2.1 AC15; 2.2 Feature 3; 2.3 not testable (tending unused); 3.1 AC14; 3.2 AC14; 4.1 and 4.2 AC8; 5.1 and 5.2 AC17; 6.1 and 6.2 AC10 and AC26 (A2 ticks daily and never skips, so there are no century batches; each band resolves in order); 7.1 AC19; 7.2 AC19; 7.3 AC19 and AC24.

Fakes: the staging, legacy and marker tests use a recording fake `EcologySimulation` seam where possible and the real hand-built `EcologySimulation` (Ecology Feature 2 helpers) for AC11, 14, 26. The hydrology scenarios use `FakeHydroSlot` registered into the composite context and drive one band through Ecology Feature 4's scheduler or the direct band seam, whichever Task 0 finds (`RunBand`).

## GDD differences

1. `Initialise` takes parameters, the registry and optional site flags (the GDD does not model the data layer).
2. A `glaciated` flag is registered next to `pre_glacial_biome` (the GDD reads `pre_glacial_biome = NONE`).
3. Marker-only triggers never overwrite a different active marker (`MarkerBusy`); the GDD is silent.
4. A glaciation or retreat that targets the current biome only records or clears (the GDD says "records `pre_glacial_biome` and adds no biome change" for glaciation; the retreat case is new).
5. Working and committed copies (`Commit`, driven by the seam's `OnCommit()`): needed because ecology runs deferred.
6. Fire rules run at the Season band, so `Resolve` is also called at Season (R2).

## Open Design Questions

1. **Marker-only conflict policy.** `MarkerBusy` means a dry riverbed never shows on a recently burned river cell until the scorch expires. Alternative: longest remaining wins. Revisit in HydrologyTestbed.
2. **Duplicate discards keep the counter.** A trigger discarded while a cell is `Transitioning` re-fires next band. If two forward rules race (drought and fire) the second may fire right after the animation ends on a biome whose counters were reset, which only happens if a counter climbs to 1.0 within two seasons (fire rules, increment 1.0). Accepted for now.

## Status

`Approved` (2026-12-18, user, batch approval U12). Plan: `succession-resolver.plan.md`.
