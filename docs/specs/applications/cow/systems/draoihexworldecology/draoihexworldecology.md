# System Spec: DraoiHexWorldEcology

**Parent:** @docs/specs/applications/cow/cow.md  
**Testbed:** required ([ecologytestbed.md](../ecologytestbed/ecologytestbed.md))  
**Design source:** `Output Docs/GDD/08_SystemsDeepDive/A1_Ecology/` (DesignDocs repo; `A1_EcologySystem.md`, `A1_TechnicalSpec.md`, `A1_TuningParameters.md`, `A1_AuthoringDebug.md`, `A1_EdgeCaseMatrix.md`, `A1_PrototypeTestbed.md`, `A1_ProductionBacklog.md`; locked 2026-10-12, re-locked 2026-11-17 CHANGE-048 and 2026-11-18 CHANGE-051)  
**Conflicts resolved here:** [draoihexworldecology-gdd-conflicts.md](draoihexworldecology-gdd-conflicts.md) (C1–C14, interviewed 2026-10-18)  
**Consolidated 2026-12-14.** Folded in: product review (2026-10-19), HexWorldInspector amendments (2026-10-20), dependency audit (2026-11-13), DraoiHexWorldHydrology split and locked-GDD alignment (2026-11-17), ecology expansion (2026-11-18), world-sim review amendment items 1–13 (2026-11-18), Spec-6 resolutions R1–R4 (2026-11-18), Draoi layer amendment (2026-11-21), and the 2026-12-14 spec audit (facts checked against code at `5763a1084`; Hydrology readiness decisions of 2026-12-13 adopted for ecology). 2026-12-18 readiness audit (ecology-readiness-audit.md: A1 to A19, U1 to U8 and cross-feature reconciliation R1 to R12) folded in. Superseded designs are under Resolved Design Decisions. Git keeps the old text.

**Gameplay Domains:** persistence, debug

## Summary

DraoiHexWorldEcology is the cell ecology of a hex world: **plants and animals per cell**. Every cell carries plant biomass (producer nodes), animal populations (consumer nodes, juvenile and adult), dead matter (detritus), soil nutrients (pools), transients, pressure fields and history. Seasonal, yearly, decadal and century rules run over those values, and booms, crashes, migrations, drought, disease, fire and recovery emerge from them; nothing is spawned on a schedule.

```
nutrient.soil ──uptake──► producers (plants) ──eats──► consumers (animals)
      ▲                                                     │
      └──── decay ◄── detritus (carrion, waste) ◄── deaths ─┘
   + weathering, ash, fish-run die-off          − leaching, river-mouth outflow
```

Who eats whom is a data-driven **flow graph**. Nutrients move downstream along rivers and settle where floods spread them. The year has a rhythm from data: **seasonal visitors** arrive from map edges and leave in autumn, and **fish runs** come up rivers, spawn and die, carrying an upstream nutrient pulse. Both draw on off-map reservoirs, so a bad year on the map shrinks next year's arrivals.

Inputs: World Generation provides the world, DraoiHexWorldWeather the weekly precipitation, temperature and snow, DraoiHexWorldHydrology the soil moisture, river flow, floods, inundation and ice, and the CoW calendar the bands. DraoiHexWorldEcology tracks the stress that builds toward biome succession and hands triggers to an optional succession resolver (DraoiHexWorldEcologySuccession). Its CoW adapter supplies DraoiHexWorldWeather's seasonal temperature baseline.

This spec builds **Layer 1** of the GDD's three layers: the analytical cell layer, which always runs. Population tokens (Layer 2) are [draoihexworldecologyherds.md](../draoihexworldecologyherds/draoihexworldecologyherds.md); this spec declares the hooks Layer 2 needs (Layer 2 hooks). Dragon inputs (tick step 9) are an interface only. Local instantiation (Layer 3) is deferred.

**Map sizes:** Small 66×42 (2,772 cells), Standard 80×52 (4,160 cells), Large 104×64 (6,656 cells; the release performance gate).

## Goals

1. **Data-only roster and food web.** Species, producers, nutrient pools, detritus and who eats whom load from records. Code never names a species, functional group, producer, pool or trophic role (TechnicalSpec §1a, extended). A richer web is a data change.
2. **Band-gated pipeline.** The GDD steps run at the Season, Year, Decade and Century boundaries, each as a full-grid pass, with no `delta_scale`. Predation, starvation and reproduction (steps 5 to 7) run every Season at the GDD's per-Season rates.
3. **Pure cell logic, testable alone.** The per-cell equations run on one cell with no neighbours and no inputs (`StepCell`, `isolate_cell`). The same code runs grid-wide in the game.
4. **Defined ecology state.** Thriving, Stable, Stressed and Collapsed come from a hysteretic health index (C4).
5. **Succession counters.** A data rule table covers every succession transition; DraoiHexWorldEcology evaluates it through extended DiaRules (per-rule counters and `on_fail` actions) and raises triggers with a `pressure_source` (C7).
6. **Deterministic.** Same world, data, inputs and step count give bit-identical state at any thread count. Randomness comes only from the ecology random streams.
7. **Save/load.** Ecology state round-trips, and a reload continues bit-identically.
8. **Observable.** Debug card, DiaCellLayers layers, per-cell detail rows with the change ledger, sim-hosted `cow.ecology.*` commands, profiling, metrics and health.
9. **Performance.** Season band ≤ 16 ms in Release at Large with the shipped default graph (about 24 nodes: 4 producers, ~15 consumers, 2 detritus, 1 pool, plus 2 seasonal species), the nutrient pass, the seasonal pass and **steps 5 to 7** (predation, starvation, reproduction; they run every Season, so the Season band is the heaviest repeating band and Feature 4 measures it against this gate). Small ≤ 6.7 ms, Standard ≤ 10.0 ms. Reported gate.
10. **Closed nutrient books.** Nutrient mass changes only through declared sources and sinks; a conservation test checks every band.
11. **A year with a rhythm.** Seasonal visitors and fish runs change cell values over the year from data alone, and reservoirs carry one year's effect into the next.

## Non-Goals

- **Dragon pressure (step 9), hunts, Full Fight, Cultivated Ground.** Interfaces declared; built with S-4.
- **Population tokens (Layer 2).** Its own system spec, on top of this one. Layer 3 is deferred.
- **Succession transition rules, legacy modifiers and recovery stages.** DraoiHexWorldEcologySuccession owns them. DraoiHexWorldEcology provides the counters, the resolver seam and the apply API.
- **Weather and water on the ground.** DraoiHexWorldWeather owns precipitation and temperature; DraoiHexWorldHydrology owns soil moisture, ground water, runoff, rivers, lakes, floods and ice. DraoiHexWorldEcology moves no water and rolls no `year_quality` (C6). The GDD `water_dragon_emission` write is dropped; dragon water goes through DraoiHexWorldWeather's influence API.
- **Feedback into hydrology.** DraoiHexWorldEcology supplies no `WaterSinkInputs`; Hydrology's sinks stay neutral (see Future Extensions).
- **Event display and naming** (D4), **world generation**, **player-facing visuals** (StrategicMapTestbed).
- **An off-map world.** The only off-map state is one reservoir per seasonal species. Hard edges and lifeboats stand (C10).
- **Year-quality scale.** The GDD's `YEAR_QUALITY_*` values belong to the testbed's pinned-climate presets, not to ecology fields.
- **Breadth extensions** (Future Extensions).

## Architecture

### Placement

Three layers, dependencies pointing down (PD-011 to PD-014, @docs/specs/applications/draoi/draoi.md), mirroring Weather and Hydrology:

| Part | Path | Namespace |
|---|---|---|
| Pure sim, package `DraoiHexWorldEcology` | `Draoi/HexWorld/DraoiHexWorldEcology/` | `Draoi::HexWorld::Ecology` |
| Package test helpers | `Draoi/HexWorld/DraoiHexWorldEcology/Testing/` | same |
| Package tests | `Draoi/Tests/DraoiTests/Ecology/` | |
| CoW adapter | `Cluiche/CoW/World/Ecology/` | `CoW::Ecology` |
| Adapter tests | `Cluiche/CoW/Tests/Ecology/` | |
| Content | `Cluiche/Assets/CoW/Global/Ecology/` (succession rules in `Global/Ecology/Succession/`) | |

**Package dependencies:** `DraoiHexWorld` (core, incl. `CompositeCellFields`), `DraoiHexWorldWeather`, `DraoiHexWorldHydrology`, and Dia (`DiaParallelExecutor`, `DiaCondition`, `DiaRules` (extended with counter rules), `DiaScalarField` (pressure fields), `DiaAttribute` with its `Curve` kind over DiaUtilityAI `ResponseCurve`, `DiaPathfinding` grid search, `DiaMaths`, DiaCore). One way: HexWorld ← Weather ← Hydrology ← Ecology. The package is scheduler-agnostic (state in, state out): no `SimModule`, bus, save participant, debug domain, file or envelope I/O, and it never names SimPU or a step chain.

**The package holds:** the record schemas, validators and compilers (species, flow graph, succession rules) as pure functions from parsed JSON to typed tables; `EcologyParameters` (the bound struct); `EcologyFields`; the cell equations, grid passes, nutrient cycle, seasonal presence, ecology state, succession rule evaluation (through extended DiaRules) and the resolver seam; event detection; the ledger; `EcologySimulation` with the band scheduler (`Step`, `Capture`/`Run`/`Commit`), the Layer 2 hooks and the two random streams; the baseline fill function; the odd-q `CFieldTopology` adapter over `HexTopology` that runs the pressure fields on `DiaScalarField`; test helpers.

**The CoW adapter holds:** `EcologyModule` and `EcologyStage` (on the World-Sim Kit), input latching, messages, `EcologyFieldOffer` (the layer offer, as `HydrologyFieldOffer` lives in CoW), the save participant, the debug domain and commands, layer and history registration, the pack and start-state participants, health and metrics, envelopes and asset paths, and the shipped content.

### Stage and weekly step

World Step kicks one step per game week, stages in order `["weather", "hydro", "ecology"]` (`Cluiche/CoW/Shared/WorldSimNames.h`). `EcologyStage` is `CoW::WorldStep::WorldStepStageBase<EcologySimulation, EcologyEntry, EcologyStepLatch>` (`Cluiche/CoW/World/WorldStep/WorldStepStageBase.h`), like `WeatherStage`. It gets the revision trio, `MutationQueue` (128) for tuning, paint and biome edits, the discard rule, visit generation, `IsReady` semantics, and the `cow.ecology.step_ms` / `cow.ecology.discarded_steps` metrics from the base. Module instances go in the hosting stage's manifests (the testbed and game stage manifests), not in `cow_main.diaapp`.

```
SimPU
  └─ EcologyModule (CoW adapter)
       HoldGeneration in DoStart until subscribed
       WorldGenerationComplete → EcologySimulation::Initialise(world, records, params, seed)
       WorldGenerationFailed   → no initialise; health Failing
       EcologyStage : WorldStepStageBase<EcologySimulation, EcologyEntry, EcologyStepLatch>
         LatchInputs(latch, key):  ParamBinding snapshot, drain MutationQueue,
                                   due bands = bands completed by this week's last day (>= Season),
                                   point the week input at weather's and hydro's working copies
                                   (through IWeatherWorkingView / IHydroWorkingView)
         RunStep(sim, latch, exec): AccumulateWeek(input); if due bands: StepBands(bands, exec)
         PublishCommit(sim, day):   ecology events, succession output, world-board summaries
       implements CoW::Weather::IBiomeSeasonalBaseline → WeatherStage::SetBaselineProvider
```

**Every week** the stage runs: `RunStep` adds the week into the Season accumulators (cheap, no grid pass). **On a boundary week** it then steps every due band, smallest first. This resolves kit Open Question 1 as the kit did on 2026-11-18: the template is kept and `EcologyStepLatch` carries the due bands; no kit change is needed.

**Reading this week's inputs.** Ecology is last in the chain, so like Hydrology (hydrology-module.md, test 26) its `Run` reads the **working** copies that `weather` and `hydro` wrote earlier in the same `Run`: `WeatherSimulation::GetWorkingFields()` and the Hydrology working fields. The adapter builds an `EcologyWeekInput` of pointers into those arrays at `LatchInputs`; `Run` reads them only, and only after the earlier stages' `Run`. Week 13 counts toward its own Season by construction. Nothing reads ecology's state from another stage in the same step.

**Working-view seams.** The adapter reaches those working copies through two CoW interfaces, `IHydroWorkingView` and `IWeatherWorkingView`, found through `ModuleRef` (pattern: `IWeatherWorkingView` in `Cluiche/CoW/World/Hydrology/HydrologyInputResolver.h`). Neither the Weather nor the Hydrology module exposes its working copy to ecology any other way.

The bus is used for notifications only. Ecology does not accumulate on `WeatherUpdated` or `HydrologyUpdated`.

### Inputs (defaulted arrays)

`EcologyWeekInput` is a package struct of `const` per-cell array pointers, like Hydrology's `WaterInput`. A null pointer means "absent" and the documented default applies, so the package always runs with or without Weather or Hydrology data (tests, hand-built grids, the testbed's pinned climate).

| Field | Source (CoW adapter fill) | Default when null |
|---|---|---|
| `precipitation` | Weather `WeatherFields::precipitation` | the pinned-climate preset's seasonal `rainfall_baseline` map, per biome |
| `temperature` | Weather `WeatherFields::temperature` (normalised [0, 1]) | the seasonal temperature baseline maps |
| `snowPack` | Weather `WeatherFields::snowPack` | 0 |
| `soilMoisture` | Hydrology `HydrologyFields::soilMoisture` (the raw store) converted to wetness [0, 1]: store / effective soil capacity, 1.0 on inundated cells, exactly as `HydrologySnapshot::SoilMoisture` does (Feature 7 task 0 picks the accessor) | water from `precipitation` (the Season mean), as before Hydrology |
| `riverFlow`, `meanFlow` | Hydrology `riverFlow`, `meanFlow` | ratio 1.0 on the static river course |
| `flooded` | Hydrology `flooded` (u8) | 0 |
| `inundated` | Hydrology `HydrologySimulation::Inundated()` (u8, per cell; the committed value, so **one week behind** during a step; accepted, while `flooded` is the same-step working value) | 0 |
| `ice` | Hydrology `ice` | 0 |
| `passability` | Hydrology `passability` (`Dry/Wet/Fordable/Deep/Frozen`) | `Dry` on land |
| `lowFlowWeeks` | Hydrology `lowFlowWeeks` (u16) | 0 |
| `minMeanFlow` (scalar) | Hydrology parameter `flood.min_flow`, from the hydro stage's latched snapshot | none; with no Hydrology the flow ratio is 1.0 on the static course, so the scalar is unused |

Hydrology's other week counters (`inundatedWeeks`, `exposedWeeks`, `glacierWeeks`, `glacierFreeWeeks`) are not ecology inputs: succession rule conditions read them through the `hydro` slot. Hydrology's `hydro` slot (`HydrologyFieldContribution`) does not carry them yet. **Ecology Feature 1's first task extends it** (pre-approved, U4) with `inundated`, `mean_flow`, `inundated_weeks`, `exposed_weeks`, `low_flow_weeks`, `glacier_weeks` and `glacier_free_weeks`, because Feature 1 validates the shipped hydrology rules against that slot.

**Temperatures are normalised [0, 1].** Weather's temperature is normalised, so every ecology temperature value (baseline maps, seasonal `temperature_above` / `temperature_below`, fit curves) is too. When `EcologyModule` is present its provider is the source of truth for the seasonal baseline; Weather's own table is the fallback when no provider is set.

**Season mapping (GDD A1 TechnicalSpec 13.4, CHANGE-048).**
- `water` = mean of the 13 weekly `soilMoisture` values (`soil_wetness_accumulator / 13`).
- River floor: `ratio` = Season mean of weekly `min(1, riverFlow / max(meanFlow, minMeanFlow))` (`river_flow_ratio_accumulator / 13`); `floor = RIVER_FLOOR_MIN + (RIVER_FLOOR_MAX − RIVER_FLOOR_MIN) × ratio`; on river cells `water = max(water, floor)`. The floor never reaches 0 (DECISION-065). `RIVER_FLOOR_MIN/MAX` are ecology parameters.
- Inundated cells: `water = 1.0`, and they count as aquatic habitat (Aquatic ecology).
- `flood_weeks_accumulator` counts weeks with `flooded` or `inundated`.
- A frozen river reads as `Frozen` passability, never as low water.

### Grid

`HexTopology` / `HexPathGrid(width, height)` from DraoiHexWorld: flat-top, odd-q offset, index `y * width + x`, directions `0..5` (NE, N, NW, SW, S, SE), `kNoCell` past hard edges, no wrap (C10). The GDD's axial equations go through `NeighbourAt`.

### Biomes

Biomes are World Generation's `BiomeRegistry` (`Draoi/HexWorld/DraoiHexWorld/BiomeRegistry.h`; content `Cluiche/Assets/CoW/Global/World/biomes.json`, format `draoi.biomes`). Cells store `BiomeIndex` (`uint8_t`, `kNoBiome = 0xFF`, `DraoiHexWorld/CellVocabulary.h`). Ids keep the `Biome.` prefix (`Biome.Grassland`, `Biome.BurnedAshland`, …).

- **Tags replace biome lists:** "any land biome" is `biome.tag.land`; the registry's tags are land, water, aquatic, wet, cold, hot, forest, open, fuel, mountain, volcanic, succession.
- **Roles:** `Ocean`, `Lake`, `Fallback`. An unknown id resolves through `ResolveOrFallback` (logged once).
- **Biome `fuel` tag** means "has a fire-succession rule". It never gates ignition (Natural fire).
- `Biome.Volcanic` (primary, eruption ash) and `Biome.BurnedAshland` (fire succession) are different ids.
- **Per-biome ecology values** are maps in the ecology params sidecar, `ecology.biome.<column>`, `keyRef: draoi.biomes/biomes[].id`, complete over the registry: `rainfall_baseline` (per season), `temperature_<season>` (normalised [0, 1]), `soil_depth`, `density`, `producer_target`, `consumer_target`, `water_optimum`. Per-biome starts (pool starts, producer starts) and `biomeGrowth` are fields on the node records in `flow_graph.json`, so a new node carries its own starts. There is no ecology biome file.

### Data: parameters and records

**Parameters** are a DiaAttribute `ParameterFile` (`Dia/DiaAttribute/ParameterFile.h`):
- Sidecar `Global/Ecology/ecology_parameters.schema.json`, format **`draoi.ecology_params`**, owns each value's kind, range and default; cross-field rules are sidecar `constraints`. There is no base `ecology_parameters.json`.
- Strict load; a fault is health Failing. Shipped data is gated by `dia validate schema`.
- Packs `Global/Ecology/Packs/<id>.ecology.json` are sparse `draoi.ecology_params` documents applied atomically with `ApplyPack`.
- `ParamBinding<EcologyParameters>` (`Dia/DiaAttribute/ParamBinding.h`) is snapshotted in `LatchInputs` once per step and passed to the sim. Init-only keys (`init.*`) are refused by `params set` with a Warning and take effect at the next `Initialise` (Hydrology decision 1 and 17 pattern).
- Fit terms (water fit, temperature fit, health curves) are values of the DiaAttribute **`Curve` kind** (`AttributeKind::Curve`, a `ResponseCurve` definition; settable by key, hashed, packable), authored in the sidecar. Curves only (the cluster-type catalogue is a records file, below). The kind, and a bell shape (`kBell`) on `Dia::UtilityAI::ResponseCurve`, come from the Dia spec `docs/specs/applications/dia/systems/diaattribute/curve-kind.md` (its own approval); Feature 1 depends on it.
- Per-pool nutrient rates (`leach_rate`, `transport_rate`, `flood_silt_rate`, and the per-biome `weathering` map keyed by biome id) are fields on the pool records in `flow_graph.json`, not params. A new pool stays a data change; they are tuned through `records {action: reload}`. The ash target pool is the one pool record with `receives_ash: true` (exactly one, validated at compile; there are no string params).

**Records** (authors add entries) load as raw `Json::Value` through package validators, like `BiomeRegistry` (`JsonDefinitionLoader` deserialises through DiaReflect and nothing in CoW or Draoi uses it); sidecar validation stays with `dia validate schema`. Records **fail loudly** (R1): any fault puts the module in health Failing naming the file, record and field, and the ecology stage refuses to run. There is no fallback roster or fallback graph.

| File | Envelope | Content |
|---|---|---|
| `Global/Ecology/species.json` | `cow.species` | per-species parameters, `habitat`, functional-group tags, `tokenised` (Layer 2), optional `seasonal` block |
| `Global/Ecology/flow_graph.json` | `cow.flow_graph` | nodes and edges; pool records carry the per-pool rates and `receives_ash`; node records carry per-biome starts and `biomeGrowth`; `fuel` on grass, shrub and tree producers, `cover` on shrub and tree |
| `Global/Ecology/event_catalogue.json` | `cow.event_catalogue` | the cluster-type catalogue (drought front, predator wave, disease bloom shipped) |
| `Global/Ecology/Succession/succession_rules.json` | `cow.succession_rules` | the 18 rules as a DiaRules `RuleSet` plus ecology's fields; content owned by DraoiHexWorldEcologySuccession |

Every file and sidecar is catalogued in `WorldAssetKinds.h` (Feature 1's first task fixes the rows: the `draoi.ecology_params` / `draoi.ecology_start` ids, the stale `Ecology/biomes.json` row and its assertion in `TestWorldAssetKinds.cpp`, the succession rule path under `Ecology/Succession/`, and a new `flow_graph.json` row), paths resolve through `PathStore`, and `FileWatcher` reloads records and params in dev builds (`flow_graph.json` and `event_catalogue.json` included) (the biome registry does not hot-reload). The schemas and validators are package code; envelopes, paths, pack handling, `dia validate schema` wiring and the shipped tables are CoW. A game supplies its own tables.

**Conditions** (succession rule `conditions`, seasonal `spawn.conditions`) are DiaCondition `ConditionExpr` (AND/OR/NOT) over a **`CompositeCellFields`** context (`Draoi/HexWorld/DraoiHexWorld/`, new in core, Feature 1) with a cell cursor. It chains several `IConditionContext`s, later contexts overriding earlier slots. Ecology builds one from WorldGen's (`terrain`, `biome`), Hydrology's (`hydro`), its own (`ecology`, plus a live `biome` slot built from `EcologyFields::biome` that overrides WorldGen's, so `biome.tag.*` stays correct after a transition) and Succession's (`succession`) when present. Leaves are `{op, slot, field, value}`; paths are `slot.field`: `ecology.producer.grass`, `hydro.flooded`, `terrain.elevation`, `biome.tag.land` (slot `biome`, field `tag.land`). Load validation uses `ConditionExpr::Validate(const IConditionContext&, outErrors)`. DraoiHexWorldEcology registers its committed fields under slot `ecology`, including `river_overlay` (read by Succession's dry riverbed rule). **Rule loading:** a rule whose conditions name a slot that is not registered (Succession or Hydrology absent) is **disabled** with one Warning per rule and shown on the card; an unknown field in a registered slot, an unknown biome or any schema fault fails loudly (health Failing, R1). Paint and preset selection may use `CellSelectorSet`.

### State (structure of arrays)

`EcologyFields` holds one `DynamicArrayC` per field, indexed by cell.

- **Abiotic:** `biome` (`BiomeIndex`), `elevation`, `slope`, `water`, `temperature`, `snow_covered`, `soil_depth`, `inundated`.
- **Season accumulators (saved):** `precipitation_accumulator` (the no-Hydrology water source), `soil_wetness_accumulator`, `river_flow_ratio_accumulator` (river cells), `flood_weeks_accumulator`, the latest `temperature` and snow, reset each Season. A mid-Season save restores them.
- **Flow-graph nodes:** dense `[node × cell]` arrays by compiled node index:
  - producers: one biomass array per producer node; `seed_bank` is one per-cell field shared by land producers
  - consumers: `juvenile` and `adult` per species, as fractions of `max_density_per_cell` [0, 1] (C14); absent = 0
  - detritus: one array per detritus node
  - pools: one array per pool node
- **Transients:** `ash`, `disease_load`, `fire_intensity`, `drought_stress`.
- **Off-map reservoirs (saved, not per cell):** per seasonal species, a cohort ring `reservoir[species][cohort]`.
- **Pressure fields:** `prey_scent`, `predator_scent`, `dragon_scent`, `carrion_scent`, `water_gradient`. Each is a `Dia::ScalarField` (double-buffered, with decay and neighbour propagation) over an odd-q `CFieldTopology` adapter in the ecology package that wraps `HexTopology`. Serial; a determinism test covers it. Feature 4 owns it.
- **Ecology state:** `ecology_state`, `health`, `state_streak` (signed Seasons past a band edge; `int8_t` in the fields, saved as an `F32` field with an integer range), `recovering`, `recovering_count`.
- **Succession:** `succession_pressure[rule × cell]` (C7), the per-rule counters held in DiaRules per-instance state.
- **History (year counters owned by Feature 4):** `years_since_fire`, `drought_years`, `last_dragon_visit`, `local_extinction_flags`, `years_low_herbivore_inflow` (consecutive years with herbivore inflow below `low_inflow_threshold`; saved, not read from the ledger), plus the tended fields (declared, unused until step 9; saved state like `route_memory`).
- **Saved-field list.** Every new saved field from Features 4, 5 and 11 (`recovering_count`, latest `passability`, `low_flow_weeks`, `frozenWeeks`, `lowFlowMax`) is added by its owning feature to the Draoi saved-field list; Feature 8 saves whatever the list holds. `WorldCellFields::kMaxFields` goes 128 → 256 (Feature 2 owns the edit; Draoi core, user-approved 2026-12-18).
- **Food satisfaction:** `food_satisfaction[species × cell]` from step 4 (read by Layer 2 and the panel; not saved, recomputed each band).
- **Static geography (derived at init):** `river_overlay` (the static course), `corridor_node`, `hearth_site`, `nexus_node`, `world_throne_type`, `route_memory` (C11), `downstream`, `river_mouth`, `upstream_order`, `edge_distance`.

`year_quality` and a `rainfall` field are not stored (C6).

### Initial state (C11)

`Initialise(world, records, params, seed)` derives everything from World Generation (`Draoi/HexWorld/DraoiHexWorld/WorldStructure.h`); World Generation's schema is unchanged.

| Field | Source |
|---|---|
| `slope` | largest elevation difference to any neighbour, normalised |
| `river_overlay` | `Cell::waterSource == WaterSource::River` |
| `corridor_node` | `Cell::terrainFlags & TerrainFlag::Pass` |
| `hearth_site`, `nexus_node`, `world_throne_type` | `SiteSet` (DraoiHexWorld core), built by World Generation's `SiteRegistry` (Terrain package) |
| `downstream`, `river_mouth`, `upstream_order` | `Cell::downstream` (direction 0..5 or `kNoDirection`); a mouth is a river cell whose downstream neighbour has role Ocean or Lake |
| `edge_distance` | `Dia::Pathfinding::MultiSourceSteps` (`Dia/DiaPathfinding/GridSearch.h`) seeded from map-edge land cells |
| pools | per-biome starts on the pool records, varied ± by seeded noise (DiaMaths) |
| `soil_depth` | per-biome sidecar map, varied ± by seeded noise (DiaMaths) and reduced by slope |
| `route_memory` | base value, raised on river and corridor cells (EcologySystem §5.1, §5.3) |
| producers, populations | per-biome starts on the node records; species seeded where affinity > 0, at affinity × the biome's `density` |
| reservoirs | each seasonal species' `reservoir.initial` |
| ecology state | `Stable`, streak 0 |

### Tick pipeline (C5)

The CoW calendar (`Cluiche/CoW/Shared/CoWCalendar.h`: `TimeBand`, `ResolveBand`) never skips days, so every boundary is visited once at any speed. `ResolveBand` returns only the largest band a day completes, so the due set is every band `>= Season` up to it (use `>=`). Each step runs **once per boundary at its band's rate**; the GDD's `delta_scale` is dropped. Schedule per EcologySystem §7:

| Band | Steps, in order |
|---|---|
| Season | 1 inputs (Season means from the accumulators), natural ignition and fire spread, 2 `water_gradient` sources, 3 producers with `band: Season`, 4 foraging, **S1** seasonal presence, **5 predation and carrion, 6 starvation and disease, 7 reproduction (every Season, at the GDD's per-Season rates, breeding windows by season)**, **N1** nutrients, 8 migration intent, 9 scent (no-op until S-4), ecology state, succession rules with `band: Season` (e.g. fire rules, whose `fire_intensity` decays fast) + resolver `Resolve` (step 10), resolver `OnSeason`, 12 evidence (declared no-op until Layer 3) |
| Year | 8 full move, 9 full (no-op), 11 guardrails, succession rules with `band: Year` + resolver `Resolve` (step 10), resolver `OnYear`, resolver `OnCommit`, **S2** reservoir year |
| Decade | 3 producers with `band: Decade`, 10 succession rules with `band: Decade` (incl. the hydrology rules) + resolver `Resolve`, seed drift, lifeboat recolonization |
| Century | 10 major succession, 11 legacy recolonization |

Succession rules may use any band from Season to Century; each is evaluated at its own band. S1 runs before steps 5 to 7, so seasonal visitors and fish runs breed, starve and are hunted like any consumer while they are present; there is no separate feast pass and no births booked at departure or spawning. The package names the bands `EcologyBand {Season, Year, Decade, Century}` (see Public Interfaces).

Year, Decade and Century boundaries are also Season boundaries (364 = 4 × 91). Bands run smallest first on the same step. **Each step is a full-grid pass, step-outer** (EcologySystem §6). Neighbour reads use the stable copy taken at the start of the pass and **gather** inflow in direction order 0..5, so results are order-independent. Every modified field is clamped at the end of its step (TechnicalSpec §3).

Step 9 and step 12 are declared no-ops (step 9 until S-4, step 12 until Layer 3), kept so the schedule numbers stay stable.

Steps have no hard-coded roles: "producers" means every producer node of that `band`; steps 4–7 run every Season over consumer nodes and their edges in compiled evaluation order. Detritus decay runs in N1; carrion is made in step 5 and eaten through ordinary `eats` edges.

**Step 2 (`water_gradient` sources).** After step 1:
```
source(cell) = 1.0                       if cell.inundated or the cell's biome role is Ocean or Lake
             = clamp(cell.water, 0, 1)   otherwise
water_gradient(cell) = max(water_gradient_after_spread_and_decay(cell), source(cell))
```
Spread and decay are the `DiaScalarField`'s (through the odd-q adapter). A source scale is the first tuning knob if dry cells with high wetness swamp the gradient.

### Ecology flow graph

Loaded from `flow_graph.json`; `species.json` holds per-species parameters joined by id. Node ids are `StringCRC`.

| Node kind | Per-cell state | Shipped nodes |
|---|---|---|
| `pool` | amount | `nutrient.soil` |
| `producer` | biomass | `producer.grass`, `producer.shrub`, `producer.tree` (tagged `fuel`), `producer.aquatic` |
| `consumer` | juvenile, adult | the roster |
| `detritus` | amount | `detritus.carrion`, `detritus.waste` |

A decomposer is a consumer whose `eats` edges point at detritus, or in the simple case a detritus node's `decay` edge (the shipped graph uses decay edges).

| Edge | From → to | Parameters |
|---|---|---|
| `eats` | consumer → producer, consumer or detritus | `preference`, `efficiency`, `life_stage` (`adult`, `juvenile`, both), `reach` (`cell` or `coastal`) |
| `uptake` | producer → pool | `rate`, `half_saturation` (Michaelis-Menten) |
| `returns` | producer or consumer → detritus | `fraction` |
| `decay` | detritus → pool | `rate` per Season, scaled by water and temperature fit curves |

Producer and consumer nodes may carry tags; tag sums give named totals (`producers_total` is the sum over producer nodes, fire fuel the sum over `fuel`-tagged producers). Functional-group tags stay on consumers and are used by layers, succession conditions and history groups.

**Compile at load.** `CompileFlowGraph` builds flat index tables: node arrays by kind, `eats` edges in CSR form both ways (food of each eater, eaters of each food), and an evaluation order by derived trophic level. The hot loop reads only these. Compilation is deterministic.

**Validation (load fails, health Failing):** every edge names an existing node of an allowed kind; every consumer has an `eats` edge and every producer an `uptake` edge; every node that can die has a `returns` edge and every detritus a `decay` edge (closed books). `eats` cycles are allowed (omnivory, cannibalism); trophic level breaks cycles at the lowest-preference edge and the order is shown in the panel. Warnings, not failures: a node nothing eats, a pool nothing takes up, a consumer whose only food never shares a biome with it.

**Equations stay the GDD's** (TechnicalSpec §4–§5), rewritten over edges. The shipped graph encodes the GDD roles, and a **role-equivalence golden** proves the generic code with the shipped graph matches the role-based equations on the reference grid (Feature 3).

Other systems see node fields by id (`producer.grass`, `nutrient.soil`) through `GetView()` and the `ecology` condition slot.

### Ecology state (C4)

Each Season, after step 4, per land cell:
```
H = curve_prod (producers_total / biome.producer_target)
  + curve_cons (consumer_total  / biome.consumer_target)
  + curve_water(water           / biome.water_optimum)
```
Each term is a weighted `ResponseCurve` (default: linear, clamped; weights 0.4 producers, 0.4 consumers, 0.2 water, GDD A1 Tuning §14). Default bands: Thriving ≥ 0.75, Stable ≥ 0.50, Stressed ≥ 0.25, otherwise Collapsed. The state moves **one tier at a time**: down after `state_down_seasons` (2) Seasons in a row below the tier, up after `state_up_seasons` (4) above it. `recovering` is set while a Stressed or Collapsed cell's `H` has risen for `recovering_seasons` in a row; it is a flag, not a fifth state. Water cells compute `H` from aquatic producers and consumers only.

### Succession rules (C7, C9)

`succession_rules.json` has one rule per transition: `{id, from, to, source, direction, band, conditions, increment, decay}`. It is a **DiaRules `RuleSet`** (guard → action ids) plus ecology's extra fields (`from`, `to`, `source`, `direction`, `band`). The shipped file has **18 rules**: 12 stress and recovery rules plus 6 hydrology rules (inundation, exposed lakebed, dry riverbed marker, two glaciation rules, glacial retreat). DraoiHexWorldEcologySuccession owns the content; DraoiHexWorldEcology owns the schema, evaluates every rule, and ships the file so it can run before Succession exists.

**Evaluation through extended DiaRules.** The counter mechanism is the Dia spec `docs/specs/applications/dia/systems/diarules/counter-rules.md` (its own approval; Feature 5 depends on it): per-rule `on_fail` actions and per-instance rule state (one counter per rule per instance, with increment, decay and threshold), evaluated over an `IConditionContext` with a cell cursor and batch-friendly for 6,656 cells × 18 rules. A rule's pass action adds `increment`, its `on_fail` action subtracts `decay` (not below 0), and reaching 1.0 raises the trigger. Ecology holds no hand-built counter loop.

- `from` is a biome id or tag expression; `to` is a biome id or `none` (marker-only, e.g. `DRY_RIVERBED`: the trigger is raised, Succession sets the marker, no `ApplyBiomeTransition`, counters stay).
- `source`: `DROUGHT`, `FIRE`, `OVERGRAZE`, `DISEASE`, `DRYING`, `COLD`, `INUNDATION`, `RECOVERY` (the recovery rules), `FORCED` (debug `apply_transition` and Succession's forced transition; carried on the trigger, no rule has it).
- `direction`: `forward` or `recovery`. Recovery rules use `decay: 0` and multiply their increment by the resolver's `GetRecoveryMultiplier(cell)` (1.0 until S-4).
- `band`: any of Season, Year, Decade, Century. Fire rules read `fire_intensity`, which decays fast, so they run at Season; stress rules run at Year; hydrology rules at Decade.
- Hydrology rules run at Decade with `increment: 1.0`, `decay: 1.0`, reading `hydro.*` fields directly. Protected cells use `terrain.is_protected`. The dry riverbed marker rule is the exception: it runs at **Year** and the marker is held for 5 years while the riverbed stays dry (GDD A3 §10b, CHANGE-050).
- At each rule's band, per matching cell: conditions true → counter += increment; else counter −= decay (≥ 0); counter ≥ 1.0 → `Trigger{cell, ruleId, to, source}`.

At step 10 the band's triggers go, in cell-index order, to the `ISuccessionResolver` if one is set. Every trigger, accepted or not, is published as `EcologySuccessionTriggered`. With no resolver, triggers are only published and counted. `GetSuccessionProgress(cell)` (highest forward counter) feeds Succession's 50 % Stressed visual. When a resolver registers, ecology calls its `RegisterCellFields(CompositeCellFields&)` to add the `succession` slot, and calls `OnCommit()` after the band's transitions are applied.

The resolver writes ecology only through the apply API, synchronously inside step 10:
- `ApplyBiomeTransition(cell, BiomeIndex to, LegacyDelta)` sets the biome, applies the legacy deltas once and clamps, and resets every succession counter on the cell. There is no `RemoveLegacy`.
- **Role change (land ↔ water).** When the old and new biome differ in `biome.tag.water`, the cell is re-initialised for its new habitat; nutrients, `soil_depth` and history are kept.
  - **Land → Lake:** land producers go to `detritus.waste` (booked `transition`); aquatic producers are seeded at the new biome's starting map × `transition_seed_fraction`. Land consumers stay for the rest of the band and, at the next step 8, must move out entirely to passable land neighbours (gather, direction order); whatever has nowhere to go becomes carrion (booked `transition`). Aquatic species arrive by ordinary migration.
  - **Lake → land** (exposed lakebed): aquatic producers and aquatic consumers go to detritus (booked `transition`); land producers are seeded at the new biome's starting map × `transition_seed_fraction` (a bare start), and land species recolonize by migration.
  - Both are deterministic and need no draw. `transition_seed_fraction` (default 0.1) is a parameter.
- Succession's output (transitions, rejections, recovery stages) is published by the adapter at the end of the band; each event goes out once (see Events). `OnCommit()` lets the resolver finish its per-band state after the apply calls.

### Natural fire

- **Ignition:** at the Season band, each cell with `biome.tag.land` and fuel > 0 may ignite with `p = base_ignition × drought_fit(drought_stress) × fuel × temperature_fit`, fuel = biomass of `fuel`-tagged producers. Fit terms are curves.
- **Determinism:** draws from the ecology stream in cell-index order.
- **Spread:** `fire_spread_rate` along neighbours (gather); burns fuel biomass into `ash`; sets `fire_intensity`, which fire succession rules read; resets `years_since_fire`.
- **By hand:** `cow.ecology.ignite`.

### Aquatic ecology and coastal feeding (C3)

Cells with role Ocean or Lake run an **aquatic-only** ecology: aquatic producers plus species with `"habitat": "aquatic"`. Aquatic species also live in river and wetland land cells and in **inundated** land cells (CHANGE-048), so a flooded valley gets fish before Succession makes it Lake. Inundated cells suppress land producer growth and cap land-species capacity at `INUNDATED_LAND_CAPACITY`. When a cell becomes Lake, land populations leave through migration and any that can't move are lost. Land species treat Ocean, Lake and `Deep` passability as impassable; aquatic species can't enter dry land.

**Coastal feeding:** an `eats` edge with `reach: coastal` lets a land predator or scavenger feed on aquatic prey in **adjacent** water cells, scaled by `coastal_reach`. Each side gathers from the stable copy (the water cell computes its losses, the land cell its gain), so the result is deterministic. Within river and wetland land cells, `reach: cell` edges apply (how bears eat a fish run). Water cells are permanent `water_gradient` sources.

### Nutrient cycle

DraoiHexWorldEcology owns the nutrients; Hydrology is read, never extended. Pools are flow-graph nodes, so a new nutrient is data. **N1, every Season, step-outer, gather from the stable copy:**

| Sub-step | Effect | Rates |
|---|---|---|
| Decay | each detritus moves `decay.rate × water_fit × temperature_fit` of itself into its pool | `decay` edges |
| Ash | `ash` releases `ash_nutrient_fraction` into the pool with `receives_ash: true`, then clears | param `ash_nutrient_fraction`; pool record flag |
| Weathering | each land cell gains the pool's per-biome `weathering` | pool record map keyed by biome id |
| Uptake | producers took Michaelis-Menten uptake in step 3; N1 books it | `uptake` edges |
| Leaching | the pool's `leach_rate × water` of each pool is lost from land cells | pool record |
| River transport | on river cells, the pool's `transport_rate × flow_ratio` moves to `downstream`; reverse `upstream_order`, gather; at a mouth it leaves the map (Ocean) or enters the Lake cell | pool record; `flow_ratio` = Season mean |
| Flood deposition | cells with `flood_weeks_accumulator > 0` take the pool's `flood_silt_rate × flood_weeks / 13` of the upstream river cell's pool | pool record |

With null hydrology inputs, `flow_ratio` is 1.0 on the static course and nothing floods.

**Books.** Every sub-step writes the ledger under its cause (`nutrient.decay`, `.uptake`, `.leach`, `.transport_in/out`, `.flood_silt`, `.weathering`, `.ash`, `.run_import`). The conservation test checks every band: `Δ total = weathering + ash + run import − leaching − mouth outflow`, to float tolerance.

Growth and the health index read the pools, so overgrazed or burned land changes fertility over time; floodplains get richer and steep wet slopes poorer. Succession conditions can read `ecology.nutrient.soil`.

### Seasonal presence

Any species may carry a `seasonal` block. Seasonal species are ordinary consumers with ordinary edges; what differs is arrival and departure.

```json
"seasonal": {
  "kind": "visitor",                        // "visitor" (map edge) or "run" (river mouth)
  "arrive": { "season": "Spring" },         // or { "temperature_above": 0.55 }   (normalised [0, 1])
  "depart": { "season": "Autumn" },         // or { "temperature_below": 0.35 }
  "entry":  { "edges": ["N", "S"] },        // run: { "water": "Ocean" | "Lake" | "any" }
  "reservoir": { "initial": 0.6, "cap": 1.0, "offmap_survival": 0.85, "offmap_growth": 1.0, "cohort_years": 2 },
  "stragglers": "die",                      // "die" or "stay" (visitors)
  "spawn": { "conditions": { "op": ">", "slot": "terrain", "field": "elevation", "value": 0.3 }, "die_after": true }
}
```

**Reservoirs.** One cohort ring of `cohort_years + 1` scalars per seasonal species (map-wide population mass). **S2, every Year:** the ready cohort × `offmap_survival`, young move up one cohort, the front joins the ready cohort, × `offmap_growth` (1.0 for species that breed only on the map), clamped to `cap`. What returns is what **left the map healthy**: visitors that reached an edge before departure, run young that drifted out of a mouth.

**Visitors (S1).**
- Arrival: on the arrival Season, the ready cohort enters map-edge land cells on the listed edges, split by affinity × available food with a seeded jitter (cell-index order). The cohort empties.
- While present: normal consumers (forage, breed, are hunted, make detritus).
- Migration bias: in the arrival Season step 8 adds an inland pull (−∇`edge_distance`); from one Season before departure a homeward push. Scaled by `seasonal_bias`.
- Departure: adults and juveniles in edge cells on the listed edges return to the reservoir (young to the youngest cohort). Inland stragglers: `die` → carrion, `stay` → residents for the year.

**Fish runs (S1).**
- Arrival: the ready cohort enters at `river_mouth` cells matching `entry.water`, split by the mouths' flow ratio, then moves up in `upstream_order`, splitting at forks by flow ratio, up to `run_reach` cells per Season.
- Blocked: `Frozen` passability or `lowFlowWeeks > run_low_flow_block` stops the run. With null inputs nothing blocks.
- Spawning: run mass reaching cells meeting `spawn.conditions` spawns there; young drift downstream `run_reach` cells per Season; young reaching a mouth join the reservoir.
- Die-off: with `die_after`, spawned adults become `detritus.carrion` (booked `nutrient.run_import`); adults stopped short die where they stop.
- Feeding: predators and scavengers with `eats` edges to the run feed in the cells it passes through ordinary Season predation (step 5); run adults and young breed, starve and are hunted like any consumer while present.

Presence changes four times a year (Open Design Question 3).

### Guardrails (C10)

No off-map world (except the reservoirs). **Lifeboat sources:** map-edge land cells and refugia (slope or tree cover above a threshold, or wetland). At each Decade, a Collapsed land neighbour of a lifeboat has `off_map_recolonization_rate` (0.02) chance per missing functional group to receive a small founding population of a species with affinity for its biome (ecology stream, cell-index order). A global **extinction floor** keeps every species with map affinity above zero somewhere. For tokenised species both go through the Layer 2 hooks.

### Layer 2 hooks

Layer 2 ([draoihexworldecologyherds.md](../draoihexworldecologyherds/draoihexworldecologyherds.md)) runs inside the ecology stage and couples through the footprint contract. DraoiHexWorldEcology provides:

1. **Band hooks.** An optional `IEcologyBandHooks*` on `EcologySimulation` (null = no Layer 2). Feature 4 owns the interface, the band scheduler that calls it and the call-order tests. Hook signatures take `EcologyBand`. Per band pass:
   ```
   for band in due bands (smallest first):
       Season band only:
         OnBandStart(band)          T1 project herds into the species arrays
         <steps 3-7 and S1>
         AfterPopulationSteps(band) T2 gather deltas back into herds, zero the arrays
       <step 8 for this band>
       AfterMigration(band, fields)  Season band: T3 move, T4 lifecycle, T5 fronts
                                  (writes carrion, trampling and route_memory, so fields are mutable)
                                  other bands: T4 lifecycle only
       <rest of the band>
   ```
   **Timing rule:** each band is its own T1..T2 bracket. The **Season band** brackets steps 3 to 7 and S1 (steps 5 to 7 run every Season), on every step that has one, including Year steps. The **Year band has no population bracket**: its step 8 full move excludes tokenised species and only T4 lifecycle runs after it. Herds move only in the Season band (once per Season, after Season step 8). Tokenised density is zero outside the Season bracket, so it is never stored between bands and a save never sees it. Feature 4 measures the larger Season band against 16 ms.
2. **Migration exclusion.** Species with `tokenised: true` are skipped by step 8 and by the seasonal migration bias.
3. **The ledger is always on.** T2 gather and the Layer 2 conservation test read per-cell, per-species population deltas, so the ledger has no off switch.
4. **Random streams.** The package owns two `RandomStream` values, `ecology` (Layer 1) and `ecology.tokens` (Layer 2, token-id order), seeded in `Initialise` from the ecology seed. Both are saved in `cow.ecology`. No `RandomStreamModule` stream is used (it has its own save participant).
5. **Food satisfaction.** `food_satisfaction[species × cell]` (what step 4 gave / what the species wanted) is exposed through `GetView()` and the `ecology` slot.
6. **Guardrails.** For tokenised species the extinction floor asks the hook for live members (`TokenisedMembers(species)`), and lifeboat founding calls `FoundHerd(species, cell, mass)` instead of writing density.
7. **Tokenised seasonal visitors.** Arrival calls `ArriveAsHerds(species, mass, entryCells)` and departure `DepartAsHerds(species, edges)` instead of splitting mass over cells; reservoirs count members returned.

### Events and summaries

Messages are hand-written POD structs in `Cluiche/CoW/World/Ecology/EcologyMessages.h`, as `WeatherMessages.h` and `HydrologyMessages.h` are (no `.diagamemessages` file exists). Event names are `Ecology<Thing>`. Published from `PublishCommit`, once each, for the bands that step:

- `EcologyCellChanged{cell, ecology_state, biome}`: per cell whose state or biome changed.
- `EcologyThresholdCrossed{type, anchor_cell, cell_count}`: connected-cell clusters (flood fill over cells past a threshold). Cluster types are a **data catalogue**, the records file `event_catalogue.json` (`cow.event_catalogue`); drought front, predator wave and disease bloom are shipped entries.
- `EcologyRecolonized{cell, species}` (C13).
- `EcologySeasonalArrival{species, mass, entry_cells}`, `EcologySeasonalDeparture{species, mass_out, stragglers}`, `EcologyRunSpawned{species, cells, mass}`, `EcologyRunBlocked{species, cell, mass}`.
- `EcologySuccessionTriggered{cell, to, source, accepted}`.
- `BiomeTransitionComplete{cell, from, to, nexus_node, hearth_site}` and `BiomeRecoveryProgressed{cell, stage}`: published by `EcologyModule` from the resolver's output (Succession Feature 4 wires it and the subscribers: Weather's `WeatherStage::QueueBiomeChange` and Hydrology's stage biome edit). Their names are fixed because Weather and Hydrology specs already cite them.

Each event is its own message type on the bus. Ecology adds well over a dozen types to Weather's and Hydrology's, which overflows the old limit, so `Bus::kMaxTypes` goes 32 → 64 (Dia, `Dia/DiaMessageBus/Bus.h`; user-approved 2026-12-18; owner Feature 7). No one-envelope workaround is used.

Cluster cell lists are read through `GetLastEvents()`. Ecology events also go to DiaCellHistory (`kind: "event"` DiaValueSchema entries with payload fields). **World summaries** are written to the World Step world board (`WorldStepModule::GetWorldBoard()`, `Blackboard::Set<T>`) at commit; gameplay reads them through `ModuleRef`. The board has 32 slots shared with Weather, so ecology writes at most 3 values: one `EcologyWorldSummary` POD (state counts, nutrient total, group totals for up to 8 tags).

### Parallel execution and performance

Passes split into cell ranges through `Dia::ParallelExecutor::IParallelExecutor::ParallelFor(count, minRange, fn)` (`Dia/DiaParallelExecutor/IParallelExecutor.h`); tests use `SerialExecutor`, the game the kit's `Dia::DeferredStep::CappedParallelExecutor`. Several `ParallelFor` calls per `Run` (one per pass) is the expected shape. Each range writes only its own cells; reductions are serial in range order, so results are bit-identical at any range count. The worker cap includes the coordinator.

### Save/load

The adapter's save participant uses the World-Sim Kit codec (`Cluiche/CoW/World/WorldStep/WorldSimSaveCodec.h`) on top of the DraoiHexWorld codec (`Draoi/HexWorld/DraoiHexWorld/HexWorldSaveCodec.h`):

- Participant id **`cow.ecology`**, format **`draoi.ecology_state`**, registered with `SaveLoadModule::RegisterParticipant`. No in-record version: `GetVersion()` + `SaveRegistry::RegisterMigration`.
- Every non-static field is a `SavedField` (`F32`, `U8`, `U16`). Biomes go through the biome palette (`WriteBiomeCells` / `ReadBiomeCells`). Node arrays carry a **node palette** (CRC list in compiled order), so a reload under an edited graph maps by id and fails `Validate` on a missing node; the species palette likewise.
- Also saved: the Season accumulators, the reservoirs, both package-owned random streams (`ecology`, `ecology.tokens`), and Layer 2's and Succession's records when present.
- `params_hash = ParameterFile::Hash()` (`ParamsHashMatches`); validate ranges come from the layer sidecar. `Validate` runs on every participant before any `Deserialize`, so a load is all-or-nothing.
- Static geography is re-derived on load. Floats round-trip bit-exactly: `HexWorldSaveCodec` gets a `%.9g` float writer (Draoi core; user-approved 2026-12-18; owner Feature 8). Feature 8 saves every field on the Draoi saved-field list, including those later features add (see State).
- **Pending step:** the stage implements the kit's pending save/restore hooks (DFS-005); DiaDeferredStep drains on `SaveManager::OnSaveStarted`. No E1 change.
- Size: about 40 fields × 6,656 cells, well inside `SaveContext::kBufferSize`.

### Change ledger

Every step records **why** values changed. Each band, `EcologyLedger` holds per-cell, per-species deltas by cause:
- populations: births, maturation, deaths by starvation, predation (by predator), disease, Allee and base mortality, migration in/out (by direction), lifeboat founding, seasonal arrival/departure/stragglers, run spawning and die-off
- producers: growth, grazing (by species), wilt, fire, trampling (Layer 2)
- nutrients: the N1 causes
- state: the health terms, and which succession conditions passed or failed

The ledger covers the last band only, is never saved and never feeds back. Equations write their terms as they compute, so it can't drift. Aggregates that need history (e.g. `years_low_herbivore_inflow`) use saved fields. Per-band top causes survive as DiaCellHistory cause events (Debug).

### Debug, tuning and editing (CoW adapter)

The tools belong to DraoiHexWorldEcology, so every stage that hosts it gets them. Every action is a `cow.ecology.*` command and the card calls the same commands.

**Commands** register through the kit's `CoW::Debug::SimCommandSet` (`Cluiche/CoW/Shared/Debug/SimCommandSet.h`) on `SimQueryHostModule`: mandatory `SimHelpInfo` description (≤ 256 chars), category `"ecology"`, owner `"EcologyModule"`, JSON-object arguments (≤ 16 `ValueParam`s), and a partial registration rolls back. The SimPU name cap is 192.

| Command | What |
|---|---|
| `params {action: set\|get\|list\|reload\|save_defaults}` | via `ParamCommandHelper("ecology", file)`; `save_defaults` is dev-only and writes the sidecar defaults |
| `records {action: reload\|list}` | reload `species.json`, `flow_graph.json`, `event_catalogue.json`, `succession_rules.json` |
| `ledger` | the selected cell's ledger |
| `cause` | the cause-event feed for HexWorldInspector |
| `set_field`, `set_species`, `paint` | edit one cell or paint a brush over the `cells.select.*` selection; painting a biome reinitialises the cells |
| `set_ecology_state`, `isolate_cell`, `step_band`, `ignite`, `apply_transition` | debug pokes; `apply_transition` stands in for Succession |
| `find_events` | search recent events |
| `flow_graph` | read-only compiled nodes, edges and trophic order as JSON |
| `seasonal` | read reservoirs, set a ready cohort, force an arrival or departure |

15 names. `cow.world.pack.save_as ecology <id>` is the normal tuning path; start states save through `cow.world.startstate.save_as` (baked terrain only) to `Global/Ecology/StartStates/<id>.ecostate.json`.

**Card and layers.**
- **Card:** season, year, cell count, state distribution, group totals, last band profile, input sources (Weather/Hydrology present or defaulted), Succession present, flow-graph summary (node counts, trophic order, warnings), nutrient total with this band's books, per seasonal species its reservoir and present/away state. Built on Weather's card contract; HTML mockup before build.
- **Layers** (DiaCellLayers, pull `read` + `version()`). Like Hydrology, the CoW adapter offers them through an `EcologyFieldOffer` (`IHexWorldFieldOffer`, `Draoi/HexWorld/DraoiHexWorld/IHexWorldFieldOffer.h`) and the adapter registers the offer with `CellLayerRegistry` through `ServiceStreamReader<CellLayerRegistry>` on `"CellLayerRegistryService"`, on SimPU (otherwise rejected as `WrongProcessingUnit` → Degraded). Schema keys `cow.ecology.layers/<field>`:

  | Layer id | Kind | Source |
  |---|---|---|
  | `ecology.state` | Category | `ecology_state` |
  | `ecology.health` | Float | `health` |
  | `ecology.producers_total` | Float | tag sum over producer nodes (default tracked) |
  | `ecology.producer.<id>` | Float | one per producer node |
  | `ecology.seed_bank`, `ecology.water` | Float | fields |
  | `ecology.nutrient.<pool>` | Float | one per pool |
  | `ecology.soil_fertility` | Float | alias of `ecology.nutrient.soil` |
  | `ecology.detritus.<id>` | Float | one per detritus node |
  | `ecology.group.<tag>` | Float | functional-group density (e.g. `ecology.group.herbivore`, default tracked) |
  | `ecology.species.<id>` | Float | one species' density |
  | `ecology.pressure.<field>` | Float | pressure fields |
  | `ecology.transient.<field>` | Float | `ash`, `fire_intensity`, `drought_stress`, `disease_load` |
  | `ecology.succession_progress` | Float | highest forward counter |
  | overlay `ecology.migration` | draw callback | top-3 migration arrows, decimated (no vector layer kind, no 2D arrow primitive; ~60k primitives at Large otherwise), respects `DroppedCount()` |
  | overlay `ecology.runs` | draw callback | run fronts and spawning cells |
  | overlay `ecology.clusters` | draw callback | event clusters |
- **Detail rows:** a `CellDetailRegistry::Register(grid, "ecology", builder)` provider (≤ 64 rows, one selected cell) plus hover extras: every field, per-species juvenile/adult, food satisfaction, and the cell's ledger by cause. Species are grouped and the selected group expands. DiaCellLayers owns the inspector and selection; DraoiHexWorldEcology builds neither.
- **History:** per-cell series need `cells.history.track`; ecology events go to DiaCellHistory as `kind: "event"` entries. The state distribution is shown on the card, in metrics and on the world board (one `EcologyWorldSummary`), not as a DiaCellHistory aggregate. There is no in-game time-series panel: long-run analysis is HexWorldInspector's.
- **Cause events:** each band, per region and tracked layer, the top `cause_events_per_region` (3) ledger causes as `cow.ecology.cause {group, layer, cause, delta, cells}` events, `cells` = the top `cause_cells_per_event` (8) contributors `[{q, r, delta}]` (HexWorldInspector Why panel). This also keeps Season-band causes on a Year step.
- **Instrumentation:** `DIA_PROFILE_SCOPE` per step, `DIA_TRACE_ZONE` per band; metrics from the base (`step_ms`, `discarded_steps`) plus `cow.ecology.band_ms` with `MetricInfo` (FullWorldTestbed R5), cells per state and events per band; health via `IHealthReporter`: Failing on record/param faults or `WorldGenerationFailed`, Degraded on rejected layer registrations. Ecology does not call `Sample()`: `HistoryDriverModule` samples after every stage commits.
- **World assets:** `EcologyPackParticipant` (kind `ecology`, sparse `draoi.ecology_params`) and `EcologyStartStateParticipant` (kind `ecology_start`, applied through the `set_field`/`paint` edit path). The edit set is cumulative and sparse; a re-`Initialise` clears it.

### Logging

Channel `ECO`.
- **Info:** load/reload complete (counts, paths), defaults written, guardrail events (recolonization, extinction-floor recovery), init-only keys deferred.
- **Warning:** unknown biome resolved to the fallback role (once per id), clamped values (field, cell, range), refused `params set` of an init-only key.
- **Error:** record or sidecar validation fails (file, record, field), world/field dimension mismatch.

## Public Interfaces

```cpp
namespace Draoi::HexWorld::Ecology {

    // Per-cell input arrays for one week; null = absent, documented default applies.
    struct EcologyWeekInput {
        const float* precipitation = nullptr;  const float* temperature = nullptr;  const float* snowPack = nullptr;
        const float* soilMoisture  = nullptr;  const float* riverFlow   = nullptr;  const float* meanFlow = nullptr;
        const uint8_t* flooded = nullptr;      const uint8_t* inundated = nullptr;  const float* ice = nullptr;
        const uint8_t* passability = nullptr;  const uint16_t* lowFlowWeeks = nullptr;
        float minMeanFlow = 0.0f;              // Hydrology `flood.min_flow`
    };

    // The package's band enum; hook and resolver signatures use it. CoW's TimeBand stays CoW's. Owned by Feature 2.
    enum class EcologyBand : uint8_t { Season, Year, Decade, Century };

    struct EcologyRecords { /* species roster, CompiledFlowGraph, succession rules (DiaRules RuleSet), event catalogue */ };
    bool LoadSpecies(const Json::Value&, SpeciesRoster& out, LoadReport& report);
    bool CompileFlowGraph(const Json::Value& flowGraph, const SpeciesRoster& species,
                          CompiledFlowGraph& out, LoadReport& report);
    bool LoadSuccessionRules(const Json::Value&, const Dia::Condition::IConditionContext& fields,
                             SuccessionRuleTable& out, LoadReport& report);

    struct CompiledFlowGraph {
        uint32_t NodeCount(NodeKind kind) const;
        NodeIndex Find(Dia::Core::StringCRC id) const;     // kNoNode if absent
        EdgeSpan  FoodOf(NodeIndex eater) const;           // eats edges, CSR
        EdgeSpan  EatersOf(NodeIndex food) const;
        const NodeIndex* EvaluationOrder() const;          // derived trophic level
    };

    class EcologySimulation {
    public:
        bool Initialise(const WorldStructure& world, const BiomeRegistry& biomes, const EcologyRecords& records,
                        const EcologyParameters& params, uint32_t seed);
        void Step(const EcologyParameters&, const EcologyWeekInput&, uint64_t stepDay,
                  Dia::ParallelExecutor::IParallelExecutor&);                 // synchronous: accumulate + due bands
        // Thread-neutral deferred form; Run touches only the working copy.
        void Capture(const EcologyLatch& latch);
        void Run(const EcologyWeekInput& input, Dia::ParallelExecutor::IParallelExecutor& executor);
        void Commit();
        void StepCell(uint32_t cell, EcologyBand band);                      // one cell, no neighbour passes

        // Succession seam (C9)
        void SetSuccessionResolver(ISuccessionResolver* resolver);         // nullptr = triggers only published
        void ApplyBiomeTransition(uint32_t cell, BiomeIndex to, const LegacyDelta& legacy);
        float GetSuccessionProgress(uint32_t cell) const;

        void SetBandHooks(IEcologyBandHooks* hooks);                        // Layer 2; nullptr = none
        void QueueDragonInput(const DragonEcologyInput& input);             // declared; ignored until S-4

        EcologyView GetView() const;                                        // values by node index + id lookup
        const EcologyLedger& GetLastLedger() const;
        const EcologyEvents& GetLastEvents() const;
        const EcologyStepProfile& GetLastProfile() const;
        const SeasonalReservoir& GetReservoir(NodeIndex species) const;
        void SetReservoirReady(NodeIndex species, float mass);              // debug
        void SetIsolated(uint32_t cell, bool isolated);                     // debug
        void RegisterCellFields(CompositeCellFields& fields) const;         // slots `ecology` and live `biome`, committed state
        void RestoreCommitted(const EcologyFields& fields);
    };

    // Fills Weather's per-biome seasonal temperature from the ecology sidecar maps.
    float SeasonalTemperature(const EcologyParameters& params, BiomeIndex biome, Weather::Season season);

    enum class TriggerSource : uint8_t { Drought, Fire, Overgraze, Disease, Drying, Cold, Inundation, Recovery, Forced };
    struct Trigger { uint32_t cell; Dia::Core::StringCRC ruleId; BiomeIndex to; TriggerSource source; };  // `to` may be none (marker-only)

    class ISuccessionResolver {
    public:
        virtual ~ISuccessionResolver() = default;
        virtual void Resolve(const TriggerList& triggers, EcologySimulation& sim, SuccessionOutput& out) = 0;   // step 10
        virtual void OnYear(const EcologyView& view, SuccessionOutput& out) = 0;
        virtual void OnSeason() = 0;
        virtual void OnCommit() {}                                                   // after the band's transitions
        virtual void RegisterCellFields(CompositeCellFields& fields) {}              // adds slot `succession`; default no-op
        virtual float GetRecoveryMultiplier(uint32_t cell) const = 0;
    };

    class IEcologyBandHooks {                                               // Layer 2
    public:
        virtual ~IEcologyBandHooks() = default;
        virtual void OnBandStart(EcologyBand band, EcologyFields& fields) = 0;            // T1 (Season band)
        virtual void AfterPopulationSteps(EcologyBand band, EcologyFields& fields,
                                          const EcologyLedger& ledger) = 0;               // T2 (Season band)
        virtual void AfterMigration(EcologyBand band, EcologyFields& fields) = 0;        // T3-T5 (Season), T4 otherwise
        virtual float TokenisedMembers(NodeIndex species) const = 0;
        virtual void FoundHerd(NodeIndex species, uint32_t cell, float mass) = 0;
        virtual void ArriveAsHerds(NodeIndex species, float mass, const CellSpan& entryCells) = 0;
        virtual float DepartAsHerds(NodeIndex species, const EdgeSet& edges) = 0;         // returns mass out
    };
}

namespace CoW::Ecology {
    class EcologyModule : public Dia::ApplicationFlow::SimModule,
                          public CoW::Weather::IBiomeSeasonalBaseline {
    public:
        float GetBaseline(uint32_t biome, Draoi::HexWorld::Weather::Season season) const override;   // → SeasonalTemperature
        const Draoi::HexWorld::Ecology::EcologySimulation& GetSimulation() const;
        void RegisterSuccessionResolver(Draoi::HexWorld::Ecology::ISuccessionResolver* resolver);
        IWorldAssetParticipant& GetEcologyPackParticipant();
        IWorldAssetParticipant& GetEcologyStartStateParticipant();
    };
}
```

Signatures are indicative; names follow Hydrology's built shape and are fixed in the feature specs.

## Features

| # | Feature | Description | Spec | Status |
|---|---------|-------------|------|--------|
| 1 | Data & Flow Graph | Package: species, flow-graph and succession-rule schemas, validators and loaders (raw `Json::Value`); `CompileFlowGraph` (CSR, trophic order); `EcologyParameters` + sidecar (per-biome maps, `Curve` values); `event_catalogue.json` (`cow.event_catalogue`); per-pool rates, `receives_ash`, per-biome starts and `biomeGrowth` on the node records; the shipped graph and roster. Also owns, first: `CompositeCellFields` in DraoiHexWorld core and the `hydro` slot extension in Hydrology (U4, A1), and the `WorldAssetKinds` fix with its test (A7). CoW: envelopes, paths, `dia validate schema`, fail-loudly health. Needs the Dia curve-kind spec. TDD | [ecology-data.md](ecology-data.md) | Approved (2026-12-18) |
| 2 | Cell State & Initialise | `EcologyFields`, `EcologyBand`, derived geography (C11) incl. `MultiSourceSteps` edge distance, seeded pools and soil, starting populations, `SeasonalTemperature`, `RegisterCellFields`, `WorldCellFields::kMaxFields` 128 → 256 (Draoi core, approved), test helpers (hand-built grids, input fakes). TDD | [ecology-cell-state.md](ecology-cell-state.md) | Approved (2026-12-18) |
| 3 | Cell Equations | Steps 1, 3–7, 12 over the compiled graph; uptake, births, maturation, Allee, competition, starvation, age-weighted predation, scavenging, `returns`, disease, clamping, food satisfaction; `StepCell`; the ledger; the role-equivalence golden and non-GDD graphs (omnivore, scavenger that hunts, two-pool producer). TDD | [ecology-cell-equations.md](ecology-cell-equations.md) | Approved (2026-12-18) |
| 4 | Grid Passes | The band scheduler (`Step`, `Capture`/`Run`/`Commit`, due-band order; steps 5 to 7 run in the Season band) and the Layer 2 hooks (`IEcologyBandHooks` on `EcologyBand`, call-order tests). Step 2, steps 8 and 11, pressure fields (`DiaScalarField` through the odd-q `CFieldTopology` adapter), the Year counters (`drought_years`, `years_since_fire`, `years_low_herbivore_inflow`, `local_extinction_flags`), migration solver (group softmax, river and corridor modifiers, passability), coastal feeding, lifeboats, extinction floor, seed drift, natural fire, `years_low_herbivore_inflow`; step-outer gather; executor bit-identity; the 16 ms Season gate plus the combined Season+Year+Decade+Century measurement. TDD | [ecology-grid-passes.md](ecology-grid-passes.md) | Approved (2026-12-18) |
| 5 | Ecology State & Succession | Health index + hysteresis (C4), rule evaluation through extended DiaRules (forward, recovery, marker-only, hydrology rules; bands Season to Century), recovery multiplier, the resolver seam at step 10 (`Trigger{cell, ruleId, to, source}`, `OnCommit`, `RegisterCellFields`), `ApplyBiomeTransition`. Needs the Dia counter-rules spec. TDD | [ecology-state-and-succession.md](ecology-state-and-succession.md) | Approved (2026-12-18) |
| 6 | Event Detection | Cluster detection from the catalogue, recolonization, change set, seasonal events. TDD | [ecology-events.md](ecology-events.md) | Approved (2026-12-18) |
| 7 | EcologyModule & Stage | CoW: `EcologyStage` on `WorldStepStageBase`, weekly latch over weather and hydro working copies, due bands, `Capture`/`Run`/`Commit`, pending save hooks, HoldGeneration/`WorldGenerationComplete`/`Failed`, messages, world-board summaries, `IBiomeSeasonalBaseline` → `SetBaselineProvider`, module instances in the stage manifests; `IHydroWorkingView` / `IWeatherWorkingView`; `Bus::kMaxTypes` 32 → 64 (Dia, approved). Hydrology is built, so it fills every input array | [ecology-module.md](ecology-module.md) | Approved (2026-12-18) |
| 8 | Ecology Save/Load | `cow.ecology` participant on the kit codec, node/species/biome palettes, accumulators, reservoirs, streams, every field on the saved-field list; `%.9g` float writer in `HexWorldSaveCodec` (Draoi core, approved); save/continue/load/continue round-trip | [ecology-save.md](ecology-save.md) | Approved (2026-12-18) |
| 9 | Ecology Debug & Tools | Command model first (15 commands), then card (mockup gate), layers and overlays, detail rows with the ledger, cause events, history events, pack and start-state participants, instrumentation, health | [ecology-debug.md](ecology-debug.md) | Approved (2026-12-18) |
| 10 | Nutrient Cycle | N1 sub-steps, per-pool rates, books and conservation test, null-input defaults; nutrient layers, save fields and card books when 7–9 exist. TDD | [ecology-nutrient-cycle.md](ecology-nutrient-cycle.md) | Approved (2026-12-18) |
| 11 | Seasonal Presence | S1 and S2, reservoirs, visitors and runs, blocking, spawning, die-off, the four events, `seasonal` command, `ecology.runs` overlay, reservoir save; one visitor and one run species in the shipped roster. TDD | [ecology-seasonal-presence.md](ecology-seasonal-presence.md) | Approved (2026-12-18) |
| 12 | Presets & Regression | Package + CoW: ecology presets (format `draoi.ecology_preset`: pinned climate GOOD/AVERAGE/BAD, drought decade, overgrazing, fire season, blocked run, reservoir crash), layer goldens via `CellLayerGolden.h`, the long-run checks as `SLOW_` tests (bounded populations, closed nutrient books over 100 years, determinism). Mirrors Hydrology Feature 6 | [ecology-presets-and-regression.md](ecology-presets-and-regression.md) | Approved (2026-12-18) |

**Build order:** Dia curve-kind and DiaRules counter-rules before F1/F5; then 1 → 2 → 3 → 5 → 4 → 6 → 10 → 11 → 12 (all package work on hand-built grids and null or fake inputs) → 7 → 8 → 9. Features 10 and 11 need 3 and 4; 11 needs 10. Layer 2 follows Features 1–12 and EcologyTestbed tuning.

**Routed elsewhere.** The stage, scenarios, walkthrough and the DraoiHexWorldSimRunner Ecology adapter (headless runs) are **EcologyTestbed** features. Transition rules, legacy and recovery are **DraoiHexWorldEcologySuccession**.

## Binding Decisions

| ID | Decision | How it applies |
|----|----------|----------------|
| PD-001 | StringCRC for ids | Species, node, functional-group and rule ids are `StringCRC`; fields store indices |
| PD-002 | ProcessingUnit/Phase/Module architecture | `EcologyModule` is a SimModule on SimPU in CoW; consumers find it through `ModuleRef`, never singletons |
| PD-004 | No STL containers in public APIs | `DynamicArrayC`/`DynamicArray`; views expose accessors |
| PD-011–PD-014 | Draoi layer | Pure sim in `DraoiHexWorldEcology` with no modules or wiring; adapter in CoW |
| AD-003 | GDD owns design intent | GDD A1 owns mechanics and constants; deviations listed below |
| AD-005 | One stage per testbed | DraoiHexWorldEcology owns no stage; EcologyTestbed hosts it |

## Deviations from GDD A1

All folded back (CHANGE-046, CHANGE-048, CHANGE-051). Numbers are stable because other specs cite them.

1. One biome id set from the registry (C1, C2); lore names are regions.
2. Ocean and Lake run aquatic-only ecology with coastal feeding (C3).
3. Ecology state is a hysteretic health index; four states plus a `recovering` flag (C4).
4. No `delta_scale`; EcologySystem §7's schedule; step-outer passes (C5).
5. *Withdrawn 2026-11-13* (no next-frame deferral exists).
6. `year_quality` dropped from ecology (C6).
7. `succession_pressure` in the cell schema; counters from a data rule table (C7).
8. Succession runs on ecology's bands through `ISuccessionResolver` and writes only through `ApplyBiomeTransition` (C9).
9. Hard map edges; lifeboats; odd-q grid (C10).
10. Slope, soil, river, corridor and route memory derived at init (C11).
11. The recolonization event is defined (C13).
12. EcologyTestbed's guided scenarios track Succession's real transitions and recovery stages (C8).
13. Stale GDD references fixed: 16 ms at Large, JSON saves (C12).
14. Populations are fractions of `max_density_per_cell` (C14).
15. Layer 1 only here; step 9, Layer 2, Layer 3 deferred or separate.
16. Ecology owns its tools; one EcologyTestbed.
17. Natural ignition.
18. `years_low_herbivore_inflow` stands in for "migration routes severed".
19. Water is Hydrology's; thin step 2 is Cluiche-specified.
20. The food web is a data flow graph (DECISION-136).
21. Nutrient cycle (DECISION-137).
22. Seasonal presence and off-map reservoirs (DECISION-138).
23. Layer 2 is its own spec with persistent herds (DECISION-139).
24. Predation and carrion, starvation and disease, and reproduction (steps 5 to 7) run every Season at the GDD's per-Season rates, not once per Year at the end of Winter (readiness audit U5, 2026-12-18). Seasonal visitors and runs breed, starve and are hunted like any consumer while present. Fold back through the GDD session.

## Dependencies

**Built:**
- World Generation (Done 2026-11-13), incl. `Cell::downstream`, `SiteSet`/`SiteRegistry`, the `BiomeRegistry` and `Global/World/biomes.json`.
- DraoiHexWorld core: `WorldCellFields`, `CellSelectorSet`, `HexWorldSaveCodec`, `CellVocabulary`.
- DraoiHexWorldWeather package and CoW `WeatherStage` (incl. `GetWorkingFields`, `SetBaselineProvider`).
- World-Sim Kit (CoW): `WorldStepStageBase`, `MutationQueue`, `WorldSimSaveCodec`, `SimCommandSet`, `ParamCommandHelper`, `WorldStepModule` world board. DiaDeferredStep (incl. `CappedParallelExecutor`), DiaParallelExecutor.
- DiaAttribute (`ParameterFile`, `ParamBinding`), DiaCondition, DiaRules (`RuleSet`), DiaScalarField (`CFieldTopology`), DiaUtilityAI `ResponseCurve`, DiaPathfinding `GridSearch`, DiaBlackboard.
- DiaCellLayers (incl. `Testing/CellLayerGolden.h`), DiaCellHistory (engine scope), DiaValueSchema, `SimQueryHostModule`, DiaSaveGame, `RandomStream` / `RandomStreamModule`, `CoWCalendar` and GameSpeedController, DiaMessageBus.

- **DraoiHexWorldHydrology** (Done: F1–F6 and coupled spin-up), incl. `Inundated()`, the stage's latched params and working-fields access. Its `hydro` slot gains the week counters, `inundated` and `mean_flow` in Ecology Feature 1 (pre-approved, U4).

**Pending approval:**
- **Dia curve-kind spec** (`docs/specs/applications/dia/systems/diaattribute/curve-kind.md`): `AttributeKind::Curve` and `ResponseCurve` `kBell`. A Dia change with its own approval; Feature 1 depends on it.
- **Dia counter-rules spec** (`docs/specs/applications/dia/systems/diarules/counter-rules.md`): per-rule `on_fail` actions and per-instance counter state in DiaRules. A Dia change with its own approval; Feature 5 depends on it.
- **Engine limit edits, user-approved 2026-12-18 (U7):** `Bus::kMaxTypes` 32 → 64 (Dia; owner Feature 7), `WorldCellFields::kMaxFields` 128 → 256 (Draoi core; owner Feature 2), a `%.9g` float writer in `HexWorldSaveCodec` (Draoi core; owner Feature 8).

**Optional at run time:** DraoiHexWorldEcologySuccession (no resolver → triggers only published; `apply_transition` by hand). Layer 2 (no hooks → none).

**Required by:** DraoiHexWorldEcologySuccession, DraoiHexWorldWeather (baseline provider), DraoiHexWorldEcologyHerds, EcologyTestbed, FullWorldTestbed, HexWorldInspector, and later S-4, StrategicMapTestbed, B1, B2, C3, D4.

## Test Strategy

**Package unit tests** (`Draoi/Tests/DraoiTests/Ecology/`, hand-built grids, null or fake inputs):
- Records: valid files, out-of-range values, unknown references, missing keys → load fails with file/record/field named.
- Initialise: derived slope, river, corridor, mouths, edge distance; seeded soil deterministic; populations follow affinity.
- One group per equation (TechnicalSpec §4–§5): growth, breeding in season, maturation, juvenile 2× predation, Allee below `min_viable`, competition, pack bonus, starvation, group totals, food satisfaction.
- Ecology state: one bad Season doesn't drop a tier; down after `state_down_seasons`; up after the longer streak; one tier per move; `recovering`.
- Succession: counters rise and decay; trigger at 1.0 with `to` and `source`; reset after `ApplyBiomeTransition`; one-shot legacy; recovery keeps progress and multiplies; marker-only rules; triggers in cell-index order; fire deterministic and scales with drought and fuel.
- Grid passes: migration conserves population; pressure fields decay; Ocean, Lake and `Deep` impassable to land species; coastal feeding symmetric; lifeboats seed only Collapsed neighbours.
- Inputs: with fake hydro arrays `water` follows the Season mean of `soilMoisture`, the river floor follows `riverFlow`, inundated cells get `water = 1` and aquatic habitat; with null arrays the precipitation default applies.
- Flow graph: each validation rule; deterministic compile; stable trophic order with cycles; role-equivalence golden; an omnivore graph stays bounded.
- Nutrients: conservation every band; order-independent transport along `downstream` only; mouth outflow; floods enrich only flooded cells; leaching rises with water.
- Seasonal presence: arrival and departure per edge; stragglers; run forks, `run_reach`, ice and low-flow blocks; die-off books `run_import`; a bad year gives smaller arrivals after `cohort_years`.
- Layer 2 hooks: call order per band on Season-only and Year steps; tokenised species skipped by step 8; density zero outside brackets.
- Determinism: bit-identical after 40 years with `SerialExecutor` vs 1, 3, 17 ranges and reversed order. `Step` vs `Capture`/`Run`/`Commit` give the same fields; poisoning an input array after `Capture` changes nothing (DFS-002).
- Layer goldens (Features 3–5): `CellLayerGolden.h` on the default tracked layers plus `ecology.state` and `ecology.health`, over a fixed grid and roster after a fixed band count (Package golden file under the ecology test folder).

**Adapter tests** (`Cluiche/CoW/Tests/Ecology/`): a Season steps once per boundary after week 13 is accumulated; no band between boundaries; in a chain with weather and hydro the ecology `Run` sees their same-step working copies; Weather gets a baseline for every registry biome; save at year 5, continue to 10, load year 5, continue to 10: identical (incl. mid-Season and mid-run).

**Performance (Feature 4):** Season and Year bands at Large in Release with the capped executor and the shipped graph, against 16 ms, with a per-step profile; Small and Standard against 6.7 / 10.0 ms; the combined four-band step reported.

**Proof:** EcologyTestbed scenarios and `SLOW_` long-run checks (Feature 12 supplies the presets).

## Open Design Questions

1. **What does the Century step cost?** The worst case is Season + Year + Decade + Century in one `Run`, never budgeted. Feature 4 measures it at Large in Release. If it badly exceeds the slack, split the channel or make the Century band incremental (an ecology design change).
2. **Starting constants.** The health weights (0.4 / 0.4 / 0.2) and bands (0.75 / 0.50 / 0.25) have GDD values (A1 Tuning §14); the streak lengths, `coastal_reach`, the aquatic roster and `RIVER_FLOOR_MIN/MAX` do not. EcologyTestbed tunes them first. Do they get locked in the GDD or stay sidecar defaults?
3. **Is one step per Season fine enough for runs and visitors?** If runs read as jumps, add a light weekly presence pass in `RunStep` (runs advance and spawn weekly). The stage already runs weekly, so this needs no World Step change.
4. **What does the generic graph cost, and how is a rich web kept stable?** CSR keeps the loop index-only, but more edges cost more, and validation catches broken books, not boom-bust collapse. Options: a per-biome active node set (also the answer to memory past ~40 species), skipping zero-density food, and a "web health" card check (any node trending to zero over N years).

## Future Extensions

Not built here; each becomes an amendment or its own spec. Names are also in BACKLOG.

| Idea | Fits the graph? | Shape |
|---|---|---|
| Pathogens as nodes | Mostly data | `pathogen` node kind with `infects` edges; spreads with herds; replaces `disease_load` |
| Pollinators and insects | Data | seasonal consumers plus a `pollinates` edge boosting a producer |
| Plant structure | New state | layered producers with shading, seed dispersal; changes Succession's inputs |
| Regional adaptation | New state | per-region trait drift per species |
| Invasive species | Data + events | introductions that outcompete natives |
| Vegetation water feedback | Hydrology seam exists | Ecology fills Hydrology's `WaterSinkInputs` (`etMultiplier` from transpiring producer biomass, `draw` from drinking) through a CoW `IWaterSinkProvider`; neutral today |

## Resolved Design Decisions

1. **Biome enum → registry (2026-11-18, world-sim review item 9).** The shared 13-value `Biome` enum in `TerrainEnums.h` (with `BiomeFromId`, `IsGeneratedBiome` and the consumer-amendments widening that once gated Feature 2) was replaced by World Generation's data `BiomeRegistry`, `BiomeIndex`, roles and tags. One list, one palette, one name table still holds, in data. The `Biome.` id prefix stays (the audit of 2026-12-14 corrected the claim that it had been dropped).
2. **`biomes.json` and `ecology_parameters.json` in `Global/Ecology/` → sidecar maps (2026-11-18, item 1).** `BiomeProfile` and the ecology biome file were removed; per-biome values are complete sidecar maps keyed by the registry; there is no base parameters file.
3. **Fallback roster and graph → fail loudly (2026-11-18, R1).** A bad record or graph once fell back to `FallbackEcologyData` with health Degraded; now it is health Failing and the stage refuses to run, so tuning never silently runs on data nobody authored.
4. **Self-scheduled season → World Step stage (2026-11-13), then kit stage base (2026-11-18, item 2).** The `mSeasonPending` next-frame deferral, deviation 5 and the old Open Question 1 were deleted; `Capture`/`Commit` are explicit points. The stage derives `WorldStepStageBase` with the latch carrying due bands (kit Open Question 1, resolved 2026-11-18).
5. **Accumulate on `WeatherUpdated` → read working copies in `Run` (2026-12-14 audit).** Following built Hydrology, ecology reads weather's and hydro's same-step working copies instead of accumulating bus messages, so the step is self-contained and replayable.
6. **Interfaces → defaulted input arrays (2026-11-21, Draoi amendment).** `IEcologyWeatherInput`, `IEcologyHydrologyInput`, `WeatherSnapshotInput`, `HydrologySnapshotInput` and `StubWeatherInput` became `EcologyWeekInput` with null defaults. Hydrology became an always-linked package rather than a soft module dependency.
7. **Baseline: interface stays at the CoW edge (2026-12-14 audit).** The Draoi amendment said `IBiomeSeasonalBaseline` would become an output array. Built Weather instead keeps the CoW `IBiomeSeasonalBaseline::GetBaseline(biome, season)` provider and turns it into the package's per-cell `SeasonalBaselineInput`. Ecology supplies the pure `SeasonalTemperature` and the CoW module implements the provider. The baseline is parameter data, so there is no step lag.
8. **Placement → Draoi package + CoW adapter (2026-11-21; paths fixed 2026-12-14).** CoW-Shared `Cluiche/CoW/Shared/Ecology/` and `Modules/` were replaced by the Hydrology layout.
9. **Messages: codegen → hand-written (2026-12-14, Hydrology readiness 11).** `cow_worldsim.diagamemessages` was never created; messages are hand-written like Weather's and Hydrology's. Names follow `Ecology<Thing>` (item 5), so `CellEcologyChanged`, `EventThresholdCrossed`, `BiomeSuccessionTriggered`, `SeasonalArrival` etc. were renamed. Cluster types became a data catalogue (item 6).
10. **Format ids `cow.*` → `draoi.*` (2026-12-14, Hydrology readiness 4).** `cow.ecology_params` / `cow.ecology_state` became `draoi.ecology_params` / `draoi.ecology_state`, plus `draoi.ecology_preset`. The participant id is `cow.ecology` (was `ecology`). The `WorldSimNames`/`WorldAssetKinds` sweep in Hydrology Feature 3 covers ecology.
11. **Commands (2026-11-18, item 4, R2).** `tuning.set`, `tuning.save`, `reload_data` and `inspect` were replaced by `params`, `records` (which now includes `flow_graph.json`) and DiaCellLayers' `cells.*`. 15 names; the cap is 192.
12. **Flat conditions → `ConditionExpr` (2026-11-18, item 8).** `{field, op, value}` AND-lists became DiaCondition expressions over `WorldCellFields`.
13. **Breadth-first search → `MultiSourceSteps` (2026-11-18, item 12).**
14. **Fire fuel → `fuel`-tagged producers (2026-11-18, item 9).** "grass + shrub + tree" became a tag sum; biome `fuel` never gates ignition.
15. **Hard-wired nutrient rates → per-pool data (2026-11-18, item 10).**
16. **Linear health terms → `ResponseCurve` (2026-11-18, item 11).**
17. **`IParallelExecutor` home.** It was ecology's, then `Dia::DeferredStep` (2026-11-12), then said to be DiaThreading (2026-11-21); it is built as `Dia::ParallelExecutor` in `Dia/DiaParallelExecutor/`.
18. **Water moved to Hydrology (2026-11-17).** Ecology lost water flow and the Decade water table; a thin step 2 and the hydrology mapping remain.
19. **Ledger off switch removed (2026-12-14).** A build flag could once turn the ledger off for the perf gate; Layer 2's gather and conservation need it, so it is always on.
20. **Same-tick Season+Year ledger loss (resolved 2026-10-19).** Per-band cause events in DiaCellHistory keep the Season band's causes.
21. **Rule count 17 → 18 (R4).** Glaciation is two rules.
22. **Stub weather location (Draoi amendment Open Question 8).** Resolved by item 6: null arrays plus package `Testing/` input fakes. The shared shape (2026-12-14): `<Package>/Testing/<Package>TestInputs.h` owns defaulted per-cell arrays, uniform setters fill one array each (untouched = null = neutral), and a `ForWeek`-style accessor hands out the package input struct. Weather ships `WeatherTestInputs.h` and Hydrology `HydrologyTestInputs.h` (`OwnedWaterInput`); Ecology ships `EcologyTestInputs.h` (an `OwnedEcologyWeekInput`) with its first task. `FixedWaterInput` stays in `WaterInput.h`: `HydrologyRunner::RunFixed` and the module's `fixed_input` config use it in production.
23. **Succession placement (Draoi amendment Open Question 9, 2026-12-14, user: Succession is not shelved).** The **mechanism** (rule schema, evaluation, counters, triggers, the `ISuccessionResolver` seam, `ApplyBiomeTransition`) stays in `DraoiHexWorldEcology`, so a game can run ecology with no resolver. The **resolver** (transition decisions, legacy, recovery stages, glaciation memory) is its own Draoi package, `DraoiHexWorldEcologySuccession`, which depends on Ecology, like Herds. Its per-cell state (`pre_glacial_biome`, legacy markers, recovery stage) is registered under its own `WorldCellFields` slot `succession`, not `ecology`.
24. **Lake ↔ land re-initialisation (Succession Open Question 3, 2026-12-14).** `ApplyBiomeTransition` re-initialises a cell whose role changes (Succession rules); previously it only set the biome, which left land producers growing in a lake.
25. **One shared `WorldCellFields` → `CompositeCellFields` (2026-12-18, U1).** The rule-condition slots (`terrain`, `biome`, `hydro`, `ecology`, `succession`) were read as one context, but each system keeps its own, and the `biome` slot reads the generated world, so it went stale after a transition. A generic `CompositeCellFields` in DraoiHexWorld core chains the contexts; ecology adds a live `biome` slot from `EcologyFields::biome`. A rule naming an unregistered slot is disabled with a Warning; other faults still fail loudly.
26. **Curves in the sidecar as JSON → DiaAttribute `Curve` kind (2026-12-18, U2, A18).** Sidecar values could only be Float, Int, Bool or Enum, and `ResponseCurve` had no bell. A new Dia spec adds `AttributeKind::Curve` and `kBell`; ecology Feature 1 depends on it.
27. **Per-pool rates as maps keyed by pool id in params → fields on pool records (2026-12-18, U3, A19).** `ParamBinding` maps only bind fixed arrays keyed by biomes. `leach_rate`, `transport_rate`, `flood_silt_rate` and the per-biome `weathering` map live in `flow_graph.json`, so a new pool stays a data change.
28. **`hydro` slot extension owned by Hydrology F3 → ecology Feature 1 (2026-12-18, U4, A1).** Hydrology F3 closed without adding the week counters, `inundated` and `mean_flow`; Feature 1 adds them first, pre-approved, because it validates the shipped hydrology rules against the slot.
29. **Input conventions (2026-12-18, A2 to A5).** `soilMoisture` is the raw store, so ecology converts it to wetness as Hydrology's snapshot does; `Inundated()` is read as committed, one week behind, accepted; weather and hydro working copies are reached through `IWeatherWorkingView` and `IHydroWorkingView`; temperatures are normalised [0, 1] (examples 0.55 and 0.35), with the ecology provider as baseline source of truth.
30. **Records and ids (2026-12-18, A6 to A8).** Biome envelope is `draoi.biomes` with keyRef `draoi.biomes/biomes[].id` (was `cow.biomes`); records load as raw `Json::Value` through package validators (was `JsonDefinitionLoader`, which goes through DiaReflect and is unused in CoW and Draoi); the `WorldAssetKinds` rows and test are fixed in Feature 1.
31. **Layers, streams, board (2026-12-18, A9 to A11).** Layers go through `EcologyFieldOffer` / `IHexWorldFieldOffer` like Hydrology (was direct registration); the package owns and saves its two random streams (was `RandomStreamModule`); at most 3 world-board values through one `EcologyWorldSummary` (the board has 32 slots shared with Weather).
32. **Schedule and seams (2026-12-18, A12 to A17).** Step 12 is a declared no-op until Layer 3; Feature 4 owns `IEcologyBandHooks`, the band scheduler and call-order tests, and `AfterMigration` takes `EcologyFields&` (Herds write carrion, trampling and `route_memory`); `BiomeTransitionComplete` and `BiomeRecoveryProgressed` are published from resolver output by Succession Feature 4, which wires the Weather and Hydrology subscribers; `OnYear(view, out)` is the signature; Hydrology is Done, so Feature 7 fills every input array; source `RECOVERY` joins the rule sources (S6).

33. **Steps 5 to 7 once per Year → every Season (2026-12-18, U5).** Breeding, starvation and predation ran once per Year at the end of Winter, so Spring breeders never bred and seasonal visitors and runs (off-map at Year end) were never hunted or bred; two drafts invented year-aggregated rates, a "feast" pass and births booked at departure. They now run every Season at the GDD's per-Season rates; the feast pass and departure births are dropped. The Season band brackets steps 3 to 7 and S1 for Layer 2 (R12); the Year band keeps step 8 full move, 11, Year rules, `OnYear` and S2 and has no population bracket. Feature 4 measures the larger Season band. A GDD deviation (24).
34. **Hand-built succession counters → extended DiaRules (2026-12-18, U6).** Counters (pass: add increment; fail: decay; trigger at 1.0) were hand-built on DiaCondition. DiaRules had no `on_fail` branch and no counters, so a new Dia spec (`diarules/counter-rules.md`) adds per-rule `on_fail` and per-instance counter state; rules are a `RuleSet` plus ecology's fields. Feature 5 evaluates through it. Rules may use any band Season to Century (R2: the fire rules need Season, and Feature 5 once rejected it).
35. **Engine limits (2026-12-18, U7).** The drafts' workarounds (one envelope message type, field truncation, 17-digit floats) were dropped for three approved edits: `Bus::kMaxTypes` 32 → 64 (Dia, Feature 7), `WorldCellFields::kMaxFields` 128 → 256 (Draoi core, Feature 2), `%.9g` float writer (Draoi core, Feature 8).
36. **Hand-rolled pressure fields → `DiaScalarField` (2026-12-18, U8).** `prey_scent`, `predator_scent`, `dragon_scent`, `carrion_scent` and `water_gradient` were bespoke spread-and-decay arrays. `DiaScalarField` does the same job, but its built-in hex grid is a radius-R hexagon; an odd-q `CFieldTopology` adapter in the ecology package wraps `HexTopology`. Serial, determinism tested, Feature 4.
37. **Seam and naming reconciliation (2026-12-18, R1 to R12).** The ash pool is `receives_ash: true` on one pool record (was `ash_target: true` in one draft and `receives_ash` in another, and "a pool id parameter" cannot exist without string params; R1). The package band enum is `EcologyBand {Season, Year, Decade, Century}`, owned by Feature 2 (R3). `state_streak` is `int8_t` in fields and saved as `F32` (R4). `ISuccessionResolver` gains `OnCommit()` and `RegisterCellFields(CompositeCellFields&)`, `Trigger{cell, ruleId, to, source}`, and sources `RECOVERY` and `FORCED` (R5). The dry riverbed marker runs at the Year band with a 5-year marker held while dry (was the Decade band; GDD A3 §10b, CHANGE-050; R6). Health weights are 0.4 / 0.4 / 0.2 (was 1/3 each), `fuel` is on grass, shrub and tree, `cover` on shrub and tree, per-biome starts and `biomeGrowth` are on node records, and the cluster catalogue is `event_catalogue.json` (`cow.event_catalogue`; was in the params sidecar; R7). `EcologyFieldOffer` lives in CoW, the state distribution is the card, metrics and world board (not a history aggregate), `route_memory` and `tended*` are saved state, module instances go in stage manifests (not `cow_main.diaapp`), and the `minMeanFlow` default is dropped (R8). Year counters belong to Feature 4 (R9). Succession's nexus and hearth flags come from `SuccessionSites` (R10). New saved fields are added by their owners to the saved-field list (R11).

## Status

**Status:** `Approved` (2026-10-18; re-approved 2026-11-13 and 2026-11-18). Consolidated 2026-12-14 and again 2026-12-18 (readiness audit; design changes are Resolved Decisions 25 to 37, decided by the user as U1 to U8 or defaulted in the audit and reconciliation). Feature specs written 2026-12-18, Draft, pending approval. No plan or code yet; plans follow the approved feature specs.

Open, with owners:
- **The `hydro` slot lacks the week counters, `inundated` and `mean_flow`.** Owner: Ecology Feature 1, first task (pre-approved, U4).
- **`WorldAssetKinds.h`** rows and `TestWorldAssetKinds.cpp`. Owner: Ecology Feature 1, first task.
- **Dia curve-kind spec** is Draft and needs its own approval before Feature 1 starts. **Dia counter-rules spec** (DiaRules) likewise before Feature 5.
- **Herds and EcologyTestbed** follow this consolidation (EcologyTestbed is Draft and needs re-approval).
