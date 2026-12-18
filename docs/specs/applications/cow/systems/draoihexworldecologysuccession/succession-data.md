# Feature Spec: DraoiHexWorldEcologySuccession Data & Rules

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecologysuccession/draoihexworldecologysuccession.md (Feature 1)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `Output Docs/GDD/08_SystemsDeepDive/A3_BiomeSuccession/`: `A3_TechnicalSpec.md` §4.1 (staging), §5 (legacy table), §6.1 (recovery preconditions), §8 (acceleration bonuses), §10a/§10b (rule table, hydrology rules); `A3_TuningParameters.md` §1 to §7; `A3_EdgeCaseMatrix.md` §4, §7. GDD `A5_Hydrology/A5_TechnicalSpec.md` §14.4 (hydrology rules). Audit `docs/specs/applications/cow/systems/draoihexworldecology/ecology-readiness-audit.md` (S1, S6 to S10, S13, S14, U1, U4, U6, R2). The GDD owns mechanics and constants (AD-003).
**Depends on:** DiaRules Counter Rules (@docs/specs/applications/dia/systems/diarules/counter-rules.md; the rule file is a DiaRules document). DraoiHexWorldEcology Feature 1 (rule schema and loader `LoadSuccessionRules`, `SuccessionRuleTable`, `LoadReport`, `CompositeCellFields`, the initial `succession_rules.json`, the extended `hydro` slot, `WorldAssetKinds` fix) and Feature 2 (the registered `ecology.*` field names). Built code: `Draoi/HexWorld/DraoiHexWorld/BiomeRegistry.h`, `Draoi/HexWorld/DraoiHexWorld/WorldCellFields.h`, `Dia/DiaAttribute` (`ParameterFile`, `ParamBinding`), `Dia/DiaCondition/ConditionExpr.h`.

## Summary

The data half of DraoiHexWorldEcologySuccession, as pure logic in a new Draoi package. This feature owns:

- **`SuccessionParameters`**: four scalars (visual and recovery thresholds) in a DiaAttribute sidecar, bound like Weather's and Hydrology's.
- **`SuccessionData`**: the tables the resolver reads. A staging table, a legacy table (marker type, year range, one-shot deltas), a rule-effects table (what the special hydrology rules do beyond "change biome") and the dragon acceleration bonuses. Raw JSON records with a package validator.
- **The final content of the 18 rules** in `succession_rules.json`. DraoiHexWorldEcology Feature 1 ships the initial file and owns the schema and loader. The file is a DiaRules `RuleSet` document (`guard`, `counter`) plus ecology's `from`, `to`, `source`, `direction`, `band` fields on each rule (U6). This feature reviews every rule against the GDD and the audit, corrects it and tests it.
- **Validation** of all of the above, loud and all-or-nothing.

Nothing here steps a simulation. Feature 2 consumes `SuccessionData`, Feature 3 consumes `SuccessionParameters`.

## Goals

1. **One mechanism per kind of value.** Four scalars go in the sidecar (live-tunable, packable, hashed). Tables go in a records file (reloaded with `records {action: reload}`), as the audit decided (S13). No compiled fallback for either.
2. **Every table value traces to the GDD** or is marked provisional with a reason.
3. **Load fails loudly.** An unknown biome, tag, rule id, delta target, marker type or a bad range fails the load, names the row, and leaves the previous data untouched (S10: the module reports Failing).
4. **The rule file and the tables agree.** A cross-check proves every biome-to-biome rule has a staging row, and every special rule has an effect row.
5. **The 18 rules are correct and complete**: biome ids that exist (S1), the `RECOVERY` source (S6), the forest rule's real condition (S7), river and water slot fields (S8), the glaciation staging row (S9), no Lake to land legacy (S14).

## Non-Goals

- **Rule schema, evaluation, counters and triggers.** DraoiHexWorldEcology Feature 1 and 5, and DiaRules Counter Rules.
- **Applying anything.** Staging checks, legacy application and markers are Feature 2. Visual and recovery behaviour is Feature 3.
- **Reload plumbing, commands, save.** `records {action: reload}` and the CoW wiring are DraoiHexWorldEcology Feature 7 and 9 and Succession Feature 4. This feature supplies the load and validate functions they call.
- **Tuned numbers.** Provisional increments are first-run values. EcologyTestbed tunes them.

## Design

### Package

New Draoi package `Draoi/HexWorld/DraoiHexWorldEcologySuccession/`, namespace `Draoi::HexWorld::Ecology::Succession`. Depends on `DraoiHexWorldEcology`, `DraoiHexWorld` core, DiaAttribute, DiaCondition, DiaCore. It holds no module, bus, save or file-I/O wiring (PD-012/013). Public signatures use `DynamicArrayC`, no STL types (PD-004).

### Scalars (`SuccessionParameters.h/.cpp`, sidecar)

Sidecar `Cluiche/Assets/CoW/Global/Ecology/Succession/succession_parameters.schema.json`: `format dia.value_schema`, `for draoi.succession_params`, keys `cow.succession.params/<key>`, same entry shape as `hydro_parameters.schema.json`. Rows (GDD `A3_TuningParameters.md` §1, §2):

| Key | GDD name | Default | Range | Used by |
|---|---|---|---|---|
| `visual.stressed_threshold` | `stressed_visual_threshold` | 0.5 | 0.3 to 0.8 | Feature 3 `OnYear` |
| `visual.transition_seasons` | `transition_animation_seasons` | 2 (whole number) | 1 to 4 | Feature 2 `Resolve`, Feature 3 `OnSeason` |
| `recovery.stage1_threshold` | `recovery_stage_1_threshold` | 0.3 | 0.1 to 0.5 | Feature 3 `OnYear` |
| `recovery.stage2_threshold` | `recovery_stage_2_threshold` | 0.7 | 0.5 to 0.9 | Feature 3 `OnYear` |

`recovery_complete_threshold` is fixed at 1.0 (GDD) and is not a row. Constraint: `recovery.stage1_threshold < recovery.stage2_threshold` (a set or pack that breaks it is refused naming both keys). The legacy marker years, the acceleration bonuses and the legacy magnitudes are **table values**, not sidecar rows (they are keyed by biome pair or archetype, and the audit routes keyed data to records, S13). Their GDD ranges are enforced by the validator.

```cpp
struct SuccessionParameters {                 // standard layout, no defaults (the sidecar owns them)
    float   stressedVisualThreshold;
    int32_t transitionAnimationSeasons;
    float   recoveryStage1Threshold;
    float   recoveryStage2Threshold;
};
void BindSuccessionParameters(Dia::Attribute::ParamBinding<SuccessionParameters>& binding);
```

### Tables (`SuccessionData.h/.cpp`, records)

File `Cluiche/Assets/CoW/Global/Ecology/Succession/succession_data.json`, envelope `{ "format": "cow.succession_data", "version": 1 }`, loaded as raw `Json::Value` through a package validator (audit A8). Unknown keys fail. A selector (`from`) is a biome id (`Biome.Grassland`) or `tag:<name>` (`tag:land`), resolved against the `BiomeRegistry`.

```cpp
enum class LegacyType : uint8_t { None, Scorch, BareRoots, DryRiverbed };
enum class StagingKind : uint8_t { Forward, Recovery, Water, Glaciation };
enum class DeltaOp : uint8_t { Add, Set };

struct BiomeSelector { BiomeIndex biome = kNoBiome; TagId tag = kNoTag; bool Matches(BiomeIndex b, const BiomeRegistry&) const; };
struct StagingRow    { BiomeSelector from; BiomeIndex to; StagingKind kind; };
struct DeltaRow      { Dia::Core::StringCRC target; DeltaOp op; float value; };   // target: an ecology field or node id
struct LegacyRow     { BiomeSelector from; BiomeIndex to; LegacyType marker; uint16_t yearsMin, yearsMax;
                       Dia::Core::Containers::DynamicArrayC<DeltaRow, 4> deltas; };
struct RuleEffect    { Dia::Core::StringCRC rule; bool markerOnly, recordsPreGlacial, clearsPreGlacial,
                       targetIsPreGlacial, bypassesStaging; LegacyType marker; uint16_t yearsMin, yearsMax; };
struct AccelerationRow { Dia::Core::StringCRC archetype; BiomeIndex biome; float bonus; };

struct SuccessionData {
    DynamicArrayC<StagingRow> staging;  DynamicArrayC<LegacyRow> legacy;
    DynamicArrayC<RuleEffect> effects;  DynamicArrayC<AccelerationRow> acceleration;
    bool IsStaged(BiomeIndex from, BiomeIndex to, const BiomeRegistry&, StagingKind* kindOut = nullptr) const;
    const LegacyRow* FindLegacy(BiomeIndex from, BiomeIndex to, const BiomeRegistry&) const;   // exact pair first, then selectors in file order
    const RuleEffect* FindEffect(Dia::Core::StringCRC rule) const;
    float AccelerationBonus(Dia::Core::StringCRC archetype, BiomeIndex biome) const;            // 1.0 when no row
};
bool LoadSuccessionData(const Json::Value& root, const BiomeRegistry& biomes, const CompiledFlowGraph& graph,
                        SuccessionData& out, LoadReport& report);
```

**Staging table** (GDD §4.1 plus the hydrology rows, audit S9). 16 rows. Anything not listed is rejected.

| Kind | Rows |
|---|---|
| Forward (9) | Grassland to Scrub; Grassland to BurnedAshland; Scrub to DesertifiedPlain; Scrub to BurnedAshland; TemperateForest to Scrub; TemperateForest to BurnedAshland; Wetland to Grassland; Tundra to Scrub; Rainforest to Scrub |
| Recovery (3) | Scrub to Grassland; BurnedAshland to Grassland; DesertifiedPlain to Scrub |
| Water (2) | `tag:land` to Lake (inundation; protected cells are excluded by the rule, not here); Lake to Wetland (exposed lakebed) |
| Glaciation (2) | `tag:land` to Alpine; `tag:land` to Tundra |

Near-floor biomes (Desert, Volcanic) have no forward row, and Ocean has none at all; Desert and Volcanic can still be inundated or glaciated through the Water and Glaciation rows. Not staged on purpose: Grassland to DesertifiedPlain, Grassland to TemperateForest and Scrub to TemperateForest (post-v1). **Retreat bypasses staging** (rule effect, below), so there is no row for "glaciated cell back to its saved biome".

**Legacy table** (GDD §5). Applied once at transition. A pair with no row has no marker and no deltas (the GDD's "none" rows; Scrub to Grassland, DesertifiedPlain to Scrub, and, by audit S14, every Lake to land and land to Lake pair: the ecology role-change re-initialisation does that work). Delta targets are ecology field or node ids as registered by DraoiHexWorldEcology Feature 2 and the flow graph.

| From to | Marker | Years | Deltas |
|---|---|---|---|
| Grassland to Scrub | BareRoots | 5 to 10 | `soil_depth` add -0.10, `seed_bank` add -0.10 |
| TemperateForest to Scrub | BareRoots | 10 to 20 | `soil_depth` add -0.15, `producer.tree` set 0 |
| TemperateForest to BurnedAshland | Scorch | 20 to 50 | `ash` add 0.6, `nutrient.soil` add 0.2 |
| Grassland to BurnedAshland | Scorch | 5 to 15 | `ash` add 0.4, `nutrient.soil` add 0.15 |
| Scrub to BurnedAshland | Scorch | 5 to 15 | same as Grassland to BurnedAshland (the GDD table left this row out; CHANGE-039 added it) |
| Scrub to DesertifiedPlain | DryRiverbed | 20 to 100 | `water_gradient` add -0.2, `seed_bank` set 0 |
| Wetland to Grassland | DryRiverbed | 10 to 30 | `producer.aquatic` set 0 (`river_overlay` is not a delta target) |
| BurnedAshland to Grassland | Scorch | 5 to 15 | none (ash and fertility already decay in ecology) |

Tundra to Scrub and Rainforest to Scrub have no GDD legacy row. They ship with no marker and no deltas (listed as a gap).

**Rule effects.** The rule file says what changes; the effects table says what Succession does with it. Five entries, keyed by rule id. A rule with no entry is an ordinary transition (staging check, legacy row, apply).

| Rule id | Effect |
|---|---|
| `lake_inundation` | `clearsPreGlacial` (a retreat can never turn a lake back into land) |
| `dry_riverbed_marker` | `markerOnly`, marker DryRiverbed, years 5 to 5 (GDD CHANGE-050 `legacy_dry_riverbed_years` 5, range 2 to 30) |
| `glaciation_alpine`, `glaciation_tundra` | `recordsPreGlacial` (saves the old biome; a cell already at its target only records) |
| `glacial_retreat` | `targetIsPreGlacial`, `bypassesStaging`, `clearsPreGlacial`, marker BareRoots, years 10 to 20 (`legacy_bare_roots_years`). Its `to` in the rule file is `none` (the target comes from state) |

**Acceleration** (GDD §8): Verdant on Scrub 1.8, Verdant on BurnedAshland 1.5, Farmer on Scrub 1.6. Validator range per row 1.0 to 3.0. No row means 1.0.

### Validation (`LoadSuccessionData`, `ValidateSuccessionContent`)

`LoadSuccessionData` is all-or-nothing and reports each fault through `LoadReport` with file, row and field. A fault is an error (Failing, audit S10), never a warning:

- wrong `format` or `version`, an unknown top-level or row key, a missing required key;
- unknown biome id, unknown tag, `from` and `to` swapped to the same biome;
- unknown delta target (checked against the compiled flow graph and the ecology field table), `op` not `add` or `set`;
- unknown marker type; years with `min > max`, `min < 1` or `max > 100`; a marker `none` row that carries years;
- duplicate staging pair; duplicate legacy pair; duplicate effect rule id;
- effect combinations that make no sense (`markerOnly` with a delta; `targetIsPreGlacial` without `bypassesStaging`);
- acceleration bonus outside 1.0 to 3.0, unknown archetype is allowed (archetypes are open ids owned by B1/B2).

`ValidateSuccessionContent(const SuccessionRuleTable&, const SuccessionData&, const BiomeRegistry&, LoadReport&)` cross-checks the rule file against the tables:

- every rule with a biome `to` has a staging row for its `from` selector and `to` (or is exempt through an effect with `bypassesStaging`). The error names the rule id;
- every rule with `to: none` has an effect row, and every effect rule id exists in the rule file;
- a rule with a `markerOnly` or `targetIsPreGlacial` effect has `to: none`.

Rules that read an unregistered slot are disabled by DraoiHexWorldEcology (U1); this check still covers them, so a hydrology rule cannot rot while Hydrology is absent.

### The 18 rules: final content

Owned here, shipped in `Cluiche/Assets/CoW/Global/Ecology/Succession/succession_rules.json` (envelope `cow.succession_rules`). **Format** (defined by DraoiHexWorldEcology Feature 1 on top of DiaRules): per rule `{ id, from, to, source, direction, band, guard, counter: { increment, decay } }`. The table's Conditions column is the `guard` (a DiaCondition `ConditionExpr` tree), Inc and Decay are the `counter` members; `threshold` and `on_trigger` are not written (the loader fixes them at 1.0 and `hold`). Guards are DiaCondition expressions over `slot.field` paths; field spellings follow DraoiHexWorldEcology Feature 2's registration (Task 0 confirms each). Values come from the system spec's rule table with the corrections below.

| # | Id | From to | Source | Dir | Band | Guard | Inc | Decay |
|---|---|---|---|---|---|---|---|---|
| 1 | `grassland_drought` | Grassland to Scrub | DROUGHT | fwd | Year | `drought_years > 8`, `producer.grass < 0.2`, `seed_bank < 0.3` | 0.08 | 0.04 |
| 2 | `grassland_fire` | Grassland to BurnedAshland | FIRE | fwd | Season | `fire_intensity > 0.6` | 1.0 | 1.0 |
| 3 | `scrub_desert` | Scrub to DesertifiedPlain | DROUGHT | fwd | Year | `drought_years > 8`, `seed_bank < 0.1` | 0.08 | 0.04 |
| 4 | `scrub_fire` | Scrub to BurnedAshland | FIRE | fwd | Season | `fire_intensity > 0.6` | 1.0 | 1.0 |
| 5 | `forest_drought` | TemperateForest to Scrub | DROUGHT | fwd | Year | `producer.tree < 0.3`, `drought_years > 6` | 0.05* | 0.025* |
| 6 | `forest_fire` | TemperateForest to BurnedAshland | FIRE | fwd | Season | `fire_intensity > 0.7` | 1.0 | 1.0 |
| 7 | `wetland_drying` | Wetland to Grassland | DRYING | fwd | Year | `water < 0.3` | 0.2* (1 / `wetland_dry_years` 5) | 1.0 |
| 8 | `tundra_cold` | Tundra to Scrub | COLD | fwd | Year | `temperature < 0.15`, `years_low_herbivore_inflow > 5` | 0.1* | 0.05* |
| 9 | `rainforest_canopy` | Rainforest to Scrub | DISEASE | fwd | Year | `producer.tree < 0.4`, `disease_load > 0.6` | 0.1* | 0.05* |
| 10 | `scrub_recovery` | Scrub to Grassland | RECOVERY | rec | Year | `water >= 0.4`, `seed_bank >= 0.2` | 0.04 | 0 |
| 11 | `ash_recovery` | BurnedAshland to Grassland | RECOVERY | rec | Year | `water >= 0.35`, `years_since_fire >= 5` | 0.05 | 0 |
| 12 | `desert_recovery` | DesertifiedPlain to Scrub | RECOVERY | rec | Year | `seed_bank >= 0.1`, `water >= 0.5` | 0.005 | 0 |
| 13 | `lake_inundation` | `tag:land` to Lake | INUNDATION | fwd | Decade | `hydro.inundated_weeks >= 104`, NOT `terrain.is_protected` | 1.0 | 1.0 |
| 14 | `lakebed_to_wetland` | Lake to Wetland | DRYING | fwd | Decade | `hydro.exposed_weeks >= 52` | 1.0 | 1.0 |
| 15 | `dry_riverbed_marker` | `tag:land` to `none` | DRYING | fwd | Year | `ecology.river_overlay`, `hydro.low_flow_weeks >= 26` | 1.0 | 1.0 |
| 16 | `glaciation_alpine` | `tag:land` to Alpine | COLD | fwd | Decade | `hydro.glacier_weeks >= 260`, `terrain.elevation >= 0.7`, NOT `succession.glaciated` | 1.0 | 1.0 |
| 17 | `glaciation_tundra` | `tag:land` to Tundra | COLD | fwd | Decade | `hydro.glacier_weeks >= 260`, `terrain.elevation < 0.7`, NOT `succession.glaciated` | 1.0 | 1.0 |
| 18 | `glacial_retreat` | `tag:land` to `none` | COLD | fwd | Decade | `hydro.glacier_free_weeks >= 260`, `succession.glaciated`, NOT `biome.tag.water` | 1.0 | 1.0 |

`*` provisional: the GDD names the threshold ("tables' threshold names become the rules' default values", A3 §10a) but gives no number for the forest, wetland, tundra and rainforest paths. Values are first-run guesses for EcologyTestbed tuning. Rows 1 to 4 and 10 to 12 match GDD TuningParameters (drought 8, increment 0.08, recovery 0.04, 0.05, 0.005, thresholds §3). Fire thresholds 0.6 and 0.7 are the system spec's, not the GDD's.

**Corrections to the shipped initial file (each with its audit or GDD reason):**

1. **S1 biome ids.** `Biome.Alpine` and `Biome.Tundra`, never `AlpineMountain` or `TundraBoreal` (they are not in `biomes.json`).
2. **S6 source.** Rows 10 to 12 use the new source `RECOVERY`.
3. **S7 forest rule.** `drought_years > 6`, not `drought_stress > 6`. The GDD's `drought_stress` is an integer-season count in A1's data model but a [0, 1] transient in DraoiHexWorldEcology, so the threshold would never hold. The GDD gives no forest conditions (§10a only names `canopy_threshold`), so the system spec's value is the only source; the year count is the closest measurable thing. Listed as a GDD fold-back item.
4. **S8 slot fields.** Row 15 reads `ecology.river_overlay` (registered by DraoiHexWorldEcology Feature 2); row 18 reads `biome.tag.water` (the live `biome` slot, so it is right after a transition). Rows 16 and 17 need no water condition: `from tag:land` already excludes Ocean and Lake. They keep the elevation split.
5. **Glaciated flag.** The system spec reads `succession.pre_glacial_biome == kNoBiome`. The rules read the bool `succession.glaciated` instead (Feature 2 registers it next to `pre_glacial_biome`), so no magic number 255 sits in data.
6. **Fire band.** Rows 2, 4 and 6 are `band: Season`. The GDD does not name a band for them, but `fire_intensity` is a transient that "decays to ash rapidly" and natural ignition runs at the Season band. A Year-band check would almost never see an active fire. The rule schema accepts every band (R2), and the resolver is called at the Season band for them.
7. **Dry riverbed band and marker.** GDD CHANGE-050 (TechnicalSpec §10b) says this rule is checked at the **Year** band, the marker lasts 5 years and is held while the river stays dry. The system spec says Decade and a 20 to 100 year marker (stale). Row 15 is `Year`; the effect gives 5 years; marker-only triggers keep re-firing each Year while dry (counters stay), which refreshes the marker.
8. **Retreat target.** Row 18 `to: none`; the target is the saved biome, supplied by the `glacial_retreat` effect.
9. **Inundation `from`.** `tag:land`. Wetland counts as land (tags: `land`, `wet`, `aquatic`).

### Shipped copies

Draoi tests read byte-identical copies under `Draoi/HexWorld/DraoiHexWorldEcologySuccession/Testing/Data/` (`succession_parameters.schema.json`, `succession_data.json`); the rule file's copy is DraoiHexWorldEcology's `Testing/Data/succession_rules.json`. A CoW test (`Cluiche/CoW/Tests/Draoi/TestCoWSuccessionShipped.cpp`) asserts each copy equals its shipped file, the pattern of `TestCoWHydrologyShipped.cpp`.

## Public API

```cpp
namespace Draoi::HexWorld::Ecology::Succession {
    struct SuccessionParameters { /* four members, above */ };
    void BindSuccessionParameters(Dia::Attribute::ParamBinding<SuccessionParameters>&);

    struct SuccessionData { /* tables and lookups, above */ };
    bool LoadSuccessionData(const Json::Value& root, const BiomeRegistry&, const CompiledFlowGraph&,
                            SuccessionData& out, LoadReport&);
    bool ValidateSuccessionContent(const SuccessionRuleTable&, const SuccessionData&, const BiomeRegistry&, LoadReport&);
}
// Testing/SuccessionTestData.h (header-only, used by Features 2 and 3 tests)
//   SuccessionData ShippedTestData(const BiomeRegistry&);          // loads Testing/Data/succession_data.json
//   SuccessionParameters DefaultTestParameters();                  // the sidecar defaults, no file
```

## Acceptance Criteria

### Parameters
- AC1. Strict `ParameterFile::Load` of the shipped sidecar succeeds. Four rows; each has a range, default and description; defaults equal the GDD literals above (0.5, 2, 0.3, 0.7); every default is inside its range; `transition_seasons` is a whole number.
- AC2. `Set` or a pack that makes `stage1_threshold >= stage2_threshold` is refused naming both keys; a pack breaking it is rejected whole.
- AC3. `BindSuccessionParameters`: `Resolve` reports clean (no unbound row, no binding without a row); `Snapshot` fills every member (a distinct value per row via `Set`, compared member by member).
- AC4. Broken-sidecar fixtures (default out of range, missing default, wrong `format`, violated constraint) each fail `Load` naming the first key and leave the file unloaded.

### Tables
- AC5. `LoadSuccessionData` loads the shipped file against the test registry and the shipped flow graph: 16 staging rows (9 Forward, 3 Recovery, 2 Water, 2 Glaciation), 8 legacy rows, 5 effects, 3 acceleration rows.
- AC6. `IsStaged`: every listed pair is staged with the right kind; every other pair of the 13 biomes is not (table-driven over all 13 x 13). Grassland to DesertifiedPlain, Volcanic to BurnedAshland, Desert to DesertifiedPlain, Ocean to anything and Lake to Grassland are not staged. Any `land` biome to Lake, Alpine and Tundra is staged; Ocean and Lake to Alpine are not.
- AC7. `FindLegacy`: every row returns its exact marker, years and deltas (values and ops compared literally). Scrub to BurnedAshland carries the Grassland values. Scrub to Grassland, DesertifiedPlain to Scrub, Tundra to Scrub, Rainforest to Scrub, land to Lake and Lake to Wetland return null (audit S14).
- AC8. `FindEffect` returns the five effects with the flags in the table; any other rule id returns null. `AccelerationBonus` returns 1.8, 1.5, 1.6 for the three rows and 1.0 for any other archetype or biome.

### Validation
- AC9. A staging, legacy or acceleration row naming an unknown biome id, or a selector naming an unknown tag, fails the load; the report names the file, row and field (table-driven, one case per table).
- AC10. Each of these fails with a named row: wrong `format`, wrong `version`, unknown key, unknown delta target, bad `op`, unknown marker type, `min > max`, `min` below 1, `max` above 100, duplicate staging pair, duplicate legacy pair, duplicate effect rule, bonus below 1.0 or above 3.0, `markerOnly` with a delta.
- AC11. A failed load leaves a previously loaded `SuccessionData` byte-for-byte unchanged (all-or-nothing); a reload of valid data replaces it.
- AC12. `ValidateSuccessionContent`: on the shipped files it passes. A rule whose biome pair is not staged fails naming the rule id; a `to: none` rule without an effect fails; an effect naming a missing rule fails; a `markerOnly` effect on a rule with a biome `to` fails.

### Rule content
- AC13. The shipped `succession_rules.json` loads with DraoiHexWorldEcology's loader and holds exactly the 18 ids above; a table-driven golden compares every rule's `from`, `to`, `source`, `direction`, `band`, `counter.increment` and `counter.decay` to the table.
- AC13a. **Format.** The file is a valid DiaRules document: no rule has a `conditions` key, every rule has a `guard` and a `counter` holding only `increment` and `decay`, `Dia::Rules::RuleSet::Validate` is true on it, and `GetRuleExtra(i)` of each rule holds exactly `from`, `to`, `source`, `direction`, `band`.
- AC14. Content corrections hold: no rule names `Biome.AlpineMountain` or `Biome.TundraBoreal`; every rule `from`/`to` resolves in `biomes.json`; rows 10 to 12 have source `RECOVERY`; `forest_drought` reads `drought_years > 6` and not `drought_stress`; `dry_riverbed_marker` reads `ecology.river_overlay` and has band `Year`; `glacial_retreat` reads `biome.tag.water`; fire rules have band `Season`.
- AC15. Direction and shape: recovery rules have `decay 0` and increments 0.04, 0.05, 0.005; the six hydrology rules are `forward`, increment 1.0, decay 1.0, band `Decade` except `dry_riverbed_marker` (`Year`); exactly six rules read slot `hydro` (ids listed).
- AC16. Every rule's conditions validate against a composite context with slots `terrain`, `biome`, `hydro`, `ecology` and `succession` registered (DraoiHexWorldEcology Feature 1's test composite). With `hydro` unregistered the six hydrology rules are disabled, not failed; with `succession` unregistered the rules reading `succession.glaciated` are disabled and the rest load.
- AC17. Sources: every rule `source` is one of the eight in the enum; `INUNDATION` and `RECOVERY` appear; no rule uses `FLOOD` or `THAW`.

### Shipping
- AC18. The CoW parity test: each shipped file equals its Draoi `Testing/Data` copy. `WorldAssetKinds` has rows for `Ecology/Succession/succession_parameters.schema.json` (`draoi.succession_params`) and `Ecology/Succession/succession_data.json` (`cow.succession_data`), and `TestWorldAssetKinds` asserts them.
- AC19. `dia validate schema` and `dia validate` pass for the new sidecar; both files are catalogued in `Cluiche/Assets/CoW/assets.catalogue.json`.

## Files Touched

| Path | Layer | Change |
|---|---|---|
| `Draoi/HexWorld/DraoiHexWorldEcologySuccession/` (`.vcxproj`, `.filters`, `dia.draoi.hexworldecologysuccession.architecture.module.md`) | Draoi | New package (pre-approved by the user 2026-12-18, U4) |
| `.../SuccessionTypes.h/.cpp`, `SuccessionParameters.h/.cpp`, `SuccessionData.h/.cpp` | Draoi | New |
| `.../Testing/SuccessionTestData.h`, `.../Testing/Data/*` | Draoi | New (test helpers and copies) |
| `Draoi/Tests/DraoiTests/EcologySuccession/TestSuccessionParameters.cpp`, `TestSuccessionData.cpp`, `TestSuccessionValidation.cpp`, `TestSuccessionRules.cpp` | Tests | New, `--layer draoi` |
| `Draoi/Tests/DraoiTests/DraoiTests.vcxproj` (+ `.filters`), `Cluiche.sln`, root `dependent_modules` | Tests / build | Project reference and sources |
| `Cluiche/Assets/CoW/Global/Ecology/Succession/succession_parameters.schema.json`, `succession_data.json` | Assets | New |
| `Cluiche/Assets/CoW/Global/Ecology/Succession/succession_rules.json` | Assets | Reviewed and corrected (initial file shipped by DraoiHexWorldEcology Feature 1) |
| `Cluiche/Assets/CoW/assets.catalogue.json` | Assets | Two entries |
| `Cluiche/CoW/World/AssetBundle/WorldAssetKinds.h` | CoW | Two rows (array size grows by 2) |
| `Cluiche/CoW/Tests/HexWorldAssetBundle/TestWorldAssetKinds.cpp` | Tests | Two asserted rows |
| `Cluiche/CoW/Tests/Draoi/TestCoWSuccessionShipped.cpp`, `CoWTests.vcxproj` | Tests | Parity test, `--layer cow` |

## Binding Decisions

| ID | Decision | How it applies |
|---|---|---|
| PD-004 | No STL in public APIs | `DynamicArrayC` in `SuccessionData` |
| PD-011 to PD-014 | Draoi layer | Plain library: no module, wiring or file I/O in the package; assets and paths live in CoW |
| AD-003 | GDD owns design intent | Constants follow the GDD; every departure is under "GDD differences" |
| S1, S6 to S10, S13, S14 | Audit | Implemented as listed in "The 18 rules" and "Validation" |
| U1 | Composite context, disabled-rule behaviour | AC16 asserts it on the shipped content |
| U4 | Draoi pre-approval | New package and its files need no further approval |

## Test Plan

All in `Draoi/Tests/DraoiTests/EcologySuccession/` (`dia run googletest --layer draoi --filter="SuccessionData*:SuccessionParameters*:SuccessionValidation*:SuccessionRules*" --shards 2`) except the CoW parity test (`--layer cow --filter="CoWSuccessionShipped*"`). Draoi tests use `Testing/Data` copies and the neutral test registry (`DraoiHexWorld/Testing/BiomeTestRegistry.h`, 13 biomes); they never read `Cluiche/Assets`.

| Test file | ACs |
|---|---|
| `TestSuccessionParameters.cpp` | 1 to 4 |
| `TestSuccessionData.cpp` | 5 to 8 |
| `TestSuccessionValidation.cpp` | 9 to 12 |
| `TestSuccessionRules.cpp` | 13, 13a, 14 to 17 |
| `TestCoWSuccessionShipped.cpp`, `TestWorldAssetKinds.cpp` | 18, 19 |

## GDD differences

For the GDD session to fold back:

1. Forest, wetland, tundra and rainforest rule values (rows 5, 7, 8, 9) are provisional; the GDD names thresholds but gives no numbers.
2. The forest drought condition is `drought_years > 6`.
3. Fire rules are checked at the Season band.
4. Glaciation reads a `glaciated` flag instead of `pre_glacial_biome == NONE` (same meaning).
5. The `RECOVERY` rule source (the GDD lists seven sources).
6. Tundra to Scrub and Rainforest to Scrub have no legacy (the GDD table has no row).
7. The dry riverbed rule follows CHANGE-050 (Year band, 5 year held marker) over the system spec's older text.

## Open Design Questions

1. **Are the provisional increments believable?** Forest, wetland, tundra and rainforest paths have no GDD numbers. If EcologyTestbed shows them firing too early or never, the numbers move; no code change.
2. **Should retreat reuse the saved biome's staging at all?** Retreat bypasses staging so a Tundra cell that became Scrub and then thawed can return to TemperateForest. That is the only way staging is skipped. If designers want every return staged, the rule needs intermediate steps instead.

## Status

`Approved` (2026-12-18, user, batch approval U12). Plan: `succession-data.plan.md`.
