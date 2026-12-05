# System Spec: DraoiHexWorldEcologySuccession

**Parent:** @docs/specs/applications/cow/cow.md  
**Testbed:** required  
**Design source:** `Output Docs/GDD/08_SystemsDeepDive/A3_BiomeSuccession/` (DesignDocs repo; `A3_BiomeSuccession.md`, `A3_TechnicalSpec.md`, `A3_TuningParameters.md`, `A3_EdgeCaseMatrix.md`, `A3_PrototypeTestbed.md`, `A3_ProductionBacklog.md`, Locked; amended by CHANGE-036, pending fold-back by the GDD session; the DraoiHexWorldHydrology rules are in GDD A5 TechnicalSpec 14.4, CHANGE-048, and the GDD A3 files have not yet been edited)  
**Works with:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (DraoiHexWorldEcology evaluates the counters; DraoiHexWorldEcologySuccession decides the transitions)
**Amended 2026-11-17, DraoiHexWorldHydrology:** DraoiHexWorldHydrology ([draoihexworldhydrology.md](../draoihexworldhydrology/draoihexworldhydrology.md)) now produces the water signals DraoiHexWorldEcologySuccession's rules need: sustained flooding, exposed lakebed, sustained low river flow and glacier mass. DraoiHexWorldEcologySuccession gains rules over them, and Lake is no longer a "no transitions" biome. DraoiHexWorldHydrology never writes biome; DraoiHexWorldEcologySuccession flips it. First-run thresholds come from the locked GDD A5 (aligned to locked GDD 2026-11-17, CHANGE-048; the GDD A3 documents do not yet carry these rules, the source is GDD A5 TechnicalSpec 14.4).
**Amended 2026-11-18, DraoiHexWorldEcology expansion:** DraoiHexWorldEcology's producers, detritus and nutrients are now flow-graph nodes, so rule conditions and legacy deltas name **node ids**: `grass` → `producer.grass`, `tree` → `producer.tree`, `aquatic` → `producer.aquatic`, `soil_fertility` → `nutrient.soil`. The shipped `succession_rules.json` is rewritten to match, and DraoiHexWorldEcology's loader rejects an unknown field id. **Tuning note:** the fire legacy's `nutrient.soil +` delta and DraoiHexWorldEcology's new ash release (N1, `ash_nutrient_fraction`) both add fertility after a fire; tune one down, or drop the direct delta, during EcologyTestbed Living-mode tuning. Rules may now also read `nutrient.soil` in conditions (for example desertification).
**Amended 2026-11-18 (world-sim review, user decisions):** see "World-sim review amendment" below.

**Gameplay Domains:** debug

## Summary

DraoiHexWorldEcologySuccession decides when and how a cell's **biome identity** changes. DraoiHexWorldEcology tracks the stress and the recovery conditions as counters, and DraoiHexWorldEcologySuccession owns three things:

- **The rules:** which transitions exist (the staging table), and the contents of the succession rule table.
- **What each transition leaves behind:** legacy deltas and a timed legacy marker.
- **How it reads:** the visual state, recovery stages, and dragon acceleration.

DraoiHexWorldEcologySuccession is pure CoW-Shared logic that DraoiHexWorldEcology's pipeline calls **synchronously** through an `ISuccessionResolver` seam, at DraoiHexWorldEcology's step 10 and at the Year and Season bands. Transitions apply through DraoiHexWorldEcology's API in the same band, so they're deterministic, and the biome changes between pipeline steps. They never wait a frame.

Degradation is always staged and recovery is always slower. Near-floor biomes (Desert, Alpine, Volcanic) never change biome; they only collapse within it. DraoiHexWorldEcologySuccession records history; it doesn't punish.

## Goals

1. **Staging enforced.** Every transition is checked against the staging table, and invalid ones are rejected and logged (EdgeCase 1.1, 4.1, 4.2). A cell can't skip a waypoint.
2. **One counter mechanism.** Forward and recovery paths are both rules in `succession_rules.json`, which DraoiHexWorldEcologySuccession authors and DraoiHexWorldEcology evaluates. DraoiHexWorldEcologySuccession adds the recovery stages and the per-cell multipliers.
3. **Same-band, deterministic resolution.** Triggers are resolved in cell-index order inside DraoiHexWorldEcology's band. The same inputs give the same transitions.
4. **Legacy that reads.** Each transition applies its legacy deltas once and starts a timed legacy marker (scorch, bare roots, dry riverbed). The marker drives the visuals, history and D4.
5. **Visual state.** Normal / Stressed / Transitioning / Post-transition per cell, as data for StrategicMapTestbed and the EcologyTestbed overlays.
6. **Save/load.** DraoiHexWorldEcologySuccession's per-cell state round-trips through E1.
7. **Observable.** A debug domain with overlays, an inspector and `cow.succession.*` commands. EcologyTestbed hosts `SuccessionDebugDomain` alongside DraoiHexWorldEcology's (amended 2026-10-19, product review).

## Non-Goals

- **Stress tracking and counter evaluation.** These belong to DraoiHexWorldEcology, which evaluates every rule.
- **Dragon behaviour.** The acceleration interface is declared (`SetAcceleration`). B1/B2 drive it from S-4, and the multiplier is 1.0 until then.
- **Post-v1 transitions:** Grassland→Forest, Scrub→Forest, and the restoration of a dried Wetland.
- **Water simulation** (amended 2026-11-17, DraoiHexWorldHydrology)**.** DraoiHexWorldHydrology owns floods, lake levels, river flow and glaciers. DraoiHexWorldEcologySuccession only reads them through DraoiHexWorldEcology.
- **Event display.** That belongs to D4. DraoiHexWorldEcologySuccession publishes the events.
- **Ecology-state collapse in near-floor biomes.** That's DraoiHexWorldEcology's ecology state.
- **A stage.** EcologyTestbed hosts DraoiHexWorldEcologySuccession.

## Architecture

### Placement

**CoW-Shared** (AD-002). DraoiHexWorldEcologySuccession is consumed by DraoiHexWorldEcology, DraoiHexWorldWeather, StrategicMapTestbed, D4, C3 and EcologyTestbed. Pure logic lives in `Cluiche/CoW/Shared/Succession/`. `SuccessionModule` and the save participant live in `Cluiche/CoW/Modules/`. `SuccessionDebugDomain` lives in `Cluiche/CoW/Modules/` and is hosted by EcologyTestbed (amended 2026-10-19, product review). Test helpers ship in `Cluiche/CoW/Shared/Succession/Testing/`.

```
SimPU
  ├─ EcologyModule (DraoiHexWorldEcology)
  │    StepBands(band) ── step 10 ──► ISuccessionResolver::Resolve(triggers, sim)      ┐ same band,
  │                    ── Year ─────► ISuccessionResolver::OnYear(sim)                  │ cell-index
  │                    ── Season ───► ISuccessionResolver::OnSeason()                   ┘ order
  │    publishes CellEcologyChanged, BiomeSuccessionTriggered (observable),
  │             BiomeTransitionComplete, BiomeRecoveryProgressed  ← from the resolver's output
  └─ SuccessionModule (DraoiHexWorldEcologySuccession)
       owns SuccessionSimulation and its save participant
       registers the resolver with EcologyModule via ModuleRef
       SuccessionDebugDomain hosted by EcologyTestbed (amended 2026-10-19, product review)
```

The resolver is optional. If DraoiHexWorldEcologySuccession is absent, DraoiHexWorldEcology publishes its triggers and nothing changes (DraoiHexWorldEcology soft dependency). DraoiHexWorldWeather already listens for `BiomeTransitionComplete`, and applies the new biome the next week.

### Why synchronous

DraoiHexWorldEcology publishes at the end of a band. A bus subscriber would get the trigger in the Reaction pass, which can't post `BiomeTransitionComplete`, so it would apply the transition a frame later. That leaves the transition between DraoiHexWorldEcology bands, at a point that depends on frame timing.

Resolving inside DraoiHexWorldEcology's step 10 instead:
- applies each transition before steps 11 and 12 run, and before the next band, deterministically
- lets the module publish every event once, at the end of the band

`BiomeSuccessionTriggered` is still published, so D4 and the debug tools can see rejected and accepted triggers.

### Per-cell state

`SuccessionFields`: one `DynamicArrayC` per field, indexed by cell (SoA, same as DraoiHexWorldEcology and DraoiHexWorldWeather).

| Field | Type | Notes |
|-------|------|-------|
| `visual_state` | enum | `Normal` / `Stressed` / `Transitioning` / `PostTransition` |
| `transition_seasons_remaining` | uint8 | Cosmetic. 0 when not transitioning |
| `legacy_type` | enum | `None` / `Scorch` / `BareRoots` / `DryRiverbed` |
| `legacy_years_remaining` | uint16 | Marker countdown |
| `recovery_stage` | enum | `None` / `Seeding` / `Establishing` / `Complete` |
| `acceleration` | float | Recovery multiplier from dragons, 1.0 until S-4 |
| `last_transition` | packed | from, to, year. For the inspector and history |

There's no recovery counter here: it is a rule counter in DraoiHexWorldEcology's `succession_pressure`.

### Succession rule table (DraoiHexWorldEcologySuccession authors, DraoiHexWorldEcology evaluates)

**Content ownership** (amended 2026-10-19, product review): DraoiHexWorldEcologySuccession owns the contents of `succession_rules.json` at `Assets/CoW/Global/Succession/succession_rules.json` with envelope `"format": "cow.succession_rules", "version": 1` (DraoiHexWorldEcology C7; amended 2026-10-19, DraoiHexWorldAssetBundle). DraoiHexWorldEcologySuccession has no DraoiHexWorldAssetBundle participant and no packs in v1 (amended 2026-10-20, DraoiHexWorldAssetBundle Feature 6): the rules file is a hand-authored defaults file, read by DraoiHexWorldEcology as before. DraoiHexWorldEcology ships an initial file translated from A3 TechnicalSpec §4 so DraoiHexWorldEcology can be exercised before DraoiHexWorldEcologySuccession exists. DraoiHexWorldEcology evaluates every rule and provides the file schema; DraoiHexWorldEcologySuccession authors the conditions and increments. The rule format, with one addition made here:

```json
{ "id": "grassland_drought_scrub", "from": "Grassland", "to": "Scrub", "source": "DROUGHT",
  "direction": "forward", "band": "Year",
  "conditions": [ {"field": "drought_years", "op": ">", "value": 8},
                  {"field": "producer.grass", "op": "<", "value": 0.2},
                  {"field": "seed_bank", "op": "<", "value": 0.3} ],
  "increment": 0.08, "decay": 0.04 }
```

- **`direction: forward`:** degradation and fire. The counter decays when the conditions fail.
- **`direction: recovery`:** Scrub→Grassland, BurnedAshland→Grassland, DesertifiedPlain→Scrub. The rule uses `decay: 0`, so stalled progress is kept (A3 §6, EdgeCase 2.1). DraoiHexWorldEcology multiplies its increment by DraoiHexWorldEcologySuccession's `acceleration` for the cell.
- **The shipped rules** are one per staging-table transition. Each one is translated from the condition columns in A3 TechnicalSpec §4 and §6.1, with the default values from DraoiHexWorldEcologySuccession and DraoiHexWorldEcology TuningParameters:

| Rule | From → To | Source | Conditions (defaults) |
|------|-----------|--------|-----------------------|
| grassland_drought | Grassland → Scrub | DROUGHT | `drought_years > 8`, `grass < 0.2`, `seed_bank < 0.3` |
| grassland_fire | Grassland → BurnedAshland | FIRE | `fire_intensity > 0.6` (increment 1.0: immediate) |
| scrub_desert | Scrub → DesertifiedPlain | DROUGHT | `drought_years > 8`, `seed_bank < 0.1` |
| scrub_fire | Scrub → BurnedAshland | FIRE | `fire_intensity > 0.6` |
| forest_drought | TemperateForest → Scrub | DROUGHT | `tree < 0.3`, `drought_stress > 6` |
| forest_fire | TemperateForest → BurnedAshland | FIRE | `fire_intensity > 0.7` |
| wetland_drying | Wetland → Grassland | DRYING | `water < 0.3` (increment = 1 / `wetland_dry_years`, decay 1.0) |
| tundra_cold | Tundra → Scrub | COLD | `temperature < 0.15`, `years_low_herbivore_inflow > 5` |
| rainforest_canopy | Rainforest → Scrub | DISEASE | `tree < 0.4`, `disease_load > 0.6` |
| scrub_recovery | Scrub → Grassland | (recovery) | `water >= 0.4`, `seed_bank >= 0.2`; increment 0.04 |
| ash_recovery | BurnedAshland → Grassland | (recovery) | `water >= 0.35`, `years_since_fire >= 5`; increment 0.05 |
| desert_recovery | DesertifiedPlain → Scrub | (recovery) | `seed_bank >= 0.1`, `water >= 0.5`; increment 0.005 |
| lake_inundation | any land biome → Lake | INUNDATION | `inundated_weeks >= 104`, not protected. Clears `pre_glacial_biome` (Decade, hydrology; aligned to locked GDD 2026-11-17, CHANGE-048) |
| lakebed_to_wetland | Lake → Wetland | DRYING | `exposed_weeks >= 52` (Decade, hydrology) |
| dry_riverbed_marker | (no biome change, `to: none`) | DRYING | river cell, `low_flow_weeks >= 26`; sets the `DRY_RIVERBED` marker only (Decade, hydrology) |
| glaciation | land → AlpineMountain or TundraBoreal | COLD | `glacier_weeks >= 260`, not Ocean or Lake, `pre_glacial_biome` unset (Decade, hydrology) |
| glacial_retreat | glaciated cell → `pre_glacial_biome` | COLD | `glacier_free_weeks >= 260`, `pre_glacial_biome` set, not Lake (Decade, hydrology) |

The table is 17 rules: 12 above plus the five hydrology rules (rule ids for the last five are Cluiche's).

These numbers are starting values. They are tuned live in EcologyTestbed's Controlled mode, and saved through DraoiHexWorldEcology's tuning write-back.

**Tundra condition** (amended 2026-10-19, product review): the GDD's "migration routes severed" isn't measurable. It becomes `years_low_herbivore_inflow`, a new DraoiHexWorldEcology history field: the number of consecutive years in which herbivore migration into the cell was below `low_inflow_threshold`. This is a saved state field tracked per cell by DraoiHexWorldEcology, not read from the ledger.

### Water and ice rules from DraoiHexWorldHydrology (amended 2026-11-17, DraoiHexWorldHydrology)

DraoiHexWorldHydrology exposes four signals through `HydrologySnapshot`. DraoiHexWorldEcology reads them and presents them to the rule table as cell fields (see DraoiHexWorldEcology, Hydrology input), so DraoiHexWorldEcologySuccession authors them as ordinary rules and DraoiHexWorldEcology evaluates them. DraoiHexWorldHydrology never writes biome.

| Signal (from DraoiHexWorldHydrology) | Rule field | Rule (first-run default) | Notes |
|---|---|---|---|
| `inundatedWeeks` | `inundated_weeks` | Any land biome → Lake at `inundated_weeks >= 104` (2 years). Protected cells (corridor, crossing, Hearth, Nexus, world-throne) are skipped. **Clears `pre_glacial_biome`** | Source `INUNDATION` (new) |
| `exposedWeeks` | `exposed_weeks` | Lake → Wetland at `exposed_weeks >= 52` (1 year) | DraoiHexWorldHydrology counts only on cells DraoiHexWorldEcologySuccession has as Lake. The existing wetland-drying rule can then take the cell to Grassland. Source `DRYING` |
| sustained low `riverFlow` | `low_flow_weeks` | River cell with `low_flow_weeks >= 26` sets the `DryRiverbed` legacy marker | **Marker-only rule: `to: none`.** DraoiHexWorldEcologySuccession sets the marker and does not call `ApplyBiomeTransition`, so DraoiHexWorldEcology's other counters are not reset. No biome change; `river_overlay` is unchanged (DECISION-064/065). Source `DRYING`. **Frozen weeks neither count nor reset** `low_flow_weeks` (a frozen river is not a dry one) |
| `glacierWeeks` (glacier mass) | `glacier_weeks` | Glaciation at `glacier_weeks >= 260` (5 years), biome not Ocean or Lake, and not already glaciated (`pre_glacial_biome` unset, so it fires **once per ice age**): → AlpineMountain if `elevation >= ALPINE_ELEVATION` (0.7), else TundraBoreal. **No new biome.** DraoiHexWorldEcologySuccession saves `pre_glacial_biome` per cell. **A cell already at its target** (an Alpine cell at elevation >= 0.7, or a Tundra cell below it) only records `pre_glacial_biome` and has no biome change | Source `COLD` |
| `glacierWeeks` (retreat) | `glacier_weeks` | Glaciated cell (`pre_glacial_biome` set), biome not Lake, with `glacier_free_weeks >= 260` (5 years) → the saved `pre_glacial_biome`, with a `BARE_ROOTS` legacy marker. Retreat bypasses staging and clears `pre_glacial_biome`. DraoiHexWorldHydrology counter: `glacierFreeWeeks` (`glacier_free_weeks`), which counts while glacier mass is below `GLACIER_BIOME_MIN` | Source `COLD`. Ocean and Lake never glaciate, so they never get `pre_glacial_biome` |

- **Thresholds (aligned to locked GDD 2026-11-17, CHANGE-048).** The numbers above are GDD A5's first-run defaults (DraoiHexWorldHydrology TechnicalSpec 14.4 and DraoiHexWorldHydrology TuningParameters: `lake_inundation_weeks` 104, `lakebed_exposed_weeks` 52, `glaciation_weeks` / `glacial_retreat_weeks` 260 / 260 (retreat compares with `glacier_free_weeks`), `ALPINE_ELEVATION` 0.7; the 26-week dry riverbed is from 14.4). They go in the shipped rule file and `succession_parameters`. The glacier-mass floor that starts `glacier_weeks` is DraoiHexWorldHydrology's (`GLACIER_BIOME_MIN`), not DraoiHexWorldEcologySuccession's. DraoiHexWorldHydrology's counter names in Cluiche are `inundatedWeeks`, `exposedWeeks`, `lowFlowWeeks`, `glacierWeeks`.
- **`pre_glacial_biome`** is a new saved DraoiHexWorldEcologySuccession field per cell (written at glaciation, read at retreat). It rides in `SuccessionSaveParticipant`'s arrays.
- **Bands.** All five rules are checked at the **Decade band** (GDD CH-A5-07: a cell can sit under water for up to about 10 years before it officially becomes Lake; StrategicMapTestbed shows inundation live, so only the biome lags). They read DraoiHexWorldHydrology's weekly counters at the band.
- **New rule source:** `INUNDATION` joins `DROUGHT`, `FIRE`, `OVERGRAZE`, `DISEASE`, `DRYING` and `COLD` (aligned to locked GDD 2026-11-17, CHANGE-048; the earlier `FLOOD` and `THAW` are dropped). Exposed lakebed and dry riverbed use `DRYING`; glaciation and retreat use `COLD`. The HexWorldInspector `source` enum grows by `INUNDATION` only.
- **Guards (GDD A3 TechnicalSpec 10b, EdgeCaseMatrix):** inundation → Lake clears `pre_glacial_biome`, so a retreat can never turn a lake back into land. Any other transition keeps the record. Glaciation fires once per ice age because it requires `pre_glacial_biome` unset. A cell already at its glaciation target only records its old biome.
- **Open item (known GDD item):** the `DRY_RIVERBED` marker duration reuses `legacy_dry_riverbed_years` (20-100 years), which is likely too long for a river that dries for half a year. The marker is refreshed at each Decade check where low flow still holds. Revisit the duration in HydrologyTestbed.
- **Staging table changes** are listed under the table below.
- **Without DraoiHexWorldHydrology** (EcologyTestbed Controlled mode, tests) these fields read 0, so none of these rules fire. Existing rules are unchanged.

### Resolution (DraoiHexWorldEcology step 10)

`Resolve(triggers, sim)` handles the band's triggers in cell-index order:

1. **Duplicates:** if the cell already transitioned this band, or is `Transitioning`, the trigger is discarded (EdgeCase 1.2).
2. **Staging check** against the table below. A rejected trigger is logged and published as rejected. Its counter is **not** reset, so pressure stays (EdgeCase 1.1). Near-floor biomes always reject (EdgeCase 4.1, 4.2).
3. **Apply:** `sim.ApplyBiomeTransition(cell, to, legacy.deltas)`. DraoiHexWorldEcology sets the biome, applies and clamps the deltas, and resets **all** of that cell's counters, forward and recovery (EdgeCase 3.1, 3.2).
4. **DraoiHexWorldEcologySuccession state:**
   - `visual_state = Transitioning`, with `transition_seasons_remaining = transition_animation_seasons` (2)
   - the legacy marker and its years are set
   - `recovery_stage = Complete` for a recovery transition, `None` for a forward one
   - `acceleration = 1.0`
5. **Output:** a `BiomeTransitionComplete{cell, from, to, nexus_node, hearth_site}` record. The module publishes it.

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
| Lake (amended 2026-11-17, DraoiHexWorldHydrology) | Wetland (exposed lakebed); the existing wetland-drying rule can then take it to Grassland |
| Land biomes that can flood (amended 2026-11-17, DraoiHexWorldHydrology) | Lake (sustained inundation). Every land biome qualifies except protected cells (GDD A5 14.4) |
| Tundra, Alpine (amended 2026-11-17, DraoiHexWorldHydrology) | glaciated: AlpineMountain (elevation >= 0.7) or TundraBoreal for glaciated cells; retreat returns to `pre_glacial_biome` |
| Desert, Volcanic, Ocean | none (near-floor or water) |

Alpine was in the "none" row. Glaciation and retreat now make it a possible target and source; Alpine otherwise stays near-floor. The per-biome staging rows are still to be written; the GDD A3 documents do not carry them yet.

### Legacy: one-shot deltas plus a timed marker

At transition, DraoiHexWorldEcologySuccession hands DraoiHexWorldEcology the pair's deltas, which **apply once**. DraoiHexWorldEcology's own processes then recover them: ash decays, soil depth rebuilds slowly, and seed drift refills the seed bank.

The legacy **marker** (type and years) is presentation and history only. It drives the visuals, D4 and the inspector, and expiring it undoes nothing. DraoiHexWorldEcology's `RemoveLegacy` is dropped (amendment below).

| From → To | Marker | Years (range) | Deltas |
|-----------|--------|---------------|--------|
| Grassland → Scrub | BareRoots | 5–10 | `soil_depth -0.10`, `seed_bank -0.10` |
| TemperateForest → Scrub | BareRoots | 10–20 | `soil_depth -0.15`, `producer.tree = 0` |
| TemperateForest → BurnedAshland | Scorch | 20–50 | `ash +0.6`, `nutrient.soil +0.2` |
| Grassland → BurnedAshland | Scorch | 5–15 | `ash +0.4`, `nutrient.soil +0.15` |
| Scrub → BurnedAshland | Scorch | 5–15 | `ash +0.4`, `nutrient.soil +0.15` |
| Scrub → DesertifiedPlain | DryRiverbed | 20–100 | `water_gradient -0.2`, `seed_bank = 0` |
| Wetland → Grassland | DryRiverbed | 10–30 | `producer.aquatic = 0` (`river_overlay` unchanged) |
| Lake → Wetland (amended 2026-11-17, DraoiHexWorldHydrology) | none | — | TBD (aquatic species cleared, soil values from the new biome's start values) |
| Land → Lake (amended 2026-11-17, DraoiHexWorldHydrology) | none | — | TBD (land producers cleared) |
| BurnedAshland → Grassland | Scorch (fading) | 5–15 | none (ash and fertility already decaying in DraoiHexWorldEcology) |
| Scrub → Grassland, DesertifiedPlain → Scrub | none | — | none |

The Scrub → BurnedAshland row was missing from the GDD table, so DraoiHexWorldEcologySuccession uses the Grassland → BurnedAshland values for it.

**Marker years** are picked inside each range by a hash of `(world seed, cell, transition year)`. This is deterministic and uses no RNG stream: DraoiHexWorldEcologySuccession has none (F-2's eight streams don't include it), and it doesn't need one.

### Year and Season ticks

- **`OnYear(sim)`:**
  - Visual state: `Stressed` if `GetSuccessionProgress(cell)` (highest forward counter) ≥ `stressed_visual_threshold` (0.5); otherwise `Normal`, unless the cell is transitioning or has a marker.
  - Recovery stage: when a recovery counter first crosses `recovery_stage_1_threshold` (0.3), the stage becomes `Seeding`. At `recovery_stage_2_threshold` (0.7) it becomes `Establishing`. Each change emits a `BiomeRecoveryProgressed{cell, stage}` record.
  - Legacy markers count down. At 0 the marker clears and the visual state returns to `Normal`.
  - Acceleration is cleared where no qualifying dragon refreshed it this year (EdgeCase 2.2). This is a no-op until S-4.
- **`OnSeason()`:** `transition_seasons_remaining` counts down. At 0 the visual state becomes `PostTransition`, or `Normal` if there is no marker.

### Dragon acceleration (interface only)

`SetAcceleration(cell, archetype)` is called by B1/B2 from S-4.

- **Bonuses:** Verdant ×1.8 on Scrub, Verdant ×1.5 on BurnedAshland, Farmer ×1.6 on Scrub.
- **Condition:** a bonus only applies while the recovery rule's conditions hold (A3 §6.3: "nothing to accelerate").
- **Expiry:** it lapses at the next Year tick unless refreshed.

Until S-4, `acceleration` is 1.0. `cow.succession.accelerate` sets it by hand for testing.

### Natural fire (DraoiHexWorldEcology amendment, resolved here)

Without dragons, nothing in DraoiHexWorldEcology starts a fire, so Burned/Ashland could never emerge in EcologyTestbed. **DraoiHexWorldEcology gains seeded natural ignition** in its Season band:

- **Chance per cell:** `p = base_ignition × drought_stress_fit × fuel × temperature_fit`, where fuel is grass + shrub + tree biomass.
- **RNG:** draws use the DraoiHexWorldEcology stream in cell-index order.
- **After ignition:** the fire spreads with the existing `fire_spread_rate`, burns biomass into ash, and sets `fire_intensity`, which is what DraoiHexWorldEcologySuccession's fire rules read.
- **Debug:** `cow.ecology.ignite` starts a fire by hand.

This is recorded as DraoiHexWorldEcology amendment 3 below, and is new GDD content for the fold-back.

### Save/load (E1)

`SuccessionSaveParticipant` saves the `SuccessionFields` arrays as JSON arrays. The recovery counters live in DraoiHexWorldEcology's `succession_pressure`, so DraoiHexWorldEcology's save covers them. Rules and tuning reload from data. A save, continue, load, continue sequence must be bit-identical.

### Debug and tools

`SuccessionDebugDomain` (SimPU, hosted by EcologyTestbed; amended 2026-10-19, product review; amended 2026-10-19, DiaCellLayers/DiaCellHistory) follows the DraoiHexWorldEcology pattern: commands first, and the panel calls them.

- **Overlays (amended 2026-10-19, DiaCellLayers/DiaCellHistory):** transitions and recovery stage changes are emitted as DiaCellHistory events. The visual-state overlay becomes a registered DiaCellLayers layer. Other layers: visual state, recovery stage, legacy marker, highest rule progress (forward or recovery), and the cells rejected by staging this band.
- **Inspector:** the cell's biome history (`last_transition`), every rule's counter and which conditions pass, the marker and years left, the recovery stage, and acceleration.
- **Commands:** `cow.succession.inspect`, `cow.succession.transition` (forced, still checked against staging), `cow.succession.accelerate`, `cow.succession.rules.reload`, `cow.succession.rejections`.
- **Instrumentation:** `DIA_PROFILE_SCOPE` for Resolve, OnYear and OnSeason. Metrics: transitions per band by pair, rejections, cells per visual state. Health is Degraded when the rule table references an unknown biome or field.
- **Logging** (added 2026-10-19, product review): on the `ECO` channel (shares DraoiHexWorldEcology's channel): rejected transitions (staging violation, cell, from, to, source) at Info; accepted transitions at Info; recovery stage changes at Info; rule-table validation errors at Error.

**Layer ids** (amended 2026-10-19, consistency pass): DraoiHexWorldEcologySuccession registers `succession.visual_state` (Category: Normal / Stressed / Transitioning / Post-transition), `succession.recovery_stage` (Category: none / Seeding / Establishing / Complete) and `succession.legacy_marker` (Float: marker years left). Succession progress is DraoiHexWorldEcology's `ecology.succession_progress`. Event types: `cow.succession.transition`, `cow.succession.recovery_stage`.

## Public Interfaces

```cpp
namespace CoW::Succession {

    // Pure logic. Unit-tested directly.
    class SuccessionSimulation final : public CoW::Ecology::ISuccessionResolver {
    public:
        bool Initialise(uint32_t cellCount, const SuccessionData& data, uint64_t worldSeed);
        void Resolve(const CoW::Ecology::TriggerList& triggers, CoW::Ecology::EcologySimulation& sim,
                     SuccessionOutput& out) override;                      // DraoiHexWorldEcology step 10
        void OnYear(const CoW::Ecology::EcologyView& view, SuccessionOutput& out) override;
        void OnSeason() override;
        float GetRecoveryMultiplier(uint32_t cell) const override;           // DraoiHexWorldEcology multiplies recovery increments
        void SetAcceleration(uint32_t cell, Dia::Core::StringCRC archetype, bool active);   // B1/B2, S-4
        bool IsValidTransition(Dia::Core::StringCRC from, Dia::Core::StringCRC to) const;
        SuccessionView GetView() const;
        void RestoreState(const SuccessionFields& fields);
    };

    struct SuccessionData { /* staging table, legacy table, visual/recovery params, acceleration bonuses */ };
    bool LoadSuccessionData(const Json::Value& params, SuccessionData& out);

    class SuccessionModule : public Dia::ApplicationFlow::SimModule {
    public:
        const SuccessionSimulation& GetSimulation() const;
    };
}
```

`ISuccessionResolver` is declared in DraoiHexWorldEcology (`Cluiche/CoW/Shared/Ecology/`), so DraoiHexWorldEcology has no dependency on DraoiHexWorldEcologySuccession. `SuccessionOutput` holds the transition, rejection and recovery-progress records, and `EcologyModule` publishes them at the end of the band. The messages `BiomeTransitionComplete` and `BiomeRecoveryProgressed` are hand-written structs in `Cluiche/CoW/Modules/SuccessionMessages.h`. DraoiHexWorldWeather already subscribes to `BiomeTransitionComplete`.

## Amendments to DraoiHexWorldEcology (approved with this spec, folded into the DraoiHexWorldEcology spec 2026-10-18)

1. **The `ISuccessionResolver` seam.** DraoiHexWorldEcology's step 10 collects the band's triggers and calls `Resolve`. The Year and Season bands call `OnYear` and `OnSeason`. Without a resolver, triggers are only published.
2. **Recovery rules.** Rules gain `direction` (`forward` / `recovery`). Recovery increments are multiplied by `GetRecoveryMultiplier(cell)`. `ApplyBiomeTransition` resets every counter for the cell. **`RemoveLegacy` is removed**, because legacy deltas are one-shot.
3. **Natural ignition**, at the Season band (see Natural fire), plus the `cow.ecology.ignite` command. New tuning constants: `base_ignition`, `ignition_drought_fit`, `ignition_temperature_fit`.
4. **The `years_low_herbivore_inflow` history field**, with a `low_inflow_threshold` constant. It's used by the tundra rule.

## Features

| # | Feature | Description | Spec | Status |
|---|---------|-------------|------|--------|
| 1 | Succession Data & Rules | `SuccessionData` (staging, legacy, visual/recovery params, bonuses) load and validate; the shipped `succession_rules.json` (17 rules: the 12 stress and recovery rules plus the five hydrology rules `lake_inundation`, `lakebed_to_wetland`, `dry_riverbed_marker`, `glaciation`, `glacial_retreat`; ids are Cluiche's); rule-table validation against DraoiHexWorldEcology's biome ids and fields. Pure logic, TDD | TBD | Draft |
| 2 | Resolver | `SuccessionSimulation::Resolve`: duplicates, staging, `ApplyBiomeTransition`, legacy deltas, marker years by hash, output records; EdgeCase 1.1–4.2 as tests. Needs the DraoiHexWorldEcology seam (amendment 1). Pure logic, TDD | TBD | Draft |
| 3 | Year/Season Ticks & Recovery | `OnYear` (visual state, recovery stages, marker countdown, acceleration lapse), `OnSeason`, `GetRecoveryMultiplier`, `SetAcceleration`; asymmetry test (degrade about 35 years vs recover 200–400 years at default tuning, A3 §2.3). Pure logic, TDD | TBD | Draft |
| 4 | SuccessionModule & Save | SimModule wiring, resolver registration via `ModuleRef`, message structs, save participant and round-trip, `cow_main.diaapp` entry | TBD | Draft |
| 5 | Succession Debug | `SuccessionDebugDomain`: commands, overlays, inspector, metrics, health. Included in the DraoiHexWorldEcology/EcologyTestbed HTML mockup | TBD | Draft |

**Build order:** 1 → 2 → 3 → 4 → 5. Features 2 and 3 need DraoiHexWorldEcology Features 1–5 plus amendments 1 and 2. DraoiHexWorldEcology amendment 3 (ignition) belongs with DraoiHexWorldEcology Feature 4. The DraoiHexWorldHydrology rules (amended 2026-11-17, aligned to locked GDD 2026-11-17, CHANGE-048) need DraoiHexWorldHydrology's `HydrologySnapshot` through DraoiHexWorldEcology's hydrology input, so they land after DraoiHexWorldEcology Feature 7 and DraoiHexWorldHydrology Feature 3; the existing 12 rules do not wait for DraoiHexWorldHydrology. Amendment 4 (inflow history) belongs with DraoiHexWorldEcology Feature 4.

## Binding Decisions

| ID | Decision | How it applies |
|----|----------|----------------|
| PD-001 | StringCRC for ids | Biome, rule, archetype and legacy ids |
| PD-002 | ProcessingUnit/Phase/Module architecture | `SuccessionModule` is a SimModule on SimPU. The resolver is registered through `ModuleRef`, with no singletons |
| PD-004 | No STL containers in public APIs | `SuccessionFields` and outputs use `DynamicArrayC` |
| AD-002 | Four-tier dependency model | CoW-Shared |
| AD-003 | GDD owns design intent | Deviations are listed below for the GDD session |
| AD-005 | One stage per testbed | DraoiHexWorldEcologySuccession owns no stage. EcologyTestbed hosts it |

## Deviations from GDD A3

For the GDD session to fold back, on top of CHANGE-036:

1. **DraoiHexWorldEcologySuccession resolves synchronously inside DraoiHexWorldEcology's step 10**, through `ISuccessionResolver`. It doesn't wait for the event on the bus. `BiomeSuccessionTriggered` is still published, as an observable event.
2. **Recovery counters are recovery rules in `succession_rules.json`** (`direction: recovery`, decay 0). DraoiHexWorldEcology evaluates them and DraoiHexWorldEcologySuccession supplies a multiplier. The `recovery_counter` field leaves `SuccessionState`.
3. **Legacy deltas apply once.** The legacy duration is a marker for visuals, history and D4, and removing it undoes nothing. This replaces "Persists for duration, then removed" (TechnicalSpec §5).
4. **Marker years are picked from a deterministic hash** within each table range.
5. **Added legacy row:** Scrub → BurnedAshland (Scorch, 5–15 years), which the table had left out.
6. **Tundra's "migration routes severed"** becomes `years_low_herbivore_inflow > 5`.
7. **Natural ignition is added to DraoiHexWorldEcology.** Fire can now emerge without dragons.
8. **Ocean and Lake have no transitions.** They are added to the near-floor row. **Amended 2026-11-17 (DraoiHexWorldHydrology): Ocean keeps no transitions. Lake now transitions both ways with land** (land → Lake on sustained inundation, Lake → Wetland on sustained exposure), because DraoiHexWorldHydrology lets lakes grow and shrink. Matches GDD A5 14.4 (CHANGE-048: "This adds Lake's first transitions"); the GDD A3 documents still say none.
10. **DraoiHexWorldHydrology water and ice rules** (amended 2026-11-17, DraoiHexWorldHydrology): inundation, exposed lakebed, dry riverbed (sustained low river flow) and glacier rules, new source `INUNDATION`. First-run thresholds are fixed (104 / 52 / 26 / 260 weeks, all at the Decade band; aligned to locked GDD 2026-11-17, CHANGE-048). Glaciated cells use existing biomes and `pre_glacial_biome` is saved. River courses stay static (DECISION-064/065).
9. **GeographyAndRegions Part 6 lists Grassland → Forest Edge and Forest → Grassland.** DraoiHexWorldEcologySuccession v1 excludes both: Forest Edge isn't a biome id, and Forest → Grassland isn't in the staging table. GeographyAndRegions should note them as post-v1.

## Dependencies

**Requires:**
- **DraoiHexWorldEcology**, Features 1–5, plus amendments 1–4.
- **DraoiHexWorldHydrology** (amended 2026-11-17; GDD locked 2026-11-17, CHANGE-048; Cluiche spec Draft, unbuilt), soft: `inundatedWeeks`, `exposedWeeks`, `lowFlowWeeks` and `glacierWeeks`, read through DraoiHexWorldEcology. Without it the water and ice rules never fire.
- GameSpeedController (bands, via DraoiHexWorldEcology), E1, DiaMessageBus, `VisualDebuggerModule`, DiaAPI `CommandRegistry`, Dia CellField (dia-needs #14) for overlays. DiaCellLayers, DiaCellHistory and DiaValueSchema (layers, events, tooltips), all Approved, not built (amended 2026-10-19, consistency pass).

**Required by:** DraoiHexWorldEcology (resolver, optional), DraoiHexWorldWeather (`BiomeTransitionComplete`), EcologyTestbed (Living mode transitions, the DraoiHexWorldEcologySuccession scenario, the succession long-run check), and later StrategicMapTestbed, D4, C3, B1 and B2.

## Test Strategy

**Unit (Features 1–3, hand-built grids, DraoiHexWorldEcology with `StubWeatherInput`):**
- Every staging pair, valid and invalid.
- Every legacy row applies its exact deltas, clamped.
- Marker years are deterministic and inside their range.
- Duplicate triggers in one band are discarded. Rejected triggers keep their counter.
- A transition resets every counter for the cell, and a pending recovery is cancelled by a forward transition (EdgeCase 2.1, 3.1, 3.2).
- Stressed at 50% progress.
- (amended 2026-11-17, DraoiHexWorldHydrology) With a stub hydrology input: sustained `inundated_weeks` turns land into Lake; sustained `exposed_weeks` turns Lake into Wetland; low river flow sets the `DryRiverbed` marker without moving `river_overlay`; glaciated cells go to AlpineMountain or TundraBoreal and return to `pre_glacial_biome` on retreat; frozen river weeks neither count nor reset `low_flow_weeks`; Ocean and Lake never glaciate; with no DraoiHexWorldHydrology none of these fire.
- Seeding at 0.3, Establishing at 0.7, transition at 1.0.
- Stalled recovery keeps its progress.
- The acceleration multiplier applies only while the conditions hold, and lapses after a year without refresh.
- **Asymmetry:** at default tuning, Grassland → DesertifiedPlain takes about 35 years under held drought. DesertifiedPlain → Grassland takes 200–400 years under held recovery conditions with seed drift (A3 §2.3, PrototypeTestbed Test 2). Reported, with a ±25% band.

**Integration (Feature 4):**
- A trigger at step 10 changes the biome before step 12 in the same band.
- `BiomeTransitionComplete` is published once per transition, and DraoiHexWorldWeather picks it up the next week.
- Save at year 50, continue to 100, load year 50, continue to 100: identical.

**Performance:** Resolve plus OnYear at Large (6,656 cells) under 1 ms. This replaces the GDD's 10,000- and 100,000-cell targets, which assumed 200×200.

**Proof:** EcologyTestbed's DraoiHexWorldEcologySuccession scenario (Living mode) and its succession long-run check (≥ 10% of cells transitioned).

## Open Design Questions

1. **Will natural ignition give a believable fire regime at default tuning?** Neither "fire every few decades in dry grassland" nor "never" is guaranteed. EcologyTestbed Controlled mode tunes it first, and the GDD may want to set the target fire return intervals per biome.
2. **Is the tundra inflow proxy right?** `years_low_herbivore_inflow` stands in for "migration routes severed". If it fires too easily in naturally sparse tundra, it may need to compare against the cell's own historical inflow instead of a fixed threshold.

## Open question added 2026-11-17 (DraoiHexWorldHydrology)

3. **Aquatic to land and back.** DraoiHexWorldEcology runs an aquatic-only ecology on Lake cells and land ecology elsewhere. `ApplyBiomeTransition` for Lake ↔ land must reinitialise the cell's producers and species from the new biome's starting values, and DraoiHexWorldEcology must accept a land cell that becomes aquatic mid-run. That is an DraoiHexWorldEcology change (Feature 5) to settle before the Lake rules are built. **Partly answered by the locked GDD (2026-11-17, CHANGE-048):** for land → Lake, land populations leave through the migration solver and any that can't move are lost (DraoiHexWorldHydrology 14.3, using DraoiHexWorldEcology's existing rule that land species can't enter Lake). DraoiHexWorldHydrology EC-16 also covers a hand-edited Lake that DraoiHexWorldHydrology never inundated. Still open: the producer and soil re-initialisation values for Lake → Wetland and for land → Lake, and DraoiHexWorldEcology accepting a mid-run aquatic switch. The question stays open.

## HexWorldInspector consumer amendment (2026-11-16, approved with HexWorldInspector Feature 12)

Requested by @docs/specs/applications/cow/systems/hexworldinspector/cross-system-causes.md, so a succession transition can be linked to the pressure that caused it.

- The `cow.succession.transition` DiaCellHistory event payload is `{ cell, from, to, rule, source }`: `rule` is the `succession_rules.json` id, and `source` is that rule's `source` (for example `DROUGHT`).
- Its `kind: "event"` DiaValueSchema entry lists these five fields, with `source` as an enum of the rule sources in use.
- The `BiomeTransitionComplete` message is unchanged (DraoiHexWorldWeather and others still read `{cell, from, to, nexus_node, hearth_site}`).
- Forced transitions (`cow.succession.transition`, the debug command) emit `rule: "forced"` and `source: "FORCED"`.

**Added criterion:** every transition event carries a `rule` that exists in the loaded rules file (or `forced`) and the matching `source`; the schema entry validates.
## World-sim review amendment (2026-11-18)

User decisions from @docs/research/worldsim_data_driven/summary.md (§0, §0.1), applied with the DraoiHexWorldEcology amendment ([draoihexworldecology.md](../draoihexworldecology/draoihexworldecology.md), "World-sim review amendment"). Each item supersedes any contradicting text in this spec. Bodies are not rewritten. No plan exists; write it at `/implement` against this amendment.

1. **`conditions[]` are DiaCondition `ConditionExpr` (A5a, A5b).** In "Succession rule table" (the JSON example and the rule table's Conditions column), conditions are an AND/OR/NOT tree over the shared `WorldCellFields` per-cell context with a cell cursor. Leaves are `{op, slot, field, value}` and fields are `slot.field`: `ecology.producer.grass`, `ecology.seed_bank`, `hydro.inundated_weeks`, `terrain.elevation`, `terrain.is_crossing`, `ecology.pre_glacial_biome`, `biome.tag.land`. The flat `{field, op, value}` AND-list is superseded. Load validation uses `ConditionExpr::Validate(const IConditionContext&)` (so Feature 1's "rule-table validation against DraoiHexWorldEcology's biome ids and fields" becomes a context validate). Bare names in the table (`drought_years`, `grass`, `tree`, `water`, `inundated_weeks`, `glacier_weeks`, …) read as the slot-qualified field.
2. **Special cases become plain conditions.** Supersedes the rows in "Succession rule table" and "Water and ice rules from DraoiHexWorldHydrology":
   - "any land biome" `from` (`lake_inundation`) becomes a `from` **tag** `land` (rules may use `fromTag`, not only `from`).
   - "not protected" becomes `NOT terrain.is_crossing` (with the other protection flags exposed as fields the same way: corridor, Hearth, Nexus, world-throne), and "`pre_glacial_biome` unset" / "set" become `ecology.pre_glacial_biome == kNoBiome` / `!= kNoBiome` with `NOT` and `==`. "not Ocean or Lake" and "not Lake" are `NOT` over biome roles or tags.
   - **Glaciation's elevation-dependent `to`** (AlpineMountain if `elevation >= ALPINE_ELEVATION`, else TundraBoreal) becomes **two rules with elevation conditions** (preferred), `glaciation_alpine` and `glaciation_tundra`. The alternative, one rule whose `to` is chosen by the first matching branch, is not taken. The rule count in the table, Feature 1 and the shipped file ("17") becomes 18; the "already at its target" bookkeeping and once-per-ice-age guard stay in the resolver.
3. **Rule envelope stays DraoiHexWorldEcologySuccession's.** `id, from, to, source, direction, band, increment, decay` are unchanged and DraoiHexWorldEcologySuccession still owns the contents of `succession_rules.json`. **DiaRules is NOT adopted**: it has no per-rule parameters and no pass/fail. Rules load through DiaData `JsonDefinitionLoader` validated by a sidecar, and reload through `cow.ecology.records {action: reload}` (DraoiHexWorldEcology amendment item 4; the shipped file is hot-reloaded in dev through `FileWatcher`).
4. **Biome ids come from the registry.** `from`, `to`, `pre_glacial_biome` and every biome name in the table (Grassland, Scrub, BurnedAshland, DesertifiedPlain, Lake, Wetland, AlpineMountain, TundraBoreal, …) are registry ids / roles resolved to `BiomeIndex`; the enum is deleted (DraoiHexWorldEcology amendment item 9 and the Superseded note at draoihexworldecology.md "Biomes (C1, C2)"). The `Biome.` string-prefix and `IsGeneratedBiome` text is superseded.
5. **Layer schema keys.** `succession.*` layer schema keys become `cow.succession.layers/<field>`. Layer ids stay `succession.<snake>`; save participant `cow.succession` (kit codec, `GetVersion` + `RegisterMigration`, no in-record version), formats `cow.succession_state`. Supersedes "Save/load (E1)" where it conflicts.
6. **Events.** `BiomeSuccessionTriggered`, the transition and cause events and any cluster events are declared in `cow_worldsim.diagamemessages` (`dia codegen messages`). Supersedes Public Interfaces event declarations and the DraoiHexWorldEcology-published trigger event shape in "Resolution (DraoiHexWorldEcology step 10)".
7. **Tuning write-back.** "Saved through DraoiHexWorldEcology's tuning write-back" (rule table note) now means `cow.ecology.params {action: save_defaults}` (dev-only) for DraoiHexWorldEcology parameters; rule records are edited in the file and reloaded.



## Spec-6 resolutions (2026-11-18, user)

These settle open points raised while amending. Each item supersedes contradicting text above, including the world-sim review amendment.

1. **Glaciation is two rules** (`glaciation_alpine`, `glaciation_tundra`), so the table has **18** rules. The ids are provisional; DraoiHexWorldEcologySuccession authors them.
2. **"Not protected"** reads `terrain.is_protected`, a single field covering all protected cells (corridor sites, Pass, RiverCrossesBarrier, Hearth, Nexus, world-throne). There are no separate per-flag fields.
3. **`succession_rules.json`** loads strictly and fails loudly (R1).

## Draoi layer amendment (2026-11-21)

The platform gained the Draoi layer (PD-011 to PD-014, @docs/specs/applications/draoi/draoi.md). DraoiHexWorldEcologySuccession's resolver runs synchronously inside DraoiHexWorldEcology's step 10, so it follows DraoiHexWorldEcology into the Draoi package. See the matching section in @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md and the World-Sim Kit's "Draoi layer amendment". This supersedes contradicting text above, including the paths in Placement. Nothing was built. **No succession design decision changes.**

**Pure logic in package `DraoiHexWorldEcology`** (depends on `DraoiHexWorld`, Weather and Hydrology only; scheduler-agnostic; no module, bus, save or debug-domain wiring; tests in `<Package>/Testing/`): the `ISuccessionResolver` seam, rule evaluation and counters, recovery multipliers and `acceleration`, one-shot legacy, hashed marker years, `SuccessionFields`, `ApplyBiomeTransition` and the `terrain.is_protected` field. The resolver is called from `EcologySimulation::Run` at step 10 and stays optional: without it, triggers are produced and counted but no biome changes. It is not a separate sim and has no `Capture`/`Commit` of its own.

**Stays in CoW:** `SuccessionModule` (hands its resolver object to the ecology adapter), the save participant (data half via the `DraoiHexWorld` codec), `SuccessionDebugDomain` hosted by EcologyTestbed, the `cow.succession.*` commands, and publishing `BiomeTransitionComplete` on the bus as a notification (DraoiHexWorldWeather applies the new biome the next week). DraoiHexWorldAssetBundle behaviour is unchanged: no participant, no packs in v1.

**Rule schema and loader are Draoi mechanism; the rule table is CoW content.** The `succession_rules.json` schema, validator and loader (unknown field ids rejected, `INUNDATION`, `to: none`, strict R1 validation) live in the package. The envelope `cow.succession_rules`, the path `Assets/CoW/Global/Succession/succession_rules.json`, the 18 shipped rules, their thresholds and the legacy tables stay in CoW. A game authors its own table.

**Reworded:** "DraoiHexWorldEcologySuccession is pure CoW-Shared logic" and the `Cluiche/CoW/Shared/Succession/` path read as the package. "Registers the resolver with EcologyModule via ModuleRef" reads as the CoW module injecting its resolver object into the sim at initialise. Acceptance criteria are unchanged.

**Open design question.** See DraoiHexWorldEcology question 9 (resolver in the Ecology package or its own).

## Status

**Status:** `Approved` (2026-10-18; HexWorldInspector consumer amendment added 2026-11-16). DraoiHexWorldEcology amendments folded into the DraoiHexWorldEcology spec. No plan yet; create `draoihexworldecologysuccession.plan.md` when implementation starts. Interview done the same day: synchronous resolver, recovery as rules, one-shot legacy, natural ignition in DraoiHexWorldEcology. **Amended 2026-11-17 (DraoiHexWorldHydrology; aligned to locked GDD 2026-11-17, CHANGE-048):** new water and ice rules, Lake ↔ land transitions, new source `INUNDATION`, marker-only `to: none` rules, `pre_glacial_biome`, 17 rules; status stays `Approved`; thresholds now set (104 / 52 / 26 / 260 weeks, Decade band). Smaller calls made in drafting: tundra proxy, Forest Edge excluded, hashed marker years, DraoiHexWorldEcologySuccession's own debug domain, Ocean/Lake no transitions.

Amended 2026-11-18 (world-sim review decisions).
