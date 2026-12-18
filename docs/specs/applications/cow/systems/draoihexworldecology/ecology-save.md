# Feature Spec: DraoiHexWorldEcology Save/Load (CoW)

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (Feature 8)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `Output Docs/GDD/08_SystemsDeepDive/A1_Ecology/`: `A1_TechnicalSpec.md` §1 (cell schema: which fields exist and which are history), the ledger note ("never saved"; yearly figures such as `years_low_herbivore_inflow` come from saved per-cell state). The GDD gives no save contract; this spec is an engineering consequence of it (AD-003). Readiness audit: @docs/specs/applications/cow/systems/draoihexworldecology/ecology-readiness-audit.md (U7, A10, A14, S5, R4, R11).
**Pattern:** @docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-save.md (with its Readiness amendment) and the built `Cluiche/CoW/World/Hydrology/HydrologySaveFields`, `HydrologySaveParticipant`.
**Depends on:**
- Ecology Feature 7 (module, stage, `SetSaveSpec` seam, `CommittedParametersHash`, `EcologyStage::Restore`), Feature 2 (`EcologyFields`, `Initialise`, the two streams, and `kSavedFixedCellFields`, the single saved-field list, R11), Feature 4 (`Capture`/`Run`/`Commit`, committed and working sets, Season accumulators), Feature 5 (succession counters, `SuccessionOutput`), Features 6 and 11 (events, reservoirs).
- Built: the Draoi data codec `Draoi/HexWorld/DraoiHexWorld/HexWorldSaveCodec.h`; the CoW half `Cluiche/CoW/World/WorldStep/WorldSimSaveCodec.h`; `WorldStepStageBase` (restore sequence, stash fallback, pending blob, `ApplyPending` re-arm); `WorldStepModule` (`RestoreRan`); `DeferredStepSaveParticipant`; `Cluiche/CoW/Tests/WorldStep/WorldStepSaveRig.h`; `WorldGenerationModule::GetWorldContentHash()`; `ParameterFile::Hash()`; `Dia::Maths::RandomStream::Restore`.

## Summary

Two things, both data:

1. **`EcologySaveParticipant`**, an `ISaveable` (`cow.ecology`, format `draoi.ecology_state`) that writes the committed ecology state as JSON text and restores it into a fresh simulation **with no warm-up**: every non-static per-cell field, the node, species and rule palettes, the Season accumulators, the reservoirs, the two random streams, and the records of optional add-ons (Succession now, Herds later) through an extra-records hook.
2. The stage's **pending-step hooks** (`WritePendingFields`, `RestorePending`) so a save taken mid-step reloads identically to the uninterrupted run (DFS-005), including the events and succession output that step will publish.

The round trip is bit-identical for finite floats, including a save in the middle of a Season and a run in progress. Floats are written with 9 significant digits (`%.9g`), which round-trips a 32-bit float exactly (U7); that is one edit to the DraoiHexWorld codec and halves every Weather, Hydrology and ecology record. Static geography is re-derived from the world. Ecology is the only owner of its state; Weather and Hydrology keep their own participants.

## Goals

1. Save, load, continue for N weeks gives committed fields, accumulators, reservoirs and stream state bit-identical to a run that never saved, at any point in a Season, a Year or a fish run.
2. A save taken mid-step restores the pending working set and applies it at its original key, and the step then publishes what the uninterrupted run would.
3. A corrupt or inconsistent ecology save aborts the load in `Validate`, before any state changes.
4. A save that does not match the loaded world is discarded and the world loads fresh. It never corrupts ecology.
5. A load never re-runs `Initialise` seeding when the save matches the world.
6. Reloading under edited data is defined: reordered nodes map by id, a removed node or species fails `Validate` naming it, an added node keeps its fresh values with a Warning.
7. Add-ons (Succession, Herds) add their state to the same record through one hook, `IEcologySaveSection`. A load that carries an add-on's records with no add-on registered fails `Validate`.
8. Readers see the same committed values after a load as without one (composite fields, summaries, layers).

## Non-Goals

- The scheduler drain, the pending envelope, stage-id tagging, the missing-blob refusal (DiaDeferredStep, World Step).
- Saving parameters or records. They live in files and packs; `params_hash` makes a difference visible.
- Saving the ledger, food satisfaction, `GetLastProfile`, the mutation queue, the cumulative edit set, the isolate flags, or any latched input. None is state (the ledger is never saved, GDD).
- Static geography: `river_overlay`, `corridor_node`, `hearth_site`, `nexus_node`, `world_throne_type`, `downstream`, `river_mouth`, `upstream_order`, `edge_distance`, `elevation`, `slope`. Re-derived on load (Feature 2). `route_memory` is **not** in this list (see below).
- A binary format, or reading old formats: there is none yet, and `GetVersion()` plus `SaveRegistry::RegisterMigration` carry future changes. (The float writer change below does not change the format: a 9-digit record and an old 17-digit record both load.)
- Re-supplying Weather and Hydrology with ecology's biomes after a load. **Succession Feature 4 owns it** (audit A15): this feature only exposes `StateReplaceCount()` and saves the in-flight step's succession output.
- The Succession and Herds record contents (Succession Feature 4 and the Herds spec); this feature defines the hook only.

## Design

### Placement

| Part | Path | Namespace |
|---|---|---|
| Saved-field table, restore surface on the sim, events codec | `Draoi/HexWorld/DraoiHexWorldEcology/EcologySavedFields.h/.cpp`, `EcologyEventsCodec.h/.cpp`, edits to `EcologySimulation.h/.cpp` | `Draoi::HexWorld::Ecology` |
| Adapter codec and participant | `Draoi/HexWorld/DraoiHexWorld/HexWorldSaveCodec.h/.cpp` | Draoi core | Edit: `%.9g` float writer (user-approved 2026-12-18, U7); shared with Weather and Hydrology saves |
| `Cluiche/CoW/World/Ecology/EcologySaveFields.h/.cpp`, `EcologySaveCodec.h/.cpp`, `EcologySaveSections.h/.cpp`, `EcologySaveParticipant.h/.cpp` | `CoW::Ecology` |
| Sidecar | `Cluiche/Assets/CoW/Global/Ecology/ecology_state.schema.json` (format `draoi.ecology_state`), catalogue id `json.ecology_state_schema` | |
| Float writer (U7) | `Draoi/HexWorld/DraoiHexWorld/HexWorldSaveCodec.h/.cpp` | `Draoi::HexWorld` |
| Tests | `Draoi/Tests/DraoiTests/Ecology/TestEcologyRestore.cpp`; `Draoi/Tests/DraoiTests/TestHexWorldSaveCodec.cpp` (float cases added); `Cluiche/CoW/Tests/Ecology/` | |

The package files are new files and edits **inside the `DraoiHexWorldEcology` package**, covered by the user's pre-approval of 2026-12-18 (U4). The one edit outside the package is `Draoi/HexWorld/DraoiHexWorld/HexWorldSaveCodec.h/.cpp` (the float writer, below), **approved by the user on 2026-12-18 (U7)**. No Dia file is touched. The package stays plain: the saved-field table, plain-array restore functions and event serialisation, with no `ISaveable`, bus or file I/O.

### Participant registration

`SaveLoadModule::RegisterParticipant(StringCRC(World::SaveId("ecology")) = "cow.ecology", &mParticipant)` in `EcologyModule::DoStart`, unregistered in `DoStop`. `SaveLoadModule` is a soft dependency: absent, ecology runs and does not participate. Registration order is serialization order:

- **After World Generation's participant.** The world must be restored before ecology is rebuilt.
- **Before DiaDeferredStep's participant.** The pending result applies on top of committed state.
- Ecology's committed state does not depend on Weather's or Hydrology's, so their relative order does not matter.

### The record

Kit header (`WriteHeader`): `ready, width, height, cell_count, step_day, params_hash, basin_count (0), world_hash`. No in-record `version`: `GetVersion()` returns `kFormatVersion` (1). `step_day = committedWeek * kDaysPerWeek`; restore uses `WeekOf(step_day)`. `params_hash = ParameterFile::Hash()` of the parameters the committed state was computed under (`EcologyStage::CommittedParametersHash()`, so a reload queued and not yet applied never reaches the record). `world_hash` is `GetWorldContentHash()` parsed as in `ParseWorldContentHash`; 0 = absent; compared only when both sides are non-zero.

```json
"cow.ecology": {
  "ready": true, "width": 104, "height": 64, "cell_count": 6656, "step_day": 36400,
  "params_hash": 7712930193384, "basin_count": 0, "world_hash": 11400714819323198485,
  "biome_palette": ["Biome.Grassland", ...], "biome_palette_hash": 123, "biome": [2, 2, 4, ...],
  "palettes": { "nodes": ["nutrient.soil", "producer.grass", ...],
                "species": ["species.deer", ...], "rules": ["forest_drought", ...] },
  "scalars": { "season_weeks": 5, "last_band_day": 36400 },
  "soil_depth": [...], "water": [...], "producer.grass": [...], "species.deer.juvenile": [...], "species.deer.adult": [...],
  "succession_pressure.forest_drought": [...], "ecology_state": [...], "state_streak": [...], ...,
  "reservoirs": { "species.geese": [0.4, 0.3, 0.2] },
  "streams": { "ecology": { "seed": 12345, "draws": 90210 }, "ecology.tokens": { "seed": 54321, "draws": 0 } },
  "sections": { "succession": { ... } }
}
```

`ready: false` writes only `ready` (a save taken before the first world is initialised) and restores as a no-op over a live sim (the base rule).

**Per-cell arrays** (the kit's `SavedField`, kinds `F32`, `U8`, `U16`, scope `PerCell`; `basin_count` is 0 and no `PerBasin` field exists). **There is no hand list in this feature.** The saved arrays are exactly what the Draoi saved-field list holds: Feature 2's `kSavedFixedCellFields` plus one array per compiled node and per rule (`BuildSavedFieldTable`, below). Each feature that adds saved state adds a row to that list (audit R11); this feature saves whatever it holds, and its coverage test (AC 1) fails until a new `EcologyFields` member is either listed or in `kNotSaved` with a reason. At the time of writing the list holds:

| Group | Fields | Kind | Owner of the row |
|---|---|---|---|
| Abiotic | `soil_depth`, `water`, `temperature`, `snow_covered`, `inundated` | F32, F32, F32, U8, U8 | F2 |
| Latest hydrology | `passability` (U8), `low_flow_weeks` (U16) | | F2 (written by F4) |
| Season accumulators | `precipitation_accumulator`, `soil_wetness_accumulator`, `river_flow_ratio_accumulator`, `flood_weeks_accumulator` | F32, F32, F32, U16 | F2 |
| Producers | one array per producer node (by id), `seed_bank` | F32 | F2, F1 graph |
| Consumers | `<speciesId>.juvenile`, `<speciesId>.adult` per consumer node | F32 | F2, F1 graph |
| Detritus, pools | one array per node (by id) | F32 | F2, F1 graph |
| Transients | `ash`, `disease_load`, `fire_intensity`, `drought_stress` | F32 | F2 |
| Pressure | `prey_scent`, `predator_scent`, `dragon_scent`, `carrion_scent`, `water_gradient` | F32 | F2 (F4 writes) |
| State | `ecology_state` (U8), `health` (F32), `state_streak` (F32, integer range [-16, 16], R4), `recovering` (U8), `recovering_count` (U8) | | F2 (F5 writes) |
| Succession | `succession_pressure.<ruleId>` per rule | F32 | F2, F1 rules |
| History | `years_since_fire`, `drought_years`, `last_dragon_visit`, `years_low_herbivore_inflow`, `local_extinction_flags`, `tended_lapse_seasons`, `tended_accumulation` (U16), `tended` (U8) | | F2 |
| Per river cell, Season | `frozen_weeks` (U8), `low_flow_max` (U16): Feature 11's `frozenWeeks` and `lowFlowMax` blocked-cell accumulators, reset after S1 each Season, so a mid-Season save restores them | | F11 adds the rows |
| Mutable geography | `route_memory` | F32 | F2 |

Notes:
- **`route_memory` is saved**, although the system spec lists it as derived at init: Layer 2 (Herds) writes it (audit A14), so it is state. Saving it now needs no later format change.
- The `tended*` fields are declared and unused until step 9; they are saved now for the same reason.
- `state_streak` is an `int8_t` in the fields (R4) and the kit has no signed kind: it is saved as an `F32` with an integer range in the sidecar (guard `-16..16`), exact in a float. There is no biased U8 form.
- `local_extinction_flags` is a bitfield over the consumer functional groups; `U16` limits it to 16 groups; Feature 2 enforces `kMaxGroupTags` = 16 at `Initialise`, so a saved record can never need more.
- The biome array goes through the kit palette (`WriteBiomeCells` / `ReadBiomeCells`). Cells hold the ecology biome, which succession may have changed from World Generation's.
- Not saved: `food_satisfaction` (recomputed every band), the ledger, pending events (restored only through the pending blob), scratch, static geography.

**Palettes.** `palettes.nodes` is the compiled node id list in compiled order, `palettes.species` the species ids, `palettes.rules` the succession rule ids, all as **id text** (written from the compiled graph's names; a reader that wants CRCs hashes the text). The system spec says "CRC list"; text carries the same information, is readable in a dump, and is what the load hashes. `palettes.nodes` includes every node kind; each saved node array is keyed by its id, so the array keys and the palette agree.

**Scalars** (not per cell, validated by an ecology codec): `season_weeks` (weeks accumulated into the open Season, 0..13), `last_band_day` (the step day of the last band step, for the world summary), both integers. The mean accumulators divide by `season_weeks`, so a mid-Season save restores the open Season exactly.

**Reservoirs.** One array per seasonal species, keyed by species id, length `cohort_years + 1`, finite and in `[0, cap]`. An absent seasonal species in the current records fails `Validate` (see Reload under edited data).

**Streams.** `ecology` and `ecology.tokens`: `{seed, draws}` as the built `RandomStreamSaveParticipant` does (`GetSeed`, `GetDrawCount`), restored with `RandomStream::Restore(seed, draws)` (re-seeds and fast-forwards). `draws` is guarded `0..2^40`. The restore cost is linear in `draws`; about 10^5 draws a Season at Large is a fraction of a second after a century. No `RandomStreamModule` stream is used (A10).

### The sidecar `draoi.ecology_state`

`Global/Ecology/ecology_state.schema.json`, format `draoi.ecology_state` (`World::StateFormat("ecology")`), the first and only source of ranges (no ecology field has a layer entry until Feature 9; when it adds them the kit's rule applies: a layer entry wins).

- One entry per **fixed field** in the saved-field list (`soil_depth`, `water`, ..., `route_memory`, `succession_pressure`, `recovering_count`, `passability`, `low_flow_weeks`, `frozen_weeks`, `low_flow_max`): `min`, `max` as corruption guards, not capacity clamps (the next step's clamp handles excess).
- **Node arrays** resolve by exact id first, then by **class entry**: `producer`, `seed_bank`, `consumer_juvenile`, `consumer_adult`, `detritus`, `pool`. A new node therefore needs no sidecar edit. The CoW resolver `ResolveEcologySaveFields` calls the kit's `ResolveSavedFields` once per exact name and, on a miss, again with a one-entry table named by the class, then writes the node name back into the resolved `SavedField`. A node with neither entry fails naming the node.
- Pools and detritus are not capped by 1.0 (`float [0.0+]`); the shipped class maxima are generous guards (`1e6`).

### `Validate` (all-or-nothing, mutates nothing)

Runs before any participant deserializes, against the **records the module has loaded**. It checks internal consistency and the palettes' fit to the current data; it never touches the live sim.

1. Not configured (no schema yet), or ecology records or parameters not loaded (the stage is Failing): only a `ready: false` record is accepted. Anything else fails with "ecology data is not loaded; fix the data and load again". A load aborts rather than silently running without ecology.
2. The palettes are read first. Every id in `palettes.nodes` must exist in the current compiled graph **with the same node kind**; every id in `palettes.species` must exist in the current roster. A missing id fails naming it and the file it came from. Ids in the current data that the record lacks are allowed (see Reload under edited data).
3. The saved-field table is built from the **record's** palettes (not the current graph), resolved through the sidecar, and the kit `Validate` runs: header keys, `cell_count == width*height`, `cell_count <= 65,536`, every array present with length `cell_count`, element range and integer-kind checks, finite values, `step_day` in `0..int32`, a palette index inside the biome palette.
4. `scalars`, `reservoirs` (length `cohort_years + 1` for the species in the **current** records; a length mismatch fails naming the species), and `streams` (`draws` guard) are validated by `ValidateEcologyExtras`.
5. `sections`: each key must have a registered handler, and the handler's `Validate` must pass (below). A `sections` key with no handler fails.
6. `SetRecordSpec` is set from this record's table, and `NoteCommittedRecord(record)` is called, so the pending blob validates against the same fields.

### `Deserialize` and restore

The base `Restore` runs its seven steps; ecology supplies the hooks.

| Hook | Behaviour |
|---|---|
| `InitialiseSimForRestore` | `Initialise` with the saved world (no further seeding step exists; the record overwrites it) |
| `ExtraCountMatches` | node and species palettes still fit (re-checked, defence in depth); `world_hash` compared when both are non-zero; the reason names both values |
| `RestoreCommitted` | decode against the record's palettes; the sim's `RestoreCommitted` overwrites arrays, scalars and reservoirs, restores both streams, re-derives nothing that is static (the world did that), then each section's `RestoreCommitted` runs in ascending section-id order |
| `RestorePending` / `WritePendingFields` | below |

- **Reload under edited data.** Arrays map by id, not by position, so reordering nodes in `flow_graph.json` is harmless. A node or species in the current data but not in the record keeps its `Initialise` values, with one Warning per id. A rule in the record but not in the current rules is dropped with one Warning; a new rule starts at 0.
- **Dimension or hash mismatch** (`width`, `height`, `world_hash` when both exist): the saved state is discarded, one Warning naming both values, the fresh `Initialise` path runs for the current revision and the load succeeds (the Weather and Hydrology rule).
- **Params hash.** Equal: no warning. Unequal: exactly one Warning and Degraded `params_changed` until a reload or pack applies; the run continues under the current parameters.
- **Idempotent re-announce** and the event-order stash are the base's; ecology asserts only its outcomes.
- After a restore `IsReady(rev)` is true at once, the composite and summary readers are re-pointed (`EcologyStage::Restore` calls the seam), the world-board summary is rebuilt from the committed arrays with `last_band_day`, and `StateReplaceCount()` increments. **Biome re-supply is Succession Feature 4's** (audit A15): it watches `StateReplaceCount()`, compares ecology's committed biome with Weather's and Hydrology's after the load and queues `QueueBiomeChange` for each difference. This feature publishes no biome message for a restore.

**Mixed cases** (ecology, Weather and Hydrology restore independently; all are defined):

| Ecology | Weather, Hydrology | What happens |
|---|---|---|
| in the save | either | Ecology restores; no seeding |
| absent from the save (older save, or not hosted) | restored | Ecology loads **fresh** from the world; health OK with one Info (no spin-up exists to be skipped) |
| in the save | absent | Ecology restores; its first week reads the defaulted arrays |
| record has `sections.succession`, no `SuccessionModule` | any | `Validate` fails |

### Extra records hook (Succession, Herds)

An add-on's CoW module registers one section with `EcologyModule::RegisterSaveSection(IEcologySaveSection*)` and removes it with `EcologyModule::UnregisterSaveSection(StringCRC sectionId)` on its `DoStop`, before any save or load. The interface name `IEcologySaveSection` is the one both sides use (Succession Feature 4's `SuccessionSaveRecords` implements it with id `succession`; Herds later with `herds`). `EcologyModule` forwards both calls to the stage that owns the section table. The record's `sections.<id>` object holds the add-on's state.

```cpp
struct EcologySectionContext {
    uint32_t cellCount;  uint32_t width, height;
    const PaletteView& nodes;  const PaletteView& species;  const PaletteView& rules;   // the record's palettes (ids + lookup)
    const Draoi::HexWorld::BiomeRegistry& biomes;
};
class IEcologySaveSection {
public:
    virtual ~IEcologySaveSection() = default;
    virtual Dia::Core::StringCRC SectionId() const = 0;
    virtual bool WriteCommitted(Json::Value& out) const = 0;                      // committed state of the add-on
    virtual bool WritePending(Json::Value& out) const = 0;                        // its working state, with the in-flight step
    virtual bool Validate(const Json::Value& section, const EcologySectionContext&, Draoi::HexWorld::SaveError&) const = 0;   // never touches live state
    virtual bool RestoreCommitted(const Json::Value& section, const EcologySectionContext&) = 0;
    virtual bool RestorePending(const Json::Value& section, const EcologySectionContext&) = 0;
    virtual void RestoreAbsent() = 0;                                              // the record has no section: reset to defaults, one Warning
};
```

- **Helpers.** `WriteSectionArrays` / `ValidateSectionArrays` wrap the kit codec (`WriteArray`, `Validate`) so an add-on declares `FieldDecl[]` and resolves ranges from its own sidecar through the kit resolver with its own token (`ResolveSavedFields(schema, World::kSuccession, ...)`, format `draoi.succession_state`). Writers and readers never copy the kit.
- **Order.** Sections write and restore in ascending `SectionId` CRC, so the JSON and the restore order are deterministic. Sections restore **after** ecology's own arrays (they may read them).
- **Failure.** A section whose `Validate` fails fails the load. A section whose `RestoreCommitted` returns false makes the base discard the restore (the fresh path runs), like any hook failure.
- **Absent section.** A record with no section for a registered handler (a save from before the add-on) calls `RestoreAbsent()`: defaults and one Warning, load succeeds.
- **Pending.** The same hook writes and reads the in-flight working state.

### Pending result

`WritePendingFields(blob, sim)` runs after the scheduler's drain and writes the sim's **working** set with the kit's `WritePendingHeader` (`pending_version`, `valid`, `step_day`, `cell_count`) first. The blob is the same codec as the committed record, so there is one code path:

- every per-cell array of the saved table from the working set, **including `biome`** (ecology changes its biome inside a step through `ApplyBiomeTransition`; the kit's `RecordSpec.pendingBiome` is true and the blob decodes its indices against the committed record's palette, never repeating it);
- `scalars`, `reservoirs`, `streams` as of the end of `Run`, and `sections` through `WritePending`;
- **the step's events and succession output** (`events`: `WriteEvents` from `Draoi::HexWorld::Ecology::EcologyEventsCodec`, bounded by the sim's own event caps), so `PublishCommit` after a restored `Commit` publishes what an uninterrupted run would, once. Without it a biome transition in the saved step would never reach Weather or Hydrology.

No palette is repeated and no latched input is saved: a pending step is a completed result, applied and not re-run (DFS-005). The committed set is unchanged by writing.

- `valid: false` is written when the stage has no valid completed step (the base rule). World Step refuses a save with a missing blob for a stage in `order`, so a stage with nothing writes `{ "pending_version": 1, "valid": false }`.
- `ValidatePending` is the kit's (`ValidatePendingBlob` through `SetRecordSpec`, built from the committed record's palettes), plus `ValidateEcologyExtras` and the `events` check, as an override like `HydrologyStage::ValidatePendingBlob`.
- `RestorePending` validates counts against the restored sim, calls the sim's `RestoreCompleted` (working set, streams, reservoirs, events), each section's `RestorePending`; the base re-arms captured day, step validity and revision from `step_day`. If the stage has no active sim (the discard path), the stage is not ready, one Error, and the coordinator's `RestoreRan` fails; `WorldStepModule::Apply` tolerates it.
- **Pending biome edits queued but not yet applied** (a Weather or Hydrology `QueueBiomeChange` queued at the last commit) are not saved: the queue is not state. This is the accepted edge case of Weather AC 35 and Hydrology AC 35; Succession Feature 4's re-supply covers it.

### Float writer (DraoiHexWorld core, user-approved 2026-12-18, U7)

The kit writes every float array as doubles through jsoncpp at 17 significant digits (`Serialize`, `precision = 17`), about 20 bytes a value. A 32-bit float round-trips exactly through `%.9g` (9 significant digits), so the writer changes to nine digits and a record and blob roughly halve. This is an edit to `HexWorldSaveCodec.cpp` (`Serialize`, and `WriteArray` if the chosen form needs it) and its header comment, shared with Weather and Hydrology.

- **Bit-exact for finite floats.** A float written and read back through real JSON text is the same 32 bits: random bit patterns across every exponent, denormals (smallest denormal and largest), the smallest and largest normal, `float::max()` and `lowest()`, 1, 0.1f, the sidecar bounds. `-0.0` is still written as `+0.0` (the existing `WriteArray` rule), asserted unchanged. NaN and Inf stay rejected by `Validate`.
- **Load-compatible.** The parser is untouched. An existing 17-digit record (a Weather or Hydrology save made before the change, or a hand-built fixture) parses and narrows to the same floats it always did; a new 9-digit record loads through the same `Validate` and read path. A test loads a stored 17-digit fixture of each existing record kind. Weather and Hydrology suites that round-trip saves are re-run, and any test asserting a byte count or exact text is updated (the text gets shorter; the values do not change).
- **Doubles.** Task 0 inventories every non-float number the saves write (hashes are integers). If a true double is ever saved at 9 digits it would lose precision; the plan stops and reports rather than writing one.
- **Size.** 9 digits plus separator average about 11 to 12 bytes a value, and values that are exactly 0 or 1 are shorter still. The estimate at Large (6,656 cells, about 90 arrays): a committed record near 6 MB and a record plus a pending blob near 12 MB, down from about 12 and 24 MB at 17 digits. AC 29 keeps the 40 MB gate as the hard budget (100 MB `SaveContext::kBufferSize` shared with Weather and Hydrology) and reports the measured sizes.

### Draoi surface (package, pre-approved U4)

```cpp
namespace Draoi::HexWorld::Ecology {
    struct EcologySavedFieldTable;  // names, kinds, scopes, class tag (producer, consumer_juvenile, ...), built from the compiled graph + rules
    EcologySavedFieldTable BuildSavedFieldTable(const CompiledFlowGraph&, const SuccessionRuleTable&);
    // Typed access so the adapter writes and reads arrays by table index without naming a field
    const float*  SavedArrayF32(const EcologyFields&, const EcologySavedFieldTable&, uint32_t index);
    // EcologySimulation additions (plain arrays, no JSON, no CoW types)
    bool RestoreCommitted(uint64_t week, const EcologyFields&, const EcologyScalars&, const ReservoirSet&, const StreamState (&streams)[2]);
    bool RestoreCompleted(const EcologyFields&, const EcologyScalars&, const ReservoirSet&, const StreamState (&streams)[2], const EcologyEvents&);
    const EcologyFields& WorkingFields() const;  void GetStreamState(bool working, StreamState (&out)[2]) const;
    // Events
    void WriteEvents(const EcologyEvents&, Json::Value& out);   bool ReadEvents(const Json::Value&, EcologyEvents& out);
}
```

All restore functions validate sizes against the table and return false with no state change. A static_assert-style test (AC 1) iterates the `EcologyFields` members so a new field is either in the table or in an explicit `kNotSaved` list with a reason.

## Public API

```cpp
namespace CoW::Ecology {
    class EcologySaveParticipant final : public Dia::SaveGame::ISaveable {
    public:
        static constexpr uint32_t kFormatVersion = 1;
        explicit EcologySaveParticipant(EcologyStage& stage);
        template <class TSchema> bool ConfigureSchema(const TSchema& schema, Draoi::HexWorld::SaveError& err);   // captures a range lookup
        bool IsConfigured() const;
        void     Serialize  (Dia::SaveGame::SaveContext&) const override;
        bool     Validate   (Dia::SaveGame::LoadContext&) const override;
        void     Deserialize(Dia::SaveGame::LoadContext&) override;
        uint32_t GetVersion () const override { return kFormatVersion; }
    };
    bool ResolveEcologySaveFields(const RangeLookup&, const EcologySavedFieldTable&, Draoi::HexWorld::SavedField* out, Draoi::HexWorld::SaveError& err);
    bool EncodeRecord(const Draoi::HexWorld::Ecology::EcologySimulation&, uint64_t paramsHash, uint64_t worldHash,
                      const Draoi::HexWorld::BiomeRegistry&, const SectionSet&, Json::Value& out);
    bool DecodeRecord(const Json::Value&, const RangeLookup&, const EcologyRecords& current, const Draoi::HexWorld::BiomeRegistry&,
                      EcologyRecordDecoded& out, Draoi::HexWorld::SaveError& err);
    bool ValidateEcologyExtras(const Json::Value& root, const EcologyRecords& current, Draoi::HexWorld::SaveError& err);
    // IEcologySaveSection as above; EcologyModule::RegisterSaveSection / UnregisterSaveSection(StringCRC id)
}
```

Signatures are indicative; names follow Hydrology's built shape.

## Acceptance Criteria

### Field list and sidecar
1. Every member of `EcologyFields` is either in the saved table or in `kNotSaved` with a reason (a test iterates the struct, so a new field fails until classified). The table lists every producer, consumer (juvenile and adult), detritus, pool and rule array of the compiled data with the right kind and scope.
2. Every field resolves a range through `ResolveEcologySaveFields` (exact name, then class entry, then fail naming the field). A node with only a class entry resolves; a field with neither fails naming the node. Changing a sidecar `max` changes what `Validate` accepts with no code change. The shipped sidecar resolves the shipped graph.
3. `route_memory` and the `tended*` fields are saved. `state_streak` round-trips negative values (-16 to 16, as `F32`). `recovering_count`, `passability`, `low_flow_weeks`, `frozen_weeks` and `low_flow_max` are saved and round-trip, including mid-Season values (R11). The saved arrays equal the Draoi saved-field list: adding a row to it with no change in this feature makes the field appear in the record and the sidecar check.

### Codec
4. Round trip through real JSON text (write, `Serialize`, parse) is bit-identical for every array: random finite floats over every exponent, 0, denormals (smallest and largest), each sidecar bound, `float::max()` and `lowest()`; `-0.0` is written as `+0.0`; `U8` and `U16` at their limits; a cell saved as one biome loads as that biome; reordered or appended registry rows remap through ids; an unknown id becomes the fallback with one Warning per id.
5. Rejections (nothing written, the field named): wrong array length, missing array, non-number, NaN or Inf literal, value outside its range (incl. negative float, a flag not 0 or 1), integer kind outside range, palette index past the palette, `cell_count != width*height`, `cell_count` over 65,536, `step_day` below 0 or over int32, `season_weeks` over 13, a reservoir of the wrong length or over `cap`, `draws` over the guard. `ready: false` is valid alone.
6. Palettes: node ids written in compiled order; a reordered graph restores each array into the right node; a node or species missing from the current data fails `Validate` naming the id; a node of a different kind fails; an added node keeps its `Initialise` values with one Warning; a removed rule is dropped with one Warning.
7. Streams: after a restore the next 1,000 draws of each stream equal the uninterrupted run's; `seed` and `draws` round-trip; a draw count over the guard is rejected.
8. The saved `params_hash` equals `ParameterFile::Hash()` of the parameters the committed state was computed under; a reload queued and not applied does not change it.

### Float writer (U7)
4a. In `HexWorldSaveCodec` a float array written by `WriteArray` and `Serialize` carries at most 9 significant digits per value, and reading it back gives the identical 32-bit pattern for: a sweep of at least 10^6 random bit patterns (finite), the smallest and largest denormal, the smallest and largest normal, `float::max()`, `lowest()`, 1.0, 0.1f and a range of sidecar bounds. `-0.0` becomes `+0.0`. The text for the same data is at most about 60 percent of the 17-digit text.
4b. A stored 17-digit record of each existing kind (a Weather record, a Hydrology record and an ecology record built at 17 digits) loads through `Validate` and the read path and yields the same floats as before the change. Weather and Hydrology's existing save round-trip, pending-blob and participant suites pass unchanged except for any asserted byte count or exact text.

### Participant
9. `ready: false` saves and loads as a no-op over a live sim, and the next `WorldGenerationComplete` initialises normally.
10. Save, load into a fresh module with the same world, run N weeks: committed fields, accumulators, reservoirs and both streams are bit-identical to an uninterrupted run, at N = 1, 13 and 52, for saves at week 5 of a Season (**mid-Season**), at a Season boundary week, at a Year boundary, with a visitor present and with a fish run in progress.
11. A successful restore starts no seeding step and `IsReady(rev)` is true immediately; the restored week is `WeekOf(step_day)` and the first step after the load publishes `WeekOf(stepDay)` from the coordinator's key.
12. `Validate` returns false for every defect in AC 5 and 6, plus a missing top-level key, a missing `palettes`, ecology records not loaded (Failing stage), a `sections` key with no handler, and **mutates nothing** (fields, week, active sim, queue, streams unchanged). A failed `Validate` makes `SaveManager::Load` abort with a deserialize error and the live state is exactly as before.
13. A dimension mismatch or a both-present content-hash mismatch discards the saved state: one Warning naming both values, a fresh initialise for the current revision, the load succeeds. A world whose `Initialise` rejects takes the discard path, not a crash.
14. `params_hash` equal: no warning. Unequal: exactly one Warning, Degraded `params_changed`, the run continues under the current parameters, and a following reload or pack apply clears Degraded.
15. The `WorldGenerationComplete` caused by the load (revision equal to the restored one) is ignored; a greater revision initialises normally.
16. Without `SaveLoadModule` the module runs and registers nothing. With it, the participant is registered after World Generation's and before DeferredStep's (an ordering assertion on a fake registry); start, stop, start registers once.
17. **Readers after a load.** Composite `ecology.*` and `biome.tag.*`, the world-board summary (restored from the arrays and `last_band_day`), the committed `GetView()` and the baseline equal the uninterrupted run's at the same point. A biome changed by succession loads as the new biome.
18. **Mixed cases** per the table: ecology absent from the save loads fresh with one Info and no Degraded; a save with ecology and no Weather or Hydrology restores and reads defaults.

### Extra records
19. Register a fake section, save, load: its state round-trips through `WriteCommitted` and `RestoreCommitted`; sections run in ascending id order and after ecology's arrays.
20. A record with `sections.succession` and no handler fails `Validate` naming the section. A registered handler with no section in the record gets `RestoreAbsent` and one Warning, and the load succeeds. A handler whose `Validate` fails fails the load; one whose `RestoreCommitted` returns false makes the stage take the discard path.
21. `WriteSectionArrays` and `ValidateSectionArrays` round-trip through real text with ranges from the add-on's own sidecar token; a field with no sidecar entry fails naming it.

### Pending result
22. Save mid-step (after `Run`, before `Commit`), load, apply at the original key: committed fields after the apply, and after N further weeks, are bit-identical to the uninterrupted run, covered at stage level and through the real coordinator with a fake `weather` before and a fake `hydro` and a fake `world` neighbour around ecology's blob.
23. The restored `Commit` publishes the same events and succession output as the uninterrupted run, once, including `BiomeTransitionComplete` for a transition made in the saved step. The blob's `biome` array carries the in-step biome change.
24. A step in flight with a band due (Season and Year) restores and applies identically; the working streams are saved as of the end of `Run` and the next step's draws match.
25. `SerializePending` writes the working set after `DrainAll` and the committed set is unchanged by it. A blob with a wrong `cell_count`, a non-finite value, a bad biome index, a missing `step_day`, a reservoir length, an `events` entry out of range, or a missing section handler fails `ValidatePending` and nothing changes.
26. A stage with no valid completed step writes `{"pending_version":1,"valid":false}`; the save passes World Step's missing-blob check; after a load `Apply()` is a logged no-op with no event, and the next kick works. With no active sim `DeserializePending` returns not-ready with an Error and the later `Apply()` is a logged no-op.
27. A blob from a step latched with inputs applies the same result with no Weather, Hydrology, view or provider present at load.
28. Hydrology-style stage-not-in-`order` rule: a save with ecology not in `order` writes no blob; loading it where ecology is in `order` is World Step's refusal; loading a save with the blob where it is not in `order` skips it with World Step's single Warning (one test through the real coordinator).

### Size and budget
29. At Large (6,656 cells, the shipped graph size, a hand-built grid) the committed record plus a pending blob is under 40 MB of JSON (inside `SaveContext::kBufferSize`, 100 MB, shared with Weather and Hydrology), and the measured sizes are reported against the estimate (record near 6 MB, record plus blob near 12 MB at 9 digits). A Weather record and a Hydrology record at Large are also measured, to report how much the writer change saved them. `CaptureState()` and `Load` durations are reported in the plan notes (Debug ballpark, not gated).

## Files Touched

| File | Layer | Change |
|---|---|---|
| `Draoi/HexWorld/DraoiHexWorldEcology/EcologySavedFields.h/.cpp`, `EcologyEventsCodec.h/.cpp`, `EcologySimulation.h/.cpp` | Draoi | New and edit, in the new package (U4) |
| `Cluiche/CoW/World/Ecology/EcologySaveFields.h/.cpp`, `EcologySaveCodec.h/.cpp`, `EcologySaveSections.h/.cpp`, `EcologySaveParticipant.h/.cpp` | CoW | New |
| `Cluiche/CoW/World/Ecology/EcologyStage.h/.cpp`, `EcologyModule.h/.cpp` | CoW | Edit: hooks, `SetSaveSpec`, registration, `RegisterSaveSection`, `TryConfigureSaveSchema`, `StateReplaceCount`, validate override |
| `Cluiche/Assets/CoW/Global/Ecology/ecology_state.schema.json`, `Cluiche/Assets/CoW/assets.catalogue.json` | Assets | New sidecar and catalogue id `json.ecology_state_schema` |
| `Draoi/Tests/DraoiTests/Ecology/TestEcologyRestore.cpp`, `Draoi/Tests/DraoiTests/TestHexWorldSaveCodec.cpp` (float cases); `Cluiche/CoW/Tests/Ecology/{TestEcologySaveFields,TestEcologySaveCodec,TestEcologySaveParticipant,TestEcologySaveSections,TestEcologyPendingSave,TestEcologySaveSize}.cpp` | Tests | New |
| `DraoiHexWorldEcology.vcxproj`, `DraoiTests.vcxproj`, `CoW.vcxproj`, `CoWTests.vcxproj` (+ filters) | | Via `dia docs vcxproj-add` |

No Dia file is added or edited.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| PD-004 | No STL in public APIs | The sim restore surface and the section context use `DynamicArrayC` and spans; jsoncpp stays behind the adapter codec boundary |
| PD-011 to PD-014 | Draoi layer | The package holds plain-array restore functions and the field table; the participant, `ISaveable`, hook interface and files are CoW |
| AD-003 | GDD owns mechanics | The GDD has no save contract; saved contents follow its cell schema and its "ledger never saved" rule |
| DFS-002, DFS-005 | `Run` reads only the captured set; saves drain and store pending results | The blob is the completed working set; nothing latched is saved; ACs 22 to 27 |
| E1 | Participant order is serialization order | AC 16 |
| World Step Feature 3 | A missing blob for a stage in `order` refuses the load | A stage with nothing still writes `valid: false` (AC 26) |
| A10 | The package owns and saves two random streams | Streams in the record and the blob, restored with `RandomStream::Restore` |
| A14 | Herds write carrion, trampling and `route_memory` | `route_memory` is saved state; the section hook carries Herds |
| S5 | Succession records live inside `cow.ecology` | `sections.succession` through the hook; a load with them and no handler fails `Validate` |
| U4 | New package files pre-approved | The saved-field table, events codec and sim restore surface are in the new package only |
| U7 | `%.9g` float writer approved | The one `HexWorldSaveCodec` edit; AC 4a, 4b; plan task 3 |
| R4, R11 | `state_streak` saved F32; the saved-field list is the single source | No hand list; AC 1, 3 |

## Test Plan

TDD, RED then GREEN, in this order, all against real JSON text for float fidelity:
0. Draoi core float writer (`TestHexWorldSaveCodec.cpp`, `--layer draoi --filter="HexWorldSaveCodec*"`): AC 4a, 4b; then Weather and Hydrology save suites re-run
1. Draoi: `EcologySavedFields` table coverage, sim restore surface on a hand-built grid (`TestEcologyRestore.cpp`, `--layer draoi --filter="EcologyRestore*"`): AC 1, 3, 7 (stream half), 24 sim half.
2. CoW sidecar and resolver (`EcologySaveFields*`): AC 2.
3. Codec and palettes (`EcologySaveCodec*`): AC 4 to 8.
4. Participant with a real `SaveManager` on a temp slot (`EcologySaveParticipant*`): AC 9 to 18.
5. Sections with a fake handler (`EcologySaveSections*`): AC 19 to 21.
6. Pending at stage level, then through `WorldStepSaveRig.h` with fake neighbours (`EcologyPendingSave*`): AC 22 to 28.
7. One test through `SaveLoadModule::CaptureState()` and size (`EcologySaveSize*`): AC 29.

State identity is asserted bitwise from arrays, never from screenshots; layer goldens are not used. `--layer cow` for the adapter; `--layer draoi` for the package. Scoped filters while iterating, the feature-wide filter once in the verification task. No mutation checks, no sanitizer. A gap audit and edge pass is the last test task; the observation scan follows (expected finds: a trace zone in `Serialize`, Warnings on mismatch and on an absent node).

## GDD differences

| Topic | GDD | This spec |
|---|---|---|
| Saved contents | The cell schema (§1) with history fields; the ledger is not saved | The cell schema's non-static fields, plus accumulators, reservoirs, streams and add-on records; `route_memory` saved because Layer 2 writes it |
| Palette form | (system spec) a CRC list | Id text in compiled order; the load hashes it |

## Open Design Questions

None open. Resolved by the audit (2026-12-18): JSON size is handled by the approved `%.9g` writer (U7); biome re-supply after a load belongs to Succession Feature 4 (A15); the bitfield width is capped by Feature 2's `kMaxGroupTags` of 16.

## Status

`Approved` (2026-12-18, user, batch approval U12). Plan: [ecology-save.plan.md](ecology-save.plan.md) (not started).
