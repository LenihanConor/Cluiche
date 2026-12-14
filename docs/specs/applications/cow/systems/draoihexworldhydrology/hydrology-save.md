# Feature Spec: DraoiHexWorldHydrology Save/Load

**Parent:** @docs/specs/applications/cow/systems/draoihexworldhydrology/draoihexworldhydrology.md (Feature 4)
**Status:** Approved (2026-11-17, user, after the locked-GDD alignment)
**Design source:** the locked GDD `C:\GitHub\DesignDocs\COW\Output Docs\GDD\08_SystemsDeepDive\A5_Hydrology\` (locked 2026-11-17: `A5_TechnicalSpec.md` §1, §16; `A5_EdgeCaseMatrix.md` EC-21, EC-22; DECISION-129..134, CHANGE-047/048). The GDD owns design intent (AD-003). Aligned to it (aligned to locked GDD 2026-11-17); the differences that remain are listed under "GDD differences".
**Depends on:**
- DraoiHexWorldHydrology Features 1, 2 and 3 (`HydrologyFields`, `BasinState`, `HydrologySimulation`, `HydrologyModule`, the stage).
- World Step Feature 3 (the coordinator delegates the pending blob to this stage through the base's `SerializePending`/`DeserializePending`/`ValidatePending` and calls `RestoreRan`). The stage-side hooks are `WritePendingFields`/`RestorePending` (see "Readiness amendment (2026-12-13)").
- DiaDeferredStep Feature 3 (`DeferredStepSaveParticipant`).
- E1 `SaveLoadModule::RegisterParticipant` and `CaptureState()` (built).
**Amended 2026-11-18 (world-sim review, user decisions):** see "World-sim review amendment" below.

**Mirrors:** DraoiHexWorldWeather Feature 4 (@docs/specs/applications/cow/systems/draoihexworldweather/weather-save.md). Same encoding, same checks, same ordering rules.
**Consumed by:** FullWorldTestbed R2/R3 (save/load determinism), every stage that saves with hydrology running.

## Summary

Two things, both data with no new mechanics:

1. **`HydrologySaveParticipant`**, an E1 `ISaveable` (`cow.hydro`) that writes the committed state as JSON text arrays and restores it into a fresh simulation on load **without re-running the spin-up**.
2. The stage's **`SerializePending` / `DeserializePending` / `ValidatePending`**, which write and restore a completed-but-unapplied working set. A save taken mid-step then reloads identically to the uninterrupted run (DFS-005).

The round trip is bit-identical for finite floats. Terrain is never saved. It comes back from World Generation.

## Goals

1. Save, load, continue for N weeks gives committed fields bit-identical to a run that never saved.
2. A save taken mid-step restores the pending working set and applies it at its original key.
3. A corrupt or inconsistent hydrology save aborts the load in `Validate`, before any state changes.
4. A save that does not match the loaded world never corrupts DraoiHexWorldHydrology. It is discarded and the world loads fresh.
5. Loading never re-runs the spin-up when the save matches the world.
6. Tuning that differs from the saved run is **visible**, not silent (DraoiHexWorldWeather's rule).
7. Every reader sees the same committed values after a load as it would have seen without one: DraoiHexWorldWeather (at its next `Capture`), DraoiHexWorldEcology, DraoiHexWorldEcologySuccession and StrategicMapTestbed.

## Non-Goals

- The scheduler's drain, the pending-record envelope, stage-id tagging and the missing-blob refusal (DiaDeferredStep Feature 3, World Step Feature 3).
- Saving parameters. They live in the file and DraoiHexWorldAssetBundle packs.
- Saving the **latched step inputs**: sink arrays, the influence array, the source view and the fixed driver's position. A pending step is a *completed* working set (see Design), so nothing re-runs and nothing needs them. After a load the next kick latches fresh ones.
- Saving the mutation queue or presets. Debug tools, as in DraoiHexWorldWeather.
- A binary format. JSON text only (the 2026-10-15 decision).
- Saving DraoiHexWorldWeather's or DraoiHexWorldEcology's state. Each owns its own participant.

## Design

### Participant registration

`SaveLoadModule::RegisterParticipant(StringCRC("cow.hydro"), &mParticipant)` in `HydrologyModule::DoStart`, unregistered in `DoStop`. `SaveLoadModule` is a **soft** dependency. Absent (HydrologyTestbed without saves), DraoiHexWorldHydrology runs and does not participate.

Registration order is serialization order:
- **After World Generation's participant.** The world must be restored before hydrology is rebuilt.
- **Before DiaDeferredStep's participant.** The pending result applies on top of committed state. That participant attaches on `DeferredStepModule`'s first `DoUpdate` (World Step Feature 3 amendment 5), so this always holds.
- DraoiHexWorldHydrology's committed state does not depend on DraoiHexWorldWeather's, so their relative order does not matter.

### Record (version 1)

```json
"cow.hydro": {
  "version": 1,
  "ready": true,
  "width": 104, "height": 64, "cell_count": 6656, "basin_count": 9,
  "week": 412,
  "world_hash": "9f3c...",                  // present only when the world exposes a content hash
  "params_hash": 7712930193384,
  "surface_water": [...], "soil_moisture": [...], "ground_water": [...], "river_store": [...],
  "mean_flow": [...], "ice": [...], "glacier": [...],
  "river_flow": [...],
  "inundated_weeks": [...], "exposed_weeks": [...], "low_flow_weeks": [...],
  "glacier_weeks": [...], "glacier_free_weeks": [...], "snow_years": [...],
  "glacier_eligible": [...], "flooded": [...],
  "biome": [2, 2, 4, ...],
  "basin_volume": [...], "basin_ice_fraction": [...]
}
```

- **Saved fields:** exactly Feature 1's "saved" list: `surfaceWater`, `soilMoisture`, `groundWater`, `riverStore` (the GDD's `channel_store`, on every land cell), `meanFlow`, `ice`, `glacier`, `inundatedWeeks`, `exposedWeeks`, `lowFlowWeeks`, `glacierWeeks`, `glacierFreeWeeks`, `snowYears`, `glacierEligible`; plus per-basin `volume` and `iceFraction` (aligned to locked GDD 2026-11-17: the GDD's cells, basins and counters are all saved). `seasonMinSnow` no longer exists.
- **Three additions to that list, each needed for the round trip:**
  - **`biome`**, the DraoiHexWorldHydrology-cached biome per cell as `uint8_t`. DraoiHexWorldEcologySuccession's succession changes reach DraoiHexWorldHydrology through `BiomeTransitionComplete`. World Generation's `Cell::biome` is only the ingest source, so without this array a load would use pre-succession capacities. It is authoritative on load, the same rule as DraoiHexWorldWeather.
  - **`riverFlow`** and **`flooded`**. They are derived every week from the cascade, but no later pass can rebuild them from the saved stores, and readers use them between a commit and the next step (DraoiHexWorldEcology's seasonal reads, DraoiHexWorldEcologySuccession's counters, StrategicMapTestbed). Without them a save taken between two kicks would read zero flow and no floods until the next commit. Open Design Question 1.
- **Re-derived on load, not saved:** basin `level`, `openWater`, `passability`. They are pure functions of the saved stores. `RederiveCommitted()` (the same code as `Initialise`'s final derivation, Feature 1) computes them. DraoiHexWorldWeather reads `openWater` and `surfaceWetness` at its next `Capture`, so a test checks that they equal the uninterrupted run's values.
- `week` is the last applied week (`WeekOf` of the last committed step day) as `int64_t`.
- `ready: false` writes only `version` and `ready` (a save taken before the first world is spun up). It restores as a no-op.
- `params_hash` is a 64-bit FNV-1a over the **bit patterns** of the effective `HydrologyParameters` in descriptor-table order, then the biome table in enum order (`HashHydrologyParameters`, pure, new here).
- `world_hash` is optional. `GetWorldContentHash()` is a pending DraoiHexWorldAssetBundle seam and is not built. The field is written and checked only when the world exposes one.
- Arrays are written with `BeginArray`/`CurrentNode().append(double)` because `SaveContext` has no array-element writer. Floats are written as doubles at 17 significant digits, so every `float` round-trips exactly (DraoiHexWorldWeather's rule). `uint8_t`/`uint16_t` are written as integers. `-0.0` is written as `+0.0`.
- Non-finite values never occur (Feature 2 clamps every field), so JSON never has to carry them.
- **Size at Large** (6,656 cells): about 9 float arrays × ~32 bytes plus the integer arrays is about 2.5 MB. Committed plus a pending blob stays under 8 MB, inside `SaveContext::kBufferSize`. Reported, not gated.

### `Validate` (all-or-nothing, mutates nothing)

Runs before any participant deserializes, so it checks **internal consistency only**. The live world is still the old one. It returns false, logging an Error with the key, when:

- `version` is missing, `0`, or greater than 1;
- `ready` is true and `width`, `height`, `cell_count`, `basin_count`, `week`, `params_hash`, or any array is missing or the wrong type;
- `cell_count != width * height`, `width` or `height` is 0, or `cell_count` exceeds 65,536 (a corrupt-count guard);
- `basin_count` exceeds 4,096 (a corrupt-count guard);
- a per-cell array's length is not `cell_count`, or `basin_volume`'s is not `basin_count`;
- a float is non-finite or negative, or `basin_ice_fraction` is outside `[0,1]`;
- a counter is outside `0..65535`, `flooded` or `glacier_eligible` is not 0 or 1, or `biome >= 13`;
- `week < 0`.

Stores are **not** range-checked against per-biome capacities. Parameters may have changed since the save, and Feature 2's clamp pushes any excess into the next store on the next step (water is not destroyed). `ready: false` is valid with nothing else present.

### `Deserialize`

SimPU, after every participant validated, in this order:

1. **Cancel** any running own spin-up job and drop `mPending`. Any coupled ticket held by DraoiHexWorldWeather's job is DraoiHexWorldWeather's to destroy; `CompleteSpinUp` for it is ignored if it arrives (its revision is not `mTargetRevision`, or equals `mRestoredRevision`).
2. If `ready` is false, or `GetCurrentWorld() == nullptr`, do nothing more. The ordinary `WorldGenerationComplete` path ingests and spins up.
3. **World identity check.** Build a `HydrologyTerrain` from the loaded world. If `width`, `height` or `basin_count` differs from the save, or both sides have a content hash and they differ, **discard the saved state**: one Warning naming both values, then the ordinary fresh path for the current revision. The load succeeds. This is DraoiHexWorldWeather's rule (decided 2026-11-16), and the same choice DraoiHexWorldWeather makes for a dimension mismatch. A save is never allowed to corrupt a world it does not belong to.
4. `sim.Initialise(terrain, params)` then `sim.RestoreCommitted(week, record)`. `RestoreCommitted` overwrites the stores, the biome array and the basin volumes, then calls `RederiveCommitted()`. A failing `Initialise` takes step 3's discard path.
5. `mActive = sim`; `mActiveRevision = mTargetRevision = the current world revision`; `mRestoredRevision` = that revision. `IsReady(revision)` is true at once, with **no spin-up**.
6. Compare `params_hash` with the current effective parameters. A mismatch logs one Warning ("saved under different hydrology parameters") and sets Degraded until the next `QueueParameterOverrides` or reload applies. The run continues under the **current** tuning. Water already stored is not rescaled. A stricter option is not built (Open Design Question 2).
7. **Idempotent re-announce.** A later `WorldGenerationComplete` whose revision equals `mRestoredRevision` is ignored (the load itself caused it). A greater revision is a real regeneration and ingests and spins up as usual. If the shared E1 + World Generation event-order spike (DraoiHexWorldWeather Feature 4's first plan task) finds the bad order, this feature takes the same committed fallback: stash the parsed, validated record and apply it on the next matching `WorldGenerationComplete`. The two participants share one test.

After a restore the committed state is exactly what was saved. `GetSnapshot().GetWeek()` is `week`. The stage's next step takes its week from the coordinator's key as usual.

**Two participants, one world.** DraoiHexWorldWeather and DraoiHexWorldHydrology restore independently, so three mixed cases exist. All are defined, none corrupt either system:

| DraoiHexWorldWeather | DraoiHexWorldHydrology | What happens |
|---|---|---|
| in the save | in the save | Both restore. No spin-up for either |
| in the save | **absent** from the save (an older save, or hydrology was not hosted) | DraoiHexWorldHydrology loads **fresh** from the world (DraoiHexWorldWeather's rule for an absent participant). DraoiHexWorldWeather is already restored, so there is no coupled job: DraoiHexWorldHydrology takes Feature 3's seed-only path and goes Degraded |
| absent | in the save | DraoiHexWorldHydrology restores. DraoiHexWorldWeather starts its job; `BeginSpinUp(revision)` returns null because `mRestoredRevision == revision`, so DraoiHexWorldWeather spins up **alone** |

### Pending result

The stage implements `SerializePending(ctx)` (called after the scheduler's `DrainAll`, so `Run` has finished) and `DeserializePending(ctx)`. The module wraps this stage in its own `stage_N` object (World Step Feature 3 amendment 4), so the stage writes at the current node:

```json
{ "pending_version": 1, "valid": true, "step_day": 412,
  "cell_count": 6656, "basin_count": 9,
  "totals": { "in": 0.0, "sea_out": 0.0, "et_out": 0.0, "draw_out": 0.0, "draw_unmet": 0.0,
              "basin_evap_out": 0.0, "fixed_lake_makeup": 0.0, "storage": 0.0, "error": 0.0 },
  "surface_water": [...], ..., "biome": [...], "basin_volume": [...] }
```

- It is the sim's **working** set (`WorkingFields()`, the working biome array and basin volumes, plus the step's `WaterTotals`), exactly what `Commit` would swap in. The encoding is the same codec as the committed record, so there is one code path. The apply key and ordering are the scheduler's and the coordinator's.
- **`step_day`** is the day the step represents. The stage's `Commit()` takes no argument, so it needs the day to set `WeekOf(stepDay)`. The coordinator keeps its own copy, but the stage cannot read it. This is why the stage saves its own.
- **Totals** (`WaterTotals`, doubles) go with it so the balance gauge and health after the restored commit match the uninterrupted run. Integer counters in `WaterTotals` are written as integers.
- **No latched inputs are saved.** The pending set is a completed result. It is applied, not re-run (DFS-005, DiaDeferredStep AC 21). The effects of the sinks, influences and source view are already in the arrays.
- **A discarded or invalid step still writes a blob.** If the stage has no valid completed set (the step's input view was invalid, or its revision no longer matches the active revision), `SerializePending` writes `{ "pending_version": 1, "valid": false }`. World Step's `Validate` refuses a save that lacks a blob for any stage in `order`, so a stage that wrote nothing would make its own save unloadable. `DeserializePending` of a `valid: false` blob restores the "discard" marker, so the restored `Apply()` is a logged no-op with no `HydrologyUpdated`.
- `DeserializePending` runs after this participant's `Deserialize`, so `mActive` exists. It validates `cell_count` and `basin_count` against `mActive`, applies `RestoreCompleted(record)` (which re-derives the working set's level, `openWater` and `passability`), sets `mCapturedDay = step_day`, `mStepValid = true`, and `mCaptureRevision = mActiveRevision`.
- `ValidatePending` delegates to the same consistency checks as `Validate` (no live-state comparison).
- **If the pending result cannot be restored** (no `mActive` because step 3 discarded the save, or a count mismatch): the stage returns not-ready, logs an Error, and the coordinator's `RestoreRan` fails. The scheduler's channel still reaches its apply key, and `WorldStepModule::Apply` tolerates `chain.Commit() == false` (World Step Feature 3 AC 20a): one log, no signal.

### New simulation surface

`RestoreCommitted(uint64_t week, const HydrologyStateRecord&)`, `RestoreCompleted(const HydrologyStateRecord&, const WaterTotals&)`, `RederiveCommitted()`, `GetWorkingBasins()`, `GetWorkingTotals()`. All validate sizes and return false on a mismatch without changing state.

## Public API

```cpp
namespace CoW::Hydrology {

    struct HydrologyStateRecord {                 // the decoded form of the JSON above
        uint16_t width = 0, height = 0;  uint32_t cellCount = 0, basinCount = 0;
        int64_t  week = 0;               uint64_t paramsHash = 0;
        bool     hasWorldHash = false;   uint64_t worldHash = 0;
        HydrologyFields         fields;           // the saved set + riverFlow + flooded
        DynamicArrayC<uint8_t>  biome;
        DynamicArrayC<float>    basinVolume;
    };

    // Pure codec. Files: Cluiche/CoW/Shared/Hydrology/HydrologyStateCodec.h/.cpp
    bool     EncodeState(const HydrologyStateRecord&, Json::Value& out);
    bool     DecodeState(const Json::Value&, HydrologyStateRecord& out, Dia::Core::Containers::String256& err);  // all checks
    bool     EncodePending(const HydrologyStateRecord&, const WaterTotals&, uint64_t stepDay, Json::Value& out);
    bool     DecodePending(const Json::Value&, HydrologyStateRecord& out, WaterTotals& totals,
                           uint64_t& stepDay, bool& valid, Dia::Core::Containers::String256& err);
    uint64_t HashHydrologyParameters(const HydrologyParameters&);

    // Cluiche/CoW/Modules/HydrologySaveParticipant.h/.cpp: a thin ISaveable over the codec and HydrologyModule
    class HydrologySaveParticipant final : public Dia::SaveGame::ISaveable {
    public:
        static const uint32_t kFormatVersion = 1;
        void     Serialize  (Dia::SaveGame::SaveContext&) const override;
        void     Deserialize(Dia::SaveGame::LoadContext&) override;
        uint32_t GetVersion () const override;
        bool     Validate   (Dia::SaveGame::LoadContext&) const override;
    };
}
```

The JSON dependency stays at the codec boundary. The record uses `DynamicArrayC`, no STL (PD-004).

## Acceptance Criteria

### Codec (pure)
1. A `HydrologyStateRecord` encodes and decodes **bit-identically** for random finite floats, for `0`, for denormals, for values at each range bound, and for `float::max()`-scale values. `-0.0` encodes as `+0.0`. `uint8_t` and `uint16_t` arrays round-trip at their limits.
2. Decoding rejects (false, nothing written), naming the key: wrong array length, a missing array, a non-number element, a NaN/Inf literal, a negative float, `basin_ice_fraction` outside `[0,1]`, a counter outside `0..65535`, a flag not 0 or 1, a biome ≥ 13, `cell_count != width*height`, `cell_count` > 65,536, `basin_count` > 4,096, `basin_volume` length mismatch, `week` < 0, `version` 0 and 2.
3. `HashHydrologyParameters` is deterministic, changes when any one scalar or any one biome-table value changes by one ULP, and is identical for two equal sets.
4. `EncodePending`/`DecodePending` round-trip the working set, the `WaterTotals` (all doubles bit-exact, counters exact) and `step_day`. A `valid: false` blob decodes with `valid == false` and nothing else required.

### Participant
5. `ready: false` saves and loads as a no-op, and the next `WorldGenerationComplete` ingests and spins up normally.
6. Save, load into a fresh module with the same world, run N weeks: committed fields bit-identical to an uninterrupted run, checked at N = 1, 13 and 52. Covers the fixed driver, and a fake DraoiHexWorldWeather source with scripted outputs.
7. A successful restore starts **no** spin-up job and `IsReady(rev)` is true immediately.
8. `Validate` returns false for every defect in criterion 2, plus a missing top-level key and a negative store, and **mutates nothing** (fields, week, active sim, queue unchanged).
9. A failed `Validate` makes `SaveManager::Load` abort with a deserialize error. The live hydrology state is exactly as before.
10. A dimension mismatch, a `basin_count` mismatch or (when both exist) a content-hash mismatch against the loaded world discards the saved state. One Warning names both values, a fresh ingest and spin-up start for the current revision, and the load succeeds.
11. A save from a world whose terrain `Initialise` rejects takes the discard path, not a crash.
12. `params_hash` equal: no warning. Unequal: exactly one Warning, Degraded, the run continues under the current parameters, and a following parameter apply clears Degraded. Stored water is not rescaled.
13. The `WorldGenerationComplete` caused by the load itself (revision equal to `mRestoredRevision`) is ignored. A greater revision ingests and spins up.
14. Without `SaveLoadModule` the module runs and registers nothing. With it, the participant is registered after World Generation's and before DeferredStep's (an ordering assertion on a fake registry).
15. The restored week is the week saved. The first step after the load publishes `WeekOf(stepDay)` from the coordinator's key.
16. **Readers after a load.** After a restore, the snapshot's `RiverFlow`, `Flooded`, `OpenWater`, `PassabilityAt`, `SoilMoisture`, `SurfaceWetness`, `GlacierEligible` and basin levels equal the values the uninterrupted run holds at the same point. DraoiHexWorldWeather's `IHydrologyInputsProvider` copy equals too.
17. The biome array comes from the save. A cell DraoiHexWorldEcologySuccession changed from Grassland to Wetland loads as Wetland, and the next step uses Wetland's capacities, even though World Generation's `Cell::biome` says Grassland.
18. **Mixed cases.** A save with DraoiHexWorldHydrology absent loads DraoiHexWorldHydrology fresh. With a fake restored DraoiHexWorldWeather it takes Feature 3's seed-only path, health OK with one Info (not Degraded; follow-up decisions 2026-12-13). A save with DraoiHexWorldHydrology present and DraoiHexWorldWeather absent restores DraoiHexWorldHydrology, and `BeginSpinUp` returns null for that revision.
19. A restore while a coupled ticket from DraoiHexWorldWeather's job is outstanding: the later `CompleteSpinUp` for the old ticket is ignored and the restored state is untouched.

### Pending result
20. Save mid-step (after `Run`, before `Commit`), load, apply at the original key: committed fields after the apply, and after N further weeks, are bit-identical to the uninterrupted run. This is the DFS-005 test, covered once at stage level and once through the real coordinator with a fake `weather` stage (and with a fake `ecology` stage after DraoiHexWorldHydrology, to prove DraoiHexWorldHydrology's blob sits correctly between them).
21. The restored step publishes `HydrologyUpdated` with `WeekOf(step_day)`. `step_day` is restored from the blob, not from live state.
22. `SerializePending` writes the working set after `DrainAll`, and the committed set is unchanged by it.
23. A pending blob with a wrong `cell_count` or `basin_count`, a non-finite value, a bad biome, or a missing `step_day` fails `ValidatePending` and nothing changes.
24. A stage with no valid completed step (invalid input view, or revision no longer matching) writes `{"pending_version":1,"valid":false}`. The save passes World Step's missing-blob check. After a load, `Apply()` is a logged no-op with no `HydrologyUpdated`, and the next kick works.
25. With no `mActive` (the discard path), `DeserializePending` returns not-ready with an Error. The later `Apply()` of the restored channel is a logged no-op, with no crash, and the next kick works.
26. A save with a step in flight whose pending blob came from sinks or influences latched at `Capture` loads and applies the same result with **no** provider, source or influence present at load time (nothing latched is needed).
27. The save taken with the hydrology stage not in `order` (WeatherTestbed) writes no hydrology blob. A save taken with it and loaded where it is not in `order` skips the blob with World Step's single Warning (the coordinator's rule; one test through the real coordinator).

### Size and budget
28. At Large (6,656 cells) the hydrology record plus a pending blob is under 8 MB of JSON. A full `CaptureState()` of hydrology is reported in Release and not gated in Debug.

## Files Touched

| File | Change |
|---|---|
| `Cluiche/CoW/Shared/Hydrology/HydrologyStateCodec.h/.cpp` | New (pure) |
| `Cluiche/CoW/Modules/HydrologySaveParticipant.h/.cpp` | New |
| `Cluiche/CoW/Shared/Hydrology/HydrologySimulation.h/.cpp` | Edit: `RestoreCommitted`, `RestoreCompleted`, `RederiveCommitted`, `GetWorkingBasins`, `GetWorkingTotals` |
| `Cluiche/CoW/Modules/HydrologyModule.h/.cpp`, `HydrologyStage.h/.cpp` | Edit: registration, `OnLoadRestore`, `mRestoredRevision`, `SerializePending`/`DeserializePending`/`ValidatePending` |
| `Cluiche/Tests/GoogleTests/CoW/Hydrology/{TestHydrologyStateCodec,TestHydrologySaveParticipant,TestHydrologyPendingSave}.cpp` | New |
| `CoW.vcxproj`, `GoogleTests.vcxproj` (+ filters) | Via `dia docs vcxproj-add` |

**Spec edits owed on approval:**
- DraoiHexWorldHydrology Feature 1: `biome`, `riverFlow` and `flooded` join the "saved" list that Feature 4 iterates. The constant list has 16 per-cell entries (`kSavedCellFieldCount`, built in Feature 1) plus 2 basin entries (`kSavedBasinFields`: `volume`, `ice_fraction`). Done; no edit owed.
- The parent spec's Features table row 4.
- World Step Feature 3: the third stage blob (already noted there).
- DraoiHexWorldWeather Feature 4: see "Uncertain items" in Status (it has the same `step_day` gap and the discard-blob conflict).

**No Dia files are added or edited, so no AD-001 sign-off.** E1 needs no change.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| PD-004 | No STL containers in public APIs | The record and codec use `DynamicArrayC`. jsoncpp is behind the codec boundary and `SaveContext` |
| PD-005 | x64 is the only target | Saves are JSON text with 17-digit floats, independent of byte order |
| AD-001 | Ask permission before Dia edits | None. `ISaveable`, `SaveContext` array writes through `CurrentNode`, `RegisterParticipant` and `CaptureState` are used as built |
| AD-003 | GDD owns design intent | The saved contents follow the locked GDD (2026-11-17). The save format is an engineering consequence, with the differences below |
| DFS-005 | Saves drain, then store pending results with apply keys; steps are not re-run on load | The stage's blob is the completed working set; the scheduler stores the keys; ACs 20–26 prove no re-run and no dependence on latched inputs |
| DFS-002 | `Run` reads only the captured working set | `DeserializePending` restores a finished set. No source or provider is touched at load |
| E1 | Participant order is serialization order | Registered after World Generation's and before DiaDeferredStep's; AC 14 |
| World Step Feature 3 | A missing blob for a stage in `order` refuses the load | A stage that has nothing to store still writes a `valid: false` blob (AC 24) |

## GDD differences

| Topic | GDD draft | This spec |
|---|---|---|
| Save contents | `serialize_state()` of cells, basins, counters and the pending working set | The Feature 1 saved list plus `biome`, `riverFlow`, `flooded`, basin volumes and basin `iceFraction`. The GDD's `channel_store` is `riverStore`. There is no `pending_spill`: spill leaves in the same pass |
| Entry points | `serialize_state()` / `restore_state()`, `GameLoaded` | An E1 `ISaveable` participant `cow.hydro`; the pending blob through DiaDeferredStep |
| Changed parameters (EC-22) | State loads as saved; a changed `BASIN_DEPTH_SCALE` recomputes level; volume above capacity is handled | `params_hash` mismatch warns and Degrades. Volume above a changed capacity is Feature 2's concern at the next step (it spills at the spill height). No rescale |
| Latched state | The pending working set | The same. No latched inputs are saved (they are not needed once the step has run) |

## Test Plan

TDD, RED then GREEN, in this order:
1. Pure codec tests (no Dia save machinery): round trip, rejections, the hash.
2. `Validate` against a real `SaveContext`/`LoadContext` round trip through `Flush` and parse. The float-fidelity risk is in the text, so no mocks there.
3. `Deserialize` happy path.
4. Identity, mismatch and hash paths, and the mixed DraoiHexWorldWeather cases with a fake source.
5. Reader equality after a load (AC 16–17).
6. Pending: stage level, then through the real coordinator with fake neighbours, and the `valid: false` blob.
7. One test through a real `SaveManager` with `SaveLoadModule::CaptureState()`.
8. Size.

Layer goldens are not used here; state identity is asserted bitwise. Scoped `--filter=*Hydrology*` while iterating, one full `--shards 2` run at the end. No mutation checks. The sanitizer runs only if asked. Gap audit and edge pass is the last plan task. **Observation scan** at verify (expected finds: a save-duration trace zone, a Warning on mismatch).

## Open Design Questions

1. **Saving `riverFlow` and `flooded` goes beyond "the saved list".** The alternative is to save only the stores and let readers see zero flow and no floods until the first step after a load. That is smaller (two arrays) but breaks "readers see the same values after a load" (Goal 7) for any save between two kicks, and it makes DraoiHexWorldEcology's seasonal means differ from the uninterrupted run. Chosen: save them. If you would rather keep Feature 1's list exactly, AC 16 must be relaxed to "after the first applied step".
2. **Is a parameter-hash warning enough for FullWorldTestbed R2?** The same question as DraoiHexWorldWeather. R2 loads under whatever tuning the bundle supplies, so its bit-identity claim holds only under matching tuning. A `strict` load option that refuses on a mismatch is the upgrade. Not built now.
3. **Discard versus refuse on a world mismatch.** The request said "refuse". DraoiHexWorldWeather's rule is to discard the saved state, spin up fresh and let the load succeed, and this spec follows DraoiHexWorldWeather. The cost is a silent-looking reset of water (a Warning is logged). The alternative is to abort the whole load, which also throws away World Generation's and DraoiHexWorldWeather's matching state. If you want the stricter behaviour, it is a one-line change in step 3 plus AC 10.

## World-sim review amendment (2026-11-18)

**Each item supersedes any contradicting text in this spec.** Full list: @docs/specs/applications/cow/systems/draoihexworldhydrology/draoihexworldhydrology.md.

Codec: @docs/specs/applications/cow/systems/worldstep/worldsim-kit.md section 2.

| # | Item | Supersedes |
|---|---|---|
| 1 | Use the kit codec helpers (`WorldSimSaveCodec`): a `SavedField[]` list, the shared `Validate`, the shared restore sequence, the event-order fallback (stash the record until the matching `WorldGenerationComplete`) and the shared pending blob | Design "`Validate`", "`Deserialize`", "Pending result"; the Codec and participant ACs that re-test the shared sequence |
| 2 | **No in-record `"version"`.** The version is `GetVersion()` (`kFormatVersion` stays); upgrades use `RegisterMigration`. The export file `cow.hydro_state` keeps the DraoiHexWorldAssetBundle envelope | "Record (version 1)" heading and the `"version": 1` line in the record example |
| 3 | **Participant id `cow.hydro`** | Goals 1; "Participant registration"; the record key; the GDD differences table (renamed inline) |
| 4 | `params_hash = ParameterFile::Hash()`, which now includes the three biome maps. `HashHydrologyParameters` is deleted | The `params_hash` bullet ("FNV-1a ... descriptor-table order, then the biome table in enum order"); AC 3; AC 12 |
| 5 | `Validate` ranges come from the layer sidecar entry `cow.hydro.layers/<field>` (min/max). A field with no layer gives its range in a hydro state sidecar. `biome` validates against the registry `Count()`, not 13 | "`Validate`" bullets (`biome >= 13`, per-field ranges); AC 2 range cases; AC 23 (bad biome) |
| 6 | The pending blob is the kit's `{pending_version: 1, valid, step_day, cell_count, ...}`; `ValidatePending` runs the same checks as `Validate`; a discarded step writes `{pending_version: 1, valid: false}` | "Pending result" design; ACs 21-24 shape text |
| 7 | **DraoiHexWorldHydrology-only extras stay:** `basin_count`, `world_hash` (optional, checked only when the world exposes one) and the mixed DraoiHexWorldWeather/DraoiHexWorldHydrology table | Unchanged |
| 8 | `BiomeIndex` replaces `uint8_t`/`Biome` for the saved biome array | Record `"biome": [...]` bullet; "New simulation surface" struct (`DynamicArrayC<uint8_t> biome`) |

## Draoi layer amendment (2026-11-21)

The platform gained the Draoi layer (PD-011 to PD-014, @docs/specs/applications/draoi/draoi.md). This amendment follows the World-Sim Kit's "Draoi layer amendment" (@docs/specs/applications/cow/systems/worldstep/worldsim-kit.md). Design decisions and the status line are unchanged. Nothing was built, so no code moves. It supersedes contradicting text above, including file paths.

Save format and restore behaviour are unchanged.

**Moves to `DraoiHexWorld` (kit codec data half).** `SavedField[]`, the record header, array writing, `Validate` and the biome-palette remap. For DraoiHexWorldHydrology, `DraoiHexWorldHydrology` exposes only the field list (names and types for `HydrologyFields` and `BasinState`) and the pending-set accessors as plain arrays; it knows nothing of participants.

**Stays in CoW.** The `cow.hydro` participant id, the 7-step restore, the event-order fallback, the pending blob, `ValidatePending` delegation to the coordinator and the `DeferredStepSaveParticipant` wiring. Field ranges are read by CoW from the state sidecar and passed to the codec. DFS-002 holds: `Run` reads only the captured working set.

ACs are unchanged; field round-trip and validation ACs are tested against the codec data half and the package field list, the rest stay adapter tests. No new open question.

**Plan.** Re-planned 2026-12-13 against this amendment and the built code (see "Readiness amendment (2026-12-13)").

## Readiness amendment (2026-12-13)

Written so the feature is ready to implement against what is built: Feature 1 in `Draoi/HexWorld/DraoiHexWorldHydrology/` (namespace `Draoi::HexWorld::Hydrology`), the Draoi data codec `Draoi/HexWorld/DraoiHexWorld/HexWorldSaveCodec.h`, the CoW codec half `Cluiche/CoW/World/WorldStep/WorldSimSaveCodec.h`, `WorldStepStageBase`, and the finished Weather save feature (@docs/specs/applications/cow/systems/draoihexworldweather/weather-save.plan.md). **Each item supersedes any contradicting text above**, including the "Public API", "Files Touched", "Test Plan" and the ACs named below. Design intent, the restore behaviour, the mixed-case table and ACs 5 to 27 are unchanged except where listed.

### Decisions (user, 2026-12-13)

| # | Decision |
|---|----------|
| D1 | `params_hash` is `ParameterFile::Hash()` (covers the biome maps). The stage snapshots the parameters in `LatchInputs` (Feature 3), so a committed record carries the hash of the parameters its state was computed under, not of a reload still queued. |
| D4 | The state format id is **`draoi.hydro_state`** (the participant and layer ids follow the same `draoi.` prefix). Fixing `Cluiche/CoW/Shared/WorldSimNames.h` to build `draoi.*` ids is **Feature 3's first CoW task** (`hydrology-module.plan.md`). Feature 4 depends on it: `ResolveSavedFields` builds its sidecar key from `World::StateFormat(sys)`. Where this spec says `cow.hydro`, `cow.hydro_state` or `cow.hydro.layers/<field>`, read `draoi.hydro`, `draoi.hydro_state`, `draoi.hydro.layers/<field>`. |
| D5 | WorldGen amendment 8 is Pending. Feature 4 tests run on hand-built and lakes-only worlds (`HydrologyTerrain` with `basinsFromLakesOnly`). Nothing here waits on it; any task that would need a real generated world is marked so in the plan (none is at present). |
| D10 | **Layer escalation pre-approved by the user 2026-12-13.** Feature 4 adds `HydrologySimulation::RestoreCommitted`, `RestoreCompleted`, `GetWorkingBasins` and `GetWorkingTotals` to the existing Draoi class (`Draoi/HexWorld/DraoiHexWorldHydrology/HydrologySimulation.h/.cpp`). No new Draoi header. They take plain arrays (`HydrologyFields`, `BasinState`, `WaterTotals`, `DynamicArray<BiomeIndex>`), never a JSON record or the CoW `HydrologyStateRecord`; `RederiveCommitted` stays the existing free function in `HydrologyDerive.h`. AD-001 is not triggered (no Dia file). |

### Corrections to the body

- **Field count.** 16 per-cell fields (`kSavedCellFieldCount`: `surface_water`, `soil_moisture`, `ground_water`, `river_store`, `river_flow`, `mean_flow`, `ice`, `glacier`, `inundated_weeks`, `exposed_weeks`, `snow_years`, `low_flow_weeks`, `glacier_weeks`, `glacier_free_weeks`, `glacier_eligible`, `flooded`) plus 2 basin fields (`kSavedBasinFields`: `volume`, `ice_fraction`), plus the biome array through the kit palette. The record's basin keys are the kit's field names (`volume`, `ice_fraction`), not `basin_volume`/`basin_ice_fraction`. "15" is wrong everywhere it appears.
- **`week` is `step_day`.** The kit header carries `step_day` (int32). The record writes `step_day = week * kDaysPerWeek` (the first day of the last committed week) and restores `week = WeekOf(step_day)`, exactly as Weather did. "week" in the body and in ACs 6, 15 means this.
- **Where code lives.** Pure simulation: `Draoi/HexWorld/DraoiHexWorldHydrology/` (`Draoi::HexWorld::Hydrology`). Adapter: `Cluiche/CoW/World/Hydrology/` (`CoW::Hydrology`): `HydrologySaveFields.h/.cpp` (the `FieldDecl[]`, `EncodeRecord`/`DecodeRecord`, the pending field write and read), `HydrologySaveParticipant.h/.cpp` (thin `ISaveable`), and the stage's hooks. Adapter tests: `Cluiche/CoW/Tests/Hydrology/` (`--layer cow`). Pure tests: `Draoi/Tests/DraoiTests/Hydrology/` (`--layer draoi`). `Cluiche/CoW/Shared/Hydrology/`, `CoW/Modules/HydrologySaveParticipant` and `Cluiche/Tests/GoogleTests/...` in "Files Touched" are obsolete. There is no `HydrologyStateCodec`, `EncodeState`/`DecodeState`/`EncodePending`/`DecodePending` or `HashHydrologyParameters`.
- **Stage hooks are the base's.** `SerializePending`/`DeserializePending`/`ValidatePending` do not exist as stage methods to write. The base (`WorldStepStageBase`) owns them over `SetRecordSpec` + `NoteCommittedRecord`. The stage supplies only `ExtraCountMatches` (basin count, world hash), `RestoreCommitted`, `WritePendingFields`, `RestorePending` and `InitialiseSimForRestore` (skips the spin-up; the record overwrites the stores). "Restore hooks into the base" is closed: `mRestoredRevision`/`mRestoredValid` live in the base, and the base's `ApplyPending` re-arms the commit state (`mStepValid`, `mInFlight`, `mCaptureRevision`, `mCapturedDay` from `step_day`) after a successful `RestorePending` (Weather save task 6). Participant registration stays in `HydrologyModule::DoStart`/`DoStop`, as `WeatherModule` does.
- **`world_hash`.** `WorldGenerationModule::GetWorldContentHash()` is built and returns 16 lower-case hex digits (`Draoi::HexWorld::AssetBundle::WorldContentHash`, FNV-1a 64 over canonical JSON). The header's `worldHash` is that value parsed as `uint64_t`; an empty string (no world, or not serialisable) writes 0 = absent. The identity check compares only when both sides are non-zero. No fake seam stands in for the real function: the stage reads the hash through the world source it already uses, and tests inject a value through the fake world source. This replaces "pending DraoiHexWorldAssetBundle seam, not built".
- **Pending biomes.** The pending blob carries the 16 cell arrays, the 2 basin arrays and `WaterTotals`. Biome is not double-buffered in `HydrologySimulation` (it lives in the owned terrain), so there is no working biome array, no `GetWorkingBiomes` and no pending `biome` (the same decision as Weather, 2026-11-24). If Feature 2 or 3 introduces a working biome array, this is revisited by the plan's task 0 (open question 4).
- **Sidecar ranges.** None of the 18 saved fields has a layer entry (Feature 5 is unbuilt), so every range comes from the `draoi.hydro_state` sidecar, authored by this feature (plan task 4). Ranges are corruption guards (finite, non-negative, counters 0..65535, flags 0..1, `ice_fraction` 0..1), not capacity clamps; Feature 2's clamp handles excess on the next step. Feature 5 may later add layer entries, which then take precedence by the kit's resolution order.
- **Open items closed.** `mRestoredValid` and `mRestoredRevision` are in the base. `ApplyPending` re-arm is built. The "Record (version 1)" `"version"` key, `HashHydrologyParameters` and the hand-rolled `Validate` list are deleted (amendment 2, 4, 5 of 2026-11-18). The Release report in AC 28 is dropped (no Release gates for this feature).

### Replacement acceptance criteria

ACs **1, 2, 3, 4 and 28 are withdrawn** and replaced by ACs 29 to 34. ACs 10, 12 and 23 are reworded as shown. All other ACs stand.

**Codec and field list (replace 1 to 4)**
29. **Field list.** The adapter's `FieldDecl[]` covers every entry of `kSavedCellFields` and `kSavedBasinFields` with the same name, kind and scope, and its length equals `kSavedCellFieldCount + kSavedBasinFieldCount` (the test iterates the Draoi list, so a field added to `HydrologyTypes.h` that the adapter forgets fails). Every field resolves a range through `ResolveSavedFields` from the `draoi.hydro_state` sidecar; a field with no entry fails naming the field. Changing a sidecar `max` changes what `Validate` accepts with no code change.
30. **Round trip.** A record built from random finite floats, `0`, denormals, each sidecar bound, `float::max()`-scale values and `-0.0` (written as `+0.0`) encodes and decodes bit-identically through real JSON text (write, `Flush`, parse) for all 16 cell arrays, both basin arrays and the biome palette. `uint8_t` and `uint16_t` arrays round-trip at their limits. A cell saved as Wetland loads as Wetland; reordered or appended registry rows remap through ids; an unknown id becomes the fallback with one Warning per id.
31. **Rejections** (nothing written, the field named): wrong array length, a missing array, a non-number element, a NaN/Inf literal, a value outside its sidecar range (including a negative float and `ice_fraction` outside `[0,1]`), a counter outside `0..65535`, a flag not 0 or 1, a palette index past the palette, `cell_count != width*height`, `cell_count` > 65,536, `basin_count` > 4,096, a basin array whose length is not `basin_count`, `step_day` < 0. `ready: false` is valid with nothing else present.
32. **Params hash.** The saved `params_hash` equals `ParameterFile::Hash()` of the parameters the committed state was computed under (the stage's `LatchInputs` snapshot). A reload queued but not yet applied does not change the saved value. The hash's own sensitivity (one-ULP changes) is `ParameterFile`'s test, not repeated.
33. **Pending blob round trip.** The 16 cell arrays, 2 basin arrays, `WaterTotals` (every double bit-exact, counters exact) and `step_day` round-trip through real text. `{pending_version: 1, valid: false}` decodes with nothing else required.
34. **Size.** At Large (6,656 cells, a hand-built grid) the hydrology record plus a pending blob is under 8 MB of JSON (inside `SaveContext::kBufferSize`). `CaptureState()` duration is a Debug ballpark, reported, not gated. No Release report.

**Reworded**
- **AC 10:** the content-hash half uses a value from the world source (real 16-hex `GetWorldContentHash()` parsed to `uint64_t`; one test checks the parse of the real function's output on a small hand-built world). Absent on either side skips the hash check.
- **AC 12:** `params_hash` equal: no warning. Unequal: exactly one Warning and Degraded (`kParamsMismatch`), the run continues under the current parameters, a following reload or pack apply clears Degraded, stored water is not rescaled. The hash value is `ParameterFile::Hash()` (D1).
- **AC 23:** a bad biome is a palette index past the palette length. A missing `step_day` on a `valid: true` blob fails `ValidatePending`.

**Follow-up decisions (2026-12-13, user)**

- **Pending biomes (accepted, as Weather).** A biome change pending in the cached biome array at a mid-step save is **not saved**. On reload Hydrology re-reads biomes from the world, so the change can apply one step earlier than in an uninterrupted run. This edge case is accepted. It does not affect the system row-7 bit-identical save-mid-step check while DraoiHexWorldEcologySuccession is unbuilt (no biome changes occur). Open question 4 is removed.
- **AC 18 wording.** The seed-only path (Weather present, no `fixed_input`) is health OK with one Info, per hydrology-module.md AC 18 (follow-up decisions). The mixed-case test asserts OK, not Degraded.
- **Init-only keys.** A saved `params_hash` covers init-only values like any other; a pack or reload that changed an init-only value (stored, applying at the next `Initialise`, hydrology-module.md AC 68) therefore changes the hash and takes the AC 12 mismatch path on the next load. No new behaviour here.

New AC:
35. **Pending biome edge case.** Save with a biome change pending in the cached biome array (queued, not yet applied) at a mid-step save; reload. The pending change is not in the blob; after the reload the change is in effect from the reload (re-read from the world), possibly one step earlier than the uninterrupted run. The committed fields and pending working set otherwise restore as AC 20.

### Start conditions (D4)

- **Pure codec and field-list tasks** (sidecar, `FieldDecl[]`, encode/decode, `Validate`, pending field codec; ACs 29 to 33) start after **Feature 2** (`WaterTotals`, working set) is Done. The Draoi simulation surface (D10) also needs Feature 2.
- **Stage, participant, registration and pending-hook tasks** need **Feature 3** (`hydrology-module.plan.md`) Done for the stage and module, which includes its first CoW task fixing `WorldSimNames.h` to `draoi.*` ids.
- The mixed-case row (AC 18, 19) needs Feature 3's coupled spin-up host. The coordinator rows need the World Step and DiaDeferredStep stages built (they are).

### Open design questions (amended)

1. to 3.: unchanged. Question 3 (discard versus refuse) stays decided as discard.
4. ~~**Pending biomes.**~~ **Resolved 2026-12-13 (user):** accepted as in Weather, see the follow-up decisions and AC 35.

## Status

**Status:** Approved (2026-11-17, user, after the locked-GDD alignment). Readiness amendment 2026-12-13. Decisions encoded from the user session the same day:
- E1 `ISaveable` participant `cow.hydro`; JSON text arrays (floats as 17-digit doubles, as DraoiHexWorldWeather).
- It saves Feature 1's saved list, basin volumes and the counters, plus the three additions above.
- The pending working set goes through `SerializePending`/`DeserializePending`, with the scheduler's apply key (DFS-005), so a reload continues bit-identically including a step in flight.
- A world identity check on dimensions, basin count and content hash (when available).
- A version field. An unknown version is refused with a reason.
- A save with hydrology absent loads hydrology fresh from the world, and World Step's missing-blob refusal applies.

**Uncertain items found while writing** (not guessed; see the report):
- The request says to save "the latched sink/influence state needed to re-run a pending step". DFS-005 forbids re-running, and a pending step is already complete, so this spec saves **none** of it (Non-Goals, AC 26).
- A pending blob needs `step_day` so `Commit` can set the week. DraoiHexWorldWeather's `weather-save.md` pending record has no such field, and its `Commit()` has the same need.
- DraoiHexWorldWeather Feature 4 AC 19 ("a step whose revision no longer matches is not written as pending") conflicts with World Step's missing-blob refusal. This spec writes a `valid: false` blob instead.
- `world_hash` depends on an unbuilt DraoiHexWorldAssetBundle seam. Dimensions and `basin_count` carry the check until then.
- ~~`low_flow_weeks` and `glacier_weeks` are not in Features 1–2.~~ **Resolved:** both are Feature 1 fields now, and `glacier_free_weeks` (DraoiHexWorldEcologySuccession's glacial retreat counter, GDD §12.1) joins them. All three are in the saved list.

Aligned to the locked GDD on 2026-11-17. Approval is a separate step.

Plan: [hydrology-save.plan.md](hydrology-save.plan.md) (re-planned 2026-12-13, not started).

Amended 2026-11-18 (world-sim review decisions).
