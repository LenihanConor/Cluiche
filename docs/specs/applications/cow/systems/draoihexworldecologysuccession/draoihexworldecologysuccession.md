# System Spec: DraoiHexWorldEcologySuccession

**Parent:** @docs/specs/applications/cow/cow.md  
**Testbed:** required  
**Design source:** `Output Docs/GDD/08_SystemsDeepDive/A3_BiomeSuccession/` (DesignDocs repo; `A3_BiomeSuccession.md`, `A3_TechnicalSpec.md`, `A3_TuningParameters.md`, `A3_EdgeCaseMatrix.md`, `A3_PrototypeTestbed.md`, `A3_ProductionBacklog.md`, Locked; CHANGE-036, CHANGE-048 folded back; the DraoiHexWorldHydrology rules are in GDD A5 TechnicalSpec 14.4)  
**Works with:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (DraoiHexWorldEcology evaluates the counters; DraoiHexWorldEcologySuccession decides the transitions)  
**Consolidated 2026-12-14.** Folded in: DraoiHexWorldHydrology amendment (2026-11-17), DraoiHexWorldEcology expansion (node ids, 2026-11-18), world-sim review (2026-11-18), Spec-6 resolutions (2026-11-18), Draoi layer amendment (2026-11-21), and the 2026-12-14 placement and event-naming decisions. 2026-12-18 readiness audit (ecology-readiness-audit.md: S1 to S16, U1 to U8 and cross-feature reconciliation R1 to R12) folded in. Superseded designs are under Resolved Design Decisions. Git keeps the old text.

**Gameplay Domains:** debug

## Summary

DraoiHexWorldEcologySuccession decides when and how a cell's **biome identity** changes. DraoiHexWorldEcology tracks the stress and the recovery conditions as counters, and DraoiHexWorldEcologySuccession owns three things:

- **The rules:** which transitions exist (the staging table), and the contents of the succession rule table.
- **What each transition leaves behind:** legacy deltas and a timed legacy marker.
- **How it reads:** the visual state, recovery stages, and dragon acceleration.

DraoiHexWorldEcologySuccession is a Draoi package (the resolver) with a CoW adapter, and DraoiHexWorldEcology's pipeline calls it **synchronously** through an `ISuccessionResolver` seam, at DraoiHexWorldEcology's step 10 and at the Year and Season bands. Transitions apply through DraoiHexWorldEcology's API in the same band, so they're deterministic, and the biome changes between pipeline steps. They never wait a frame.

Degradation is always staged and recovery is always slower. Near-floor biomes (Desert, Alpine, Volcanic) never change biome; they only collapse within it. DraoiHexWorldEcologySuccession records history; it doesn't punish.

## Goals

1. **Staging enforced.** Every transition is checked against the staging table, and invalid ones are rejected and logged (EdgeCase 1.1, 4.1, 4.2). A cell can't skip a waypoint.
2. **One counter mechanism.** Forward and recovery paths are both rules in `succession_rules.json`, which DraoiHexWorldEcologySuccession authors and DraoiHexWorldEcology evaluates. DraoiHexWorldEcologySuccession adds the recovery stages and the per-cell multipliers.
3. **Same-band, deterministic resolution.** Triggers are resolved in cell-index order inside DraoiHexWorldEcology's band. The same inputs give the same transitions.
4. **Legacy that reads.** Each transition applies its legacy deltas once and starts a timed legacy marker (scorch, bare roots, dry riverbed). The marker drives the visuals, history and D4.
5. **Visual state.** Normal / Stressed / Transitioning / Post-transition per cell, as data for StrategicMapTestbed and the EcologyTestbed overlays.
6. **Save/load.** DraoiHexWorldEcologySuccession's per-cell state round-trips through E1.
7. **Observable.** A debug domain with overlays, per-cell detail rows (through `CellDetailRegistry`) and `cow.succession.*` commands. EcologyTestbed hosts `SuccessionDebugDomain` alongside DraoiHexWorldEcology's.

## Non-Goals

- **Stress tracking and counter evaluation.** These belong to DraoiHexWorldEcology, which evaluates every rule.
- **Dragon behaviour.** The acceleration interface is declared (`SetAcceleration`). B1/B2 drive it from S-4, and the multiplier is 1.0 until then.
- **Post-v1 transitions:** Grassland→Forest, Scrub→Forest, and the restoration of a dried Wetland.
- **Water simulation.** DraoiHexWorldHydrology owns floods, lake levels, river flow and glaciers. DraoiHexWorldEcologySuccession only reads them through DraoiHexWorldEcology.
- **Event display.** That belongs to D4. DraoiHexWorldEcologySuccession publishes the events.
- **Ecology-state collapse in near-floor biomes.** That's DraoiHexWorldEcology's ecology state.
- **A stage.** EcologyTestbed hosts DraoiHexWorldEcologySuccession.

## Architecture

### Placement

Three layers, dependencies pointing down (PD-011 to PD-014, @docs/specs/applications/draoi/draoi.md), mirroring DraoiHexWorldEcology:

| Part | Path | Namespace |
|---|---|---|
| Succession mechanism (rule schema, evaluation, counters, triggers, `ISuccessionResolver` seam, `ApplyBiomeTransition`) | Lives in `DraoiHexWorldEcology` package: `Draoi/HexWorld/DraoiHexWorldEcology/` | `Draoi::HexWorld::Ecology` |
| Pure sim resolver, package `DraoiHexWorldEcologySuccession` | `Draoi/HexWorld/DraoiHexWorldEcologySuccession/` | `Draoi::HexWorld::Ecology::Succession` |
| Package test helpers | `Draoi/HexWorld/DraoiHexWorldEcologySuccession/Testing/` | same |
| Package tests | `Draoi/Tests/DraoiTests/EcologySuccession/` | |
| CoW wiring (commands, debug domain, overlay, save records, events) | `Cluiche/CoW/World/Ecology/Succession/` | `CoW::Ecology` |
| Content | `Cluiche/Assets/CoW/Global/Ecology/Succession/` (`succession_rules.json`, `succession_data.json`, `succession_parameters.schema.json`) | |

**Package dependencies:** `DraoiHexWorldEcology` (the mechanism), and Dia (`DiaCondition`, `DiaRules` for the rule file format, `DiaMaths`, DiaCore). One way: Ecology ← Succession. The resolver is scheduler-agnostic (state in, state out): no `SimModule`, bus, save participant, debug domain, file or envelope I/O.

**The DraoiHexWorldEcology package holds:** the succession mechanism (rule schema, evaluation, counters, triggers, `ISuccessionResolver` seam, `ApplyBiomeTransition`, role-change re-initialization) and the shipped `succession_rules.json` so ecology can run before Succession exists. It adds the `succession` context to its `CompositeCellFields` when a resolver registers.

**The DraoiHexWorldEcologySuccession package holds:** the resolver implementation (transition decisions, legacy modifiers, recovery stages SEEDING/ESTABLISHING/COMPLETE, glaciation memory `pre_glacial_biome`, markers), `SuccessionFields`, `SuccessionData` and its loader, `SuccessionSimulation::RegisterCellFields` (which registers the `succession` slot), test helpers.

**The CoW adapter holds:** `SuccessionModule`, its save records (written inside ecology's `cow.ecology` participant), the debug domain and commands, layer registration, succession events (published by `EcologyModule` from resolver output), and the shipped rule content.

```
SimPU
  ├─ EcologyModule (DraoiHexWorldEcology CoW adapter)
  │    StepBands(band) ── step 10 ──► ISuccessionResolver::Resolve(triggers, sim)      ┐ same band,
  │                    ── Year ─────► ISuccessionResolver::OnYear(view, out)            │ cell-index
  │                    ── Season ───► ISuccessionResolver::OnSeason()                   ┘ order
  │                    ── band end ─► ISuccessionResolver::OnCommit()
  │    publishes EcologyCellChanged, EcologySuccessionTriggered,
  │             BiomeTransitionComplete, BiomeRecoveryProgressed  ← from resolver output
  └─ SuccessionModule (CoW wiring)
       owns SuccessionSimulation (DraoiHexWorldEcologySuccession resolver)
       registers the resolver with EcologyModule::RegisterSuccessionResolver via ModuleRef
       SuccessionDebugDomain hosted by EcologyTestbed
```

The resolver is optional. If DraoiHexWorldEcologySuccession is absent, DraoiHexWorldEcology publishes its triggers and nothing changes (soft dependency). Nothing subscribes to `BiomeTransitionComplete` yet: Feature 4 wires Weather (`WeatherStage::QueueBiomeChange`) and Hydrology (its stage biome edit) so each applies the new biome the next week.

### Why synchronous

DraoiHexWorldEcology publishes at the end of a band. A bus subscriber would get the trigger in the Reaction pass, which can't post `BiomeTransitionComplete`, so it would apply the transition a frame later. That leaves the transition between DraoiHexWorldEcology bands, at a point that depends on frame timing.

Resolving inside DraoiHexWorldEcology's step 10 instead:
- applies each transition before step 11 runs, and before the next band, deterministically
- lets the module publish every event once, at the end of the band

`EcologySuccessionTriggered` is still published, so D4 and the debug tools can see rejected and accepted triggers.

### Per-cell state

`SuccessionFields`: one `DynamicArrayC` per field, indexed by cell (SoA, same as DraoiHexWorldEcology and DraoiHexWorldWeather). Registered by `SuccessionSimulation::RegisterCellFields` under its own slot **`succession`** (not `ecology.*`); ecology adds that context to its `CompositeCellFields` when a resolver registers. So conditions read fields as `succession.pre_glacial_biome`, `succession.recovery_stage`, etc.

| Field | Type | Notes |
|-------|------|-------|
| `visual_state` | enum | `Normal` / `Stressed` / `Transitioning` / `PostTransition` |
| `transition_seasons_remaining` | uint8 | Cosmetic. 0 when not transitioning |
| `legacy_type` | enum | `None` / `Scorch` / `BareRoots` / `DryRiverbed` |
| `legacy_years_remaining` | uint16 | Marker countdown |
| `recovery_stage` | enum | `None` / `Seeding` / `Establishing` / `Complete` |
| `acceleration` | float | Recovery multiplier from dragons, 1.0 until S-4 |
| `last_transition` | packed | from, to, year. For the detail rows and history |
| `pre_glacial_biome` | BiomeIndex | Saved at glaciation, read at retreat; `kNoBiome` when unset |

Recovery counters live in DraoiHexWorldEcology's `succession_pressure` (ecology slot), not here. `last_transition` and the other fields feed the detail rows.

### Succession rule table (DraoiHexWorldEcologySuccession authors, DraoiHexWorldEcology evaluates)

**Content ownership:** DraoiHexWorldEcologySuccession owns the contents of `succession_rules.json` at `Cluiche/Assets/CoW/Global/Ecology/Succession/succession_rules.json` with envelope `cow.succession_rules`. DraoiHexWorldEcology ships an initial file translated from A3 TechnicalSpec §4 so ecology can be exercised before Succession exists. DraoiHexWorldEcology evaluates every rule through extended DiaRules (the file is a DiaRules `RuleSet` plus ecology's `from`, `to`, `source`, `direction` and `band`; the counter mechanism is the Dia spec `docs/specs/applications/dia/systems/diarules/counter-rules.md`) and provides the file schema (loaded as raw `Json::Value` through the package validator, fails loudly with health Failing); DraoiHexWorldEcologySuccession authors the conditions and increments. The rule format:

```json
{ "id": "grassland_drought_scrub", "from": "Biome.Grassland", "to": "Biome.Scrub", "source": "DROUGHT",
  "direction": "forward", "band": "Year",
  "conditions": {
    "op": "AND",
    "children": [
      {"op": ">", "slot": "ecology", "field": "drought_years", "value": 8},
      {"op": "<", "slot": "ecology", "field": "producer.grass", "value": 0.2},
      {"op": "<", "slot": "ecology", "field": "seed_bank", "value": 0.3}
    ]
  },
  "increment": 0.08, "decay": 0.04 }
```

Conditions are DiaCondition `ConditionExpr` (AND/OR/NOT) over ecology's `CompositeCellFields` with leaves `{op, slot, field, value}` and `slot.field` paths. Field names use node ids: `ecology.producer.grass`, `ecology.producer.tree`, `ecology.nutrient.soil`. Hydrology fields via slot `hydro` (`hydro.inundated_weeks`, `hydro.exposed_weeks`, `hydro.low_flow_weeks`, `hydro.glacier_weeks`, `hydro.glacier_free_weeks`); river cells `ecology.river_overlay` (registered by ecology), Ocean and Lake roles `biome.tag.water` (the live `biome` slot); protected cells `terrain.is_protected`; succession state `succession.pre_glacial_biome`. A rule naming a slot that is not registered (Hydrology or Succession absent) is **disabled** with one Warning and shown on the card; an unknown field in a registered slot, an unknown biome or any schema fault fails loudly (health Failing). Biome ids keep the `Biome.` prefix (`Biome.Grassland`, `Biome.Scrub`, `Biome.BurnedAshland`, etc.).

- **`direction: forward`:** degradation and fire. The counter decays when the conditions fail.
- **`band`:** any of Season, Year, Decade, Century. The three fire rules (`grassland_fire`, `scrub_fire`, `forest_fire`) run at **Season**, because `fire_intensity` decays fast; the stress and recovery rules run at Year; the hydrology rules at Decade, except `dry_riverbed_marker` at Year.
- **`direction: recovery`:** Scrub→Grassland, BurnedAshland→Grassland, DesertifiedPlain→Scrub, with source `RECOVERY`. The rule uses `decay: 0`, so stalled progress is kept (A3 §6, EdgeCase 2.1). DraoiHexWorldEcology multiplies its increment by the resolver's `GetRecoveryMultiplier(cell)` (the cell's `acceleration`).
- **The shipped rules** are one per staging-table transition. Each one is translated from the condition columns in A3 TechnicalSpec §4 and §6.1, with the default values from DraoiHexWorldEcologySuccession and DraoiHexWorldEcology TuningParameters:

| Rule | From → To | Source | Conditions (defaults, slot.field form) |
|------|-----------|--------|----------------------------------------|
| grassland_drought | Biome.Grassland → Biome.Scrub | DROUGHT | `ecology.drought_years > 8`, `ecology.producer.grass < 0.2`, `ecology.seed_bank < 0.3` |
| grassland_fire | Biome.Grassland → Biome.BurnedAshland | FIRE | `ecology.fire_intensity > 0.6` (Season; increment 1.0: immediate) |
| scrub_desert | Biome.Scrub → Biome.DesertifiedPlain | DROUGHT | `ecology.drought_years > 8`, `ecology.seed_bank < 0.1` |
| scrub_fire | Biome.Scrub → Biome.BurnedAshland | FIRE | `ecology.fire_intensity > 0.6` (Season) |
| forest_drought | Biome.TemperateForest → Biome.Scrub | DROUGHT | `ecology.producer.tree < 0.3`, `ecology.drought_years > 6` (Feature 1 checks A3 TechnicalSpec §4 and notes it if the GDD differs) |
| forest_fire | Biome.TemperateForest → Biome.BurnedAshland | FIRE | `ecology.fire_intensity > 0.7` (Season) |
| wetland_drying | Biome.Wetland → Biome.Grassland | DRYING | `ecology.water < 0.3` (increment = 1 / `wetland_dry_years`, decay 1.0) |
| tundra_cold | Biome.Tundra → Biome.Scrub | COLD | `ecology.temperature < 0.15`, `ecology.years_low_herbivore_inflow > 5` |
| rainforest_canopy | Biome.Rainforest → Biome.Scrub | DISEASE | `ecology.producer.tree < 0.4`, `ecology.disease_load > 0.6` |
| scrub_recovery | Biome.Scrub → Biome.Grassland | RECOVERY | `ecology.water >= 0.4`, `ecology.seed_bank >= 0.2`; increment 0.04 |
| ash_recovery | Biome.BurnedAshland → Biome.Grassland | RECOVERY | `ecology.water >= 0.35`, `ecology.years_since_fire >= 5`; increment 0.05 |
| desert_recovery | Biome.DesertifiedPlain → Biome.Scrub | RECOVERY | `ecology.seed_bank >= 0.1`, `ecology.water >= 0.5`; increment 0.005 |
| lake_inundation | land biomes (tag `land`) → Biome.Lake | INUNDATION | `hydro.inundated_weeks >= 104`, `NOT terrain.is_protected`. Clears `succession.pre_glacial_biome` (Decade, hydrology) |
| lakebed_to_wetland | Biome.Lake → Biome.Wetland | DRYING | `hydro.exposed_weeks >= 52` (Decade, hydrology) |
| dry_riverbed_marker | (no biome change, `to: none`) | DRYING | `ecology.river_overlay`, `hydro.low_flow_weeks >= 26`; sets the `DRY_RIVERBED` marker only, held 5 years while the riverbed stays dry (Year, hydrology) |
| glaciation_alpine | land → Biome.Alpine | COLD | `hydro.glacier_weeks >= 260`, `terrain.elevation >= 0.7`, `NOT biome.tag.water`, `succession.pre_glacial_biome == kNoBiome` (Decade, hydrology) |
| glaciation_tundra | land → Biome.Tundra | COLD | `hydro.glacier_weeks >= 260`, `terrain.elevation < 0.7`, `NOT biome.tag.water`, `succession.pre_glacial_biome == kNoBiome` (Decade, hydrology) |
| glacial_retreat | glaciated cell → `succession.pre_glacial_biome` | COLD | `hydro.glacier_free_weeks >= 260`, `succession.pre_glacial_biome != kNoBiome`, biome role `NOT` Lake (Decade, hydrology; bypasses staging) |

The table is **18 rules**: 12 stress/recovery rules plus 6 hydrology rules (inundation, exposed lakebed, dry riverbed marker, two glaciation rules, glacial retreat).

These numbers are starting values. They are tuned live in EcologyTestbed's Controlled mode, and saved through DraoiHexWorldEcology's tuning write-back.

**`SuccessionData` files (Feature 1).** Scalars (visual and recovery thresholds, marker settings, acceleration bonuses) are a DiaAttribute sidecar `Global/Ecology/Succession/succession_parameters.schema.json`, format `draoi.succession_params`. The staging and legacy tables are records in `Global/Ecology/Succession/succession_data.json` (envelope `cow.succession_data`), loaded as raw JSON through a package validator and failing loudly like the rule file.

**Tundra condition:** the GDD's "migration routes severed" isn't measurable. It becomes `years_low_herbivore_inflow`, a DraoiHexWorldEcology history field: the number of consecutive years in which herbivore migration into the cell was below `low_inflow_threshold`. This is a saved state field tracked per cell by DraoiHexWorldEcology, not read from the ledger.

**Note:** hydrology week counters (`inundated_weeks`, `exposed_weeks`, `low_flow_weeks`, `glacier_weeks`, `glacier_free_weeks`) are not yet exposed by DraoiHexWorldHydrology's `hydro` slot. Owner: DraoiHexWorldEcology Feature 1, first task (pre-approved, U4); until then the hydrology rules are disabled at load.

### Water and ice rules from DraoiHexWorldHydrology

DraoiHexWorldHydrology exposes its signals through the `hydro` slot of the composite cell fields (`HydrologyFieldContribution`, extended by DraoiHexWorldEcology Feature 1). Rules read them as ordinary cell fields, so DraoiHexWorldEcologySuccession authors them as ordinary rules and DraoiHexWorldEcology evaluates them. DraoiHexWorldHydrology never writes biome.

| Signal (from DraoiHexWorldHydrology) | Rule field | Rule (first-run default) | Notes |
|---|---|---|---|
| `inundatedWeeks` | `inundated_weeks` | Any land biome → Lake at `inundated_weeks >= 104` (2 years). Protected cells (corridor, crossing, Hearth, Nexus, world-throne) are skipped. **Clears `pre_glacial_biome`** | Source `INUNDATION` |
| `exposedWeeks` | `exposed_weeks` | Lake → Wetland at `exposed_weeks >= 52` (1 year) | DraoiHexWorldHydrology counts only on cells DraoiHexWorldEcologySuccession has as Lake. The existing wetland-drying rule can then take the cell to Grassland. Source `DRYING` |
| sustained low `riverFlow` | `low_flow_weeks` | River cell with `low_flow_weeks >= 26` sets the `DryRiverbed` legacy marker for 5 years, held while the riverbed stays dry | **Marker-only rule: `to: none`; checked at the Year band.** DraoiHexWorldEcologySuccession sets the marker and does not call `ApplyBiomeTransition`, so DraoiHexWorldEcology's other counters are not reset. No biome change; `river_overlay` is unchanged (DECISION-064/065). Source `DRYING`. **Frozen weeks neither count nor reset** `low_flow_weeks` (a frozen river is not a dry one) |
| `glacierWeeks` (glacier mass) | `glacier_weeks` | Glaciation at `glacier_weeks >= 260` (5 years), biome not Ocean or Lake, and not already glaciated (`pre_glacial_biome` unset, so it fires **once per ice age**): → Alpine if `elevation >= ALPINE_ELEVATION` (0.7), else Tundra. **No new biome.** DraoiHexWorldEcologySuccession saves `pre_glacial_biome` per cell. **A cell already at its target** (an Alpine cell at elevation >= 0.7, or a Tundra cell below it) only records `pre_glacial_biome` and has no biome change | Source `COLD` |
| `glacierFreeWeeks` (retreat) | `glacier_free_weeks` | Glaciated cell (`pre_glacial_biome` set), biome not Lake, with `glacier_free_weeks >= 260` (5 years) → the saved `pre_glacial_biome`, with a `BARE_ROOTS` legacy marker. Retreat bypasses staging and clears `pre_glacial_biome`. DraoiHexWorldHydrology counter: `glacierFreeWeeks` (`glacier_free_weeks`), which counts while glacier mass is below `GLACIER_BIOME_MIN` | Source `COLD`. Ocean and Lake never glaciate, so they never get `pre_glacial_biome` |

- **Thresholds (aligned to locked GDD 2026-11-17, CHANGE-048).** The numbers above are GDD A5's first-run defaults (DraoiHexWorldHydrology TechnicalSpec 14.4 and DraoiHexWorldHydrology TuningParameters: `lake_inundation_weeks` 104, `lakebed_exposed_weeks` 52, `glaciation_weeks` / `glacial_retreat_weeks` 260 / 260 (retreat compares with `glacier_free_weeks`), `ALPINE_ELEVATION` 0.7; the 26-week dry riverbed is from 14.4). They go in the shipped rule file and `succession_parameters`. The glacier-mass floor that starts `glacier_weeks` is DraoiHexWorldHydrology's (`GLACIER_BIOME_MIN`), not DraoiHexWorldEcologySuccession's. DraoiHexWorldHydrology's counter names in Cluiche are `inundatedWeeks`, `exposedWeeks`, `lowFlowWeeks`, `glacierWeeks`, `glacierFreeWeeks`.
- **`pre_glacial_biome`** is a new saved DraoiHexWorldEcologySuccession field per cell (written at glaciation, read at retreat). It is saved as a record inside ecology's `cow.ecology` participant.
- **Bands.** Five of the six rules are checked at the **Decade band** (GDD CH-A5-07: a cell can sit under water for up to about 10 years before it officially becomes Lake; StrategicMapTestbed shows inundation live, so only the biome lags). The dry riverbed marker rule is checked at the **Year band** (GDD A3 §10b, CHANGE-050). They read DraoiHexWorldHydrology's weekly counters at the band.
- **Rule sources:** `INUNDATION` joins `DROUGHT`, `FIRE`, `OVERGRAZE`, `DISEASE`, `DRYING` and `COLD` (aligned to locked GDD 2026-11-17, CHANGE-048; the earlier `FLOOD` and `THAW` are dropped); the recovery rules use `RECOVERY`. Exposed lakebed and dry riverbed use `DRYING`; glaciation and retreat use `COLD`. The HexWorldInspector `source` enum grows by `INUNDATION` and `RECOVERY`.
- **Guards (GDD A3 TechnicalSpec 10b, EdgeCaseMatrix):** inundation → Lake clears `pre_glacial_biome`, so a retreat can never turn a lake back into land. Any other transition keeps the record. Glaciation fires once per ice age because it requires `pre_glacial_biome` unset. A cell already at its glaciation target only records its old biome.
- **Dry riverbed marker duration.** The marker-only rule's marker lasts 5 years and is refreshed at each Year check where low flow still holds, so it stays while the riverbed is dry and expires 5 years after. (The 20 to 100 year `DryRiverbed` ranges in the legacy table belong to biome transitions, not to this rule.)
- **Staging table changes** are listed under the table below.
- **Without DraoiHexWorldHydrology** (EcologyTestbed Controlled mode, tests) these fields read 0, so none of these rules fire. Existing rules are unchanged.

### Resolution (DraoiHexWorldEcology step 10)

`Resolve(triggers, sim, out)` handles the band's triggers in cell-index order. A trigger is `Trigger{cell, ruleId, to, source}`; sources are the rule sources plus `RECOVERY` and `FORCED` (the debug transition). Resolution runs at every band that has triggers (Season, Year, Decade, Century), not only Year. After the band's transitions ecology calls `OnCommit()`, where the resolver finishes its per-band state.

1. **Duplicates:** if the cell already transitioned this band, or is `Transitioning`, the trigger is discarded (EdgeCase 1.2).
2. **Staging check** against the table below. A rejected trigger is logged and published as rejected. Retreat (`glacial_retreat`) bypasses this check. Its counter is **not** reset, so pressure stays (EdgeCase 1.1). Near-floor biomes always reject (EdgeCase 4.1, 4.2).
3. **Apply:** `sim.ApplyBiomeTransition(cell, to, legacy.deltas)`. DraoiHexWorldEcology sets the biome, applies and clamps the deltas, and resets **all** of that cell's counters, forward and recovery (EdgeCase 3.1, 3.2).
4. **DraoiHexWorldEcologySuccession state:**
   - `visual_state = Transitioning`, with `transition_seasons_remaining = transition_animation_seasons` (2)
   - the legacy marker and its years are set
   - `recovery_stage = Complete` for a recovery transition, `None` for a forward one
   - `acceleration = 1.0`
5. **Output:** a `BiomeTransitionComplete{cell, from, to, nexus_node, hearth_site}` record. `EcologyModule` publishes it.

**Events** (hand-written POD messages in `Cluiche/CoW/World/Ecology/Succession/SuccessionMessages.h`, no `.diagamemessages` file exists): `BiomeTransitionComplete`, `BiomeRecoveryProgressed`, published through `EcologyModule` at the end of the band from resolver output (Feature 4). `EcologySuccessionTriggered` (every trigger, accepted or not) is published by `EcologyModule`. Each is its own bus type; they fit under `Bus::kMaxTypes` 64 (Dia, raised from 32 and approved 2026-12-18; owner Ecology Feature 7).

**Sites.** `Initialise` takes an optional `SuccessionSites` (the nexus and hearth flags per cell, which have no other source). Feature 4 fills it from a CoW `WorldGenerationModule` site accessor (World Generation's `SiteSet`, `Draoi/HexWorld/DraoiHexWorld/Sites.h`); with none, the flags are false and `BiomeTransitionComplete` carries no site.

Recovery transitions are resolved the same way. They arrive as triggers from recovery rules.

**Staging table** (A3 TechnicalSpec §4.1; v1). Anything not listed is rejected.

| From | Valid targets |
|------|---------------|
| Grassland | Scrub, BurnedAshland |
| Scrub | DesertifiedPlain, BurnedAshland, Grassland (recovery) |
| TemperateForest | Scrub, BurnedAshland |
| Wetland | Grassland |
| Tundra | Scrub |
| Rainforest | Scrub |
| BurnedAshland | Grassland (recovery) |
| DesertifiedPlain | Scrub (recovery) |
| Lake | Wetland (exposed lakebed); the existing wetland-drying rule can then take it to Grassland |
| Land biomes that can flood | Lake (sustained inundation). Every land biome qualifies except protected cells (GDD A5 14.4) |
| Any `land` biome (glaciation) | Alpine (elevation >= 0.7) or Tundra, by elevation. Retreat returns to `pre_glacial_biome` and bypasses staging |
| Desert, Volcanic, Ocean | none (near-floor or water) |

Alpine was in the "none" row. Glaciation makes it a possible target from any land biome, and retreat a possible source; Alpine otherwise stays near-floor. The GDD A3 documents do not carry the hydrology staging rows; Feature 1 writes them into `succession_data.json`.

### Legacy: one-shot deltas plus a timed marker

At transition, DraoiHexWorldEcologySuccession hands DraoiHexWorldEcology the pair's deltas, which **apply once**. DraoiHexWorldEcology's own processes then recover them: ash decays, soil depth rebuilds slowly, and seed drift refills the seed bank.

The legacy **marker** (type and years) is presentation and history only. It drives the visuals, D4 and the detail rows, and expiring it undoes nothing. DraoiHexWorldEcology has no `RemoveLegacy`.

| From → To | Marker | Years (range) | Deltas |
|-----------|--------|---------------|--------|
| Grassland → Scrub | BareRoots | 5–10 | `soil_depth -0.10`, `seed_bank -0.10` |
| TemperateForest → Scrub | BareRoots | 10–20 | `soil_depth -0.15`, `producer.tree = 0` |
| TemperateForest → BurnedAshland | Scorch | 20–50 | `ash +0.6`, `nutrient.soil +0.2` |
| Grassland → BurnedAshland | Scorch | 5–15 | `ash +0.4`, `nutrient.soil +0.15` |
| Scrub → BurnedAshland | Scorch | 5–15 | `ash +0.4`, `nutrient.soil +0.15` |
| Scrub → DesertifiedPlain | DryRiverbed | 20–100 | `water_gradient -0.2`, `seed_bank = 0` |
| Wetland → Grassland | DryRiverbed | 10–30 | `producer.aquatic = 0` (`river_overlay` unchanged) |
| Lake → Wetland | none | — | none; the role-change re-initialisation does the work |
| Land → Lake | none | — | none; the role-change re-initialisation does the work |
| BurnedAshland → Grassland | Scorch (fading) | 5–15 | none (ash and fertility already decaying in DraoiHexWorldEcology) |
| Scrub → Grassland, DesertifiedPlain → Scrub | none | — | none |

The Scrub → BurnedAshland row was missing from the GDD table, so DraoiHexWorldEcologySuccession uses the Grassland → BurnedAshland values for it.

**Marker years** are picked inside each range by a hash of `(world seed, cell, transition year)`. This is deterministic and uses no RNG stream: DraoiHexWorldEcologySuccession has none (F-2's eight streams don't include it), and it doesn't need one.

### Year and Season ticks

- **`OnYear(view, out)`:**
  - Visual state: `Stressed` if `GetSuccessionProgress(cell)` (highest forward counter) ≥ `stressed_visual_threshold` (0.5); otherwise `Normal`, unless the cell is transitioning or has a marker.
  - Recovery stage: when a recovery counter first crosses `recovery_stage_1_threshold` (0.3), the stage becomes `Seeding`. At `recovery_stage_2_threshold` (0.7) it becomes `Establishing`. Each change adds a `BiomeRecoveryProgressed{cell, stage}` record to `out`.
  - Legacy markers count down. At 0 the marker clears and the visual state returns to `Normal`.
  - Acceleration is cleared where no qualifying dragon refreshed it this year (EdgeCase 2.2). This is a no-op until S-4.
- **`OnSeason()`:** `transition_seasons_remaining` counts down. At 0 the visual state becomes `PostTransition`, or `Normal` if there is no marker.

### Dragon acceleration (interface only)

`SetAcceleration(cell, archetype)` is called by B1/B2 from S-4.

- **Bonuses:** Verdant ×1.8 on Scrub, Verdant ×1.5 on BurnedAshland, Farmer ×1.6 on Scrub.
- **Condition:** a bonus only applies while the recovery rule's conditions hold (A3 §6.3: "nothing to accelerate").
- **Expiry:** it lapses at the next Year tick unless refreshed.

Until S-4, `acceleration` is 1.0. `cow.succession.accelerate` sets it by hand for testing.

### Natural fire (DraoiHexWorldEcology Feature 4)

Without dragons, nothing in DraoiHexWorldEcology starts a fire, so Burned/Ashland could never emerge in EcologyTestbed. **DraoiHexWorldEcology gained seeded natural ignition** in its Season band:

- **Chance per cell:** `p = base_ignition × drought_stress_fit × fuel × temperature_fit`, where fuel = biomass of `fuel`-tagged producer nodes.
- **RNG:** draws use the DraoiHexWorldEcology ecology stream in cell-index order.
- **After ignition:** the fire spreads with the existing `fire_spread_rate`, burns fuel biomass into ash, and sets `fire_intensity`, which is what DraoiHexWorldEcologySuccession's fire rules read.
- **Debug:** `cow.ecology.ignite` starts a fire by hand.

This is new GDD content for fold-back (deviation 7).

### Save/load

Succession's state is saved by ecology's save participant, using the World-Sim Kit codec (`Cluiche/CoW/World/WorldStep/WorldSimSaveCodec.h`) on top of the DraoiHexWorld codec:

- Succession's per-cell state (`pre_glacial_biome` included) is extra records in ecology's **`cow.ecology`** participant (format `draoi.ecology_state`), as Layer 2's are. There is no `SuccessionSaveParticipant`. There is no separate participant or format id: Succession has no stage of its own and steps inside ecology's, so one participant keeps the save atomic. Ecology's `GetVersion()` + `SaveRegistry::RegisterMigration` cover it; a load with Succession records but no `SuccessionModule` fails `Validate`.
- Every `SuccessionFields` field is a `SavedField`. Biomes go through the biome palette.
- The recovery counters live in DraoiHexWorldEcology's `succession_pressure`, so DraoiHexWorldEcology's save covers them. Rules and tuning reload from data.
- A save, continue, load, continue sequence must be bit-identical.

### Debug and tools

`SuccessionDebugDomain` (SimPU, hosted by EcologyTestbed) follows the DraoiHexWorldEcology pattern: commands first, and the panel calls them. Commands register through the kit's `CoW::Debug::SimCommandSet` on `SimQueryHostModule`: mandatory `SimHelpInfo` description (≤ 256 chars), category `"succession"`, owner `"SuccessionModule"`, JSON-object arguments (≤ 16 `ValueParam`s). The SimPU name cap is 192.

- **Commands:** `cow.succession.inspect`, `cow.succession.transition` (forced, still checked against staging), `cow.succession.accelerate`, `cow.succession.rejections`. The rule file reloads with ecology's `cow.ecology.records {action: reload}` (no separate command).
- **Layers** (DiaCellLayers, `CellLayerRegistry::Register(CellLayerDesc)`, pull `read` + `version()`, schema keys `cow.succession.layers/<field>`):
  - `succession.visual_state` (Category: Normal / Stressed / Transitioning / Post-transition)
  - `succession.recovery_stage` (Category: none / Seeding / Establishing / Complete)
  - `succession.legacy_marker` (Float: marker years left)
  - Succession progress is DraoiHexWorldEcology's `ecology.succession_progress` layer.
  - Cells rejected by staging this band as a layer.
- **Detail rows** (`CellDetailRegistry`; DiaCellLayers owns the inspector and selection): the cell's biome history (`last_transition`), every rule's counter and which conditions pass, the marker and years left, the recovery stage, and acceleration.
- **Instrumentation:** `DIA_PROFILE_SCOPE` for Resolve, OnYear and OnSeason. Metrics: transitions per band by pair, rejections, cells per visual state. Health is Failing when the rule table references an unknown biome or field or has any schema fault, as in ecology; a rule disabled for an absent slot is a Warning only.
- **Logging:** on the `ECO` channel (shares DraoiHexWorldEcology's channel): rejected transitions (staging violation, cell, from, to, source) at Info; accepted transitions at Info; recovery stage changes at Info; rule-table validation errors at Error.

## Public Interfaces

```cpp
namespace Draoi::HexWorld::Ecology {
    // Succession mechanism (declared in DraoiHexWorldEcology package)
    struct Trigger { uint32_t cell; Dia::Core::StringCRC ruleId; BiomeIndex to; TriggerSource source; };  // sources incl. Recovery, Forced

    class ISuccessionResolver {
    public:
        virtual ~ISuccessionResolver() = default;
        virtual void Resolve(const TriggerList& triggers, EcologySimulation& sim, SuccessionOutput& out) = 0;   // step 10
        virtual void OnYear(const EcologyView& view, SuccessionOutput& out) = 0;
        virtual void OnSeason() = 0;
        virtual void OnCommit() {}                                                   // after the band's transitions
        virtual void RegisterCellFields(CompositeCellFields& fields) {}              // default no-op
        virtual float GetRecoveryMultiplier(uint32_t cell) const = 0;
    };
}

namespace Draoi::HexWorld::Ecology::Succession {
    // Pure sim resolver (DraoiHexWorldEcologySuccession package)
    class SuccessionSimulation final : public Draoi::HexWorld::Ecology::ISuccessionResolver {
    public:
        bool Initialise(uint32_t cellCount, const SuccessionData& data, uint64_t worldSeed,
                        const SuccessionSites* sites = nullptr);                     // nexus/hearth flags; optional
        void Resolve(const TriggerList& triggers, EcologySimulation& sim, SuccessionOutput& out) override;
        void OnYear(const EcologyView& view, SuccessionOutput& out) override;
        void OnSeason() override;
        void OnCommit() override;
        float GetRecoveryMultiplier(uint32_t cell) const override;
        void SetAcceleration(uint32_t cell, Dia::Core::StringCRC archetype, bool active);   // B1/B2, S-4
        bool IsValidTransition(BiomeIndex from, BiomeIndex to) const;
        SuccessionView GetView() const;
        void RestoreState(const SuccessionFields& fields);
        void RegisterCellFields(CompositeCellFields& fields) override;      // slot `succession`
    };

    struct SuccessionSites { /* per-cell nexus and hearth flags */ };

    struct SuccessionData { /* staging table, legacy table, visual/recovery params, acceleration bonuses */ };
    bool LoadSuccessionData(const Json::Value& records, const Dia::Attribute::ParameterFile& params, SuccessionData& out);
}

namespace CoW::Ecology {
    // CoW adapter
    class SuccessionModule : public Dia::ApplicationFlow::SimModule {
    public:
        const Draoi::HexWorld::Ecology::Succession::SuccessionSimulation& GetSimulation() const;
    };
}
```

`ISuccessionResolver` is declared in DraoiHexWorldEcology (`Draoi/HexWorld/DraoiHexWorldEcology/`), so DraoiHexWorldEcology has no dependency on DraoiHexWorldEcologySuccession. `SuccessionOutput` holds the transition, rejection and recovery-progress records, and `EcologyModule` publishes them at the end of the band. The messages `BiomeTransitionComplete` and `BiomeRecoveryProgressed` are hand-written structs in `Cluiche/CoW/World/Ecology/Succession/SuccessionMessages.h`. DraoiHexWorldWeather already subscribes to `BiomeTransitionComplete`.

## Resolved Design Decisions

1. **Placement: CoW-Shared → Draoi package + CoW adapter (2026-11-21, 2026-12-14).** The succession **mechanism** (rule schema, evaluation, counters, triggers, `ISuccessionResolver` seam, `ApplyBiomeTransition`) moved into the `DraoiHexWorldEcology` package when the Draoi layer was added. The **resolver** (transition decisions, legacy, recovery stages, glaciation memory, markers) is its own Draoi package `DraoiHexWorldEcologySuccession` depending on Ecology. CoW wiring (commands, debug domain, save, events) is in `Cluiche/CoW/World/Ecology/Succession/`, not `Cluiche/CoW/Shared/Succession/` or `Cluiche/CoW/Modules/`. The two-package split keeps the mechanism always available (ecology can run before Succession exists) and the resolver optional.

2. **Biomes: enum → registry `BiomeIndex` (2026-11-18, world-sim review item 4).** The shared 13-value `Biome` enum in `TerrainEnums.h` (with `BiomeFromId`, `IsGeneratedBiome`) was replaced by World Generation's data `BiomeRegistry`, `BiomeIndex`, roles and tags. Biome ids keep the `Biome.` prefix (`Biome.Grassland`, `Biome.Scrub`, `Biome.BurnedAshland`, `Biome.Lake`, `Biome.Alpine`, `Biome.Tundra`, etc.). The staging table uses registry ids; "any land biome" uses `fromTag: land` (item 2).

3. **Conditions: flat AND-list → `ConditionExpr` (2026-11-18, world-sim review item 1).** Rule conditions changed from flat `[{field, op, value}]` AND-lists to DiaCondition `ConditionExpr` (AND/OR/NOT) over `WorldCellFields` with leaves `{op, slot, field, value}` and `slot.field` paths: `ecology.producer.grass`, `ecology.drought_years`, `hydro.inundated_weeks`, `terrain.elevation`, `succession.pre_glacial_biome`. Load validation uses `ConditionExpr::Validate(const IConditionContext&)`.

4. **Node ids in conditions and legacy (2026-11-18, ecology expansion amendment).** DraoiHexWorldEcology's producers, detritus and nutrients became flow-graph nodes, so rule conditions and legacy deltas name **node ids**: `grass` → `ecology.producer.grass`, `tree` → `ecology.producer.tree`, `soil_fertility` → `ecology.nutrient.soil`. The shipped `succession_rules.json` was rewritten to match.

5. **Rule count 17 → 18 (2026-11-18, Spec-6 resolution 1).** Glaciation's elevation-dependent target (Alpine if `elevation >= 0.7`, else Tundra) became **two rules with elevation conditions**: `glaciation_alpine` and `glaciation_tundra`. The table has 18 rules: 12 stress/recovery rules plus 6 hydrology rules.

6. **Hydrology rules added (2026-11-17, DraoiHexWorldHydrology amendment).** Six hydrology rules join the 12 stress/recovery rules: `lake_inundation` (land → Lake, sustained flooding), `lakebed_to_wetland` (Lake → Wetland, sustained exposure), `dry_riverbed_marker` (marker-only `to: none` rule, sustained low river flow), `glaciation_alpine`, `glaciation_tundra`, and `glacial_retreat` (glaciated cell → `succession.pre_glacial_biome`). New source `INUNDATION` joins DROUGHT, FIRE, OVERGRAZE, DISEASE, DRYING, COLD. Decade band, except the marker-only `dry_riverbed_marker` at Year (resolved decision 24). Lake now transitions both ways with land; Ocean keeps no transitions.

7. **Succession state slot (2026-12-14).** Succession's per-cell state (`pre_glacial_biome`, legacy markers, recovery stage, visual state, acceleration) is registered under its own `succession` slot (registered by `SuccessionSimulation`), not `ecology.*`. Conditions read `succession.pre_glacial_biome`, ecology counters read `ecology.succession_pressure`.

8. **Events: codegen → hand-written POD (2026-12-14, Hydrology readiness decision 11).** Succession events (`BiomeTransitionComplete`, `BiomeRecoveryProgressed`) are hand-written POD structs in `Cluiche/CoW/World/Ecology/Succession/SuccessionMessages.h`, not declared in `cow_worldsim.diagamemessages`. Names stay `BiomeTransitionComplete` and `BiomeRecoveryProgressed`: DraoiHexWorldWeather and DraoiHexWorldHydrology already subscribe to `BiomeTransitionComplete` in their specs, so renaming it would only churn a live contract (decided 2026-12-14). `EcologySuccessionTriggered` is published by `EcologyModule`.

9. **Format ids `cow.*` → `draoi.*` (2026-11-18, world-sim review item 5).** Succession's state rides ecology's `cow.ecology` participant and `draoi.ecology_state` format (decided 2026-12-14; a separate `cow.succession` participant was rejected because Succession has no stage and the save must stay atomic). Envelope `cow.succession_rules` unchanged (CoW content). Layer schema keys `cow.succession.layers/<field>`.

10. **Lake ↔ land re-initialization (2026-12-14, Open Question 3 → ecology spec).** When a cell's biome role changes (land ↔ water), `ApplyBiomeTransition` re-initializes the cell for its new habitat (land producers cleared when → Lake, aquatic producers cleared when → land, soil and nutrients kept). This is DraoiHexWorldEcology's `ApplyBiomeTransition` "Role change (land ↔ water)" rule.

11. **Fire fuel: grass+shrub+tree → `fuel`-tagged producers (2026-11-18, ecology expansion).** Natural ignition fuel = biomass of `fuel`-tagged producer nodes, not "grass + shrub + tree". Biome `fuel` tag means "has a fire-succession rule", never gates ignition.

12. **Protected cells: separate flags → `terrain.is_protected` (2026-11-18, Spec-6 resolution 2).** "not protected" reads `terrain.is_protected`, a single field covering all protected cells (corridor sites, Pass, RiverCrossesBarrier, Hearth, Nexus, world-throne). No separate per-flag fields.

13. **Tundra condition: "migration routes severed" → `years_low_herbivore_inflow` (original spec).** The GDD's "migration routes severed" isn't measurable. It became `ecology.years_low_herbivore_inflow`, a DraoiHexWorldEcology history field: consecutive years with herbivore inflow below `low_inflow_threshold`.

14. **Legacy deltas: persisting → one-shot (original spec).** Legacy deltas apply once at transition; the marker duration is cosmetic (visuals, history, D4). Removing the marker undoes nothing. `RemoveLegacy` was removed.

15. **Marker years: RNG → deterministic hash (original spec).** Marker years are picked from a hash of `(world seed, cell, transition year)` within each legacy table range, using no RNG stream.

16. **Recovery counters: `SuccessionFields` → ecology rules (original spec).** Recovery counters are recovery rules in `succession_rules.json` (`direction: recovery`, `decay: 0`) evaluated by DraoiHexWorldEcology. `SuccessionFields` has no `recovery_counter`. Stalled progress is kept.

17. **Synchronous resolver (original spec).** DraoiHexWorldEcologySuccession resolves inside DraoiHexWorldEcology's step 10, synchronously, through `ISuccessionResolver`. It doesn't wait for a bus event. `EcologySuccessionTriggered` is still published, as an observable event.

18. **Natural ignition added to DraoiHexWorldEcology (original spec).** DraoiHexWorldEcology gained seeded natural ignition at the Season band so fire can emerge without dragons: `p = base_ignition × drought_stress_fit × fuel × temperature_fit`, plus the `cow.ecology.ignite` command.

19. **Rule conditions and fields (2026-12-18, readiness audit U1, S1, S7, S8, S12).** Conditions read ecology's `CompositeCellFields`, not one shared `WorldCellFields` (a rule naming an unregistered slot is disabled with a Warning). Biome ids are `Biome.Alpine` and `Biome.Tundra` (`AlpineMountain` and `TundraBoreal` never existed); `forest_drought` reads `ecology.drought_years > 6` (`drought_stress` is a [0, 1] transient); river cells read `ecology.river_overlay` and the water roles `biome.tag.water`; hydrology signals come from the `hydro` slot, not `HydrologySnapshot`; the recovery rules get source `RECOVERY`.

20. **Staging, counts and data files (2026-12-18, S3 to S6, S9, S10, S13, S14).** Event name `EcologySuccessionTriggered` (was `BiomeSuccessionTriggered`); six hydrology rules, `glacier_free_weeks` for retreat; save records live inside `cow.ecology` (no `SuccessionSaveParticipant`); staging allows glaciation from any `land` biome and retreat bypasses staging; health is Failing, not Degraded, on a bad rule table; `SuccessionData` comes from a `draoi.succession_params` sidecar plus `succession_data.json` records (`cow.succession_data`); Lake to land and land to Lake legacy rows are "none", the role-change re-initialisation does the work.

21. **Placement and wording (2026-12-18, S2, S11, S15, S16, A12, A15, A16).** Succession is a Draoi package plus CoW adapter (not "pure CoW-Shared"); `SuccessionSimulation::RegisterCellFields` registers the `succession` slot and ecology adds it to its composite; debug uses `CellDetailRegistry` detail rows (DiaCellLayers owns the inspector); the old "amendments 1 to 4" references became ecology feature numbers (mechanism Ecology F5, ignition and inflow history Ecology F4, hydro fill Ecology F7); `OnYear(view, out)` is the signature; the "before step 12" claim is removed because step 12 is a declared no-op; Feature 4 publishes `BiomeTransitionComplete` and `BiomeRecoveryProgressed` through `EcologyModule` and wires the Weather and Hydrology subscribers.

22. **Counters hand-built on DiaCondition → extended DiaRules (2026-12-18, U6).** The rule file is a DiaRules `RuleSet` plus ecology's `from`, `to`, `source`, `direction` and `band`; per-rule `on_fail` and per-instance counter state come from the Dia spec `diarules/counter-rules.md`, which ecology Feature 5 evaluates through. Ecology holds no hand-built counter loop.
23. **Rule bands: Year, Decade only → Season to Century (2026-12-18, R2).** The fire rules need `band: Season` (`fire_intensity` decays fast) and Feature 5 once rejected it; any band Season to Century is valid, and the three fire rules run at Season.
24. **Dry riverbed marker: Decade, long marker → Year, 5 years held while dry (2026-12-18, R6).** The marker-only rule is checked at the Year band; the marker lasts 5 years and is refreshed while the riverbed stays dry (GDD A3 §10b, CHANGE-050). It no longer reuses the 20 to 100 year `legacy_dry_riverbed_years` range.
25. **Resolver seam additions (2026-12-18, R5).** `ISuccessionResolver` gained `OnCommit()` and `RegisterCellFields(CompositeCellFields&)` (default no-op); triggers carry `ruleId` (`Trigger{cell, ruleId, to, source}`); sources include `RECOVERY` and `FORCED`. The slot registration and `OnCommit` replace "ecology adds the context itself".
26. **Nexus and hearth flags → `SuccessionSites` (2026-12-18, R10).** The flags had no source. `Initialise` takes an optional `SuccessionSites`; Feature 4 fills it from a CoW `WorldGenerationModule` site accessor.
27. **Engine limit and breeding cadence (2026-12-18, U7, U5).** Succession events fit under `Bus::kMaxTypes` 64 (Dia, approved), not a single envelope type. Ecology's steps 5 to 7 now run every Season (GDD deviation, folded back through the GDD session), so the stress counters fed by populations update each Season; the rules still evaluate at their own bands.

## Features

| # | Feature | Description | Spec | Status |
|---|---------|-------------|------|--------|
| 1 | Succession Data & Rules | `SuccessionData` (staging, legacy, visual/recovery params, bonuses; `succession_data.json` and the `draoi.succession_params` sidecar) load and validate; the shipped `succession_rules.json` (a DiaRules `RuleSet` plus ecology's fields; 18 rules: the 12 stress and recovery rules plus the 6 hydrology rules `lake_inundation`, `lakebed_to_wetland`, `dry_riverbed_marker`, `glaciation_alpine`, `glaciation_tundra`, `glacial_retreat`; ids are Cluiche's); rule-table validation via `ConditionExpr::Validate` over the composite cell fields; the `succession_rules.json` sidecar checks. Pure logic, TDD | [succession-data.md](succession-data.md) | Approved (2026-12-18) |
| 2 | Resolver | `SuccessionSimulation::Resolve`: duplicates, staging, `ApplyBiomeTransition`, legacy deltas, marker years by hash, output records; EdgeCase 1.1–4.2 as tests. Needs the DraoiHexWorldEcology seam (Ecology F5). Pure logic, TDD | [succession-resolver.md](succession-resolver.md) | Approved (2026-12-18) |
| 3 | Year/Season Ticks & Recovery | `OnYear` (visual state, recovery stages, marker countdown, acceleration lapse), `OnSeason`, `GetRecoveryMultiplier`, `SetAcceleration`; asymmetry test (degrade about 35 years vs recover 200–400 years at default tuning, A3 §2.3). Pure logic, TDD | [succession-ticks-and-recovery.md](succession-ticks-and-recovery.md) | Approved (2026-12-18) |
| 4 | SuccessionModule & Save | SimModule wiring, resolver registration via `ModuleRef`, message structs, save records inside `cow.ecology` and round-trip, module instance in the stage manifests, the `SuccessionSites` fill from a CoW `WorldGenerationModule` site accessor; publishes `BiomeTransitionComplete` / `BiomeRecoveryProgressed` via `EcologyModule` and wires the Weather (`WeatherStage::QueueBiomeChange`) and Hydrology biome-edit subscribers | [succession-module-and-save.md](succession-module-and-save.md) | Approved (2026-12-18) |
| 5 | Succession Debug | `SuccessionDebugDomain`: commands, overlays, detail rows, metrics, health. Included in the DraoiHexWorldEcology/EcologyTestbed HTML mockup | [succession-debug.md](succession-debug.md) | Approved (2026-12-18) |

**Build order:** Dia curve-kind and DiaRules counter-rules before F1/F5 (the ecology features that need them), then 1 → 2 → 3 → 4 → 5. Features 2 and 3 need DraoiHexWorldEcology Features 1–5 (the mechanism is Ecology F5; natural ignition and the inflow history are Ecology F4). The hydrology rules read the `hydro` slot week counters, which DraoiHexWorldEcology Feature 1 adds to Hydrology's slot (pre-approved, U4); the hydro fill is Ecology F7. The existing 12 rules do not wait for either.

## Binding Decisions

| ID | Decision | How it applies |
|----|----------|----------------|
| PD-001 | StringCRC for ids | Rule, archetype and legacy ids; biomes are `BiomeIndex` from the registry |
| PD-002 | ProcessingUnit/Phase/Module architecture | `SuccessionModule` is a SimModule on SimPU. The resolver is registered through `ModuleRef`, with no singletons |
| PD-004 | No STL containers in public APIs | `SuccessionFields` and outputs use `DynamicArrayC` |
| PD-011–PD-014 | Draoi layer | Succession mechanism in `DraoiHexWorldEcology` package, resolver in `DraoiHexWorldEcologySuccession` package (pure sim, no modules or wiring), CoW adapter in CoW |
| AD-003 | GDD owns design intent | Deviations are listed below for the GDD session |
| AD-005 | One stage per testbed | DraoiHexWorldEcologySuccession owns no stage. EcologyTestbed hosts it |

## Deviations from GDD A3

For the GDD session to fold back (CHANGE-036, CHANGE-048 folded):

1. **DraoiHexWorldEcologySuccession resolves synchronously inside DraoiHexWorldEcology's step 10**, through `ISuccessionResolver`. It doesn't wait for the event on the bus. `EcologySuccessionTriggered` is still published as an observable event.
2. **Recovery counters are recovery rules in `succession_rules.json`** (`direction: recovery`, decay 0). DraoiHexWorldEcology evaluates them and DraoiHexWorldEcologySuccession supplies a multiplier. No separate `recovery_counter` field.
3. **Legacy deltas apply once.** The legacy duration is a marker for visuals, history and D4, and removing it undoes nothing. This replaces "Persists for duration, then removed" (TechnicalSpec §5).
4. **Marker years are picked from a deterministic hash** within each table range.
5. **Added legacy row:** Scrub → BurnedAshland (Scorch, 5–15 years), which the table had left out.
6. **Tundra's "migration routes severed"** becomes `ecology.years_low_herbivore_inflow > 5`.
7. **Natural ignition is added to DraoiHexWorldEcology.** Fire can now emerge without dragons.
8. **Lake now transitions both ways with land** (land → Lake on sustained inundation, Lake → Wetland on sustained exposure; GDD A5 14.4, CHANGE-048). Ocean keeps no transitions (near-floor).
9. **DraoiHexWorldHydrology water and ice rules:** inundation, exposed lakebed, dry riverbed (marker-only `to: none`), and glacier rules (two rules: `glaciation_alpine`, `glaciation_tundra`, plus `glacial_retreat`). New source `INUNDATION`. First-run thresholds are fixed (104 / 52 / 26 / 260 weeks, all at the Decade band; GDD A5 TechnicalSpec 14.4, CHANGE-048). Glaciated cells use existing biomes and `succession.pre_glacial_biome` is saved. River courses stay static (DECISION-064/065).
10. **GeographyAndRegions Part 6 lists Grassland → Forest Edge and Forest → Grassland.** DraoiHexWorldEcologySuccession v1 excludes both: Forest Edge isn't a biome id, and Forest → Grassland isn't in the staging table. GeographyAndRegions should note them as post-v1.
11. **Data-driven conditions and biomes.** Conditions are `ConditionExpr` over `WorldCellFields`, not hard-coded checks. Biomes are `BiomeRegistry` ids, not an enum. The food web is a data flow graph with node ids (ecology deviation 20).
12. **Ecology breeds, starves and hunts every Season** (ecology deviation 24, readiness audit U5), not once per Year. Succession rules are unaffected in shape; fold back through the GDD session.

## Dependencies

**Requires:**
- **DraoiHexWorldEcology**, Features 1–5 (the `ISuccessionResolver` seam, rule evaluation, `ApplyBiomeTransition`, `CompositeCellFields`, natural ignition, `years_low_herbivore_inflow`).
- **DraoiHexWorldHydrology** (Done; soft at run time): `inundatedWeeks`, `exposedWeeks`, `lowFlowWeeks`, `glacierWeeks`, `glacierFreeWeeks` exposed through the `hydro` slot (extended by Ecology Feature 1). Without them the water and ice rules never fire (the other 12 rules work).
- DraoiHexWorld core (`WorldCellFields`, `HexWorldSaveCodec`, `BiomeRegistry`), World-Sim Kit (CoW): `WorldStepStageBase` (Succession runs inside `EcologyStage`), `WorldSimSaveCodec`, `SimCommandSet`, `WorldStepModule`.
- DiaCondition, DiaAttribute (`ParameterFile`), DiaMaths, DiaCore, DiaCellLayers, DiaCellHistory, DiaValueSchema, `SimQueryHostModule`, DiaSaveGame, GameSpeedController, DiaMessageBus.

**Pending approval (Dia specs, reached through ecology):**
- **Dia counter-rules spec** (`docs/specs/applications/dia/systems/diarules/counter-rules.md`): per-rule `on_fail` and per-instance counter state in DiaRules; the rule file is a `RuleSet`. Needed by Ecology Feature 5.
- **Dia curve-kind spec** (`docs/specs/applications/dia/systems/diaattribute/curve-kind.md`): `AttributeKind::Curve`, which the `draoi.succession_params` sidecar may use for curves and ecology Feature 1 needs.

**Engine limit edits, user-approved 2026-12-18 (U7), owned by ecology:** `Bus::kMaxTypes` 32 → 64 (Dia; Ecology Feature 7), `WorldCellFields::kMaxFields` 128 → 256 (Draoi core; Ecology Feature 2), `%.9g` float writer in `HexWorldSaveCodec` (Draoi core; Ecology Feature 8).

**Required by:** DraoiHexWorldEcology (resolver, optional), DraoiHexWorldWeather (`BiomeTransitionComplete`), EcologyTestbed (Living mode transitions, the DraoiHexWorldEcologySuccession scenario, the succession long-run check), and later StrategicMapTestbed, D4, C3, B1 and B2.

## Test Strategy

**Unit (Features 1–3, hand-built grids, fake inputs):**
- Every staging pair, valid and invalid.
- Every legacy row applies its exact deltas, clamped.
- Marker years are deterministic and inside their range.
- Duplicate triggers in one band are discarded. Rejected triggers keep their counter.
- A transition resets every counter for the cell, and a pending recovery is cancelled by a forward transition (EdgeCase 2.1, 3.1, 3.2).
- Stressed at 50% progress.
- **Hydrology rules.** With fake hydrology inputs: sustained `hydro.inundated_weeks` turns land (tag `land`) into Biome.Lake; sustained `hydro.exposed_weeks` turns Lake into Wetland; low `hydro.low_flow_weeks` on river cells sets the `DryRiverbed` marker without changing biome (`to: none`); `hydro.glacier_weeks >= 260` with elevation conditions turns cells into Biome.Alpine or Biome.Tundra (two rules), saving `succession.pre_glacial_biome`; `hydro.glacier_free_weeks >= 260` with `succession.pre_glacial_biome != kNoBiome` returns the cell to its saved biome; frozen river weeks neither count nor reset `low_flow_weeks`; Ocean and Lake never glaciate (`NOT biome.tag.water`); with no hydrology inputs the week counters read 0 and none of these fire, and with the `hydro` slot unregistered the six hydrology rules are disabled with a Warning.
- Seeding at 0.3, Establishing at 0.7, transition at 1.0.
- Stalled recovery keeps its progress (decay 0).
- The acceleration multiplier applies only while the conditions hold, and lapses after a year without refresh.
- **Asymmetry:** at default tuning, Grassland → DesertifiedPlain takes about 35 years under held drought. DesertifiedPlain → Grassland takes 200–400 years under held recovery conditions with seed drift (A3 §2.3, PrototypeTestbed Test 2). Reported, with a ±25% band.

**Integration (Feature 4):**
- A trigger at step 10 changes the biome before step 11 and the next band, in the same band.
- `BiomeTransitionComplete` is published once per transition, and DraoiHexWorldWeather (`QueueBiomeChange`) and DraoiHexWorldHydrology pick it up the next week.
- Save at year 50, continue to 100, load year 50, continue to 100: identical.

**Performance:** Resolve plus OnYear at Large (6,656 cells) under 1 ms. This replaces the GDD's 10,000- and 100,000-cell targets, which assumed 200×200.

**Proof:** EcologyTestbed's DraoiHexWorldEcologySuccession scenario (Living mode) and its succession long-run check (≥ 10% of cells transitioned).

## Open Design Questions

1. **Will natural ignition give a believable fire regime at default tuning?** Neither "fire every few decades in dry grassland" nor "never" is guaranteed. EcologyTestbed Controlled mode tunes it first, and the GDD may want to set the target fire return intervals per biome.
2. **Is the tundra inflow proxy right?** `years_low_herbivore_inflow` stands in for "migration routes severed". If it fires too easily in naturally sparse tundra, it may need to compare against the cell's own historical inflow instead of a fixed threshold.

## Open Design Questions (continued)

3. **Aquatic to land and back (partly resolved).** DraoiHexWorldEcology's `ApplyBiomeTransition` re-initializes cells when their biome role changes (land ↔ water), covered by ecology spec's "Role change" rule. For land → Lake, land populations leave through the migration solver and any that can't move are lost (using DraoiHexWorldEcology's existing rule that land species can't enter Lake). Still open: tuning the transition seed fractions and legacy values during EcologyTestbed Living-mode tuning.

## DiaCellHistory event shape (from HexWorldInspector consumer requirements)

Succession transition events for DiaCellHistory carry additional fields for causal tracking:

- The `cow.succession.transition` DiaCellHistory event payload is `{ cell, from, to, rule, source }`: `rule` is the `succession_rules.json` id, and `source` is that rule's `source` (e.g. `DROUGHT`).
- Its `kind: "event"` DiaValueSchema entry lists these five fields, with `source` as an enum of the rule sources in use.
- The `BiomeTransitionComplete` message is unchanged (DraoiHexWorldWeather and others still read `{cell, from, to, nexus_node, hearth_site}`).
- Forced transitions (`cow.succession.transition`, the debug command) emit `rule: "forced"` and `source: "FORCED"`.
- **Validation criterion:** every transition event carries a `rule` that exists in the loaded rules file (or `forced`) and the matching `source`; the schema entry validates.

## Status

**Status:** `Approved` (2026-10-18; consolidated 2026-12-14 and 2026-12-18; the 2026-12-18 readiness audit changed design only as Resolved Design Decisions 19 to 27). Feature specs written 2026-12-18, Draft, pending approval. No plan or code yet; create `draoihexworldecologysuccession.plan.md` at `/implement`.

Open, with owners:
- **Hydrology's `hydro` slot does not yet expose the week counters** (`inundated_weeks`, `exposed_weeks`, `low_flow_weeks`, `glacier_weeks`, `glacier_free_weeks`) that hydrology succession rules read. Owner: DraoiHexWorldEcology Feature 1, first task (pre-approved, U4); until then the six hydrology rules are disabled at load.
- **Ecology work Succession builds on.** The `ISuccessionResolver` seam and rule evaluation (Ecology F5), natural ignition and the inflow history (Ecology F4), the hydro fill (Ecology F7) and `CompositeCellFields` (Ecology F1); tracked in ecology's plan.
- **The `forest_drought` condition** (`ecology.drought_years > 6`) is checked against GDD A3 TechnicalSpec §4 in Feature 1.
