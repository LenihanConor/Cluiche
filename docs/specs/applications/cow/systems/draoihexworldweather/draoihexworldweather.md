# System Spec: DraoiHexWorldWeather

**Parent:** @docs/specs/applications/cow/cow.md  
**Testbed:** required  
**Design source:** `Output Docs/GDD/08_SystemsDeepDive/A4_Weather/` (DesignDocs repo; `A4_WeatherSystem.md`, `A4_TechnicalSpec.md`, `A4_TuningParameters.md`, `A4_AuthoringDebug.md`, `A4_EdgeCaseMatrix.md`, `A4_ProductionBacklog.md`; locked 2026-10-11, **re-locked 2026-11-17 after CHANGE-047**)

**Gameplay Domains:** simulation, debug

> **Revised 2026-11-13 (dependency audit).** The simulation design is unchanged. What changed around it: DiaDeferredStep (Approved 2026-11-12) now owns `IParallelExecutor` and makes the weekly step **deferred** rather than in-frame; DiaCellLayers, DiaCellHistory and CellField are all **built**; World Generation is **built** and its `Cell` carries a biome **enum**, not a `StringCRC`; SimPU commands must be **sim-hosted with mandatory help**. Sections that merely re-specified built Dia capability (cell inspector, selection commands, the history ring, the executor implementations, a snapshot store, season arithmetic) have been deleted in favour of pointers. Every claim here was checked against code on 2026-11-13.

**Amended 2026-12-04 (tool tiers, PD-015 live-only cards):** the weather debug card is DraoiHexWorldWeather's (`WeatherDebugDomain`) and shows and tweaks the running game only, in any stage that runs DraoiHexWorldWeather, including the game. The world and pack are chosen at launch, history and graphs are the Inspector's, and saving tuned values is the Editor's (HexWorldEditor). Audit (amended 2026-12-04, audit): the DraoiHexWorldWeather card keeps parameters generated from the sidecar, live pokes (force storm `cow.weather.force`, wind `cow.weather.wind`, preset `cow.weather.load_preset`) and the wind overlay registered with the `viewer` section; world, clock, health and the layer picker and cell inspector come from the shared sections. Cut: history hint row and baseline table (a verdict). Shared sections (`world`, `clock`, `health`, `viewer`) are registered once by the CoWTestbedHost host and cards declare `uses`; see CoWTestbedHost multi-panel-layout-v2.html.

> **Amended 2026-11-17 (DraoiHexWorldHydrology; user decisions).** A new system, DraoiHexWorldHydrology (`../draoihexworldhydrology/draoihexworldhydrology.md`), owns all water on the ground. DraoiHexWorldWeather now stops at "water reaching the ground":
> - `groundWater` leaves `WeatherFields`. DraoiHexWorldWeather outputs `waterToGround` (rain + snowmelt) instead, and the ground-water drain step (§12) moves to DraoiHexWorldHydrology.
> - DraoiHexWorldWeather reads DraoiHexWorldHydrology's previous committed week (`surfaceWetness`, `openWater`, `glacierEligible`), latched at `Capture`. With no DraoiHexWorldHydrology present DraoiHexWorldWeather falls back to World Generation's static `waterSource`.
> - Snow above the 1.0 cap becomes `glacierInput` on DraoiHexWorldHydrology-flagged cells.
> - Spin-up runs DraoiHexWorldWeather + DraoiHexWorldHydrology together when DraoiHexWorldHydrology is present. World Step order is `["weather", "hydro", "ecology"]`.
> - Three new features are added (7 Weather Influence API, 8 Climate Cycles, 9 Smoothing); their `Draft` specs are written (see the Features table).
>
> Features 1–6 keep their specs; each is amended in place and marked "(amended 2026-11-17, DraoiHexWorldHydrology)".

> **Amended 2026-11-17 (aligned to locked GDD, CHANGE-047; row 6d of the plan).** The GDD re-locked DraoiHexWorldWeather the same day, so the specs now follow it and the sibling "amendments owed" lists of Features 7–9 and DraoiHexWorldHydrology's `hydrology-module.md` are applied:
> - **Carried pressure anomaly.** `pressureAnomaly` (signed, saved, ±0.5) is a tenth field; pass 2 adds it, passes 5a/5b transport it with the moisture gather, new pass 5c decays it (× 0.7). A storm is an impulse that seeds it (−0.3). New pass 0 evaluates influences. The step has **14 profile entries**.
> - **Firn hand-off (GDD §11.3).** Once a year at DraoiHexWorldHydrology's `GLACIER_CHECK_WEEK` (26), DraoiHexWorldWeather moves snow above `GLACIER_SNOW_FLOOR` (0.2) on glacier-eligible cells into `glacierInput`, beside the above-cap path.
> - **Climate cycles.** Temperature offset, ocean-evaporation multiplier and wind-latitude shift (no moisture amplitude); `SINE` (cosine) or `KEYFRAME`; 364-day game years; `u = 0` is the warm point. **Spin-up is 52 frozen-phase weeks**; "spin-up extended by cycles" is gone.
> - **DraoiHexWorldHydrology seams.** `WeatherModule` implements `IWaterInputSource` (incl. `IsReadyForRevision` and the influence array), drives DraoiHexWorldHydrology's `IHydrologySpinUpHost`, allocates working buffers once per promotion, and `IHydrologyInputsProvider` has its own header.
> - **Counts.** Eight sim-hosted names (seven plus `cow.weather.influence`); eight scalar base layers (seven field layers plus `weather.climate_offset`) and two wind component layers, ten in all; ten saved float arrays.
> - **Save.** The pending record carries `step_day`; a stage with no valid completed step writes `{"valid":false}`.
>
> Statuses are unchanged: Features 1–6 stay `Approved` ("Amended 2026-11-17 (aligned to locked GDD, CHANGE-047)"), Features 7–9 stay `Draft`.

**Amended 2026-11-18 (world-sim review, user decisions):** see "World-sim review amendment" below.

**Amended 2026-12-11 (storm movement and precipitation, user decision):** Storms now **move** and **bring rain**. (1) **Storm advection**: pressure anomalies are transported with moisture flow (pass 5a/5b) so storms travel on-screen following prevailing winds. (2) **Storm precipitation**: pressure anomalies below the threshold (e.g., < −0.15) increase the precipitation multiplier in pass 6 (orographic lift and precipitation), so storm cells produce visible rain/snow. These changes make storms dynamic and observable in WeatherTestbed. Implementation affects Feature 2 (CA Pipeline pass 5 and pass 6), Feature 5 (debug visuals), and WeatherTestbed showcase beat 3 (storm movement check). Decision recorded 2026-12-11; builds at weathertestbed/visual-weathertestbed.plan.md row B4 and G2.

**GDD CHANGE-058 / DECISION-150 (applied by the GDD session 2026-12-11; A4 marked "awaiting re-lock", user has not yet signed off the text).** Supersedes the loose wording above:
- TechnicalSpec §4.1: advection of `pressureAnomaly` is an explicit requirement (the GDD already said it is wind-transported, so decay-in-place was out of line).
- TechnicalSpec §10: `precip_amount` is multiplied by `(1 + max(STORM_RAIN_THRESHOLD - anomaly, 0) * STORM_RAIN_GAIN)`. (Superseded by 1B below: a deep low opens a closed gate.) Below `SNOW_THRESHOLD` the water goes to snow as before. The boost is capped at `1 + 0.35 * gain` by the +/-0.5 anomaly clamp.
- Sidecar parameters (not literals): `storm_rain_threshold = -0.15`, `storm_rain_gain = 2.0` (2.0 was a placeholder; tuned to **4.0** on 2026-12-11, see below).
- EdgeCaseMatrix §16: anomaly outflow at the downwind edge leaves the map (CHANGE-053).
- Unchanged: -0.3 seed, +/-0.5 clamp, x0.7 decay (pass 5c), 14 profile entries, no RNG.
- **Decided 2026-12-11 (user):** upwind edge inflow for `pressureAnomaly` is **zero** (the zero-gradient `edge_inflow` would re-feed a low sitting on the upwind edge). **GDD fold-back applied 2026-12-11** (folded into CHANGE-058 / DECISION-150, no new CHANGE id): TechSpec §10 deep-low gate rule, `STORM_RAIN_GAIN` 4.0 (range 0-5), threshold -0.15, EdgeCaseMatrix §16 and TechSpec §4.1 zero upwind anomaly inflow. A4 TechSpec and TuningParameters await the user's re-lock sign-off.
- **Decided 2026-12-11 (user, 1B): a deep low opens a closed gate.** This supersedes "the existing moisture and temperature gate still applies, so a storm over dry air does not rain" above. Pass 8 (precipitation), exactly as built: with `depth = storm_rain_threshold - pressureAnomaly`, an open gate (moisture above `rain_threshold` and temperature below `condensation_temp`) rains the natural amount x `(1 + max(depth, 0) * storm_rain_gain)`; a CLOSED gate with `depth > 0` rains `moisture * precip_rate * depth * storm_rain_gain` instead. Either way the amount is capped at the cell's moisture (water is never created), is routed to snow below `snow_threshold` as before, and is zero at `depth = 0` (continuous). With no deep low (anomaly at or above the threshold) the pass is bit-identical to before. No new parameter: it reuses `precip_rate`. The earlier uncommitted `precipitation.storm_rain_rate` formula is removed.
- **Tuned 2026-12-11:** `storm_rain_gain` default is **4.0** (range 0 to 5), not the 2.0 placeholder: on the showcase storm cell, neighbourhood rain at week 1 is 0.0211 (3.8x the pre-storm 0.0056) against 0.0105 (1.9x) at 2.0. Rain shows in weeks 1 and 2 only, because the seeded -0.3 anomaly decays x0.7 a week and is above the -0.15 threshold from week 3; the gain cannot lengthen that.
- **Watch:** S-2.5 Test 3 may want a storm-rain bar, and baselines may shift (PARK-031).

## World-sim review amendment (2026-11-18)

User decisions from the world-sim review. Each item **supersedes** any contradicting text in this spec and in Features 1-9. Sources: [summary](../../../../../research/worldsim_data_driven/summary.md) §0, §0.1; [parameter-files](../../../dia/systems/diaattribute/parameter-files.md); [biome-registry](../worldgeneration/biome-registry.md); [worldsim-kit](../worldstep/worldsim-kit.md); [grid-search-helpers](../../../dia/systems/diapathfinding/grid-search-helpers.md); [blackboard-scopes](../../../dia/systems/diablackboard/blackboard-scopes.md).

1. **Parameters are a sidecar plus `ParameterFile`.** `Global/Weather/weather_parameters.schema.json` (format and `for` `cow.weather_params`) is the single source of every parameter's kind (float, int, bool, enum), range, default and description. There is **no base `weather_parameters.json`** and **no C++ `ParamDescriptor` table (41 rows)**. Superseded: Goal 4's table, the Parameters section (file, envelope, `.diaapp` `parameters` path), and `WeatherParameters` / `LoadWeatherParameters` in Public Interfaces. `Dia::Attribute::ParameterFile` loads the sidecar strictly: any fault fails loudly, module health goes Failing, and there is **no compiled fallback** (the "fall back to `DefaultWeatherParameters()`" behaviour is gone). `DefaultWeatherParameters`, `ApplyOverrides` and `SetParam` are replaced by `ParameterFile::Load`, `ApplyPack`, `Set`, `Reload`. `ParamBinding<WeatherParameters>::Snapshot` fills the C++ struct once per step at `Capture`. `ParameterFile::Hash()` replaces the params hash. Cross-field rules (`precipitation.snow_threshold <= snow.melt_threshold`) become sidecar `constraints`.
2. **Packs.** `Global/Weather/Packs/<id>.weather.json` are lenient (unknown keys dropped with a warning, values clamped) and atomic through `ParameterFile::ApplyPack`. Preset parameter overrides use packs.
3. **`baseline_table` is a fallback only.** The 13 x 4 table becomes one map per season column, keyed `keyRef cow.biomes` and complete over the registry. **DraoiHexWorldEcology owns seasonal temperature** through `IBiomeSeasonalBaseline`; the table is used only when DraoiHexWorldEcology is absent. The GDD range-column question (Feature 1 Open Q1) is resolved: ranges live in the sidecar.
4. **The stage derives `WorldStepStageBase`** ([worldsim-kit](../worldstep/worldsim-kit.md) section 1). The base owns active/pending, the revision trio, `MutationQueue(128)`, `SpinUpSlot`, `HoldGeneration`, the discard rule and the visit generation. DraoiHexWorldWeather supplies hooks: `InitialiseSim` (with the EC-01 cause), `LatchInputs`, `ApplyEntry` (its 9 mutation kinds), `RunStep`, `PublishCommit` (ages the influence book, publishes `WeatherUpdated`). Supersedes the hand-written stage state in Architecture and Feature 3's stage table.
5. **Health uses DiaObservation levels** `kOK` / `kDegraded` / `kFailing`. Every "Unhealthy" in this spec and its features reads **Failing**. Metrics `cow.weather.step_ms` and `cow.weather.discarded_steps` are registered by the base.
6. **Ids.** Stage id `weather`; World Step order `["weather", "hydro", "ecology"]`; save participant id `cow.weather`. `IWorldStepStage` gains `ValidatePending(LoadContext&) const`.
7. **Save.** Kit save codec helpers. **No in-record `"version"`**: use `ISaveable::GetVersion` and `SaveRegistry::RegisterMigration`. `params_hash` is `ParameterFile::Hash()`. `Validate` field ranges come from each field's layer sidecar entry `cow.weather.layers/<field>`. Restore is the shared 7-step sequence with the event-order fallback; a discarded step writes the `{pending_version, valid:false}` blob. The export file `cow.weather_state` keeps the DraoiHexWorldAssetBundle file envelope.
8. **Commands.** One sim-hosted `cow.weather.params {action}` built with `ParamCommandHelper`: `set | get | list | reload | save_defaults`, plus DraoiHexWorldWeather's own `cycle` action under the same name. `save_defaults` is dev-only and writes the sidecar `default` fields in place. `set` replies `{queued, key, value, effectiveDay, visibleDay}`. A separate `cow.weather.reload` is retired (it is `params reload`). Registration goes through `SimCommandSet` (all-or-nothing). Feature 5 re-counts the names.
9. **Naming.** Layer ids stay `weather.<snake_case>`. Layer schema keys become `cow.weather.layers/<field>` (were `weather/<key>`); param schema keys `cow.weather.params/<key>`; formats `cow.weather_params` and `cow.weather_state`. Names are built by `WorldSimNames.h`; no string literals in DraoiHexWorldWeather code.
10. **Events.** `WeatherUpdated` and DraoiHexWorldWeather's other messages are declared in the single `cow_worldsim.diagamemessages` and generated by `dia codegen messages`. No hand registration.
11. **Data I/O.** Every DraoiHexWorldWeather file and sidecar (params sidecar, packs, presets, `climate_cycles.json`, the influence kind data) is catalogued in `assets.catalogue.json`. Paths resolve through `PathStore`. In dev builds `FileWatcher` triggers the queued reload (params and packs only); the reload is still applied at `Capture`.
12. **Presets and selectors.** Selectors use `CellSelectorSet`: DiaCondition `ConditionExpr` over `WorldCellFields`, with `derived` fields. `distanceToWater` becomes derived `distance {from: water}`. DraoiHexWorldWeather contributes its committed fields to `WorldCellFields` (slot `weather`).
13. **Biomes.** `Cell::biome` is a `BiomeIndex` from the World Generation `BiomeRegistry`; the 13-entry enum is deleted. Code asks for tags and roles. An unknown biome resolves to the registry `fallback` biome (logged once). Supersedes the one-enum decision (Architecture, biome list), the 10-to-13 widening prerequisite in Status, and every "13-biome" / `BiomeFromId` mention.
14. **Influence kind catalogue.** Each influence kind (storm, drought, cold snap, heat wave, ...) is a data row: pressure, moisture and temperature deltas, falloff, lifetime, strength cap. Rows live in the weather params sidecar or a record file, so a new kind is data only. Supersedes the hard-coded kinds in Feature 7. Influences may apply as DiaAttribute modifiers where they alter parameters.
15. **Climate cycles are data.** Definitions (period, amplitude, phase, which parameters or fields they modulate) are data. A cycle's effect on a parameter is a DiaAttribute Multiply/Add modifier on the `ParameterFile`.
16. **Westerly band latitudes** (30 and 60 degrees, hard-coded at World Generation `BiomeClimate.cpp:33`) become parameters **owned by World Generation and read by DraoiHexWorldWeather**, so World Generation stage 13 and DraoiHexWorldWeather cannot disagree.
17. **Orographic factor.** `terrain.orographic_factor` (World Generation param map keyed by `TerrainType`, provisional) is available to DraoiHexWorldWeather's orographic pass.
18. **World summaries.** DraoiHexWorldWeather writes season, climate phase and drought flags to the World Step-owned world blackboard with `Blackboard::Set` ([blackboard-scopes](../../../dia/systems/diablackboard/blackboard-scopes.md)). Gameplay reads through `ModuleRef` / `Lookup`. Off-SimPU readers use a FrameStream snapshot.
19. **Feature map.** F1: 1, 2, 3, 13, 16, 17. F2: 1, 13, 15, 16, 17. F3: 1, 4, 5, 6, 8, 10, 11, 18. F4: 5, 6, 7, 13. F5: 5, 8, 9, 12. F6: 2, 11, 12. F7: 14. F8: 15, 16. F9: 14, 18.

## Summary

DraoiHexWorldWeather simulates CoW's weather as a weekly **cellular automaton** over the world's hex grid. Each cell carries moisture, temperature, pressure, a carried pressure anomaly (GDD §4.1), wind, precipitation, cloud cover, snow pack and a per-week `waterToGround` output. Once per game week every cell updates from local rules: solar heating, pressure, wind, evaporation, transport, orographic lift, precipitation and snow. Water that reaches the ground is handed to DraoiHexWorldHydrology (amended 2026-11-17, DraoiHexWorldHydrology). Coastal rain, rain shadows, moving storms, spring floods and droughts emerge from those rules rather than being scripted.

DraoiHexWorldWeather owns the **DraoiHexWorldEcology ↔ DraoiHexWorldWeather contract**. It publishes one `WeatherUpdated{week}` notification per week and exposes a read-only per-cell snapshot that DraoiHexWorldEcology (ecology) and StrategicMapTestbed (tile rendering) read. It defines the `IBiomeSeasonalBaseline` query that DraoiHexWorldEcology implements.

DraoiHexWorldWeather also ships the tools for tuning weather on its own: a debug domain with ten cell layers (eight scalar base layers and two wind component layers) plus a wind overlay, per-cell detail rows, console commands, presets and live parameter tuning. The **WeatherTestbed** testbed hosts them as a stage before EcologyTestbed Living Ecology exists.

## Goals

1. **Weekly CA update.** On every `SimulationTick` with `band >= TimeBand::Week`, run the GDD's pipeline (TechnicalSpec §2, steps 0–11; passes 0–9 here, 14 profile entries) over all cells, then commit atomically.
2. **Deterministic.** No RNG. Same world + same parameters + same tick count gives bit-identical state, whatever the game speed, however the grid is iterated, and whether the step ran synchronously or deferred.
3. **The DraoiHexWorldEcology/StrategicMapTestbed contract.** `WeatherUpdated{week}` plus a const `WeatherSnapshot` view carrying every field the GDD's §13 payload lists.
4. **Data-driven tuning.** All 20 constants (19 GDD constants plus `cloud_decay`; the ground-water drain moved to DraoiHexWorldHydrology, amended 2026-11-17) and the 18-row `influence` block (GDD §10a; amended 2026-11-17, row 6d) load from `weather_parameters.json`, are validated, hot-reload, and can be overridden live. Climate cycles load from their own file (Feature 8).
5. **Save/load.** Committed weather state round-trips through E1. A reload continues bit-identically, including a step that was in flight when the save was taken.
6. **Observable.** A debug domain with eight scalar base layers (seven field layers plus `weather.climate_offset`, Feature 8) and two wind component layers, plus a wind overlay (ten saved floats per cell: wind has two components and `pressureAnomaly` is the tenth, amended 2026-11-17, row 6d; amended 2026-11-17, DraoiHexWorldHydrology: `weather.water_to_ground` replaces `weather.ground_water`, and transient arrays `glacierInput` and `influenceWater` are not saved or layered), per-cell detail rows, console commands, and per-step profiling (14 pass entries).
7. **Tunable in isolation.**
   - The five presets and the four regression scenarios (AuthoringDebug §5–§6) ship with DraoiHexWorldWeather.
   - The WeatherTestbed hosts the stage that proves the GDD success criteria (`A4_WeatherSystem.md` §Success Criteria).

## Non-Goals

- **Weather narrative events** (`DroughtFrontDetected`, `StormFormed`, `SpringMeltFlood`). These belong to D4. DraoiHexWorldWeather's `find_storms` / `find_droughts` are debug queries only.
- **Player-facing weather visuals.** Rain/snow particles, cloud shading and snow overlay belong to StrategicMapTestbed, which reads the snapshot. The DraoiHexWorldWeather overlays are debug-only.
- **Ecology response.** DraoiHexWorldEcology consumes `WeatherUpdated`. DraoiHexWorldWeather never writes DraoiHexWorldEcology state.
- **Terrain data.** Elevation, latitude, water source and biome come from World Generation (see Dependencies). DraoiHexWorldWeather doesn't derive or generate them.
- **Water after it reaches the ground** (added 2026-11-17, DraoiHexWorldHydrology). Soil moisture, ground water, runoff, rivers, lakes, floods and ice belong to DraoiHexWorldHydrology. DraoiHexWorldWeather stops at `waterToGround` and `glacierInput`.
- **Dragon climate manipulation content** (GDD "fire dragons → warming") (amended 2026-11-17, DraoiHexWorldHydrology). Supported through the influence API (Feature 7); no dragon content now (there is a backlog review row).
- **Step scheduling, the job pool and the worker cap.** DiaDeferredStep owns all of it (amended 2026-11-13). DraoiHexWorldWeather supplies `Capture` / `Run` / `Apply` and nothing more.
- **The `world` channel and stage ordering.** `WorldStepModule` owns the channel and sequences DraoiHexWorldWeather → DraoiHexWorldHydrology → DraoiHexWorldEcology → DraoiHexWorldEcologySuccession (amended 2026-11-13; DraoiHexWorldHydrology added 2026-11-17, DraoiHexWorldHydrology). Order is `["weather", "hydro", "ecology"]`; WeatherTestbed alone stays `["weather"]`.
- **Cell selection, the cell inspector and layer query commands.** DiaCellLayers owns these (amended 2026-11-13).
- **History storage, scrubbing and snapshots.** DiaCellHistory owns these (amended 2026-11-13).

## Architecture

### Placement

**CoW-Shared** (AD-002). DraoiHexWorldWeather is consumed by DraoiHexWorldEcology, StrategicMapTestbed, WeatherTestbed and EcologyTestbed, and it is CoW-specific content. Pure logic lives in `Cluiche/CoW/World/Weather/`. The SimModule, debug domain and save participant live in `Cluiche/CoW/Modules/`.

```
SimPU
  └─ WorldStepModule (SimModule, CoW-Shared, own system spec)
  |    owns the `world` DiaDeferredStep channel; orders stages inside Run
  |    stage 0 → WeatherModule    stage 1 → HydrologyModule (DraoiHexWorldHydrology, optional; amended 2026-11-17)
  |    stage 2 → EcologyModule (DraoiHexWorldEcology, with DraoiHexWorldEcologySuccession inline)
  |
  └─ WeatherModule (SimModule)
       on WorldGenerationComplete → WeatherSimulation::Initialise(terrain) → spin-up N weeks
       registers itself as a world-step stage; does NOT kick or schedule
       on Apply (from WorldStepModule) → Broadcast WeatherUpdated{week}
       on BiomeTransitionComplete → update cached biome for the cell (applies next week)
       owns: WeatherSimulation, WeatherParameters, save participant, debug domain, cell layers
```

DraoiHexWorldWeather runs standalone: a stage may register `WeatherModule` as the only world-step stage, which is exactly WeatherTestbed's case. DraoiHexWorldWeather's only coupling to DraoiHexWorldEcology is `IBiomeSeasonalBaseline`, which DraoiHexWorldWeather declares and for which it ships a fallback.

### Grid

The hex grid is Dia's, constructed from World Generation's world dimensions (amended 2026-11-13: World Generation owns no topology helper — it constructs `Dia::Geometry2D::HexTopology` ad hoc per algorithm, and there is **no neighbour accessor on `WorldStructure` or `Cell`**; DraoiHexWorldWeather does the same).

- `Dia::Geometry2D::HexTopology topo(width, height)` — rectangular **flat-top odd-q**; odd columns shifted half a cell down; `index = y * width + x`.
- Cells are indexed `0..N-1`, each with up to 6 neighbours in a fixed direction order `d = 0..5`.
- Direction `d` sits at on-screen angle `30° + d × 60°`, counter-clockwise (flat-top hexes have no east or west neighbour; `0` NE, `1` N, `2` NW, `3` SW, `4` S, `5` SE). `NeighbourAt(i, d)` returns `Dia::Geometry2D::kNoCell` (`0xFFFFFFFF`) past the world edge.
- Wind angles snap to the nearest direction with `HexTopology::DirectionFromAngle`, `d = round((angle - 30°) / 60°) mod 6`, where the angle is the on-screen counter-clockwise angle in y-down world space. This is the GDD's CH-06 adapted to flat-top hexes; the GDD's east-based wind angle needs the same 30° shift.

Map sizes come from World Generation's `WorldSize` (verified against `WorldSizeDimensions`, 2026-11-13): Small 66 × 42 = 2,772 cells, Standard 80 × 52 = 4,160, Large 104 × 64 = 6,656.

**Shared grid description.** DiaCellLayers registration needs a `Dia::Graphics::CellGridDesc`, and World Generation, DraoiHexWorldWeather and DraoiHexWorldEcology must all register against the *same* one. Today that desc belongs to `WorldHexGrid`, owned inside World Generation's `DIA_DEBUG`-only `WorldGenViewHost`. Ownership of the shared grid is settled in the `WorldStepModule` spec, not here (added 2026-11-13).

### State (structure of arrays)

```cpp
// Amended 2026-11-24 (CA pipeline built): the pure simulation lives in Draoi::HexWorld::Weather (package DraoiHexWorldWeather); the shapes below are the contract, the real signatures take a snapshotted WeatherParameters, a BiomeRegistry and an optional SeasonalBaselineInput instead of IBiomeSeasonalBaseline, and Dia::ParallelExecutor::IParallelExecutor.
namespace CoW::Weather {

    // Per-cell dynamic state. One float array per field, N cells each.
    struct WeatherFields {
        DynamicArrayC<float> moisture, temperature, pressure;
        DynamicArrayC<float> windDirection, windSpeed;     // radians [0, 2π), [0, 1]
        DynamicArrayC<float> precipitation, cloudCover, waterToGround, snowPack;
        DynamicArrayC<float> pressureAnomaly;              // [-0.5, 0.5], carried and decayed (GDD §4.1; amended 2026-11-17, row 6d)
        // Amended 2026-11-17 (DraoiHexWorldHydrology): groundWater is gone. waterToGround is a per-week
        // output (rain + snowmelt reaching the ground this week), zeroed at the start of each step.
    };

    // Amended 2026-11-17 (DraoiHexWorldHydrology). Per-week hand-off to DraoiHexWorldHydrology, held with the working copy.
    // Not part of WeatherFields: not saved, recomputed every step.
    struct WeatherHandoff {
        DynamicArrayC<float> glacierInput;    // glacierEligible cells only: snow above the 1.0 cap plus the yearly firn (GDD §10, §11.3), [0, 2]
        DynamicArrayC<float> influenceWater;  // Feature 7's signed water weight for DraoiHexWorldHydrology (amended 2026-11-17, row 6d)
    };

    // Amended 2026-11-17 (DraoiHexWorldHydrology). DraoiHexWorldHydrology's previous committed week, latched in Capture.
    // Absent when no DraoiHexWorldHydrology is registered (WeatherTestbed alone): DraoiHexWorldWeather then uses waterSource and zero ground evaporation.
    struct HydrologyInputs {
        DynamicArrayC<float>   surfaceWetness;   // [0,1] feeds §6.2 secondary evaporation
        DynamicArrayC<float>   openWater;        // [0,1] open-water fraction, feeds §6.1 primary evaporation
        DynamicArrayC<uint8_t> glacierEligible;  // 1 = snow above the cap becomes glacierInput
        uint32_t               glacierCheckWeek = 26;    // DraoiHexWorldHydrology's GLACIER_CHECK_WEEK / GLACIER_SNOW_FLOOR, from DraoiHexWorldHydrology's parameter file (GDD §11.3);
        float                  glacierSnowFloor = 0.2f;  //   DraoiHexWorldWeather holds no copy. Amended 2026-11-17, row 6d
        bool                   present = false;
    };

    // Read-only inputs, captured at Initialise from World Generation's Cell array.
    // Amended 2026-11-13: biome is World Generation's enum (1 byte), not a StringCRC (4 bytes).
    struct WeatherTerrain {
        DynamicArrayC<float>   elevation;     // [0, 1], Cell::elevation
        DynamicArrayC<float>   latitude;      // [0, 1] normalised, 0 = equator, 1 = pole; Cell::latitude
        DynamicArrayC<uint8_t> waterSource;   // WorldGeneration::WaterSource; Cell::waterSource
        DynamicArrayC<uint8_t> biome;         // WorldGeneration::Biome; Cell::biome, updated by DraoiHexWorldEcologySuccession
    };
}
```

At Large (6,656 cells) this is 10 floats (40 B) of dynamic state per cell, about 266 KB per copy, plus 14 B/cell of terrain. Amended 2026-11-17 (DraoiHexWorldHydrology): the working copy also holds `glacierInput` (4 B) and the latched `HydrologyInputs` (9 B) per cell, about 90 KB more; none of it is saved. Amended 2026-11-17 (row 6d): `influenceWater` (4 B), the scratch `anomalyOut` (4 B) and, with Feature 9's third (`previous`) buffer, three copies of the ten arrays in all (about 800 KB at Large). The GDD's 64 B/cell estimate (at 200 × 200) assumed an array-of-structs layout.

**Terrain ingest (amended 2026-11-13, verified against World Generation code).** All four inputs are plain fields on `WorldGeneration::Cell`, read through `WorldGenerationModule::GetCurrentWorld()` → `WorldStructure::Cells()`, row-major. DraoiHexWorldWeather copies them once at `Initialise` and never holds the pointer. Notes:

- `GetCurrentWorld()` returns `nullptr` until `GetWorldRevision() >= 1`. Readiness is `IsReady(uint32_t revision)` — there is no zero-arg form.
- `Cell::latitude` is **normalised [0, 1]**, not degrees.
- DraoiHexWorldWeather needs none of World Generation's generator layers. This matters: `temperature`, `moisture` and `slope` are generator layers rather than `Cell` fields, are absent from `.wld.json`, and read **zero on any imported or `world_file` world**. DraoiHexWorldWeather computes its own temperature and moisture (see Open Design Question 1).

### Deferred execution (amended 2026-11-13)

The weekly step runs through **DiaDeferredStep**: inputs are captured on SimPU at kick key N, the step runs on worker threads against its own working copy, and the result is applied on SimPU at apply key N+k. SimPU never waits for it except when the result is late. DraoiHexWorldWeather does not schedule, submit, wait or cap — it implements the contract and `WorldStepModule` drives it.

DraoiHexWorldWeather's committed/working split maps onto the contract directly, which is why the pipeline design survives unchanged:

| `IDeferredStep` | DraoiHexWorldWeather |
|---|---|
| `Capture()` (SimPU) | copy committed fields → working set; latch season, parameters, pending forcings and biome edits |
| `Run(IParallelExecutor&)` (workers) | the 10 pipeline steps over the working set; reads nothing SimPU-owned |
| `Commit()` (SimPU; the stage's `Commit`, called by `WorldStepModule` in `Apply`) | swap working → committed; set the week to `WeekOf(stepDay)` (Feature 3: the week and season come from the step day, not an internal counter); publish `WeatherUpdated`. **No history sampling** — the coordinator signals `HistoryDriverModule` once after every stage has committed |
| `SerializePending` / `DeserializePending` | a completed-but-unapplied working set plus its apply key (DFS-005) |

- **Readers only ever see committed state** (EC-14). `WeatherSnapshot`, the save participant and the debug layers all read committed.
- **`Run` is a pure function of the captured inputs.** After `Capture` returns, `Run` must not read any SimPU-owned state — this is what makes it lock-free (DFS-002).
- **`Dia::DeferredStep::IParallelExecutor`** supplies the range split: `ParallelFor(count, minRange, fn)`. DraoiHexWorldWeather does not define the interface and does not implement `SerialExecutor` or a JobSystem-backed executor; Dia provides both, along with the worker cap, the `TrySubmit` inline fallback and job attribution.
- **The synchronous path stays** as `WeatherRunner` (see Public Interfaces). It is the determinism oracle: a deferred run must be bit-identical to the synchronous run of the same weeks. It is also the simpler path for WeatherTestbed, where weather alone fits inside a sim frame comfortably.
- **Choosing k** is CoW's decision and lives in the `WorldStepModule` spec. At Fastest a week is 7 frames (~233 ms); at Slow it is minutes.

**Bit-identity.** Each range writes only its own cells, reads from neighbours only fields the same pass does not write (two scratch arrays, no field copies), and gathers inflow in a fixed direction order. So the result does not depend on the range count or on which range finishes first. Grid totals for the panel and metrics are a serial reduction in cell order at the end of `Run` (amended 2026-11-24, CA pipeline), so they are range-count independent; they never use atomics and never feed back into the simulation.

**Performance (amended 2026-11-13).** The gate is now **CPU time**, not frame time, because the step is off SimPU's critical path. One `Step()` at Large in Release, summed across ranges: **≤ 10 ms of CPU**, with Small ≤ 4.2 ms and Standard ≤ 6.3 ms (scaled by cell count). Separately, the step must complete within its slack — `k` weeks of wall time at the fastest speed preset — or DiaDeferredStep stalls SimPU and reports it (DFS-003). Missing either is reported but doesn't fail the build. A miss means optimising the hot pass or raising k, not spreading the pipeline across frames.

**Spin-up** (52 weeks) runs through `WeatherRunner` as a cancellable **worker job** on the capped executor (amended 2026-11-16, Feature 3): the stage reports not-ready until it finishes, and a newer world cancels it. SimPU never hitches on regeneration.

**Coupled spin-up (amended 2026-11-17, DraoiHexWorldHydrology).** When DraoiHexWorldHydrology is present, the spin-up job runs DraoiHexWorldWeather and DraoiHexWorldHydrology **together**, week by week in World Step order (`WeatherRunner` + `HydrologyRunner`, driven through DraoiHexWorldHydrology's `IHydrologySpinUpHost` ticket), so the first live year is consistent (evaporation feedback, lake levels and baseflow settled). **Length is 52 weeks (`SPINUP_WEEKS`) with the climate cycles frozen at the world's start phase** (aligned to locked GDD §19, frozen-phase spin-up, amended 2026-11-17, row 6d; the earlier "extended to the longest active cycle's settling period" is gone). DraoiHexWorldHydrology seeds its slow stores (glaciers, deep lakes) from a phase-scaled value that DraoiHexWorldHydrology owns (`StartColdness`, Feature 8). With no DraoiHexWorldHydrology, DraoiHexWorldWeather spins up alone as before. See `../draoihexworldhydrology/draoihexworldhydrology.md` "Initial state and spin-up".

### Update pipeline

`WeatherSimulation::Step()` runs the TechnicalSpec §2 pipeline in GDD order. Each step is a **full-grid pass**. The profile has **14 entries** (amended 2026-11-17, row 6d): 0, 1, 2, 3, 4, 5a, 5b, 5c, 6a, 6b, 7, 8, 9, finish (`WeatherStepProfile::kPassCount`).

- **Pass 0 and the forcing step (amended 2026-11-17, aligned to locked GDD §2 step 0, §18, §19).** Pass 0 (Influence, Feature 7) evaluates the latched influence list: the storm seeds `pressureAnomaly`, and temperature and moisture deltas land after passes 1 and 4. Climate-cycle offsets (Feature 8) are latched at `Capture` and read in passes 1 (temperature), 3 (wind band shift) and 4 (ocean-evaporation multiplier). With no influences and no cycles both are skipped and the pipeline is bit-identical to one without them.
- **Pressure anomaly (GDD §4, §4.1).** Pass 2 computes `pressure = clamp(0.5 − (temperature − 0.5)·pressure_sensitivity + pressureAnomaly, 0, 1)`. Passes 5a/5b carry `pressureAnomaly` with the same gather, direction order and edge rule as moisture, and new pass 5c multiplies it by `pressure_anomaly_decay` (0.7) and clamps it to ±`pressure_anomaly_max` (0.5).
- **Firn hand-off (GDD §11.3).** In pass 9, once a year at `weekOfYear == GLACIER_CHECK_WEEK` (26) on a `glacierEligible` cell, `max(snowPack − GLACIER_SNOW_FLOOR, 0)` (0.2) leaves `snowPack` and is added to `glacierInput`. Both constants come from DraoiHexWorldHydrology's parameter file through `HydrologyInputs`. DraoiHexWorldWeather still owns `snowPack`.
- **Steps that read neighbours never read a field the same pass writes** (amended 2026-11-24, CA pipeline; replaces "read a stable copy"). These are wind (§5, the pressure gradient), moisture and temperature transport (§7, §8) and orographic lift (§9). Each reads fields as they stood at the end of the previous pass; transport reads only the `*Out` scratch arrays and `dirIndex`, wind reads `pressure`, orographic reads immutable `elevation`. A reverse-range-order test proves it. Local steps update in place. This is how the GDD's "synchronous update" (§14 invariant 2) is met when steps depend on earlier steps' results.
- **Transport is a gather.** Pass A computes each cell's outflow and downwind direction. Pass B sets each cell's inflow to the sum of the outflows aimed at it, summed in direction order 0..5. The result is independent of iteration order, which is what makes parallel execution deterministic. Outflow toward `kNoCell` leaves the map: the cell loses it and nothing is delivered (GDD EC-16 changed 2026-11-24, DECISION-141, CHANGE-053). With `edge_inflow` on, the edge term replaces it, so a uniform field stays uniform at every cell (CA pipeline AC 25). See Deviation 23.
- **Upwind edge inflow.** When a cell's upwind neighbour is `kNoCell`, the cell receives an inflow equal to its own outflow, as if the world past the edge had the same weather (a zero-gradient boundary). Without this, upwind edge cells would lose moisture and heat every week and get nothing back. With steady prevailing winds that leaves fake cold, dry strips along the map edges. The `boundary.edge_inflow` parameter (default `true`) switches it off so WeatherTestbed can show the GDD-literal behaviour side by side.
- **Precomputed directions.** The unit vector for each hex direction is a constant table. The wind step's pressure gradient (§5.2) uses it instead of computing `cos`/`sin` per neighbour.
- **Water hand-off to DraoiHexWorldHydrology (amended 2026-11-17, DraoiHexWorldHydrology).** Precipitation (§10) and snow melt (§11.2) add into `waterToGround`, not `groundWater`. The ground-water drain step (§12) is deleted from DraoiHexWorldWeather; the `ground_water_drain_rate` / `ground_water.drain_rate` parameter moves to DraoiHexWorldHydrology. Evaporation (§6) reads DraoiHexWorldHydrology's latched values: `openWater` for primary evaporation (lake extent now varies) and `surfaceWetness` for secondary evaporation (was ground water). With no DraoiHexWorldHydrology present, §6.1 uses World Generation's static `waterSource` and §6.2 is zero. `waterToGround` is a per-week amount, not a store: it is clamped to [0, 2] (rain up to 1 plus melt up to 1).
- **Clamping.** Precipitation amounts are clamped non-negative (CH-09). Snow pack is capped at 1.0 (CH-04). **Amended 2026-11-17 (DraoiHexWorldHydrology):** snow above the cap is no longer discarded everywhere. On cells DraoiHexWorldHydrology flags `glacierEligible` it is output as `glacierInput`; elsewhere it is still discarded. DraoiHexWorldWeather still owns `snowPack` and DraoiHexWorldHydrology never writes it. The EC-12 ground-water cap is deleted with the store. Temperature after transport is clamped non-negative (CH-07). After the last step every field is clamped to its range (EC-20).
- **Season.** DraoiHexWorldWeather owns the named-season enum (there is none in the engine or in CoW today). The week and season come from GameSpeedController's existing helpers (amended 2026-11-13): `WeekOf(day)`, `SeasonOf(day)`, `kWeeksPerSeason = 13`, `kSeasonsPerYear = 4` in `CoW/Shared/GameSpeedController.h`. DraoiHexWorldWeather does **not** re-derive the 13-week arithmetic. There is no `SeasonAdvanced` message.

### Biome seasonal baseline (DraoiHexWorldWeather-owned contract, DraoiHexWorldEcology implements)

```cpp
namespace CoW::Weather {
    enum class Season : uint8_t { Spring, Summer, Autumn, Winter };   // DraoiHexWorldWeather owns this; engine has none

    class IBiomeSeasonalBaseline {
    public:
        virtual ~IBiomeSeasonalBaseline() = default;
        // Baseline air temperature [0, 1] for the biome in the season.
        // Must return a value for all 13 biomes: Ocean and Lake included, and the three
        // DraoiHexWorldEcologySuccession succession outputs, which DraoiHexWorldWeather receives via BiomeTransitionComplete.
        // An unknown biome returns 0.5 (EC-19). DraoiHexWorldWeather asserts the result is in range.
        virtual float GetSeasonalTemperature(WorldGeneration::Biome biome, Season season) const = 0;
    };

    // Default implementation until DraoiHexWorldEcology exists: a table from weather_parameters.json.
    // Used by WeatherTestbed and by tests.
    class TableBiomeSeasonalBaseline final : public IBiomeSeasonalBaseline { /* ... */ };
}
```

**Amended 2026-11-13:** keyed on the shared `Biome` enum, not a `StringCRC`. **One biome list** serves World Generation, DraoiHexWorldWeather, DraoiHexWorldEcology and DraoiHexWorldEcologySuccession (user decision 2026-11-13: the systems should feel cohesive, and one list means one palette, one name table and no mapping call at every boundary). World Generation's enum is widened from 10 to **13** by appending DraoiHexWorldEcologySuccession's three succession outputs:

| Subset | Values |
|---|---|
| Generated by World Generation classification (indices 0–9) | `Ocean, Lake, GrasslandSteppe, TemperateForest, WetlandDelta, DesertBasin, AlpineMountain, TundraBoreal, Rainforest, VolcanicAshland` |
| Produced only by DraoiHexWorldEcologySuccession succession (indices 10–12) | `Scrub, BurnedAshland, DesertifiedPlain` |

Appending rather than renumbering keeps every serialized `biomeIndex` value and `.wld.json` name valid, and leaves `BiomeClassify` untouched — it simply never emits 10–12, guarded by `kGeneratedBiomeCount = 10` and `IsGeneratedBiome(Biome)`. DraoiHexWorldWeather holds all 13, because `BiomeTransitionComplete` delivers succession biomes World Generation cannot generate. The baseline is a flat `float[13][4]` lookup, and `baseline_table` is keyed by `BiomeId` strings (`Biome.Grassland`, `Biome.Desert`, `Biome.Scrub` … — note these are **not** the enum names) resolved through `BiomeFromId` at load. **This needs the World Generation amendment below before DraoiHexWorldWeather Feature 1 is built.**

`WeatherModule` takes the provider via `ModuleRef` to whichever module implements it (DraoiHexWorldEcology's `EcologyModule` once it exists). If none is found it falls back to `TableBiomeSeasonalBaseline` and reports Degraded health.

### Output to DraoiHexWorldEcology and StrategicMapTestbed

| Direction | Message | Payload |
|---|---|---|
| Publishes | `WeatherUpdated` | `uint64_t week; Season season;`, sent from `Apply()` |
| Subscribes | `SimulationTick` | gate `band >= TimeBand::Week` |
| Subscribes | `WorldGenerationComplete` | `{seed, retryAttempts, worldRevision}` — initialise and spin up |
| Subscribes | `WorldGenerationFailed` | `{reason, seed, attempts, message}` — do not initialise; report Unhealthy (added 2026-11-13) |
| Subscribes | `BiomeTransitionComplete` | `{cell, newBiome}` from DraoiHexWorldEcologySuccession, takes effect from the next week. Not subscribed until DraoiHexWorldEcologySuccession publishes it |

**Gate correctness (verified 2026-11-13).** `TimeBand` is `{Day, Week, Season, Year, Decade, Century}` ordered smallest to largest, and `ResolveBand(day)` returns the **largest** band the day completes — day 91 reports `Season`, not `Week`. So the gate must be `band >= TimeBand::Week`; `== TimeBand::Week` would silently skip four weeks a year. The `SimulationTick` bus queue holds 16, so DraoiHexWorldWeather must drain promptly.

**Registration order (added 2026-11-13).** `WorldGenerationModule` exposes `HoldGeneration()` / `ReleaseGeneration()` for dependants that must be subscribed before the first world lands. `WeatherModule` calls `HoldGeneration()` in `DoStart` and releases once subscribed.

Per-cell data is read through the snapshot, never sent through the bus (bus payloads are small POD):

```cpp
namespace CoW::Weather {
    enum class PrecipitationType : uint8_t { None, Rain, Snow };

    class WeatherSnapshot {          // const view over committed state; valid until the next Apply()
    public:
        uint32_t GetCellCount() const;
        uint64_t GetWeek() const;

        // DraoiHexWorldEcology fields (GDD §13)
        float Rainfall(uint32_t cell) const;        // precipitation only (amended 2026-11-17, DraoiHexWorldHydrology: the groundWater·0.1 term is dropped; DraoiHexWorldEcology reads soil moisture from DraoiHexWorldHydrology)
        float WaterToGround(uint32_t cell) const;   // added 2026-11-17: rain + snowmelt reaching the ground this week (DraoiHexWorldHydrology reads the working copy; this is the committed view)
        float Temperature(uint32_t cell) const;
        bool  SnowCover(uint32_t cell) const;       // snowPack > kSnowCoverThreshold (0.1)

        // StrategicMapTestbed fields (GDD §13)
        float CloudCover(uint32_t cell) const;
        float PrecipitationIntensity(uint32_t cell) const;
        PrecipitationType GetPrecipitationType(uint32_t cell) const;   // None if intensity == 0
        float WindDirection(uint32_t cell) const;
        float SnowPack(uint32_t cell) const;

        const WeatherFields& GetFields() const;     // raw access: debug, save, bulk readers
    };
}
```

Same access rule as GameSpeedController: subscribers read the snapshot **in response to `WeatherUpdated`** and do not poll it on other frames. DraoiHexWorldEcology accumulates `Rainfall` over the 13 weeks of each season (A1 §13).

### Initial state and spin-up

On `WorldGenerationComplete`:

1. Read terrain from World Generation. **Assert at least one water-source cell** (EC-01, `Cell::waterSource != WaterSource::None`). If none, log an error, report Unhealthy health, and don't run.
2. Seed each cell:
   - temperature: the seasonal baseline for its biome in Spring, with the latitude modifier applied
   - moisture: `initial_moisture_water` on water-source cells, `initial_moisture_land` elsewhere
   - pressure: 0.5
   - all other fields: 0 (including `pressureAnomaly`, amended 2026-11-17, row 6d)
3. **Spin up.** Run `spinup_weeks` steps silently, off SimPU as a cancellable job (Feature 3), (default 52, set in the module config). No `WeatherUpdated` is sent, and the week counter resets to 0 afterwards. The first published week has settled winds and moisture. Amended 2026-11-17 (DraoiHexWorldHydrology): with DraoiHexWorldHydrology present this is the coupled DraoiHexWorldWeather + DraoiHexWorldHydrology spin-up described above, and `waterToGround` starts at 0 like every other output. Amended 2026-11-17 (aligned to locked GDD §19, row 6d): the 52 weeks run with every climate cycle frozen at the world's start phase; nothing extends them.

Spin-up is deterministic, so a save does not need to know about it. A new game rerunning it gives the same result.

### Parameters

The tuning constants live in `Assets/CoW/Global/Weather/weather_parameters.json`, using the GDD TuningParameters §14 schema with envelope `"format": "cow.weather_params", "version": 1`. The schema is extended with an `init` block holding `initial_moisture_water` and `initial_moisture_land`, a `baseline_table` block for the default `TableBiomeSeasonalBaseline`, and a `boundary` block for `edge_inflow`. The `.diaapp` module config gives the file path and `spinup_weeks`:

```json
{
    "instance_id": "WeatherModule",
    "type_id": "WeatherModule",
    "stages": ["WeatherTestbedStage"],
    "dependencies": ["MessageBusHostModule", "WorldStepModule", "WorldGenerationModule", "SimQueryHostModule"],
    "soft_dependencies": ["SaveLoadModule", "CellLayersModule", "CellHistoryModule"],
    "config": {
        "parameters": "Global/Weather/weather_parameters.json",
        "spinup_weeks": 52,
        "climate": { "file": "Global/Weather/climate_cycles.json", "start": "warm" }
    }
}
```

The optional `climate` block (Feature 8; amended 2026-11-17, row 6d) names the cycle file and the world start (`warm`, a per-cycle fraction map, or `seeded`); absent means no cycles.

`weather_job_ranges` and `history_weeks` are **removed** (amended 2026-11-13): range count and the worker cap belong to DiaDeferredStep's `.diaapp` config, and history belongs to DiaCellHistory's. `SaveLoadModule` is a soft dependency: when present, weather state is saved; without it, DraoiHexWorldWeather still runs but doesn't participate in saves (this is the WeatherTestbed case).

- **Validation on load.** Every constant must be inside its GDD range (Feature 1; the earlier "every rate in `[0, 1]`" is superseded) and `snow_threshold <= melt_threshold`. The `influence` block (GDD §10a values) is validated the same way. A missing or invalid file logs an error, falls back to the compiled defaults (the GDD values), and reports Degraded health. This is the same rule as GameSpeedController.
- **Hot reload.** `cow.weather.params {action: reload}` re-reads the file between steps. `cow.weather.params {action: set, key, value}` overrides one value until the next reload. Both are latched at `Capture()`, never applied mid-`Run`. (Names corrected 2026-11-18 to match Feature 5's merged `cow.weather.params` command; the world-sim conventions spec may change the verb shape.)
- **Tuned parameters are saved as weather packs by the Editor (HexWorldEditor)** (DraoiHexWorldAssetBundle; amended 2026-12-04, PD-015 live-only cards). `cow.world.pack.save_as weather <id>` writes overrides-only to `Assets/CoW/Global/Weather/Packs/<id>.weather.json` via the `source` alias, and its caller is HexWorldEditor, not the debug card or a testbed. Tuning in a testbed or the game is ephemeral. Parameters in the defaults file are not saved; packs are the normal tuning path.

### History (DiaCellHistory)

DraoiHexWorldWeather has **no history buffer of its own** (amended 2026-11-13; the interim `WeatherHistory` ring and `cow.weather.step_back` are deleted — this was already the plan of record). Recording, scrubbing, snapshots and step-back all come from DiaCellHistory, which is built. DraoiHexWorldWeather's obligations:

- **DraoiHexWorldWeather does not sample** (amended 2026-11-13, World Step Approved). CoW-Shared `HistoryDriverModule` owns `Sample()` and is signalled by `WorldStepModule` once after every stage has committed, so a world week produces exactly one sample at the correct apply key with a consistent layer set. DraoiHexWorldWeather only registers its layers and emits its events.
- **Declare tracked layers in the module's `.diaapp` `config`**, not a `.diastage` — the `history` block is read by `CellHistoryModule::OnConfigure` and is capped at **255 characters**, so the list must stay short. WeatherTestbed declares:
  ```json
  "config": { "history": { "bands": ["Week"], "track": ["weather.precipitation", "weather.temperature", "weather.water_to_ground"], "cellBudgetMB": 16 } }
  ```
- **Give every tracked float layer a schema `min`/`max`**, or tracking is refused with an Error. Values are quantised to Float16 over `[min, max]`.
- **Budget awareness.** The scrub window is `budgetBytes / bytesPerSample`, so every extra tracked layer shortens the window for all of them. Ring cap is 64 layers; budget defaults are 64/64/16 MB.
- **Snapshots reuse E1's store.** `SaveLoadModule::GetSnapshotStore()` already returns a `Dia::CellHistory::ISnapshotStore` backed by `SnapshotStoreAdapter`. DraoiHexWorldWeather implements no store. Take/restore are driven by `SnapshotManager` at a frame boundary.
- **Events.** Droughts and storms are emitted as `CellHistoryRecorder::Emit(HistoryEvent{type, group, cell, payloadJson, text})`.
  - `HistoryEvent` carries **one anchor `cell` and no cell-count field**, so DraoiHexWorldWeather's affected-cell count goes in `payloadJson` (compact JSON, ≤ 1 KB).
  - Events stay **pending until the next `Sample()`** commits them. DraoiHexWorldWeather `Emit`s during its `Commit`, and `HistoryDriverModule` samples after every stage has committed, so ordering is satisfied by construction — but it means an event DraoiHexWorldWeather emits is committed by the driver's sample, not by any call of DraoiHexWorldWeather's own.
  - Each event type needs a `kind: "event"` ValueSchema entry with its payload field list, or the recorder logs a warning per type in Debug builds.

**Not built, by decision:** DiaCellHistory's in-game panel (snapshot controls, delta banner, group table) was deliberately left out and re-homed to the CluicheEditor Inspector as HexWorldInspector Feature 7. DraoiHexWorldWeather Feature 5 therefore has **no in-game history UI to host**; the live card shows the current week only, and scrubbing is reached through `cells.history.*` commands or HexWorldInspector.

### Save/load (E1)

`WeatherSaveParticipant` (`Dia::SaveGame::ISaveable`, version 1) follows the `GameSpeedSaveParticipant` pattern. It is registered with `SaveLoadModule::RegisterParticipant(StringCRC("cow.weather"), &participant)` — the id is a **registration argument, not a member of `ISaveable`** (amended 2026-11-13), and registration order is serialization order.

The real interface (verified 2026-11-13):

```cpp
void     Serialize  (SaveContext& ctx) const override;
void     Deserialize(LoadContext& ctx)       override;
uint32_t GetVersion () const                 override;    // not `version`
bool     Validate   (LoadContext& ctx) const override;    // optional; default returns true
```

- **Serialize** writes the format `version`, `ready`, `width`/`height`/`cell_count`, the applied `week` (derived from the step day), a 64-bit `params_hash` of the effective parameters, ten committed `WeatherFields` arrays (the ninth is `water_to_ground`, the tenth `pressure_anomaly`; amended 2026-11-17, row 6d) as JSON float arrays, the DraoiHexWorldWeather-cached `uint8_t` biome array (amended 2026-11-16, Feature 4), and the `influences` book (Feature 7) and `climate` phase settings (Feature 8; `enabled`, `phase_days`, `pinned_phase_days` per cycle) blocks (amended 2026-11-17, row 6d). Terrain is not saved; it comes back from World Generation's world on load. `ready: false` is a valid no-op record.
- **Pending deferred step (added 2026-11-13, DFS-005).** If a step has completed but not yet been applied when the save is taken, `SerializePending` writes the working set (with `valid: true` and the step's `step_day`, amended 2026-11-17, row 6d) and its apply key alongside. A stage with no valid completed step writes `{"valid":false}` instead, so World Step's missing-blob check passes (amended 2026-11-17, row 6d). On load it is restored and applied at that key, so a save taken mid-step reloads identically to the uninterrupted run. DraoiHexWorldWeather writes **no** save code for this beyond `SerializePending`/`DeserializePending` on its step: DiaDeferredStep Feature 3 drains automatically on `SaveManager::OnSaveStarted` and owns the single `ISaveable` holding every channel's pending result, so **E1 needs no change** (corrected 2026-11-13; the planned "E1 calls `DrainAll`" amendment was dropped). The coordinator delegates to DraoiHexWorldWeather's step in declared order.
- **Validate** checks internal consistency only (lengths, ranges, version), because the live world is still the old one. A dimension mismatch against the loaded world is handled in `Deserialize` by discarding the saved state and spinning up fresh. A `params_hash` mismatch warns and runs under the current tuning (Feature 4).
- **Deserialize** restores everything into committed state.

**Size.** DraoiHexWorldWeather's 10 float fields as JSON doubles (`%.17g`, bit-identical round-trip) at ~30 bytes per float: Small ≈ 0.9 MB, Standard ≈ 1.3 MB, Large ≈ 2.1 MB (amended 2026-11-17, row 6d; plus up to ~0.1 MB for the influence book). Combined with DraoiHexWorldEcology's ~35 fields/cell the total ecology + weather save is projected at ~10–15 MB at Large, well inside `SaveContext::kBufferSize` (verified 2026-11-13: exactly 100 MB). The 8-slot cap limits total disk use to 800 MB.

E1 saves at the sim-frame boundary and `Apply()` runs on SimPU, so a save can never see a half-updated grid and the GDD's `is_update_in_progress()` flag isn't needed. `SaveLoadModule::CaptureState()` (a dry-run capture with no disk I/O) is available for DraoiHexWorldWeather's round-trip tests.

### Debug and observability

`WeatherDebugDomain` (`Dia::VisualDebugger::IDebugDomain`) is registered with `VisualDebuggerModule::RegisterDomain(domain)` in Debug builds, which also registers its drawers with `DebugLayerManager` (amended 2026-11-13: the container is `DiaDebugDomainRegistry`; there is no `ModuleDebugRegistry`, and `DebugLayerManager::BroadcastLayerState` has been deleted). Interface constraints: `GetDescription()` must be ≤ 80 characters and `GetAccentColour()` must return a `DebugGroupAccents` constant, never a literal.

**Panel card:**
- shows the week and season, cell count, grid totals (mean moisture, total snow pack, number of cells raining), parameter source (file or fallback), baseline provider (DraoiHexWorldEcology or table), and the last step's CPU time and slack
- has overlay toggles
- posts commands, never mutates state directly (UI/business separation)
- (amended 2026-12-04, audit) The card is slimmed: the week/season, parameter-source, baseline-provider and step-time readouts above move to the shared `clock` and `health` sections or are cut (baseline table, history hint row); the card keeps sidecar-generated parameters, live pokes and the wind overlay toggle.

**Cell layers (DiaCellLayers, built).** Registration is `CellLayerRegistry::Register(CellLayerDesc)` → `CellRegisterResult{Ok, Duplicate, CapacityReached, WrongProcessingUnit, NullGrid}`. DraoiHexWorldWeather reaches the registry through a `ServiceStreamReader<CellLayerRegistry>` on `"CellLayerRegistryService"`, resolved with `FindCellLayerRegistry()` in `DoUpdate` or later. **Registration must happen on the owning PU (SimPU) or it is rejected** and flips the module's health to Degraded.

- Seven scalar fields, plus the climate offset (`weather.climate_offset`, Feature 8; amended 2026-11-17, row 6d) as the eighth, are **base layers** (one at a time), supplied by a **pull callback**: `read(float* dest, uint32_t count)` plus a `version()` change counter that gates re-reads. DraoiHexWorldWeather does *not* implement `IViewValueSource` — that is DiaCellHistory's replay seam.
- **Canonical layer ids:** `weather.moisture`, `weather.pressure`, `weather.temperature`, `weather.precipitation`, `weather.snow_pack`, `weather.cloud_cover`, `weather.water_to_ground`, `weather.climate_offset` (Feature 8; amended 2026-11-17, row 6d) and the two wind component layers `weather.wind_east`, `weather.wind_north` (Feature 5 HexWorldInspector amendment): **ten in all**. Shared with WeatherTestbed's scenario loader, which rejects unknown names. **Amended 2026-11-17 (DraoiHexWorldHydrology):** `weather.ground_water` is removed; ground water is DraoiHexWorldHydrology's `hydro.ground`. `weather.water_to_ground` takes its place. `glacierInput`, `influenceWater` and `pressureAnomaly` have no layer.
- Labels, ramps and hotkeys come from DiaValueSchema via `schemaKey = StringCRC("<for>/<key>")`. DraoiHexWorldWeather owns its layers' `ui.hotkey` values and follows the WeatherTestbed GDD hotkey table (Snow = **K**); a clash logs a warning and the later layer gets none. Float layers need `min`/`max` for both the legend and history tracking.
- **Wind overlay (amended 2026-11-13).** There is **no vector layer kind** — `CellValueKind` is `{Float, Category}` and `read` is `float*`, one scalar per cell. Wind is registered as a `CellOverlayDesc` whose `draw(IDebugDraw&, const void* selection)` callback composes each arrow by hand, because **`IDebugDraw` has no 2D arrow primitive** (`RequestDrawArrow3D` is 3D-only): a line or ray plus an explicit head. One arrow per cell at Large is ~20k primitives per frame, so the overlay **decimates by default** (every Nth cell, exposed as a panel control) and respects `DroppedCount()`.
- **Per-cell detail rows** are registered with `CellLayerRegistry::Details()` (a `CellDetailBuilder` provider, 64 rows max, invoked only when exactly one cell is selected), plus a hover-extra fn for tooltip lines. DraoiHexWorldWeather shows its fields and the derived values: seasonal baseline, prevailing direction, pressure perturbation, upwind elevation. **DraoiHexWorldWeather does not build a cell inspector or any selection commands** — DiaCellLayers owns `cells.select.*`, `cells.query.*` and `cells.inspect`.

Layers and overlays are hosted wherever the domain is registered: WeatherTestbed first, then EcologyTestbed.

**Console commands.** All `cow.weather.*` commands are **sim-hosted** via `SimQueryHostModule::RegisterCommand(name, SimHelpInfo, handler)` (amended 2026-11-13). This is not optional: `QueryRegistry` has an owner-thread veto, so a SimPU module cannot register there, and a DiaAPI command's handler runs on the caller's thread, which would race SimPU state. Consequences:

- **A description is mandatory** (non-empty, ≤ 256 chars); registration fails and logs an Error without one. `category` is `"weather"`, `owner` is `"WeatherModule"`, and arguments are declared as `Dia::API::ValueParam`s (≤ 16).
- **Arguments are JSON objects.** No positional forms.
- **Name budget.** DraoiHexWorldWeather registers **8** names (amended 2026-11-16: 7; amended 2026-11-17, row 6d: plus Feature 7's `cow.weather.influence`). The cap is **192 per PU in code** (the earlier 64 is stale, Gap-pass amendment 3), enforced in three tables that must all hold (`SimQueryHost::kMaxHandlers`, `SimQueryHostModule::kMaxAnnounced`, `DebugServer::kMaxSimNames`); the registration past the cap returns false and logs an Error, with no assert. It is **per-stage in practice** — names are unregistered on stage exit and an outgoing stage is fully down before the incoming one starts — so DraoiHexWorldWeather's own stages are safe (WeatherTestbed is well under). The problem is FullWorldTestbed, which hosts every layer at once and projects to **≥99**. DraoiHexWorldWeather does not shrink to fit; the cap is raised. See Open Design Question 3.
- All mutations are queued and latched at the next `Capture()`.
- The commands are a typed command model (`WeatherCommandExecutor`) bound to a `WeatherSimulation&`, so a scenario's setup commands mean the same thing live and headless.

**Eight names (consolidated 2026-11-16, Feature 5; was sixteen; the eighth added 2026-11-17, row 6d).** `cow.weather.force` (storm / high_pressure / rain; `storm` goes through the influence API), `cow.weather.wind` (set / set_region / clear), `cow.weather.params` (reload / set / cycle), `cow.weather.state` (export / import), `cow.weather.load_preset`, `cow.weather.influence` (add / remove / list / clear; Feature 7), and the queries `cow.weather.find` (storms / droughts / rain_shadow) and `cow.weather.info` (profile / memory / cycles). Each takes a JSON object with an `action` (or, for the two queries, `what`) field and queues its mutation to the next `Capture` (`influence` add/remove/list act at once, because they return an id or reason). Droughts are computed from the DiaCellHistory precipitation ring, not from DraoiHexWorldWeather state. The wind overlay is a 4 × 4 block plan refined where wind varies or pressure is below 0.3, capped at 2,000 arrows. See `weather-debug.md`.

**Dropped (owned elsewhere, 2026-11-13):** `inspect <cell>` → DiaCellLayers `cells.inspect`; `step_back` → DiaCellHistory `cells.history.view` and `cells.snapshot.restore`.

**Regions** for `set_wind_region` and `find_droughts` come from World Generation's `RegionTable` (`RegionRecord{id, zone, landmass, isIsland, primaryBiome, purity, cellCount, centreCell, neighbours}`, `kMaxRegions = 64`) and `Cell::region` (`RegionId`, 0 = ocean or unassigned).

Forcings and overrides are deterministic inputs applied at a fixed point in the pipeline (EC-15). They are **not saved**: they are debug tools. (Influences, Feature 7, are **not** forcings: they are saved with the game.)

**Instrumentation:**
- traces and profiling: `DIA_TRACE_ZONE` on the step, `DIA_PROFILE_SCOPE` per pipeline step (backs `profile`). Worker-side scopes carry the `world` channel as subject via DiaDeferredStep's job attribution.
- metrics: `cow.weather.step_ms` **registered with `MetricInfo`** (required by FullWorldTestbed R5, added 2026-11-13), plus raining-cell count and mean moisture. Features 7–9 add `cow.weather.influences_active`, `cow.weather.influences_rejected`, one `cow.weather.cycle.<id>.wave` gauge per cycle and `cow.weather.preview_active` (amended 2026-11-17, row 6d).
- events: droughts and storms as DiaCellHistory events (see History).
- health (`IHealthReporter`):
  - Degraded: fallback parameters or fallback baseline
  - Unhealthy: no water sources, or world generation failed

**Logging:** channel `WTH`.
- **Info:** parameter file load/reload success (path, source: file or fallback), preset loaded, reset, baseline provider (DraoiHexWorldEcology or table)
- **Warning:** parameter out of range (clamped, key, value), unknown overlay id (scenario loader), unknown preset name, debug-draw primitives dropped
- **Error:** parameter file not found or parse failed (path), no water-source cells (EC-01), baseline provider returned out-of-range temperature, a command failed to register

### Presets and regression scenarios

DraoiHexWorldWeather provides the reusable pieces that a testbed needs. It does not own the stage.

- **Presets.** The five AuthoringDebug §5 presets are `coastal_storm`, `rain_shadow`, `winter_snow`, `spring_melt` and `drought`: whether each is a weather pack (parameter overrides) or a scenario (forced state) is decided in DraoiHexWorldWeather Feature 6 (see DraoiHexWorldAssetBundle Open Design Question 1).
  - Each preset is a data file: a starting committed state, forcings, and a season, over a fixed preset world. That world is WeatherTestbed's `weather_testbed_coast_range` (an World Generation preset + seed).
  - `cow.weather.load_preset <name>` applies one at the next capture boundary. A preset also clears the influence book and disables every climate cycle before applying its optional `climate` block (Feature 6; amended 2026-11-17, row 6d).
- **Regression scenarios.** The four AuthoringDebug §6.1–6.4 scenarios are GoogleTests over hand-built hex terrains. Each terrain has a coast, an inland region and a mountain range. The tests use the GDD's success ratios:
  - coastal precipitation > 1.5× inland
  - windward > 2× leeward
  - more than 70% of mountain cells have snow
  - less than 30% of the snow remains after spring

### Testbed host: WeatherTestbed

DraoiHexWorldWeather in isolation is proven in **WeatherTestbed**, a separate testbed, which registers `WeatherModule` as the only world-step stage. WeatherTestbed owns the stage, the preset and overlay panels, click-to-inspect, and the GDD's nine tests as numeric checks run headless for the verdict and live as check lines.

WeatherTestbed uses DraoiHexWorldWeather's debug domain, presets and commands as they are. Its spec asked for three DraoiHexWorldWeather changes, applied here on 2026-10-18: the pure `WeatherRunner` driver, the command executor binding to a `WeatherSimulation&`, and `weather_testbed_coast_range` as the preset world. **WeatherTestbed needs amending in turn (2026-11-13):** its weekly tick budget (`weathertestbed.md`, "the slowest `Step()`") is written as an in-frame figure and must become CPU-ms plus slack, and its step-back controls now come from DiaCellHistory.

## Public Interfaces

```cpp
namespace CoW::Weather {

    // Pure logic, no Dia module dependencies. Unit-tested directly.
    class WeatherSimulation {
    public:
        bool Initialise(const WeatherTerrain& terrain, const WeatherParameters& params,
                        const IBiomeSeasonalBaseline& baseline);        // false if no water source
        // Amended 2026-11-17 (row 6d; Features 2, 7, 8): the three-method form below, and Step takes the baseline, week of year, DraoiHexWorldHydrology inputs and influences
        void Capture(Season season, uint32_t weekOfYear, const IBiomeSeasonalBaseline& baseline,
                     const HydrologyInputs& hydro, const InfluenceSnapshot& influences);   // SimPU
        void LatchClimate(uint64_t evalDay);                            // SimPU: climate-cycle offsets for the step day
        void Run(Dia::DeferredStep::IParallelExecutor& executor);       // any thread; working set only
        void Commit();                                                  // SimPU
        void Step(Season season, uint32_t weekOfYear, const IBiomeSeasonalBaseline& baseline,
                  const HydrologyInputs& hydro, const InfluenceSnapshot& influences,
                  Dia::DeferredStep::IParallelExecutor& executor);      // one week, synchronous
        void SetParameters(const WeatherParameters& params);            // effective next capture
        void SetBiome(uint32_t cell, WorldGeneration::Biome biome);     // DraoiHexWorldEcologySuccession; effective next capture
        void AddForcing(const WeatherForcing& forcing);                 // debug; effective next capture
        WeatherSnapshot GetSnapshot() const;
        const WeatherStepProfile& GetLastProfile() const;
        void RestoreCommitted(uint64_t week, const WeatherFields& fields);
    };

    struct WeatherParameters { /* GDD §14 groups + init + baseline_table + boundary */ };
    bool LoadWeatherParameters(const Json::Value& root, WeatherParameters& out);   // false = invalid; out = defaults
    WeatherParameters DefaultWeatherParameters();

    // Pure synchronous driver: initialise + spin-up, then one Step per week with the season
    // taken from the week. Shared by WeatherModule's spin-up, WeatherTestbed's headless runner, and the
    // determinism oracle (a deferred run must match this bit-for-bit).
    class WeatherRunner {
    public:
        bool Start(const WeatherTerrain& terrain, const WeatherParameters& params,
                   const IBiomeSeasonalBaseline& baseline, uint32_t spinupWeeks,
                   Dia::DeferredStep::IParallelExecutor& executor,
                   uint64_t startWeekOffset = 0,    // calendar start (WeatherTestbed Feature 3, 2026-11-16): preset runs start at the preset's season
                   uint64_t climateFreezeDay = 0);  // Feature 8 (row 6d): the day the frozen-phase spin-up evaluates the cycles at; StartColdness(cell) follows
        void StepWeek(Dia::DeferredStep::IParallelExecutor& executor);
        WeatherSimulation& GetSimulation();
    };

    // The deferred-step contract. Registered as a stage with WorldStepModule, which owns the channel.
    class WeatherStage final : public Dia::DeferredStep::IStepStage {   // Feature 3; was IDeferredStep
    public:
        bool IsReady() const override;
        void Capture(StepKey stepDay) override;                         // SimPU
        void Run(Dia::DeferredStep::IParallelExecutor&) override;        // workers, working copy only
        void Commit() override;                                         // SimPU
        void SerializePending(SaveGame::SaveContext&) const override;
        void DeserializePending(SaveGame::LoadContext&) override;
    };

    // SimModule wiring.
    class WeatherModule : public Dia::ApplicationFlow::SimModule {
    public:
        WeatherSnapshot GetSnapshot() const;        // DraoiHexWorldEcology, StrategicMapTestbed, debug: read on WeatherUpdated
        SmoothedWeather GetSmoothed() const;        // Feature 9: blend of the last two committed snapshots (amended 2026-11-17, row 6d)
        // Feature 7: AddInfluence / RemoveInfluence / ListInfluences / GetInfluencePreviewSource (SimPU, by ModuleRef)
        // DraoiHexWorldHydrology seams (Feature 3): IWaterInputSource methods, SetHydrologyProvider(provider, spinUpHost)
        const WeatherSimulation& GetSimulation() const;
        // DraoiHexWorldAssetBundle: the module owns a `WeatherPackParticipant` (kind `weather`,
        // defaults `cow.weather_params`) and exposes it by reference; it does not inherit the
        // interface. Apply validates and swaps mParams (effective next week); Initialise uses
        // mParams, never the file; IsReady(rev) is true after Initialise AND spin-up for that revision.
        IWorldAssetParticipant& GetWeatherPackParticipant();
    };
}
```

Messages (`WeatherUpdated`, `BiomeTransitionComplete`) are hand-written structs following the `GameSpeedMessages.h` pattern, in `Cluiche/CoW/Modules/WeatherMessages.h`.

## Features

| # | Feature | Description | Spec | Status |
|---|---------|-------------|------|--------|
| 1 | Weather Data & Parameters | `WeatherFields`/`WeatherTerrain` SoA, `WeatherParameters` + JSON load/validate/defaults, `IBiomeSeasonalBaseline` + `TableBiomeSeasonalBaseline` over the 13-biome enum, `Initialise` (terrain ingest, seeding, EC-01 assert); ten-array `WeatherFields` incl. `pressureAnomaly` and the 18-row `influence` parameter block (amended 2026-11-17, row 6d). Pure logic, TDD | @docs/specs/applications/cow/systems/draoihexworldweather/weather-data.md | Approved |
| 2 | CA Pipeline | The GDD pipeline (passes 0–9, pressure anomaly transport and decay, firn hand-off, cycle offsets; 14 profile entries; amended 2026-11-17, row 6d) + clamping as full-grid passes, committed/working swap, gather transport, upwind edge inflow, precomputed hex directions, forcings/overrides. One test group per step plus EC-03 to EC-20, serial-vs-parallel bit-identity, CPU-time gate. Consumes `Dia::DeferredStep::IParallelExecutor`. Pure logic, TDD | @docs/specs/applications/cow/systems/draoihexworldweather/ca-pipeline.md | Approved |
| 3 | WeatherModule & Deferred Step | SimModule: `.diaapp` config, parameter file load and hot reload, `WeatherStep` (`Capture`/`Run`/`Apply`), registration as a `WorldStepModule` stage, `SimulationTick` week gate, `HoldGeneration` + `WorldGenerationComplete`/`Failed`, spin-up, baseline provider lookup and fallback, `WeatherUpdated` publish, snapshot access, `BiomeTransitionComplete`, `cow_main.diaapp` entry, deletion of `JobSystemPlaceholderConsumerModule`; DraoiHexWorldHydrology seams (`IWaterInputSource`, spin-up host, allocate-once working buffers; amended 2026-11-17, row 6d), influence book and climate cycles ownership, three-buffer `Commit` | @docs/specs/applications/cow/systems/draoihexworldweather/weather-module.md | Approved |
| 4 | Weather Save/Load | `WeatherSaveParticipant`: JSON array serialize/deserialize of committed `WeatherFields` (10 float arrays incl. `pressure_anomaly`) + `uint8_t` biome array + `influences` and `climate` blocks (amended 2026-11-17, row 6d); `SerializePending`/`DeserializePending` for an unapplied step (DFS-005; record carries `step_day`, and a stage with no valid step writes `{"valid":false}`); size-checking `Validate`; save/continue/load/continue round-trip test including a save taken mid-step | @docs/specs/applications/cow/systems/draoihexworldweather/weather-save.md | Approved |
| 5 | Weather Debug | `WeatherDebugDomain` panel card, 8 scalar base cell layers (7 + `weather.climate_offset`) + 2 wind component layers + the decimated wind overlay, `CellDetailRegistry` rows + hover extras, 8 sim-hosted `cow.weather.*` names (consolidated 2026-11-16; `cow.weather.influence` added 2026-11-17, row 6d) with help metadata, DiaCellHistory events, profiling, metrics, health | @docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md | Approved |
| 6 | Presets & Regression | The 5 preset data files + `load_preset` (clears influences and disables cycles first; optional `climate` block; amended 2026-11-17, row 6d), and the 4 AuthoringDebug §6 scenarios as GoogleTests over hand-built hex terrains (GDD ratios), with layer goldens (10 fields) | @docs/specs/applications/cow/systems/draoihexworldweather/presets-and-regression.md | Approved |
| 7 | Weather Influence API | Public, deterministic way for any CoW system to influence weather: storm, warmer, cooler, wetter, drier. Each has a source, a region (cell set or centre + radius), strength, lifetime and falloff, and is saved with the game. Generalises the CA forcing hooks the debug `spawn_storm` uses. A STORM is an impulse that seeds the carried `pressureAnomaly` (GDD §4.1, §18); overlaps are capped per field. DraoiHexWorldHydrology applies the ground-water part of wetter/drier. DraoiHexWorldEcology's GDD `water_dragon_emission` moves onto this path. Dragon abilities are enabled but there is no content now (backlog review row). Added 2026-11-17; aligned to the locked GDD 2026-11-17 | @docs/specs/applications/cow/systems/draoihexworldweather/weather-influence.md | Approved |
| 8 | Climate Cycles | Data-driven layered cycles: period, per-field amplitude, optional regional pattern, phase. Deterministic functions of the game day. Targets a ~4-year El Niño-style oscillation and a ~4-decade ice-age cycle (1,456 and 14,560 days; 364-day game years; `u = 0` is the warm point). Fields: temperature offset, ocean-evaporation multiplier, wind-latitude shift. `enabled`, `phase_days` and `pinned_phase_days` are saved. Presets can switch cycles off or pin a phase. **Spin-up stays 52 weeks, frozen at the start phase.** Added 2026-11-17; aligned to the locked GDD 2026-11-17 | @docs/specs/applications/cow/systems/draoihexworldweather/climate-cycles.md | Approved |
| 9 | Smoothing | The CA stays weekly. A presentation layer interpolates across the week for StrategicMapTestbed and gameplay reads, plus an immediate visual-only preview of a new influence (the deferred step applies at N+7). It never feeds back into the CA. No forecasting. Added 2026-11-17 | @docs/specs/applications/cow/systems/draoihexworldweather/weather-smoothing.md | Approved |
| 10 | Living Weather | Four deterministic sources of week-to-week change: a smooth seasonal curve, storm genesis through the influence book (seeded hash of world seed, step day, cell), longer and wider storms that pull the wind, and travelling pressure fronts that vary wind and sweep rain bands. Lively default; per-game feel via packs (WeatherTestbed: Wild). Changes locked GDD (fold-back in the spec). Added 2026-12-11 | @docs/specs/applications/cow/systems/draoihexworldweather/living-weather.md | Done |

**Features 1–6 are amended (2026-11-17, DraoiHexWorldHydrology)** for the ground-water hand-off, the DraoiHexWorldHydrology inputs, the snow-cap hand-off and coupled spin-up, and again (2026-11-17, aligned to locked GDD CHANGE-047; row 6d) for the carried pressure anomaly, firn, the sibling amendments of Features 7–9 and DraoiHexWorldHydrology's module spec. Features 7–9 have `Draft` specs; they build after Features 1–3 and 6.

**Routed elsewhere:** the stage, panels, click-to-inspect and success-criteria walkthrough go to the WeatherTestbed. The `world` channel, stage ordering and the choice of k go to `WorldStepModule`.

**Build order (revised 2026-11-16):** 1 can start now on hand-built terrain. 6's loader, selectors and fills need only 1, but its forcings and every regression test need 2 built. 2 follows DiaDeferredStep Feature 2 (the executor interface). 5 is largely unblocked — DiaCellLayers, DiaCellHistory and CellField are all built — and needs only Feature 1's fields to read. 3 needs `WorldStepModule` and World Generation. 4 needs DiaDeferredStep Feature 3 for the pending-result rule.

- Features 1, 2 and 6 need no World Generation code: their tests build `WeatherTerrain` by hand.
- Features 3–5 need World Generation (built) and the engine dependencies below.

## Binding Decisions

| ID | Decision | How it applies |
|----|----------|----------------|
| PD-002 | ProcessingUnit/Phase/Module architecture | `WeatherModule` is a SimModule on SimPU. No singletons; providers come in through `ModuleRef` or ServiceStreams |
| PD-004 | No STL containers in public APIs | `WeatherFields`/`WeatherTerrain` use `DynamicArrayC`. The snapshot exposes accessors, not `std::` types |
| PD-005 | x64 is the only build target | Saves are JSON text, little-endian floats stored as doubles (jsoncpp `%.17g`) |
| AD-001 | Ask permission before Dia edits | DraoiHexWorldWeather adds no Dia code. The capabilities it uses are all built or separately approved: `JobSystemService` + `TrySubmit` (dia-needs #12, built 2026-10-15), CellField (#14, built), DiaCellLayers, DiaCellHistory, DiaValueSchema (all built), DiaDeferredStep (Approved 2026-11-12, `IParallelExecutor` sign-off given). `WorldStepModule` is CoW-Shared, not Dia |
| AD-002 | Four-tier dependency model | CoW-Shared, because DraoiHexWorldEcology, StrategicMapTestbed, WeatherTestbed and EcologyTestbed all consume it |
| AD-003 | GDD owns design intent | GDD A4 owns the mechanics and constants. Deviations are listed below for the GDD owner |
| AD-005 | One stage per testbed | DraoiHexWorldWeather is a System and owns no stage. The WeatherTestbed is the single stage that hosts it |
| DFS-002 | `Run` reads only the captured working copy | `Capture()` latches terrain, parameters, season, forcings and biome edits. Enforced by a test that poisons the source after capture |
| DFS-003 | A late step stalls SimPU at its apply key; the key never slips | DraoiHexWorldWeather's CPU budget must leave slack inside k weeks of wall time at the fastest preset |
| DFS-005 | Saves drain, then store pending results with their apply keys | Feature 4 implements `SerializePending`/`DeserializePending` |
| SD-PERF-7 | Telemetry cost budgets | `cow.weather.step_ms` is one gauge per applied step, written on SimPU; no per-cell telemetry leaves SimPU |

## Deviations from GDD A4

These are for the DesignDocs owner to fold back into DraoiHexWorldWeather. Numbering is stable; 13 is restated and 14 is new.

1. **`WeatherUpdated` is a notification, not a per-cell payload.** It is one `{week, season}` broadcast. The §13 per-cell fields are read through `WeatherSnapshot` because bus payloads are small POD. The fields and formulas are unchanged.
2. **`SeasonAdvanced` is replaced by `SimulationTick`.** DraoiHexWorldWeather steps on `band >= Week` and reads the season from the day (GameSpeedController deviation 2).
3. **Prevailing winds don't depend on the season.** This follows TechnicalSpec §5.1. ProductionBacklog DraoiHexWorldWeather-019's "winter westerlies stronger" isn't in the mechanics, so it isn't implemented.
4. **The steps run as staged passes.** Each step reads the previous step's results. Steps that read neighbours read a stable copy, and transport is a gather. This makes TechnicalSpec §2's "read current, write next" concrete, since later steps depend on earlier ones.
5. **No `is_update_in_progress()`** (EC-14). `Apply()` runs on SimPU and E1 saves at frame boundaries.
6. **The initial state and spin-up are new.** The GDD doesn't define them. DraoiHexWorldWeather adds seeding rules and 52 silent weeks.
7. **`year_quality` forcing (CH-01) is left out.** Closed 2026-10-18: `year_quality` is gone (CHANGE-038), and CHANGE-042 removed the stale term from the DraoiHexWorldWeather TechSpec.
8. **Terrain inputs come from World Generation, which is built.** Closed 2026-11-13: World Generation is hex and `Cell` carries `elevation`, `latitude`, `waterSource` and `biome`. The GDD's square `{biome, terrain, region}` description is stale.
9. **The DraoiHexWorldWeather docs' open question 2 ("S-1.5 sandbox?") is closed.** The GDD has since decided on a separate WeatherTestbed (2026-10-12). DraoiHexWorldWeather's own docs still list the question as open.
10. **History and step-back come from DiaCellHistory, not DraoiHexWorldWeather** (restated 2026-11-13). This answers GDD open question 3. Production builds track no layers; WeatherTestbed tracks three. DraoiHexWorldWeather holds no ring buffer.
11. **Overlays are debug-only.** This answers GDD open question 1 for now. Player-facing weather is StrategicMapTestbed's call.
12. **Upwind world edges get inflow.** The GDD's hard boundary (EC-16) only covers outflow at the downwind edge. DraoiHexWorldWeather adds a zero-gradient inflow at the upwind edge so the map edge doesn't create a fake climate strip. It can be switched off with `boundary.edge_inflow`.
13. **The weekly update is deferred, and the budget is CPU time** (restated 2026-11-13). This replaces the GDD's 200 × 200 and 35 ms / 30 fps figure (EC-18, AuthoringDebug §7.1) *and* DraoiHexWorldWeather's own earlier "≤ 10 ms inside one sim frame". The step now runs on worker threads and applies k weeks later, so the gate is ≤ 10 ms of CPU at Large (Small ≤ 4.2 ms, Standard ≤ 6.3 ms) plus completion inside k's wall-clock slack. Shrinking the grid stays the last resort.
14. **World Generation already models a static climate, and DraoiHexWorldWeather overrides it** (new 2026-11-13). World Generation derives `temperature`, `airMoisture` and `rainOut` layers and classifies biomes from them. DraoiHexWorldWeather recomputes temperature and moisture dynamically from the same terrain, so the two can disagree — a `DesertBasin` cell can run wet for a season. The GDD should state which is authoritative for player-facing text and for DraoiHexWorldEcology's thresholds. See Open Design Question 1.

15. **Influence temperature and moisture land after passes 1 and 4** (new 2026-11-17, row 6d; Feature 7 GDD difference 3). The GDD applies influences in step 0. Pass 1 relaxes temperature toward the seasonal baseline, which would erase a step-0 delta, so temperature and moisture deltas land after the pass that owns them. The storm's pressure seed does land in step 0, into the carried `pressureAnomaly`, as the GDD says.
16. **The influence ground-water share lives in DraoiHexWorldWeather's file** (new 2026-11-17, row 6d). The GDD puts `INFLUENCE_GROUND_WATER` in DraoiHexWorldHydrology's file. Here DraoiHexWorldHydrology holds no influence constant (DraoiHexWorldHydrology `hydrology-module.md`), and DraoiHexWorldWeather's `influence.ground_water_factor` (0.05) converts the signed water weight to cell-depth units.
17. **Cycle-file extras** (new 2026-11-17, row 6d; Feature 8). A `cow.climate_cycles` envelope and Cluiche asset path instead of `data/climate_cycles.json`, world start modes (`warm`, `fraction`, `seeded`) that set the saved `phase_days`, a `cycles_hash` in the save, provisional sum clamps, and "a bad cycle file means no cycles".
18. **Influence geometry and limits** (new 2026-11-17, row 6d; Feature 7). Falloff uses `distance / (radius + 1)` (GDD: `/ radius`); `max_radius`, `max_set_cells` and `cap_water` are Cluiche additions.
19. **Orographic condensate is routed like precipitation** (new 2026-11-24; CA pipeline; ACCEPTED by the user via the GDD session, CHANGE-053). The GDD adds it to `precipitation` only; here it goes to `snowPack` or `waterToGround` by temperature with the same cap and glacier rules (`RouteCondensate`), and never exceeds `moisture`.
20. **`precipitation` is reset each week and `cloudCover` decays** by the new `solar.cloud_decay` (0.5) (ACCEPTED, CHANGE-053). The GDD never clears either.
21. **Wind snap ties break by column parity** (ACCEPTED, CHANGE-053). Both prevailing directions fall exactly on a hex tie; ties within 1e-4 rad zigzag so air makes no net row progress. The pressure gradient pushes wind toward low pressure (the earlier GDD pseudo-code sign was flipped in the GDD).
22. **Grid totals are a serial cell-order reduction** (ACCEPTED, CHANGE-053), so they are range-count independent. **Latitude cooling is on the target** (ruled 2026-11-24, option a): `target = clamp(baseline * (1 - latitude_cooling_factor * latitude), 0, 1)`, shared with seeding through `SeasonalTargetTemperature`; the rate has no latitude term, so poles settle colder. The GDD (TechSpec §3) now matches. (An earlier version of this note wrongly called this a double application.)
23. **Downwind-edge outflow leaves the map (resolved 2026-11-24).** The rule is now: outflow toward the map edge leaves the map (GDD EC-16 changed 2026-11-24, DECISION-141, CHANGE-053). A downwind-edge cell loses its outflow and nothing is delivered. With `edge_inflow` on the zero-gradient edge term replaces it, so uniform fields stay uniform at every cell. With `edge_inflow` off, downwind-edge cells lose moisture and conservation no longer holds there.

## Dependencies

**Requires:**
- **World Generation — built.** DraoiHexWorldWeather reads `elevation`, `latitude`, `waterSource` and `biome` from `Cell` via `WorldGenerationModule::GetCurrentWorld()`, plus `RegionTable` for `set_wind_region` and `find_droughts`, and holds the first generation with `HoldGeneration()`. It subscribes to `WorldGenerationComplete` and `WorldGenerationFailed`.
- **DiaDeferredStep** — system Approved 2026-11-12 (amended 2026-11-13); **all five feature specs Approved 2026-11-13, plans written, `Not Started`.** Supplies `IDeferredStep`, `IParallelExecutor::ParallelFor(count, minRange, fn)`, `StepKey`, the capped executor (strict worker cap, coordinators included), the scheduler and the whole pending-result save rule. **Gates DraoiHexWorldWeather Features 2, 3 and 4** on the build, not on spec work: DraoiHexWorldWeather Feature 2 can start once DeferredStep Feature 1 Task 1 ships the headers. DeferredStep Open Q1 confirms DraoiHexWorldWeather's grid (~100 KB as JSON at Large) is cheap enough to serialize as a pending result. Note `ParallelFor` is expected to be called more than once per `Run` — DraoiHexWorldWeather's multi-pass pipeline is the normal consumer shape.
- **`WorldStepModule` (CoW-Shared, own system spec, not written).** Owns the `world` channel, orders stages, chooses k, owns the shared `WorldHexGrid`. **Blocks Feature 3.**
- **GameSpeedController — built.** `SimulationTick`, `TimeBand`, `WeekOf`/`SeasonOf`/`kWeeksPerSeason`.
- **E1 `SaveLoadModule` — built** (soft: DraoiHexWorldWeather runs without it; WeatherTestbed has no SaveLoadModule). Also supplies `GetSnapshotStore()` and `CaptureState()`.
- **DiaCellLayers — built.** Layer and overlay registration, `CellDetailRegistry`, selection, the cell inspector and the `cells.*` command surface. Reached via the `CellLayerRegistryService` stream; registration is SimPU-only.
- **DiaCellHistory — built (engine scope; the in-game panel was not built).** Sampling, tracking, scrubbing, snapshots and events.
- **CellField — built and fully behind DiaCellLayers.** DraoiHexWorldWeather's layers reach the screen through layer registration alone; the wind overlay goes through `IDebugDraw`, not CellField. The viewer *host* needs the `KernelCellFieldRegistry` stream, and whoever lands as its first real consumer clears CoW's `KernelModule` provider+consumer stopgap in `cow_main.diaapp`.
- **DiaValueSchema — built.** Labels, ramps, `ui.hotkey`, `min`/`max`, and the `kind: "event"` entries DraoiHexWorldWeather's history events need.
- **`SimQueryHostModule` (CluicheGameBaseline) — built.** All `cow.weather.*` commands register here with `SimHelpInfo`.
- **`VisualDebuggerModule` + `DebugLayerManager`.**
- **DiaThreading `JobSystem` / `JobSystemService` / `TrySubmit` — built.** Used only *through* DiaDeferredStep's executor. DraoiHexWorldWeather owns deleting CoW's `JobSystemPlaceholderConsumerModule` (module, `cow_main.diaapp` entry, vcxproj entries) once the real consumer exists. Note there is no `TrySubmit(fn, tag)` overload, so the non-asserting path cannot carry per-range job attribution.
- DiaMessageBus via `MessageBusHostModule`; DiaCore (Json, StringCRC, containers, logging).

**Soft dependencies (fallbacks until they exist):**
- **DraoiHexWorldHydrology** (Draft; added 2026-11-17). DraoiHexWorldWeather runs without it: primary evaporation uses World Generation's static `waterSource`, secondary evaporation is zero, `glacierInput` is zero, and spin-up runs DraoiHexWorldWeather alone. With DraoiHexWorldHydrology, DraoiHexWorldWeather latches `surfaceWetness`, `openWater`, `glacierEligible` and DraoiHexWorldHydrology's firn constants (`GLACIER_CHECK_WEEK`, `GLACIER_SNOW_FLOOR`) from DraoiHexWorldHydrology's previous committed week in `Capture`, and spin-up is coupled (through DraoiHexWorldHydrology's `IHydrologySpinUpHost`). DraoiHexWorldHydrology reads `waterToGround`, `temperature`, `snowPack`, `glacierInput` and the influence array from DraoiHexWorldWeather's working copy (through `IWaterInputSource`, implemented by `WeatherModule`) inside the same `Run`; the buffers are allocated once per promotion. This is the one compile dependency DraoiHexWorldWeather's module has on DraoiHexWorldHydrology: DraoiHexWorldHydrology's header-only `Shared/Hydrology/HydrologyCoupling.h`.
- DraoiHexWorldEcology implements `IBiomeSeasonalBaseline`. Until then DraoiHexWorldWeather uses the table fallback and reports Degraded.
- DraoiHexWorldEcologySuccession publishes `BiomeTransitionComplete`. Until then biomes are fixed after world generation.

**Required by:** DraoiHexWorldHydrology (soft; added 2026-11-17: reads `waterToGround`, `glacierInput`, temperature and snow pack), DraoiHexWorldEcology (§13 weather integration; amended 2026-11-17: no `groundWater·0.1` in `rainfall`, soil moisture comes from DraoiHexWorldHydrology), StrategicMapTestbed (weather rendering), WeatherTestbed (DraoiHexWorldWeather-isolated testbed), EcologyTestbed (DraoiHexWorldWeather overlays and emergence), D4 later. **DraoiHexWorldEcology inherits this spec's executor change** — its own `IParallelExecutor` seam (`draoihexworldecology.md`) must move to `Dia::DeferredStep` too.

## Test Strategy

**Unit (Features 1–2, GoogleTests, hand-built hex terrain):**
- Parameter load: valid file, out-of-range values, missing keys → defaults. `baseline_table` resolves all 10 `BiomeId` strings; an unknown id is rejected.
- Initialise: seeding rules; no water source → false (EC-01).
- One test group per pipeline step, using each step's GDD worked expectations:
  - pressure: temp 1.0 → 0.0
  - wind: uniform pressure gives prevailing wind only; a high-pressure cell gives divergence
  - evaporation: saturation self-limits
  - transport: downwind move and edge retention
  - orographic: windward rain and dry leeward
  - precipitation: rain vs snow split
  - melt: thresholds
  - hand-off (amended 2026-11-17, DraoiHexWorldHydrology; replaces the drainage test, which moves to DraoiHexWorldHydrology): rain and snowmelt route into `waterToGround`; snow above the cap becomes `glacierInput` on `glacierEligible` cells only and is discarded elsewhere; with no DraoiHexWorldHydrology present, primary evaporation uses `waterSource` and secondary evaporation is zero
- Edge cases EC-03 to EC-13, EC-16 and EC-20.
- Pressure anomaly (amended 2026-11-17, row 6d): pass 2 adds it, passes 5a/5b carry it with the moisture gather, pass 5c decays it; a zero-anomaly world matches the pre-anomaly pipeline bit for bit.
- Firn hand-off (GDD §11.3): at `GLACIER_CHECK_WEEK` on glacier-eligible cells only, constants from DraoiHexWorldHydrology's inputs, none with no DraoiHexWorldHydrology.
- Features 7–9 add their own groups (influence book and caps, cycles and frozen-phase spin-up, smoothing and preview); each is bit-identical at any range count and with the feature absent.
- Upwind edge inflow: on, a uniform field under steady wind stays uniform at the edges. Off, the upwind edge loses moisture each week (the GDD-literal behaviour).
- Determinism:
  - the same inputs give bit-identical fields
  - `SerialExecutor` vs a test executor with 1, 3 and 17 ranges, and with ranges run in reverse order, all give bit-identical fields after 52 weeks
  - **deferred vs synchronous:** a `WeatherStep` driven through DiaDeferredStep's manual executor matches `WeatherRunner` bit-for-bit over 52 weeks
  - **capture isolation:** the test step poisons its terrain source after `Capture()`; `Run` is unaffected

**Layer goldens (added 2026-11-13, "cell data over pixels").** Verification is by cell data and stats, not screenshots. Feature 2 and Feature 6 use `Dia/DiaCellLayers/Testing/CellLayerGolden.h` (`HashLayer`, `GoldenStore::Check`, update with `DIA_UPDATE_GOLDEN=1`) with DraoiHexWorldWeather's own golden file under `Tests/GoogleTests/CoW/Golden/weather_layers.golden.json`: all 10 fields over the 5 presets at Small after a fixed week count (amended 2026-11-17, row 6d; was 9). Screenshots stay as a per-feature taste check for the user.

**Integration (Features 3–4):**
- No step without a week band; the gate uses `>=` so season/year boundaries still step the week (a test asserts 52 weeks per year, not 48).
- Exactly one `WeatherUpdated` per week, published from `Apply()`. No broadcast during spin-up.
- A step applies at exactly its apply key; a late step stalls and reports.
- `HoldGeneration` keeps the first world until DraoiHexWorldWeather is subscribed; `WorldGenerationFailed` leaves DraoiHexWorldWeather uninitialised and Unhealthy.
- Hot reload takes effect at the next capture only.
- Save at week 26, continue to 52, load week 26, continue to 52: identical (DraoiHexWorldWeather-042).
- Save taken with a step in flight: the reload applies the pending result at its key and matches the uninterrupted run.
- Every registered command has a non-empty description, and all 8 register successfully (amended 2026-11-17, row 6d; was 16, the system spec's old verb list; a failed registration must not leave a partial set behind — see the `WorldGenerationModule` leak in BACKLOG Loose Ends).

**Emergence (Feature 6):** AuthoringDebug §6.1–6.4 over hand-built hex terrains, using the GDD's ratios. Each preset loads and runs 13 weeks without health errors. Checking the patterns by eye in a running world is WeatherTestbed's job.

**Performance (Feature 2 gate):** one `Step()` at Large in Release, CPU time summed across ranges, reported against the 10 ms budget, plus the per-step `profile` breakdown and the wall-clock slack against k.

**Close-out:** a gap audit and edge-case pass per the standing rule, scoped `--filter` runs while iterating and one full `--shards 2` run at the end. No mutation checks.

## Resolved Design Decisions

1. **Upwind world edges use a zero-gradient inflow.** An edge cell whose upwind neighbour is off the map receives an inflow equal to its own outflow.
   - Rejected: the GDD's literal hard boundary, which leaves fake cold, dry strips along upwind edges and probably fails the coastal-rain criterion.
   - Rejected: moving temperature differences instead of raw temperature. That changes §8 throughout the map and doesn't fix moisture.
   - The `boundary.edge_inflow` toggle keeps the GDD-literal behaviour available in WeatherTestbed for comparison.
2. **The step is deferred through DiaDeferredStep, and DraoiHexWorldWeather keeps a synchronous path as its oracle** (revised 2026-11-13; was "parallel from the start and runs in one frame"). Inputs are captured at kick key N, the pipeline runs on workers, the result applies at N+k. The order-independent gather makes the result bit-identical at any range count, and `WeatherRunner` gives a synchronous reference run to compare against.
   - Rejected: running inside one sim frame. Even spread across the pool, SimPU waits at the end of the frame, so the cost stays on the critical path as a spike — and the coincident week+season+year frames of the full DraoiHexWorldWeather→DraoiHexWorldEcology→DraoiHexWorldEcologySuccession chain cannot fit.
   - Rejected: DraoiHexWorldWeather owning its own `IParallelExecutor`, `SerialExecutor` and JobSystem adapter. These moved into Dia with the AD-001 sign-off of 2026-11-12, so every world system shares one capped executor instead of competing pools.
   - Rejected: spreading the pipeline over the week's 7 day ticks. A save could then land mid-pipeline, which brings back the `is_update_in_progress` problem; DFS-005 solves the save case properly.
   - Rejected: a dedicated world PU (DFS-006).
3. **Saves use JSON text.** At Large, DraoiHexWorldWeather's 10 fields (9 before the carried `pressureAnomaly`, amended 2026-11-17 row 6d) as JSON doubles (`%.17g`) are about 2.1 MB; with DraoiHexWorldEcology the total is ~10–15 MB against a 100 MB buffer. Text is simpler than binary blobs, human-readable, and needs no base64 codec. Float precision is exact: jsoncpp writes doubles with `%.17g`, so floats round-trip bit-identically.
   - Rejected: blob API with base64 (dia-needs #11, rejected 2026-10-15 once the buffer was raised).
   - Rejected: quantising fields to fixed point. The simulation would have to run in fixed point too to stay deterministic.
4. **One biome list, carried as an enum, not a `StringCRC`** (new 2026-11-13, user decision). A single 13-value `Biome` enum in `CoW/World/WorldGen/` serves World Generation, DraoiHexWorldWeather, DraoiHexWorldEcology and DraoiHexWorldEcologySuccession: World Generation's 10 generated values plus DraoiHexWorldEcologySuccession's 3 succession outputs, appended. The terrain array is 1 byte per cell instead of 4, the seasonal baseline is a flat `float[13][4]`, and the save needs no CRC palette.
   - Rejected: keeping `StringCRC` for loose coupling. CoW-Shared owns the type; `BiomeId`/`BiomeFromId` bridge to strings where JSON needs them.
   - Rejected: two types (`Biome` 10 for worldgen, a wider `RuntimeBiome` 13 for runtime). It would have given compile-time proof that classification cannot emit a succession biome, but at the cost of two palettes, two name tables and a mapping call at every system boundary — and the `IBiomeSeasonalBaseline` signature would have had to take the wider type anyway, since DraoiHexWorldWeather declares the interface and DraoiHexWorldEcology implements it. Cohesion won. The lost type safety is replaced by one test: after generation, every cell satisfies `IsGeneratedBiome`.
   - Zone validity (`IsBiomeValidInZone`) and forbidden neighbour pairs (`AreBiomesForbidden`) stay **classification** predicates and return `false` for the three succession outputs. Succession may legitimately create adjacencies classification forbids.
5. **DraoiHexWorldWeather registers cell layers and detail rows; it builds no inspector, selection or history UI** (new 2026-11-13). DiaCellLayers and DiaCellHistory own those surfaces and are built.
   - Rejected: DraoiHexWorldWeather's own cell inspector and `inspect` command, its `WeatherHistory` ring and `step_back`, and its own `ISnapshotStore`. All duplicate built engine capability.

## Open Design Questions

1. ~~**Does DraoiHexWorldWeather seed from World Generation's static climate, or ignore it?**~~ **Resolved 2026-11-16 (Feature 1): DraoiHexWorldWeather is self-contained.** Original question: World Generation computes `temperature`, `airMoisture` and `rainOut` and classified every biome from them; DraoiHexWorldWeather recomputes both dynamically. Seeding from World Generation's fields would make week 0 agree with the biome map, but those layers read **zero on imported and `world_file` worlds**, so the seed would silently differ between a generated and a loaded world — and DraoiHexWorldWeather would then need a fallback anyway. Ignoring them keeps DraoiHexWorldWeather self-consistent at the cost of visible disagreement with biome names. Affects Feature 1's seeding rules and GDD deviation 14.
2. ~~**How much does the wind overlay decimate, and is per-cell wind worth it?**~~ **Resolved 2026-11-16 (Feature 5): adaptive 4 × 4 block plan.** Original question: One arrow per cell at Large is ~20k debug-draw primitives per frame against a budget that was raised to 8,192 geometry entries. Every Nth cell is the cheap answer, but a coarse flow-field style overlay (one arrow per 3×3 block, averaged) may read better and cost less. Affects Feature 5 only; decide against the mockup.
3. **The sim-hosted name cap must be raised before FullWorldTestbed is wired** (measured 2026-11-13; not an DraoiHexWorldWeather blocker). The cap is per-stage in practice, so today's worst stage is 45/64 (CluicheTest CellLayersViewer) and CoW's World Generation stage is 38/64. But FullWorldTestbed's **built** components alone are 58/64, so it crosses 64 with just its own 10 names — before DraoiHexWorldWeather's 16, DraoiHexWorldEcology's ≥9, DraoiHexWorldEcologySuccession's 6 or DraoiHexWorldAssetBundle's ≥11 exist. Projected total **≥99**, over by ≥35. Release is not safe either (~59/64 if the new modules follow World Generation's unguarded pattern). Recommended fix: raise all three tables 64 → 192 (there is precedent — commit `6b3a7f80` did 32 → 64; the SimPU table is a `std::vector` so costs nothing, and only `DebugServer::mSimHelp` has real cost at ~7 KB/slot, 450 KB → 1.35 MB Debug heap), plus raise the `SimQueryReply` stream capacity from 48. Needs AD-001 sign-off. Owned by FullWorldTestbed, not DraoiHexWorldWeather.

4. **Gameplay read API (DraoiHexWorldWeather + DraoiHexWorldHydrology): derived per-cell flight wind cost, visibility, fire risk, footing — undecided** (raised 2026-11-17). Who owns the derived values, and whether they are computed per cell each week or on demand, is open.
5. ~~**Coupled spin-up length at Large**~~ (added 2026-11-17) **Resolved 2026-11-17 by GDD §19 (locked): the spin-up is frozen-phase and 52 weeks with cycles on or off**, so there is no multi-year spin-up to time. DraoiHexWorldHydrology's phase-scaled slow-store seed replaces it (DraoiHexWorldHydrology Open Design Question 1 is moot).

## Gap-pass amendments (2026-11-16)

Found by the plan-writing pass; each item below **supersedes** any contradicting text above. Numbering is stable.

1. The Features table's Feature 1 description reads "13-biome enum" (the shared `Biome` list was widened from 10 to 13); the "10-biome enum" wording is superseded.
2. The parameter count is **21** (the 20 GDD constants plus `solar.cloud_decay`, owned by Feature 1). **Superseded 2026-11-17 (DraoiHexWorldHydrology):** it is now **20** (19 GDD constants plus `solar.cloud_decay`); the `ground_water` group moves to DraoiHexWorldHydrology. **Amended 2026-11-17 (row 6d):** the parameter table has 41 rows (20 constants, 2 `init`, 1 `boundary`, and the 18-row `influence` block); "20 constants" still means the §1–§10 constants.
3. The sim-hosted name cap is 192 per PU in code (`SimQueryHost::kMaxHandlers`); the earlier 64 is stale.
4. `WeatherRunner::Start` takes a `startWeekOffset` (WeatherTestbed Feature 3); `WeatherSimulation` gains `SetCommittedWeek`, `ClearForcings`, `Reseed`, `RegisterCellSet`/`ClearCellSets` (Features 2, 3, 6).
5. (amended 2026-11-17, row 6d) `WeatherRunner::Start` also takes `climateFreezeDay` (Feature 8); `WeatherSimulation` gains `LatchClimate`, `GetWorkingFields`; `Capture` takes `weekOfYear` and an `InfluenceSnapshot`.
6. (amended 2026-11-17, row 6d) **Counts:** 10 saved float arrays; 14 profile entries; 8 sim-hosted names; 8 scalar base layers plus 2 wind component layers (10); 41 parameter rows. Any earlier "seven/eight layers", "16 names", "9 fields" or "13 pass entries" wording in this file is superseded by these.


## Spec-6 resolutions (2026-11-18, user)

These settle open points raised while amending. Each item supersedes contradicting text above, including the world-sim review amendment.

1. **Cycles and influences stay per-cell field forcings (R4).** They are applied in DraoiHexWorldWeather's pipeline at `Capture`/`Run` as today. What becomes data is their **definitions**:
   - a **cycle catalogue**: period, amplitude, phase, and the target field or forcing (temperature offset, ocean-evaporation multiplier, wind-latitude shift);
   - an **influence-kind catalogue** with `mode: impulse|sustained`. A storm is `impulse` (it seeds `pressureAnomaly`, decayed by `pressure_anomaly_decay`); warmer, cooler, wetter and drier are `sustained`. The GDD section 10a values are its rows.

   DiaAttribute modifiers are used **only** where a cycle or influence changes a scalar parameter. This supersedes amendment items J1/J2 wherever they imply modifiers for field effects.
2. **Saved cycle state** (`enabled`, `phase_days`, `pinned_phase_days`) stays in DraoiHexWorldWeather's save record. It is not modifier state.
3. **Saves** store biomes through the kit's biome palette (World-Sim Kit, spec-6 resolution 1). EC-19's 0.5 applies only to `kNoBiome`.
4. **Presets** use format `cow.weather_preset`, at `Global/Weather/Presets/<id>.weather_preset.json`.
5. **Stale counts** (the 41-row table, the 8 command names, golden counts) are recounted at re-plan.

## Status

**Status:** `Approved` (2026-10-14). **Revised 2026-11-13** by a dependency audit: the execution model moved to DiaDeferredStep, three "not built" dependencies turned out to be built, duplicated engine surfaces were removed, and the biome type, command hosting and history ownership were corrected. **Revision re-approved 2026-11-16** (user, during the Feature 2 interview).

**Blocked on:** nothing in spec work. DiaDeferredStep's five features are Approved with plans (2026-11-13) and World Step is drafted, so DraoiHexWorldWeather Features 2, 3 and 4 are gated only on those builds — Feature 2 can start as soon as DeferredStep Feature 1 Task 1 ships the headers. Features 1, 5 and 6 are startable now. The one real prerequisite is the **World Generation biome widening** (10 → 13), which gates Feature 1.

**Ripple edits owed elsewhere:** `draoihexworldecology.md` (its `IParallelExecutor` seam and 16 ms band gate) and `weathertestbed.md` (its weekly tick budget and step-back controls). Both deliberately left until this spec is re-approved, so they are touched once.

**Amended 2026-11-17 (user decisions: DraoiHexWorldHydrology hand-off, Features 7–9).** Status stays `Approved`. Features 7–9 are `Draft` specs. The DraoiHexWorldEcology and GDD fold-backs for the hand-off go through the GDD session.

**Amended 2026-11-17 (aligned to locked GDD, CHANGE-047; row 6d).** Status stays `Approved`. The amendment, and Features 7–9, were approved by the user on 2026-11-17 after the GDD re-locked.

**Plan:** [draoihexworldweather.plan.md](draoihexworldweather.plan.md) (written 2026-11-16, not started).

**Amended 2026-11-18 (world-sim review).** Status stays `Approved`. Amended 2026-11-18 (world-sim review decisions; user-approved designs in the specs referenced below).


## Draoi layer amendment (2026-11-21)

The platform gained the Draoi layer (PD-011 to PD-014, @docs/specs/applications/draoi/draoi.md). The World-Sim Kit's "Draoi layer amendment" (@docs/specs/applications/cow/systems/worldstep/worldsim-kit.md) divides the world-sim between Draoi and CoW; this section applies it to DraoiHexWorldWeather. It supersedes contradicting text above, including the file paths in Placement, Public Interfaces and each feature's Files Touched. Nothing in DraoiHexWorldWeather was built, so no code moves. **No design decision changes: status stays `Approved`.** The plans need a re-plan (markers added).

**1. What becomes the pure sim, package `DraoiHexWorldWeather`** (depends on `DraoiHexWorld` core and Dia only; not on the World Generation generator, not on DiaDeferredStep):
- the data and parameter types (`WeatherFields`, `WeatherTerrain`, `WeatherParameters` and its value structs, `WeatherForcing`, the influence and climate state types);
- the CA pipeline and its helpers (`WeatherPipeline`, `WindDirection`, step profile);
- `WeatherSimulation` with a synchronous `Step(...)` and a thread-neutral `Capture` / `Run` / `Commit` (the sim owns its working copy and swaps on `Commit`; `Run` touches only the working copy and the caller must not overlap it with `Capture` or `Commit`);
- `WeatherRunner` (the synchronous determinism oracle);
- the data half of the save codec (Feature 4) and the weather contributions to `WorldCellFields` / `CellSelectorSet`;
- no `SimModule`, bus, save-participant or debug-domain wiring, no SimPU or step-chain knowledge (PD-012, PD-013); tests and test helpers in `DraoiHexWorldWeather/Testing/`. The pipeline takes a parallel-for (`IParallelExecutor`, which moves to DiaThreading), not a scheduler.

**2. What stays in CoW:** `WeatherModule` / `WeatherStage` (the `WorldStepStageBase` adapter: `InitialiseSim`, `LatchInputs`, `ApplyEntry`, `RunStep`, `PublishCommit`, manifest, spin-up job, health, metrics); `WeatherUpdated` / `WeatherSnapshot` (notifications on DiaMessageBus, snapshot via the stream/query path; per-cell data never rides the bus); the save participant `cow.weather` and the restore sequence; `WeatherDebugDomain`, cell layers, wind overlay and detail rows; the `cow.weather.*` sim-hosted commands; presets as scenarios and the loader; content data under `Global/Weather/` (parameter sidecar with ranges and defaults, cycle and influence catalogues, baseline table, presets).

**3. Reworded sections.**
- *Placement* and the Public Interfaces headers: pure types live in `DraoiHexWorldWeather`, not `CoW/World/Weather/`; the module, domain and participant stay in `CoW/Modules/`.
- *Biome seasonal baseline*: `IBiomeSeasonalBaseline` is replaced by an **optional plain input struct owned by DraoiHexWorldWeather** (per-cell seasonal baseline temperature array) with a default computed from the `baseline_table` fallback; DraoiHexWorldEcology's package supplies the fill function at `Capture`. The DraoiHexWorldHydrology-to-DraoiHexWorldWeather feedback is `HydrologyInputs { surfaceWetness, openWater, glacierEligible }`, a plain struct of per-cell arrays **owned by `DraoiHexWorldWeather`** (matching the DraoiHexWorldHydrology amendment), defaulted from `DraoiHexWorld` (World Generation static water sources, zero ground evaporation, no glacier). `DraoiHexWorldHydrology` supplies `FillHydrologyInputs(const HydrologySimulation&, HydrologyInputs&)`, which the CoW adapter calls at DraoiHexWorldWeather's `Capture` from DraoiHexWorldHydrology's committed state (one-week lag preserved). `IWaterInputSource` and `IHydrologyInputsProvider` are dropped. The forward direction (DraoiHexWorldWeather to DraoiHexWorldHydrology) needs no interface: DraoiHexWorldHydrology includes Weather and reads `waterToGround`, `temperature`, `snowPack` and `glacierInput` directly; the optional `groundWaterInfluence` array (Feature 7) rides on DraoiHexWorldHydrology's `WaterInput`, filled by the adapter. The coupled spin-up driver and DraoiHexWorldHydrology's `IHydrologySpinUpHost` seam stay adapter code in CoW; each package exposes only its own single-sim spin-up.
- *Biome type*: the sim reads `BiomeIndex` and the `BiomeRegistry` from `DraoiHexWorld` core (draoi.md, Biome Registry), not the 13-value CoW enum; the 13 x 4 `baseline_table` stays keyed by registry names in CoW data.
- *Deferred execution*: `Capture`/`Run`/`Commit` is the sim's public API; the stage maps them to the DiaDeferredStep jobs.
- *Features table*: Features 1, 2 (and the pure halves of 7, 8, 9) are Draoi code; 3, 5, 6 are CoW adapter/wiring code; Feature 4 splits (codec data half Draoi, participant and restore CoW).
- *Dependencies / Test Strategy*: pure-logic tests use helpers from `DraoiHexWorldWeather/Testing/` (they still run in the GoogleTests project); adapter, save-round-trip and debug tests stay in `Tests/GoogleTests/CoW/Weather/`.

**New open design question.** *Influences and climate cycles across the boundary.* Feature 7's influence book and Feature 8's cycle state are sim inputs (Draoi) but their **catalogues and the public influence API** are consumed by CoW systems (dragon abilities) and their saved state rides in `cow.weather`. Proposal: the sim takes an `InfluenceSnapshot` and cycle definitions as plain inputs at `Capture` (already the shape), while the book and its ageing stay in the CoW adapter; confirm at re-plan. (Coupled spin-up placement is settled in item 3 above, following the DraoiHexWorldHydrology amendment's recommendation.)

## Backlog notes

The long BACKLOG.md rows for DraoiHexWorldWeather were moved here verbatim on 2026-11-22 and 2026-11-29, then cut down on 2026-11-29. The full text is in git history: the 2026-11-22 move in this file's history, and the 2026-11-29 row in `docs/BACKLOG.md`'s history (the DraoiHexWorldWeather row before commit of 2026-11-29). Progress and open tasks now live in the plans: [draoihexworldweather.plan.md](draoihexworldweather.plan.md) and the feature plans. Design decisions from those rows that are not stated elsewhere in this spec:

- **2026-11-16:** DraoiHexWorldWeather seeds itself (no World Generation climate). Week and season derive from the step day. Spin-up is an async job. Presets are scenarios (forced state). Drought queries read DiaCellHistory.
- **2026-11-13 revision:** the weekly step is deferred through DiaDeferredStep (capture at N, apply at N+k), with the budget as CPU ms plus slack on k. `WorldStepModule` owns the `world` channel and orders DraoiHexWorldWeather, DraoiHexWorldEcology, DraoiHexWorldEcologySuccession. Removed as duplicated engine capability: cell inspector, selection commands, `WeatherHistory` ring, `step_back`, own `ISnapshotStore`, season arithmetic (use `WeekOf`/`SeasonOf`).
- **2026-10-18 (WeatherTestbed):** a pure `WeatherRunner` (init, spin-up, weekly steps) is shared with WeatherTestbed's headless runner.
- **Placement:** the simulation is built in Draoi (`DraoiHexWorldWeather`). CoW keeps module wiring and ordering. Climate-cycle pure logic is in Draoi (user decision 2026-11-25).
- **F2 lapse-rate amendment (CHANGE-056):** `solar.lapse_rate` 0.15, Alpine baselines re-set, `snow.melt_threshold` 0.15, `snow.melt_rate` 4.5, `rain_shadow` preset moisture 0.7 and speed 0.5, winter-snow bar 0.05. F6 deviations D-6.1 to D-6.7 are folded into the GDD (CHANGE-055, CHANGE-056, DECISION-148, DECISION-149).
- `SimQueryHost::kMaxHandlers` is 192 in code; the "64" in older text is stale.
- Gameplay read API is parked (PARK-030).
