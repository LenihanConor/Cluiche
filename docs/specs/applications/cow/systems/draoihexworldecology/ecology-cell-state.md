# Feature Spec: DraoiHexWorldEcology Cell State & Initialise

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (Feature 2)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** the locked GDD `C:\GitHub\DesignDocs\COW\Output Docs\GDD\08_SystemsDeepDive\A1_Ecology\`: `A1_TechnicalSpec.md` §1 (grid), §2 (CellState schema, value ranges), §15.1 (biome tags), §15.6 (inputs derived from World Generation), `A1_EcologySystem.md` §3.3, §5.1 and §5.3 (river overlay, corridor nodes), `A1_TuningParameters.md` §9, §10 (river and corridor route memory). The GDD owns design intent and constants (AD-003). Audit decisions in @docs/specs/applications/cow/systems/draoihexworldecology/ecology-readiness-audit.md (U1, U4, U7, A5, A10, R3, R4, R11).
**Depends on:** Ecology Feature 1 (Data & Flow Graph): `EcologyParameters`, `EcologyRecords` (species roster, `CompiledFlowGraph`, rule table), the package project and module doc, and F1's `CompositeCellFields`. Built code: `Draoi/HexWorld/DraoiHexWorld/` (`WorldStructure.h`, `Sites.h`, `BiomeRegistry.h`, `CellVocabulary.h`, `WorldCellFields.h`, `HexWorldSaveCodec.h`), `Draoi/HexWorld/DraoiHexWorldWeather/` (`Weather::Season`), `Dia/DiaPathfinding/GridSearch.h`, `HexNeighbours.h`, `Dia/DiaMaths/Noise/Noise.h`, `Dia/DiaMaths/Core/RandomStream.h`.

## Summary

The state of DraoiHexWorldEcology and how it starts, as pure logic.

- **`EcologyFields`:** the structure-of-arrays state of every cell, with a type, a range and a saved/derived flag per field.
- **`EcologySimulation::Initialise`:** derives everything from World Generation's world and the ecology records, and seeds a ready simulation.
- **Derived geography:** slope, river overlay, corridor nodes, site flags, river topology (downstream, mouths, upstream order), distance to the map edge.
- **Seeded start:** soil and nutrient pools, route memory, producers, starting populations, seasonal reservoirs.
- **`SeasonalTemperature`:** the per-biome seasonal baseline for DraoiHexWorldWeather.
- **`RegisterCellFields`:** slot `ecology` and the live `biome` slot, so rule conditions read committed ecology state.
- **The shared types** every later feature and hook signature uses: `EcologyBand`, `EcologyView`, `EcologyWeekInput`, `BiomeTraits` (audit R3).
- **The `WorldCellFields::kMaxFields` raise** from 128 to 256 (Draoi core, user-approved 2026-12-18, U7).
- **The two random streams** (`ecology`, `ecology.tokens`).
- **Test helpers:** `EcologyWeekInput`, `OwnedEcologyWeekInput`, hand-built grid and world builders.

It follows DraoiHexWorldHydrology Feature 1 (types, `Initialise`, static tables) and DraoiHexWorldWeather Feature 1 (`Initialise` builds into a temporary and swaps on success). No equations run here: Feature 3 owns the cell equations, Feature 4 the passes and the scheduler.

## Goals

1. Every field Features 3 to 11 name exists, with a type, a range, a saved flag and an owner.
2. `Initialise` rejects bad inputs with a named reason and leaves the previous world unchanged. Otherwise it leaves a seeded, ready simulation.
3. The derived geography (C11) is exact on hand-built grids, including the odd-q hex layout.
4. The seeded start is deterministic: same world, records, parameters and seed give byte-identical state. The soil noise depends on `(seed, cell coordinates)` only.
5. Other systems read committed ecology state through the `ecology` and `biome` condition slots.
6. Features 3 to 11 test on hand-built grids and null inputs with no file I/O (`Testing/` helpers).

## Non-Goals

- **The equations, passes and scheduler.** Features 3 and 4. This feature allocates the fields they write.
- **Records and parameters.** Feature 1 owns `EcologyParameters`, the species roster and the compiled graph. This feature reads them.
- **The composite context.** Feature 1 owns `CompositeCellFields`. This feature fills ecology's own contexts.
- **Save/load.** Feature 8 serialises the fields marked saved. This feature declares which and their ranges.
- **Layers and detail rows.** Feature 9.
- **Hydrology and Weather state.** Read-only inputs through `EcologyWeekInput`.

## Design

### Placement

Package `DraoiHexWorldEcology` (`Draoi/HexWorld/DraoiHexWorldEcology/`, namespace `Draoi::HexWorld::Ecology`), created by Feature 1. Pure logic: no module, bus, save, file or envelope I/O, no scheduler (PD-012, PD-013). Dependencies: `DraoiHexWorld`, `DraoiHexWorldWeather`, `DraoiHexWorldHydrology`, `DiaPathfinding`, `DiaGeometry2D`, `DiaMaths`, DiaCore. No CoW type appears: the game-specific site kind ids come in through `EcologySiteKinds`.

### Types (`EcologyTypes.h`)

```cpp
enum class EcologyBand : uint8_t { Season, Year, Decade, Century };    // the package's band enum, owned here (R3); the CoW calendar's TimeBand maps onto it in Feature 7. Every hook, event and rule signature in the package uses this name
enum class EcologyState : uint8_t { Collapsed, Stressed, Stable, Thriving };   // ordered by health; the saved value

constexpr uint32_t kMaxConsumerNodes = 64, kMaxProducerNodes = 16, kMaxDetritusNodes = 8, kMaxPoolNodes = 8;
constexpr uint32_t kMaxGroupTags = 16;      // local_extinction_flags is a u16 bitfield, one bit per consumer functional-group tag

struct BiomeTraits {                        // per registry biome, built once in Initialise (derivation 3); Features 3 and 4 read it
    bool isWater, isLand, isAquaticTag;     // registry tags `water`, `land`, `aquatic`
    bool isOceanOrLakeRole;                 // the biome is Role(Ocean) or Role(Lake)
};

struct SeasonAccumulatorMeta {              // scalars, saved
    uint8_t weeks;                          // weeks added since the last Season reset (13 in a normal Season)
    uint8_t hasSoilWetness;                 // 1 when any week this Season carried a soilMoisture array
    uint8_t hasRiverFlow;                   // 1 when any week this Season carried riverFlow
};
```

`Initialise` fails when the compiled graph exceeds the four node limits, or the roster has more than `kMaxGroupTags` consumer group tags. The limits size the per-cell scratch Feature 3 uses, so no equation allocates.

**Types this feature owns and declares** (audit R3, R11): `EcologyBand` (above), `BiomeTraits` (above), `EcologyWeekInput` (`EcologyInputs.h`), `EcologyView` (`EcologyView.h`) and the saved-field list `kSavedFixedCellFields`. Features 3 to 12 and the Succession package include them from here; none redeclares them.

### `EcologyFields` (`EcologyFields.h`)

`DynamicArray<T>` per field, one entry per cell, `Reserve` then `Add` (as `HydrologyFields`). Node arrays are dense `[nodeKindIndex * N + cell]` blocks by the compiled graph's per-kind node index. `Resize(graph, ruleCount, cellCount)` replaces every array with zeros (a smaller second `Resize` leaves no stale values). "Saved" means Feature 8 writes it; ranges are the clamp ranges (Feature 3, 4, 5 clamp at the end of each step, TechnicalSpec §3).

| Group | Field | Type | Range | Saved | Notes |
|---|---|---|---|---|---|
| Abiotic | `biome` | `BiomeIndex` | registry | yes (palette) | live; overrides World Generation's after a transition |
| | `elevation` | f32 | [0, 1] | no | copied from `Cell::elevation`, static |
| | `slope` | f32 | [0, 1] | no | derived, static |
| | `water` | f32 | [0, 1] | yes | Season mean (Feature 3 step 1) |
| | `temperature` | f32 | [0, 1] | yes | latest weekly value, normalised (A5) |
| | `snow_covered`, `inundated` | u8 | 0/1 | yes | latest weekly value |
| | `passability` | u8 | 0..4 | yes | latest weekly Hydrology `Passability` (Feature 4 writes it; step 8 and Feature 11 read it; R11) |
| | `low_flow_weeks` | u16 | 0..65535 | yes | latest weekly value from Hydrology (Feature 4 writes it; Feature 11 reads it; R11) |
| | `soil_depth` | f32 | [0, 1] | yes | seeded; changed by legacy deltas |
| Accumulators | `precipitation_accumulator`, `soil_wetness_accumulator`, `river_flow_ratio_accumulator` | f32 | [0, 13] | yes | Season sums; Feature 4 adds, Feature 3 step 1 reads and resets |
| | `flood_weeks_accumulator` | u16 | [0, 13] | yes | weeks with `flooded` or `inundated`; Feature 10 reads and resets |
| | `accum` (`SeasonAccumulatorMeta`) | scalars | | yes | not per cell |
| Producers | `producer[p]` | f32 | [0, 1] | yes | biomass, one array per producer node |
| | `seed_bank` | f32 | [0, 1] | yes | one per cell, shared by land producers |
| Consumers | `juvenile[s]`, `adult[s]` | f32 | [0, 1] | yes | fractions of `max_density_per_cell` (C14); absent = 0 |
| | `food_satisfaction[s]` | f32 | [0, 1] | no | Feature 3 step 4 and 5; recomputed each band |
| Detritus, pools | `detritus[d]` | f32 | [0, 1] | yes | |
| | `pool[n]` | f32 | [0, pool max] | yes | lower bound 0; the pool record may declare a max |
| Transients | `ash`, `disease_load`, `fire_intensity`, `drought_stress` | f32 | [0, 1] | yes | `drought_stress` is normalised: dry Seasons / `drought.full_seasons` |
| Pressure | `prey_scent`, `predator_scent`, `dragon_scent`, `carrion_scent`, `water_gradient` | f32 | [0, 1] | yes | |
| State | `ecology_state` | u8 (`EcologyState`) | 0..3 | yes | |
| | `health` | f32 | [0, 1] | yes | |
| | `state_streak` | i8 | [-16, 16] | yes | signed Seasons past a band edge. Held as `int8_t`; saved as an `F32` with an integer range (R4), exact in a float, so there is no bias form |
| | `recovering` | u8 | 0/1 | yes | derived from `recovering_count > 0` |
| | `recovering_count` | u8 | 0..255 | yes | hidden counter behind `recovering` (Feature 5 writes it; R11) |
| Succession | `succession_pressure[r]` | f32 | [0, 1] | yes | `ruleCount * N`; counters may exceed 1.0 only inside Feature 5's step |
| History | `years_since_fire`, `drought_years`, `last_dragon_visit` | u16 | 0..65535 | yes | |
| | `years_low_herbivore_inflow` | u8 | 0..255 | yes | saturating |
| | `local_extinction_flags` | u16 | bitfield | yes | one bit per group tag |
| | `tended`, `tended_lapse_seasons`, `tended_accumulation` | u8 | | yes | declared, unused until step 9 |
| Static geography | `river_overlay`, `corridor_node`, `hearth_site`, `nexus_node`, `river_mouth` | u8 | 0/1 | no | re-derived on load |
| | `world_throne_type` | u8 | 0..6 | no | 0 none, else site variant + 1 |
| | `route_memory` | f32 | [0, 1] | no | static at this feature; Layer 2 may raise it (Herds trampling), so Feature 8 saves it only if Herds declare it |
| | `edge_distance` | u16 | 0..65534 | no | 0xFFFF = unreached |

`kSavedFixedCellFields[]` is **the** Draoi saved-field list: the non-node saved fields with name, `SavedKind` (`F32`, `U8`, `U16`) and range, in the style of `kSavedCellFields` in `HydrologyTypes.h`. It includes `recovering_count`, `passability` and `low_flow_weeks` (declared here for Features 4 and 5) and `state_streak` as `F32` with range [-16, 16]. Feature 8 saves whatever this list holds and keeps no list of its own (R11): a feature that adds a saved field adds one row here, and Feature 8's coverage test fails until it is classified. Feature 11 adds its per-river-cell `frozen_weeks` (u8) and `low_flow_max` (u16) rows the same way; they are named in Feature 8's spec. Node arrays and the succession counters get their names from the compiled graph and the rule table (the node palette is Feature 8's). `year_quality` and `rainfall` are not stored (C6).

### Geography (`EcologyGeography.h`)

Static tables derived once at `Initialise`, not saved, re-derived on load:

```cpp
struct EcologyGeography {
    uint32_t width, height;
    DynamicArray<uint32_t> neighbours;       // N*6, direction 0..5 (NE,N,NW,SW,S,SE), kNoCell past a hard edge (C10)
    DynamicArray<uint32_t> downstream;       // river cells: the downstream cell; kNoCell otherwise or at a dead end
    DynamicArray<uint32_t> upstreamOrder;    // river cells, every cell AFTER its downstream cell (mouths first, headwaters last)
    DynamicArray<uint32_t> feederFirst;      // CSR over cells: river cells whose downstream is this cell, ascending cell index
    DynamicArray<uint32_t> feeders;
};
```

The neighbour table is built from `Dia::Geometry2D::HexTopology::NeighbourAt`. Every pass in Features 3 to 11 reads neighbours from it.

### `EcologyInputs.h`

`EcologyWeekInput` as in the system spec (`const` per-cell array pointers, null = absent, `minMeanFlow` scalar). This feature defines the struct; Feature 4 consumes it and Feature 7 fills it.

### `Initialise`

```cpp
struct EcologySiteKinds {                    // supplied by the adapter; the package never names a game's site kinds
    Dia::Core::StringCRC hearth, nexus, worldThrone;      // empty = absent
    Dia::Core::StringCRC corridor = Dia::Core::StringCRC("HexWorld.Node.Corridor");   // NodeKindIds default
};
bool Initialise(const WorldStructure& world, const BiomeRegistry& biomes, const EcologyRecords& records,
                const EcologyParameters& params, uint32_t seed, const EcologySiteKinds& siteKinds = {},
                Dia::Core::Containers::String256* err = nullptr);
```

**Validation** (fails with `err` naming the first problem, leaves the previous state unchanged; builds into a temporary and swaps on success):
- the world has at least one cell, and `width * height` equals the cell count
- the registry is not empty
- the parameter biome maps cover `biomes.Count()` (a map shorter than the registry fails, naming the map)
- the graph and roster respect the node limits and `kMaxGroupTags`
- the `ecology` slot's entry count (`EcologyFieldCount(graph, ruleCount)`) fits `WorldCellFields::kMaxFields` (256, U7); the error names the count and the limit
- every `Cell::biome` is `< biomes.Count()` or `kNoBiome`. An out-of-range index resolves through `ResolveOrFallback` semantics (the registry's `Fallback` role) and is counted in an init report, logged once at Warning on channel `ECO`. `kNoBiome` resolves to the fallback too.

**Derivations**, in this order (each reads only earlier results):

| # | Result | Rule |
|---|---|---|
| 1 | `biome`, `elevation` | copied from the world cells |
| 2 | `neighbours` | `HexTopology` |
| 3 | `BiomeTraits` (per biome, not per cell) | from the registry: `isWater` (tag `water`), `isLand` (tag `land`), `isAquaticTag` (tag `aquatic`), `isOceanOrLakeRole` (the biome is `Role(Ocean)` or `Role(Lake)`). Features 3 and 4 read it. An unknown tag name in the registry vocabulary gives all false |
| 4 | `slope` | land cells: the largest `|elevation - neighbour elevation|` over **land** neighbours, divided by `init.slope_norm` (default 0.1), clamped to [0, 1]. Water cells: 0. Ocean and lake neighbours are skipped so a coast is not a cliff |
| 5 | `river_overlay` | `Cell::waterSource == WaterSource::River` |
| 6 | `corridor_node` | `Cell::terrainFlags` has `TerrainFlag::Pass` or `TerrainFlag::RiverCrossesBarrier`, or a site of kind `siteKinds.corridor` is at the cell (GDD: passes, valley throats, river crossing points) |
| 7 | `hearth_site`, `nexus_node`, `world_throne_type` | `SiteSet::Find(kind, cell)`; the throne's `Site::variant` + 1. An empty kind id sets nothing |
| 8 | `downstream`, `river_mouth`, `upstreamOrder`, feeders | below |
| 9 | `edge_distance` | below |
| 10 | pools, `soil_depth` | seeded soil, below |
| 11 | `route_memory` | below |
| 12 | water, temperature, producers, populations, reservoirs, state | below |

**Rivers.** For a river cell with `Cell::downstream` in 0..5 whose neighbour exists, `downstream` is that neighbour. `kNoDirection`, a missing neighbour or a non-river cell gives `kNoCell`. A cell's `downstream` is set only on river cells, so a land cell with a stray direction is ignored. A river cell is a **mouth** when its downstream neighbour's biome is the registry's `Role(Ocean)` or `Role(Lake)` biome. A river cell with `kNoCell` downstream and no water neighbour is a dead end: not a mouth (Feature 10 decides where its nutrients go). `upstreamOrder` is a topological order of the river cells by the downstream relation: repeatedly emit the river cells whose downstream is already emitted or `kNoCell`, ascending cell index among the ready cells, so the order is deterministic. A cycle in `Cell::downstream` fails `Initialise` naming one cell on it. The feeder CSR is the inverse of `downstream`, ascending by cell index.

**Edge distance.** `Dia::Pathfinding::MultiSourceSteps` over `Dia::Pathfinding::HexNeighbours`, with seeds = every land cell that has at least one missing neighbour (`startSteps` 0, ascending cell index) and `passable` = land cell (biome tag `land`, not `water`). `maxSteps` is 65534. Water cells and land cells the search never reaches (an island away from the edge) get `0xFFFF`. The scratch is a local `GridSearchScratch`.

**Seeded soil and pools.** Noise is `Dia::Maths::ValueNoise2D(subSeed, col * f, row * f)` in [-1, 1], where `f = init.noise_frequency` (default 0.2 per cell) and `subSeed = EcologySubSeed(seed, key)`; the key is a fixed salt for `soil_depth` and the pool node's id CRC for each pool, so every pool and soil layer differs. Being a function of `(seed, col, row)`, it needs no iteration order and does not draw from the ecology stream.
```
soil_depth = clamp( biome.soil_depth * (1 + init.noise_amplitude * noise_soil) * (1 - init.slope_soil_loss * slope), 0, 1 )
pool[n]    = max( 0, startAmount(n, biome) * (1 + init.noise_amplitude * noise_n) * (1 - init.slope_soil_loss * slope) )
```
`biome.soil_depth` is the sidecar per-biome map. `startAmount(n, biome)` comes from the compiled graph (the pool record's per-biome start; Open Design Question 2). Water cells get 0 for both. Defaults: `init.noise_amplitude` 0.25, `init.slope_soil_loss` 0.5 (provisional; HexWorld testbeds tune).

**Route memory.** `route_memory = clamp(init.route_memory_base + river_overlay * init.river_route_memory + corridor_node * init.corridor_route_memory, 0, 1)`. Defaults 0.2, 0.4 (`river_route_memory_weight`, TuningParameters §9) and 0.35 (`corridor_route_memory_weight`, §10).

**Starting state.**
- `water = clamp(biome.water_optimum, 0, 1)`; water cells 1.0. `temperature = SeasonalTemperature(params, biome, Spring)`. The world starts in Spring. `snow_covered`, `inundated` 0.
- **Producers:** `producer[p] = clamp(startAmount(p, biome), 0, 1)` on cells where the producer's habitat fits (land producers on `isLand` cells, aquatic producers on water cells and on cells with `river_overlay` or the `aquatic` tag); 0 elsewhere. `seed_bank` = the mean of the land producers' starts, clamped, on land cells.
- **Populations:** for each consumer node that is not seasonal, where `affinity(species, biome) > 0` and the habitat fits the cell, `total = affinity * biome.density`, `adult = total * (1 - init.juvenile_share)`, `juvenile = total * init.juvenile_share` (default 0.3). `total <= affinity` always, because `density <= 1`. Land species are placed on land cells only, aquatic species on water cells and aquatic-habitat land cells. Seasonal species start at 0 on the map.
- **Detritus** 0, **transients** 0, **pressure fields** 0 except `water_gradient` = 1.0 on water cells (permanent sources).
- **State:** `ecology_state` `Stable`, `health` 0.5, `state_streak` 0, `recovering` 0. History counters 0. Succession counters 0.
- **Reservoirs:** each seasonal species gets a ring of `cohort_years + 1` scalars, every cohort set to `reservoir.initial` (a steady-state start; otherwise a run species would arrive once and then nothing for `cohort_years` years). Index 0 is the ready cohort; Feature 11 owns the ring's behaviour.
- **Streams:** `ecology` and `ecology.tokens` `RandomStream`s are re-seeded from `EcologySubSeed(seed, "ecology")` and `EcologySubSeed(seed, "ecology.tokens")` (`Restore(subSeed, 0)`), so `Initialise` leaves both at draw count 0 and they differ.

`EcologySubSeed(seed, key)` is a splitmix64 finaliser of `seed ^ key * golden ratio` folded to 32 bits (pattern: `DeriveSubSeed.h` in the Terrain package, which this package may not depend on; the helper is package-local, `EcologyHash.h`).

**Re-initialise** discards everything, including the streams and reservoirs.

### `SeasonalTemperature` (`EcologyClimate.h`)

```cpp
float SeasonalTemperature(const EcologyParameters& params, BiomeIndex biome, Weather::Season season);
```
Returns the per-biome `temperature_<season>` map value from the sidecar, clamped to [0, 1] (normalised, A5). A `biome` at or beyond the map length, or `kNoBiome`, returns 0.5 (GDD EC-19: 0.5 for an unknown id). Pure, no registry; `EcologyModule::GetBaseline` (Feature 7) calls it.

### `EcologyView`

Read-only accessors over committed state by node index or id (`StringCRC`): `Producer(id, cell)`, `Juvenile(id, cell)`, `Adult(id, cell)`, `Detritus(id, cell)`, `Pool(id, cell)`, `FoodSatisfaction(id, cell)`, `Biome(cell)`, and the scalar fields by name. An unknown id returns 0 and `kNoNode` lookups are false. `EcologySimulation::GetView()` returns it. Features 4, 5, 6, 9 and Succession read through it.

### Cell fields (`RegisterCellFields`)

`EcologyFieldSource` (pattern: `HydrologyFieldSource`, `BiomeFieldSource`) holds the simulation pointer; the caller keeps it alive at a fixed address until the target `WorldCellFields::Clear`. Two registration targets, so each slot has its own capacity:

- **Slot `ecology`** into a `WorldCellFields` the simulation owns (`EcologyCellFields()`), later chained by Feature 1's `CompositeCellFields`. Every field is readable as float; the bool-like ones also as bool:
  - abiotic: `elevation`, `slope`, `water`, `temperature`, `soil_depth`, `snow_covered`, `inundated`
  - geography: `river_overlay`, `corridor_node`, `hearth_site`, `nexus_node`, `world_throne_type`, `route_memory`, `edge_distance`, `river_mouth`
  - nodes by id: `producer.grass`, `nutrient.soil`, `detritus.carrion`; consumers as `<nodeId>.juvenile`, `<nodeId>.adult`, `<nodeId>.satisfaction`
  - tag sums: `producers_total` and `tag.<tag>` for every node tag (producers: biomass; consumers: juvenile + adult), `group.<tag>` for every consumer functional-group tag
  - transients, pressure fields, history fields, `ecology_state`, `health`, `recovering`, and `succession_pressure.<ruleId>` per rule
- **Slot `biome` (live)** into a second `WorldCellFields` (`EcologyBiomeFields()`): `biome.index` and `biome.tag.<tag>` for every registry tag, read from `EcologyFields::biome`. Chained after WorldGen's own `biome` slot, it makes `biome.tag.*` correct after a transition (U1).

Reads touch committed state only. A null or uninitialised simulation reads 0 and false. **Capacity (U7).** `WorldCellFields::kMaxFields` is raised from 128 to **256** per instance (Draoi core edit in `WorldCellFields.h`, user-approved 2026-12-18; plan task 11). The shipped graph (about 24 nodes, 15 consumers) needs about 120 `ecology` entries, so the slot has room for roughly twice the roster. There is no truncation by priority: `Initialise` counts the slot's entries from the graph and rules (`EcologyFieldCount`) and **fails** with an error naming the count and `kMaxFields` when it would not fit, so a too-rich roster stops at load and never silently loses fields. `RegisterEcologyFields` therefore returns false only if that check was bypassed, with one Error.

### Test helpers (`Testing/`)

- **`EcologyTestInputs.h`:** `OwnedEcologyWeekInput(cellCount)`, the pattern of `HydrologyTestInputs.h`: per-cell arrays all null at construction (null = the documented default), uniform setters fill one array each (`Precipitation`, `Temperature`, `SnowPack`, `SoilMoisture`, `RiverFlow`, `MeanFlow`, `Flooded`, `Inundated`, `Ice`, `Passability`, `LowFlowWeeks`, `MinMeanFlow`), `*Cells()` accessors for per-cell edits, and `ForWeek()` returning `EcologyWeekInput`. Arrays stay valid until the next setter call.
- **`EcologyTestGrids.h`:** hand-built `WorldStructure` builders on the real odd-q layout, all under 12 x 8 cells: `FlatLand(w, h, biome)`, a coast (ocean columns, land elsewhere), `AddRiverChain` (cell directions, last cell flows into water), a fork, `MarkPass`, `AddSite(kind, cell, variant)`, an island, and a valley with a lake. Biome indices come from `BiomeTestRegistry.h`; no builder names a game biome.
- Hand-built `EcologyParameters` and records come from Feature 1's `Testing/` helpers. If Feature 1 did not ship them, task 0 of the plan adds `EcologyTestParams.h` here.

## Public API

Files under `Draoi/HexWorld/DraoiHexWorldEcology/`:

| File | Contents |
|---|---|
| `EcologyTypes.h/.cpp` | `EcologyBand`, `EcologyState`, `BiomeTraits`, limits, `SeasonAccumulatorMeta`, `kSavedFixedCellFields` |
| `EcologyFields.h/.cpp` | `EcologyFields`, `Resize`, node array accessors |
| `EcologyInputs.h` | `EcologyWeekInput` (declared here; Feature 4 consumes, Feature 7 fills) |
| `EcologyGeography.h/.cpp` | `EcologyGeography`, slope, rivers, edge distance derivations |
| `EcologyHash.h` | `EcologySubSeed` |
| `EcologySimulation.h/.cpp` | class shell: `Initialise`, `IsInitialised`, `Fields()`, `Geography()`, `GetView()`, stream and reservoir accessors, empty `BuildTables()` seam called last (Feature 3 fills it) |
| `EcologyInitialise.cpp` | the seeding functions |
| `EcologyClimate.h/.cpp` | `SeasonalTemperature` |
| `EcologyView.h/.cpp` | `EcologyView` |
| `EcologyFieldContribution.h/.cpp` | `EcologyFieldSource`, `RegisterEcologyFields` (slot `ecology`), `RegisterEcologyBiomeFields` (slot `biome`) |
| `Testing/EcologyTestInputs.h`, `Testing/EcologyTestGrids.h` | helpers |

`EcologySimulation::RegisterCellFields(WorldCellFields& ecologyFields, WorldCellFields& biomeFields) const` calls both registration functions.

## Acceptance Criteria

### Types and fields
1. After `Initialise`, every per-cell array has N entries and every node block has `kindCount * N`; every array is zero-filled where the start state says 0. A smaller second `Initialise` leaves no stale values.
2. `kSavedFixedCellFields` names every field marked saved above (non-node, including `recovering_count`, `passability`, `low_flow_weeks`), with a `SavedKind` and range. No static geography field and no `food_satisfaction` is in it. Every range is inside its type's limits.
3. `state_streak` is an `int8_t` field and `kSavedFixedCellFields` lists it as `F32` with range [-16, 16]; -16 and 16 are exact through the `F32` form (no biased U8 form exists). The list also names `recovering_count` (u8), `passability` (u8) and `low_flow_weeks` (u16) with their ranges; a test asserts every `EcologyFields` member classified saved appears in the list exactly once (the coverage test Feature 8 extends).
4. `EcologyWeekInput` default-constructs with every pointer null. `OwnedEcologyWeekInput`: untouched arrays are null in `ForWeek()`; a setter fills one array uniformly and leaves the others null; a `*Cells()` edit shows through the pointer; `MinMeanFlow` passes through.

### Initialise: validation
5. `Initialise` fails, naming the cause and leaving a previously initialised simulation byte-identical, for: zero cells, a dimension/cell-count mismatch, an empty registry, a parameter biome map shorter than the registry, a graph over any node limit, a field count over `kMaxFields`, a cycle in `Cell::downstream`.
6. An out-of-range or `kNoBiome` cell biome resolves to the fallback biome and is counted once; initialisation succeeds.
7. A second successful `Initialise` with a different-sized world gives correctly sized state and no trace of the first.

### Derived geography
8. `neighbours` equals `HexTopology::NeighbourAt` for every cell and direction on an even and an odd width; `kNoCell` past every hard edge.
9. `slope` on a hand-built terrain with known elevation steps: the largest land-neighbour difference over `init.slope_norm`, clamped to 1; a coast cell ignores its ocean neighbour; water cells are 0.
10. `river_overlay` is exactly the `WaterSource::River` cells. `corridor_node` is exactly the cells with `Pass`, `RiverCrossesBarrier` or a corridor-kind site. `hearth_site`, `nexus_node` and `world_throne_type` (variant 0 gives 1, variant 5 gives 6) come from the sites; an empty kind id sets none.
11. `downstream` follows `Cell::downstream` on river cells only; `kNoDirection`, an off-grid direction and a stray direction on a land cell give `kNoCell`. `river_mouth` is true exactly for river cells whose downstream is an Ocean-role or Lake-role cell; a river cell flowing into another river cell is not a mouth; a dead end is not a mouth.
12. `upstreamOrder` lists each river cell exactly once, after its downstream cell. The feeder CSR is the exact inverse of `downstream`, ascending by cell index; a fork cell has two feeders.
13. `edge_distance` equals a brute-force breadth-first search from the map-edge land cells in the test, on a land strip, a coast, an inland lake and an island: edge land cells 0, interior cells their step count, water cells and unreachable land `0xFFFF`.

### Seeding
14. **Soil and pools** are deterministic: the same `(world, seed)` gives byte-identical `soil_depth` and pools; a different seed differs; `init.noise_amplitude` 0 gives exactly `biome.soil_depth * (1 - slope_soil_loss * slope)`. The value at a cell with the same biome and slope is equal in two worlds of different sizes (it depends on `(seed, col, row)` only). Results are clamped, water cells are 0, and two pools differ from each other.
15. `route_memory` for a plain cell, a river cell, a corridor cell and both: base, base + river, base + corridor, base + both, clamped to 1.
16. **Producers** start at the per-biome amount where the habitat fits and 0 elsewhere (a land producer on an ocean cell is 0; an aquatic producer on a river cell is seeded). `seed_bank` is the land mean.
17. **Populations:** a species with affinity 0 for a biome is absent there; with affinity a, `juvenile + adult = a * density`, split by `init.juvenile_share`; a land species is 0 on every water cell; an aquatic species is 0 on dry land cells without the river overlay or `aquatic` tag; a seasonal species is 0 everywhere; no cell total exceeds the species' affinity.
18. **Reservoirs:** each seasonal species has `cohort_years + 1` cohorts, all equal to `reservoir.initial`; a non-seasonal species has none.
19. **State defaults:** every cell `Stable`, streak 0, `recovering` 0, counters 0, `water_gradient` 1.0 on water cells and 0 elsewhere, `water` = the biome `water_optimum` clamped, `temperature` the Spring baseline.
20. **Streams:** after `Initialise` both streams report draw count 0; their seeds differ and equal `EcologySubSeed(seed, "ecology")` and `(seed, "ecology.tokens")`; a second `Initialise` with the same seed re-seeds both to the same state; drawing from one does not move the other.
21. **Determinism:** two `Initialise` calls on the same inputs give byte-identical fields (`memcmp` per array), geography and reservoirs.

### SeasonalTemperature
22. For every registry biome and each season it returns the sidecar map value within [0, 1]; values differ across seasons for a biome the map varies; an out-of-range index and `kNoBiome` return 0.5; a map value above 1 or below 0 is clamped.

### Cell fields and view
23. Every registered `ecology.*` float field reads the array value for several cells; the bool fields read true or false; node fields resolve by id (`producer.<id>`, `<consumer>.adult`, `nutrient.<id>`); tag and group sums equal the sum of the member nodes; `succession_pressure.<ruleId>` exists per rule; an unknown field reports `Has` false; an uninitialised simulation reads 0 and false.
24. **Live biome slot:** after the test writes a different `EcologyFields::biome` for a cell, `biome.tag.land` and `biome.index` read the new biome from the ecology context while a WorldGen `BiomeFieldSource` over the unchanged world still reads the old one; with a composite or two chained contexts the ecology value wins.
25. **Capacity (U7):** `WorldCellFields::kMaxFields` is 256. With the shipped-size graph (24 nodes) every `ecology` entry registers and the count is under 256; with a hand-built graph of 60 nodes (about 200 entries) every entry registers and none is dropped; with a graph whose count would exceed 256 `Initialise` fails naming the entry count and 256 and leaves the previous world unchanged. Reads of the last registered entry return the right value.
28. **Types owned here (R3, R11):** `EcologyBand`, `BiomeTraits`, `EcologyWeekInput` and `EcologyView` are declared in this package and compile from their stated headers with no CoW include; `BiomeTraits` is built per registry biome (water, land, aquatic, Ocean or Lake role) and an unknown tag name gives all false.
26. `river_overlay` is readable as bool and float under slot `ecology` (Succession's dry riverbed rule reads it).
27. `EcologyView` returns the same values as the arrays by id and by index; an unknown id returns 0.

## Files Touched

| File | Layer | Change |
|---|---|---|
| The `Draoi/HexWorld/DraoiHexWorldEcology/` files in "Public API" | Draoi | New (pre-approved, U4) |
| `Draoi/HexWorld/DraoiHexWorld/WorldCellFields.h` | Draoi core | Edit: `kMaxFields` 128 to 256 (user-approved 2026-12-18, U7). Its tests are capacity-relative; re-run `WorldCellFields*`, `FieldContributions*`, `HydrologyFieldContribution*`, `CellSelector*`, `Weather*Preset*` |
| `Draoi/HexWorld/DraoiHexWorldEcology/DraoiHexWorldEcology.vcxproj` + `.filters`, `dia.draoi.hexworldecology.architecture.module.md` | Draoi | Add dependencies `DiaPathfinding`, `DiaGeometry2D` if Feature 1 did not |
| `Draoi/Tests/DraoiTests/TestWorldCellFields.cpp` (one added capacity test), `Draoi/Tests/DraoiTests/Ecology/TestEcologyFields.cpp`, `TestEcologyTestInputs.cpp`, `TestEcologyInitialiseValidation.cpp`, `TestEcologyGeography.cpp`, `TestEcologySeeding.cpp`, `TestEcologySeasonalTemperature.cpp`, `TestEcologyCellFields.cpp` | Tests | New |
| `Draoi/Tests/DraoiTests/DraoiTests.vcxproj` (+ filters) | Tests | Via `dia docs vcxproj-add` |

No Dia files. The one Draoi core edit (`kMaxFields`) is the user's approval of 2026-12-18 (U7); any other Draoi edit outside the new package still stops and asks.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| PD-001 | `StringCRC` ids | Node, field and site kind ids are `StringCRC`; fields store indices |
| PD-004 | No STL in public APIs | `DynamicArray` and `String256`; the `Testing/` helpers follow `HydrologyTestInputs.h` (test-only, std::vector inside) |
| PD-011 to PD-014 | Draoi layer | Plain library, scheduler-agnostic, no module, no CoW type; site kind ids and the world come in as arguments |
| AD-003 | GDD owns design intent | Schema and derivations follow GDD A1 §2, §15.6; differences listed below |
| U1 | Composite context, live `biome` slot | Ecology fills its own `ecology` and `biome` contexts; `CompositeCellFields` (Feature 1) chains them |
| U4 | Draoi pre-approval | New package files only |
| U7 | Engine limit edits approved | `kMaxFields` 128 to 256 (plan task 11); no priority truncation, a too-rich roster fails `Initialise` |
| R3, R4, R11 | `EcologyBand` owned here; `state_streak` int8 saved F32; the saved-field list is the single source | Types and list above |
| A5 | Normalised temperature | `SeasonalTemperature` and the stored `temperature` are [0, 1] |
| A10 | Two package-owned streams | Seeded in `Initialise` from the ecology seed; `RandomStreamModule` unused |
| C10, C11, C14 | Hard edges, derived geography, fractional populations | As the system spec |

## Test Plan

All GoogleTests in `Draoi/Tests/DraoiTests/Ecology/` (`--layer draoi`), on hand-built worlds, no file I/O. Written test-first (RED, then GREEN), in this order:
0. `WorldCellFields::kMaxFields` raise (AC 25 capacity half), in `TestWorldCellFields.cpp`/`TestEcologyCellFields.cpp`
1. Types and `EcologyFields` (AC 1 to 3)
2. `EcologyWeekInput` and `OwnedEcologyWeekInput` (AC 4)
3. Validation and atomicity (AC 5 to 7)
4. Neighbours, slope, overlay, corridor, sites (AC 8 to 10)
5. Rivers and edge distance (AC 11 to 13)
6. Seeded soil, pools, route memory (AC 14, 15)
7. Producers, populations, reservoirs, state defaults, streams, determinism (AC 16 to 21)
8. `SeasonalTemperature` (AC 22)
9. Cell fields, live biome slot, capacity, view (AC 23 to 28)

Scoped filters `EcologyFields*`, `EcologyTestInputs*`, `EcologyInitialise*`, `EcologyGeography*`, `EcologySeeding*`, `EcologySeasonalTemperature*`, `EcologyCellFields*`. Byte identity uses `memcmp` over field arrays, never float `==`.

## GDD differences

| Topic | GDD | This spec |
|---|---|---|
| Cell schema as a struct | `CellState` with a species map | Structure of arrays, dense node blocks (C14, flow graph) |
| `corridor_node` | "passes, valley throats, river crossing points" | `Pass` flag, `RiverCrossesBarrier` flag or a corridor-kind site. The system spec's "`Pass` flag" alone omitted the other two |
| Slope | "from neighbour elevation" | Largest difference over **land** neighbours over `init.slope_norm`; coasts are not cliffs |
| Initial water | none | The biome `water_optimum`, so a reader before the first Season sees a fit-1 start |
| Reservoir start | `reservoir.initial` | Every cohort starts at `initial` (steady state) |
| `drought_stress` | "integer seasons" | Normalised [0, 1] (audit S7); Feature 3 defines the increment |
| Axial coordinates | `(q, r)` | Flat-top odd-q offset through `HexTopology` (C10) |

## Open Design Questions

1. **How far does 256 go?** The raise to 256 (U7) leaves room for about twice the shipped roster (three to four entries per species). A larger web fails `Initialise` with the count named rather than losing fields, so the next step is making the capacity a constructor argument. Not needed now.
2. **Where do per-biome producer and pool start amounts live?** The system spec lists "pool starts" and "producer starts" among the per-biome sidecar maps, but `ParamBinding` binds fixed-length arrays, and the producer and pool sets are data. This spec reads `startAmount(node, biome)` from the compiled graph (a per-biome start map on each producer and pool record, as U3 did for `weathering`). Feature 1 must expose that accessor, or the maps stay sidecar columns and the graph accessor forwards to them.
3. **Static mouths after a lake appears.** `river_mouth` is derived once. When Succession turns a land cell into a Lake, a river that now ends at it is not a mouth, and a drained Lake leaves a stale one. Options: re-derive the mouths of the affected river cells in `ApplyBiomeTransition` (Feature 5), or accept the drift as the GDD does ("permanent geography"). Feature 5 owns the call; this feature exposes `RederiveRiverMouth(const EcologyFields&, EcologyGeography&, const BiomeTraits&, uint32_t riverCell)` so it can.

## Status

**Status:** `Approved` (2026-12-18, user, batch approval U12). Plan: [ecology-cell-state.plan.md](ecology-cell-state.plan.md).
