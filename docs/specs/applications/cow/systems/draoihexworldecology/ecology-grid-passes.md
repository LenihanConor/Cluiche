# Feature Spec: DraoiHexWorldEcology Grid Passes & Scheduler

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (Feature 4)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `C:\GitHub\DesignDocs\COW\Output Docs\GDD\08_SystemsDeepDive\A1_Ecology\`: `A1_EcologySystem.md` §5 (biomes, river overlay, corridor), §6 (tick pipeline), §7 (time bands), §9 (pressure fields), §11 (migration), §16 (guardrails); `A1_TechnicalSpec.md` §5.2 (migration), §6 (pressure fields), §9 (seed drift), §13.4 to 13.5 (water, inundated cells), §15.4 to 15.5 and 15.9 (bands, lifeboats, ignition); `A1_TuningParameters.md` §3, §5, §7, §8, §9, §10, §14.
**Depends on:** DraoiHexWorldEcology Features 1 (parameters, compiled graph, `species.json` fields), 2 (`EcologyFields`, geography, `Testing/EcologyTestInputs.h`, the two random streams), 3 (cell equations, ledger, step functions), 5 (health, rules, resolver seam; its passes are wired here). Built: `Dia::ParallelExecutor` (`Dia/DiaParallelExecutor/`), `Dia::Maths::RandomStream` (`Dia/DiaMaths/Core/RandomStream.h`), `Dia::Pathfinding::MultiSourceSteps` (`Dia/DiaPathfinding/GridSearch.h`), `Dia::ScalarField::DiaScalarField<Topology, Policy>` with `CFieldTopology` (`Dia/DiaScalarField/DiaScalarField.h`, `CFieldTopology.h`), DraoiHexWorld `BiomeRegistry`, `HexTopology` (`Dia/DiaGeometry2D/Grid/HexTopology.h`, odd-q), Hydrology `Passability` (`Draoi/HexWorld/DraoiHexWorldHydrology/HydrologyTypes.h`), the Weather test executors (`Draoi/HexWorld/DraoiHexWorldWeather/Testing/WeatherTestExecutors.h`).

## Summary

The scheduler and the grid-wide passes of DraoiHexWorldEcology, as pure package logic. `EcologySimulation::Step` takes one game week of inputs and a set of due bands, adds the week into the Season accumulators, then runs every due band, smallest first, each as a table of full-grid passes. This feature owns:

- the **band scheduler** (`Step`, and its split form `Capture` / `Run` / `Commit` with frozen committed views), the pass table and the pass observer
- the **weekly accumulate** into the Season accumulators
- the passes that act on the whole grid: step 2 (`water_gradient`), the pressure fields (both through `DiaScalarField`, audit U8), step 8 (migration, with eviction after a role change), coastal feeding, natural fire, step 11 (lifeboats, extinction floor), Decade seed drift, and the Year history counters (audit R9: this feature owns `drought_years`, `years_since_fire`, `years_low_herbivore_inflow`, `local_extinction_flags`)
- the **Layer 2 hooks** (`IEcologyBandHooks`) and the tests that fix their call order
- executor bit-identity and the performance gates

Cell equations (steps 1, 3 to 7, 12; steps 5 to 7 run every Season, audit U5) are Feature 3's, health and succession rules Feature 5's, nutrients Feature 10's, seasonal presence Feature 11's, events Feature 6's. They all run from this feature's pass table; a pass that is not built yet is a declared no-op, so the schedule order is fixed once and later features only register a function.

```
Run(input, executor)
  AccumulateWeek(input)                         every week, cheap
  for band in due bands (Season first):
      for entry in schedule[band]:  pass | hook
         pass: ParallelFor over cells (step-outer; reads stable copy, writes own cell)
```

## Goals

1. One schedule, in one table, for all four bands, with the order of steps, hooks and the other features' passes under test.
2. `Step` equals `Capture` / `Run` / `Commit` bit for bit. Committed state is untouched between `Capture` and `Commit`, and readers get frozen copies while a step is in flight (the Hydrology lesson).
3. Bit-identical state at any range count, with the serial executor, and with reversed range order.
4. Migration moves population without creating or losing any, except what eviction turns into carrion.
5. Fire, recolonization and the extinction floor are seeded and reproducible; every draw has a fixed place in the order.
6. The Layer 2 hooks are called in the order the Herds spec relies on.
7. Season band at most 16 ms at Large in Release with the capped executor. The Season band now carries steps 5 to 7 (audit U5), so the gate measures them; the four-band step is measured and reported.
8. The five pressure fields run through `DiaScalarField` and an odd-q topology adapter, serial and deterministic (audit U8).

## Non-Goals

- **Cell equations, health, rules, nutrients, seasonal presence, events.** Other features; only their slots in the schedule are here.
- **Dragon pressure (step 9) and visible evidence (step 12).** Declared no-ops. `dragon_scent` stays 0.
- **Layer 2 itself** (herds, tokens). Only the hooks and their order.
- **Accumulating bus messages.** The adapter (Feature 7) builds `EcologyWeekInput`; `Run` only reads it.
- **Calendar logic.** The adapter decides which bands are due (`ResolveBand`, `>= Season`); this feature takes the set as given.
- **Hot reload, save format, commands, layers.** Features 7 to 9.

## Design

### Types (package `Draoi/HexWorld/DraoiHexWorldEcology/`)

`TimeBand` is CoW's (`Cluiche/CoW/Shared/CoWCalendar.h`) and a Draoi package cannot include it. The package's `EcologyBand { Season, Year, Decade, Century }` (run order) is owned by Feature 2 in `EcologyTypes.h` (audit R3); this feature uses it and never redefines it. The CoW adapter (Feature 7) maps `TimeBand` onto it.

```cpp
struct BandSet {                       // bit per band
    uint8_t bits = 0;
    bool Has(EcologyBand b) const;  BandSet With(EcologyBand b) const;
    bool IsPrefix() const;             // empty, or Season..X with no gap
    static BandSet UpTo(EcologyBand largest);
};

struct EcologyLatch {                  // what one Capture takes from the owner
    EcologyParameters params;          // ParamBinding snapshot (Feature 1)
    BandSet  due;                      // empty on a non-boundary week
    uint8_t  seasonOfYear = 0;         // 0..3, the season being completed
    uint32_t year = 0;                 // years completed, for seeding draws and marker years
    uint64_t stepDay = 0;
    DynamicArrayC<EcologyEdit> edits;  // type owned by Feature 9; empty until then
};
```

`due` must be a prefix (Year implies Season; the calendar guarantees it because a Year boundary is a Season boundary). A non-prefix set asserts in Debug; in Release the missing lower bands are added and one Warning is logged.

### Lifecycle

```cpp
void Step(const EcologyLatch&, const EcologyWeekInput&, IParallelExecutor&);   // == Capture; Run; Commit
void Capture(const EcologyLatch&);
void Run(const EcologyWeekInput&, IParallelExecutor&);
void Commit();
```

- **Two sets.** Committed and working `EcologyFields`, ledger, event and guardrail lists, profile. `Capture` copies committed to working (a full copy only when `due` is non-empty; on a non-boundary week only the accumulator group is copied, because only it can change), latches `params` into a run copy, rebuilds the param-derived tables when a live key changed (init-only keys come from the `Initialise` copy, as in Hydrology), and applies `edits` in order to the working set only. `Commit` swaps; it never copies and never allocates.
- **Nothing allocates in `Run`.** Scratch (stable copies, migration weights, scent emission, fire marks, trigger list) is sized at `Initialise` and reused.
- **Frozen committed views.** Between `Capture` and `Commit` every public getter serves committed values: `GetView()`, `GetLastLedger()`, `GetLastEvents()`, `GetLastGuardrails()`, `GetLastProfile()`, and the param-derived tables and lifeboat map. Anything a pass rebuilds in `Run` (the lifeboat map, per-species effective values, rule tables) has a committed copy that `Commit` swaps. A reader never sees a half-applied step.
- **Inputs.** `Run` takes `EcologyWeekInput` as an argument: the adapter points it at weather's and hydro's working copies, which are stable while ecology runs (the stage chain is serial). It is not copied at `Capture`. DFS-002 therefore reads: **poisoning the latch sources after `Capture` (the `EcologyParameters` object, the edit list) changes nothing**, and `Run` reads no module state. This differs from Hydrology's AC 1 on purpose (Hydrology reads captured copies; ecology reads the upstream working copies by design, parent spec).
- **Before `Initialise`:** assert in Debug, no-op in Release. `Commit` without `Capture`: assert, no-op.

### Weekly accumulate (`AccumulateWeek`, one `ParallelFor`)

Every `Run`, before any band. Each cell writes only its own fields.

| Field | Update |
|---|---|
| `soil_wetness_accumulator` | `+= soilMoisture[c]` (the adapter already converts to wetness [0, 1]); skipped when the array is null |
| `precipitation_accumulator` | `+= precipitation[c]` when `soilMoisture` is null (the no-Hydrology water source) |
| `river_flow_ratio_accumulator` | river cells: `+= min(1, riverFlow / max(meanFlow, minMeanFlow))`; null `riverFlow` gives `+= 1` |
| `flood_weeks_accumulator` | `+= 1` when `flooded` or `inundated` |
| latest values (overwritten) | `temperature`, `snow_covered`, `inundated`, and **`passability`, `low_flow_weeks`** (needed by step 8 and by runs, see GDD differences) |

Null arrays use the defaults in the parent spec's input table. Step 1 (Feature 3) turns the accumulators into Season means and clears them; this feature never clears them.

### The schedule

One table, `EcologySchedule` (`EcologySchedule.h/.cpp`), lists `{band, order, PassId or HookId}`. `Run` walks it for each due band. A pass id with no registered function is skipped but still announced to the observer, so call-order tests do not change when a later feature registers its pass. Owner column = who writes the function.

| Band | # | Entry | Owner |
|---|---|---|---|
| Season | 1 | pass `Inputs` (step 1: Season means, river floor, drought stress) | F3 |
| | 2 | pass `NaturalFire` (ignition, spread, burn) | F4 |
| | 3 | pass `WaterGradient` (step 2) | F4 |
| | 4 | hook `OnBandStart` | F4 |
| | 5 | pass `Producers` (step 3, `band: Season`) | F3 |
| | 6 | pass `Foraging` (step 4) | F3 |
| | 7 | pass `CoastalFeedProducers` | F4 |
| | 8 | pass `Predation` (step 5) | F3 |
| | 9 | pass `CoastalFeedConsumers` | F4 |
| | 10 | pass `Starvation` (step 6) | F3 |
| | 11 | pass `Reproduction` (step 7) | F3 |
| | 12 | pass `SeasonalPresence` (S1) | F11 |
| | 13 | hook `AfterPopulationSteps` | F4 |
| | 14 | pass `Nutrients` (N1) | F10 |
| | 15 | pass `Pressure` | F4 |
| | 16 | pass `Migration` (step 8, Season share, "intent") | F4 |
| | 17 | hook `AfterMigration` (T3 to T5) | F4 |
| | 18 | pass `Scent` (step 9, no-op) | F4 |
| | 19 | pass `EcologyState` | F5 |
| | 20 | pass `ResolverOnSeason` | F5 |
| | 21 | pass `Evidence` (step 12, no-op) | F4 |
| | 22 | pass `Events` | F6 |
| Year | 1 | pass `Pressure`, then `Migration` (step 8, full move) | F4 |
| | 2 | hook `AfterMigration` (T4 only) | F4 |
| | 3 | pass `Scent` (step 9 full, no-op), then `HistoryYear` | F4 |
| | 4 | pass `Guardrails` (step 11) | F4 |
| | 5 | pass `SuccessionRules`, `Resolve` (step 10), `ResolverOnYear` | F5 |
| | 6 | pass `SeasonalReservoirYear` (S2; documented no-op slot, see below) | F11 |
| | 7 | pass `Events` | F6 |
| Decade | 1 | hook `OnBandStart` | F4 |
| | 2 | pass `Producers` (step 3, `band: Decade`) | F3 |
| | 3 | pass `SuccessionRules`, `Resolve` | F5 |
| | 4 | pass `SeedDrift`, then `LifeboatRecolonization` | F4 |
| | 5 | hooks `AfterPopulationSteps`, `AfterMigration` (T4 only) | F4 |
| | 6 | pass `Events` | F6 |
| Century | 1 | hook `OnBandStart` | F4 |
| | 2 | pass `SuccessionRules`, `Resolve` (step 10 major) | F5 |
| | 3 | pass `LegacyRecolonization` (step 11 legacy) | F4 |
| | 4 | hooks `AfterPopulationSteps`, `AfterMigration` (T4 only) | F4 |
| | 5 | pass `Events` | F6 |

Rules for reading the table:

- **The Season band is the population bracket** (audit U5, R12). `OnBandStart` sits before step 3 and `AfterPopulationSteps` after S1, so the bracket covers steps 3 to 7 and S1, and tokenised density exists only between the two hooks; a save never sees it. The **Year band has no population bracket**: it calls only `AfterMigration` (T4, the Herds lifecycle). Decade and Century keep an opening and closing bracket as before, so Herds' T4 lifecycle runs.
- **Steps 5 to 7 are Season passes** (audit U5): `Predation`, `Starvation` and `Reproduction` run in every Season band at the GDD's per-Season rates. Coastal feeding on producer targets follows `Foraging`; on consumer and detritus targets it follows `Predation` and comes before `Starvation`. Season bands before a Year boundary are therefore the heavy ones, and the Year band no longer touches populations except through migration.
- **S2 versus S1 at a Year boundary.** One `Run` runs the Season band before the Year band, so a literal S2 in the Year band would age the reservoir ring after the arrival. Feature 11's finding still holds: S2 must run before S1 at a Year boundary. The Year-band `SeasonalReservoirYear` entry is therefore a documented no-op slot (kept so the schedule is complete); the S1 entry (`SeasonalPresence`) calls S2 first when the due set contains Year (Feature 11 `RunSeason(yearBoundary)`).
- Year `Guardrails` (11) comes before `SuccessionRules` and `Resolve` (10), as the parent's Year row lists them, so a transition's eviction never kills the last population the floor would have restored.
- Year `HistoryYear` runs after migration (it needs this Year's herbivore inflow, which only the Year band's ledger holds) and before rules (they read the counters).
- `EcologyState` runs after the Season population and migration steps, so health reads this Season's final populations.
- Bands run smallest first within one `Run`. Each pass finishes over the whole grid before the next begins (step-outer).

**Pass observer.** `IEcologyPassObserver { OnPass(band, PassId, Phase begin|end); OnHook(band, HookId); }`, null by default, set with `SetPassObserver`. Cost when null is one pointer test per entry. The call-order tests and the pass profile use it.

### Passes: common rules

- Every pass is `ParallelFor(count, kMinRange = 256, fn)`. A range writes only its own cells; a pass that reads neighbours reads the **stable copy** of those fields taken at the start of the pass (a scratch array, or the old half of a ping-pong pair) and gathers in direction order 0..5, with `kNoCell` neighbours counted as absent.
- Fields a pass modifies are clamped at the end of that pass (TechnicalSpec §3).
- **Reductions that feed state** (global species totals for the floor, group presence) are serial loops in cell order, never per-range partials, so they do not depend on the range count. Per-range double partials are used only for reported totals that never feed back.
- **Draws are serial**, in cell-index order, from the package's `ecology` stream: fire and recolonization. A draw is consumed whenever its guarding condition is true, whatever the outcome, so the stream position depends only on state.
- Every pass writes the ledger under its cause (below) as it computes.

### Pressure and gradient fields through `DiaScalarField` (audit U8)

The five pressure fields (`prey_scent`, `predator_scent`, `dragon_scent`, `carrion_scent`, `water_gradient`) are computed with `Dia::ScalarField::DiaScalarField<Topology, Policy>` (`Dia/DiaScalarField/DiaScalarField.h`). Its own `HexFieldTopology` is a radius-R axial hexagon and cannot hold our rectangular odd-q map, so the package supplies the topology.

- **`OddQFieldTopology`** (`PressureFieldTopology.h`, in the package) satisfies `CFieldTopology`: `GetCellCount()` is the world's cell count; `ForEachNeighbour(CellIndex{col,row}, cb)` converts to a cell id, visits `HexTopology::NeighbourAt(cell, d)` for `d = 0..5` in order, skips `kNoCell`, and calls `cb(CellIndex{col,row})`. It holds a `const Dia::Geometry2D::HexTopology*`. Direction order 0..5 is the gather order of this feature's other passes, so float sums match a hand loop. `DiaScalarField` enumerates its cells by a breadth-first walk from `{0,0}`; the odd-q grid is connected, so every cell is reached, but its **linear index is BFS order, not our cell id**: all access goes through `CellIndex`, and a policy never uses its `cell` argument.
- **Two policies** (`PressureFieldPolicies.h`), each a small value type with `ComputeCell(int, float current, float staticModifier, float neighbourSum)` and a pointer to a package-owned parameter struct (latched at `Capture`, so live parameter changes need no rebuild):
  - `ScentPolicy`: `result = (current + spread * neighbourSum / 6) * staticModifier`, where `spread = pressure.spread_factor`. For `carrion_scent` the instance uses `spread = 0`.
  - `GradientPolicy`: `result = max(staticModifier, (1 - gradient_decay) * max(current, spread * neighbourSum / 6))`, where `staticModifier` is read as the cell's **source level**. The field's own clamp `[0, 1]` finishes the formula.
- **Which `DiaScalarField` API fits.** `QueueWrite` overwrites the read buffer at the start of `Tick`, so decay would then act on a written source and a permanent source could never hold exactly 1.0; it is therefore used only to **seed the old value** (`water_gradient`, from the saved field) and to **inject the per-cell emission** (scents). A source for `water_gradient` goes through `SetStaticModifier` and the `max(gradient, source)` rule in `GradientPolicy`; the scent washouts `(1 - rain_washout)(1 - fire_intensity)` go through `SetStaticModifier` as the per-cell multiplier, which is what that slot means. `Blocked`, `Combine` and the write shapes are not used.
- **State of record stays in `EcologyFields`.** Each pass (a) writes every cell into the field with `QueueWrite` (old gradient, or this call's emission), (b) sets the per-cell `staticModifier`, (c) calls `Tick()`, (d) reads `GetValue` back into the `EcologyFields` array. The `DiaScalarField` objects are scratch, built once at `Initialise` (one per field), so `Capture`, `Commit`, save and restore never see them and a rebuilt field gives the same bytes. The queue and buffers reach their capacity at the first call; after that nothing allocates.
- **Serial.** `DiaScalarField::Tick` is single-threaded. The five ticks run one after another in cell order of the internal list; no executor is used, so the result does not depend on ranges. Its internal STL containers are not part of our public API (PD-004 binds our API, not a dependency's internals).
- **`dragon_scent`** has its instance (same `ScentPolicy`) so S-4 only has to write emission; the instance is not ticked and the field stays 0. `carrion_scent` ticks a spread-0 `ScentPolicy` instance after its per-cell write of `clamp(carrion_gain * detritus_carrion, 0, 1)`.
- **Cost risk.** `DiaScalarField` finds a cell by an `unordered_map` lookup per neighbour per cell. The spike task measures four ticks plus the copy-out at Large before anything else is built on it; if it misses the budget in Open Design Question 4, the passes keep the same formulas as plain per-cell loops and this section is rewritten (a decision for the user, not a silent change).
- **Dependency.** The package module doc adds `DiaScalarField` (Dia domain) to its dependencies; `dia check deps` and `dia check arch` must pass.

### Step 2: `water_gradient`

Sources as in the parent spec:
```
source(c) = 1.0                        if inundated(c) or role(biome(c)) in {Ocean, Lake}
          = clamp(water(c), 0, 1)      otherwise
spread(c) = pressure.spread_factor * (sum of old[nb_d] over d = 0..5) / 6
g(c)      = max(source(c), (1 - pressure.gradient_decay) * max(old(c), spread(c)))
```
`old` is the seeded read buffer of the `DiaScalarField` (the previous value of the saved field). The pass uses `GradientPolicy` above. The GDD fixes the first ring at 0.7 of the source (`pressure.spread_factor`, default 0.7); the decay constant is new (default 0.1 per Season). Water cells are permanent sources. Run in every due Season band.

### Pressure fields (species-derived)

Computed before every step 8 (Season, then Year) through the `ScentPolicy` fields above. Dragon scent is step 9 and stays 0.

```
emission_prey(c)     = sum over species s with scent.contributes_to == prey:     (juv+adult)(s,c) * scent.emission_rate(s)
emission_predator(c) = same for predator
field(c) = clamp(emission(c) + pressure.spread_factor * (sum of emission[nb_d]) / 6, 0, 1)
           * (1 - rain_washout(c)) * (1 - fire_intensity(c))
rain_washout(c) = pressure.rain_washout_factor * clamp(Season mean precipitation, 0, 1)
carrion_scent(c) = clamp(pressure.carrion_gain * (sum of detritus nodes tagged `carrion`)(c), 0, 1)
```
Prey and predator scent are recomputed, not accumulated (GDD §6). Carrion scent follows the detritus amount, which Feature 10 already decays, so there is no separate rot term. Tokenised species have zero density here (outside their bracket) and contribute nothing; Herds adds its own scent in `AfterMigration`, which gets the fields mutable. The Season precipitation mean is read from the field step 1 leaves behind.

### Step 8: migration

Runs per consumer species, in compiled node order, **skipping tokenised species**. Two sub-passes over `[species x cell]`, both parallel by cell:

**8a (scores and weights), per species s and cell c.** Candidate targets are the six neighbours `n` that are *open* for `s`:
- land species (`habitat: land`): `n` is not role Ocean or Lake, and `passability(n)` is not `Deep`
- aquatic species: `n` is aquatic habitat (`biome.tag.water`, `biome.tag.wet`, `river_overlay`, or `inundated`)
- affinity of `s` for `biome(n)` is above 0 (an excluded biome is a wall)

```
food(n)   = min(1, sum over eats edges e of s with reach cell: density(e.food, n) * e.efficiency * e.preference / sum(e.efficiency * e.preference))
score(n)  = w.food * food(n) * affinity(s, n)
          + w.water * water(n)
          + w.cover * cover(n)                         // tag sum over producers tagged `cover`, clamped
          + route_memory_weight(s) * route_memory(n)   // field raised on river and corridor cells at init (Feature 2)
          - w.predator_avoidance * predator_scent(n)
          - w.dragon_avoidance * dragon_scent(n)
          + seasonal_bias * bias(s) * (edge_distance(n) - edge_distance(c)) / max_edge_distance
          + (corridor_node(n) ? migration.corridor_concentration : 0)
friction(n) = (1 - river_friction_reduction * river_overlay(n)) * (1 - corridor_friction_reduction * corridor_node(n))
weight(n)   = exp(score(n) / migration.softmax_temperature) / friction(n)
```
`bias(s)` is -1, 0 or +1: +1 inland pull (arrival Season), -1 homeward push; it is written by Feature 11's S1 pass through `SetMigrationBias(species, value)` and is 0 for every species until then. Friction enters as a divisor so total outflow stays fixed (a low-friction neighbour gets a larger share).

Outflow fraction of `s` at `c`:
```
frac(c) = clamp(mobility(s) * (migration_as_group ? migration.herd_mobility_bonus : 1)
                * seasonal_activity(s, season) * bandShare, 0, 1)
bandShare = migration.season_fraction (0.25) in the Season band, 1.0 in the Year band
```
Direction weights `w[d]`, summing to 1 over open neighbours (0 for closed):
- individual species: `w[d] = weight(n_d) / sum(weight)`
- group species (`migration_as_group`): the best open neighbour (highest score, ties lowest direction) gets `herd_cohesion`; the other open neighbours share `1 - herd_cohesion` by softmax; with one open neighbour it gets 1
- no open neighbour: `frac = 0` (the population stays)

**Eviction.** If the cell is not habitat for `s` at all (a land species on a Lake or Ocean role cell, an aquatic species on a cell that is not aquatic habitat), `frac = 1` regardless of mobility, band share or season, in **every** step 8 (Season and Year). That is the parent's "must move out entirely at the next step 8". What cannot leave (no open neighbour) is converted to the compiled graph's carrion detritus through Feature 3's death routine and booked under `transition`. Nothing else turns population into carrion here.

**8b (gather), per species and cell.** `moved(c) = frac(c) * pop(c)` for adults and juveniles alike. Then
```
in(c)   = sum over d = 0..5 of ( moved(nb_d) * w_nb_d[opposite(d)] )     // neighbours' weight toward c
pop'(c) = pop(c) - moved(c) + in(c)
```
Both sub-pass arrays are scratch `[species x cell x 6]` floats sized at `Initialise`. Ledger: `migration_out[d]` and `migration_in[d]` per species and cell.

Defaults for weights (`w.*`, `route_memory_weight`, `mobility`, `herd_cohesion`, `scent.*`) come from `species.json`; `migration.*` scalars from the sidecar (table below).

### Coastal feeding

An `eats` edge with `reach: coastal` lets a land eater feed on food in **adjacent water cells**. Two phases per band, because food kinds differ: `CoastalFeedProducers` after Foraging (producer targets) and `CoastalFeedConsumers` after Predation (consumer and detritus targets). Feature 3 exposes, per coastal edge `e` and land cell `c`, the eater's unmet demand `D(e,c)` (what it still wanted after ordinary feeding) and takes back an intake. This pass:

```
D_w(c)  = coastal_reach * D(e,c) / nw(c)                    // c's demand split over its nw adjacent water cells
supply(w) = food density of e.food at water cell w
scale(w)  = min(1, supply(w) / sum over land neighbours c of w: D_w(c))      // computed at w, from the stable copy
gain(e,c) = sum over adjacent water cells w (direction order) of D_w(c) * scale(w)
loss(e,w) = scale(w) * sum over land neighbours c of w (direction order) of D_w(c)
```
Both sides read the same stable arrays and use the same `scale(w)`, so total gain equals total loss to float tolerance, and neither side writes the other's cell. Cells with `nw(c) = 0` get nothing. `reach: cell` edges are untouched (bears eating a fish run in a river cell). `coastal_reach = 0` disables the pass (a zero test, no work). The ledger records the gain (cause `coastal_feed`, by predator) and the loss (cause `predation`, by predator, on the water cell).

### Natural fire (Season, serial draws)

Order inside the pass:
1. **Decay.** Cells burning from last Season: `fire_intensity *= (1 - fire.decay)` (0.6; a fire lasts about one Season).
2. **Spread.** For every land cell with fuel > 0 and at least one neighbour whose stable `fire_intensity >= fire.spread_min_intensity` (0.2): one draw `u`; the cell catches if `u < fire.spread_rate * (sum of neighbour intensities >= min) / 6 * drought_fit(drought_stress) * temperature_fit`.
3. **Ignition.** For every land cell with fuel > 0 that is not already burning: one draw; ignites if `u < fire.base_ignition * drought_fit(drought_stress) * fuel * temperature_fit(temperature)`.
4. **Burn.** A cell that caught or ignited gets `fire_intensity = clamp(fuel, 0, 1)` (spread: `clamp(fuel * (0.5 + 0.5 * max neighbour intensity))`), burns `burned = fire.burn_fraction * fire_intensity` of each `fuel`-tagged producer, adds `ash += fire.ash_yield * burned_total`, sets `years_since_fire = 0`. `seed_bank` is untouched.

`fuel` = tag sum of producers tagged `fuel` (parent spec; never gated by the biome `fuel` tag). `drought_fit` and `temperature_fit` are **Curve-kind** parameters (`fire.drought_fit`, `fire.temperature_fit`). The two draw loops visit cells in index order; spread draws happen only where the stable copy has a burning neighbour, so the draw count depends on state, not on thread count. `IgniteCell(cell, intensity)` (for `cow.ecology.ignite`, Feature 9) sets a fire on the working set at `Capture` through the edit list and burns it in the next Season pass. Ledger: `fire` on each burned producer and on `ash`.

### Step 11 and recolonization

**Lifeboat sources** (map rebuilt in the Year `Guardrails` pass, committed copy swapped at `Commit`): a land cell is a source if it is a map-edge land cell (`edge_distance == 0`), or a **refugia** cell: `slope >= guardrail.refugia_slope_threshold` (0.6), or (`biome.tag.forest` and `cover` tag sum `>= guardrail.refugia_tree_threshold` (0.7)), or `biome.tag.wet`.

**Extinction floor** (Year `Guardrails`). For every consumer species without a `seasonal` block and with affinity above 0 for some cell: total mass `T(s)` is a serial sum in cell order (for tokenised species `TokenisedMembers(s)`). If `T(s) < guardrail.species_floor_total` (0.01), the shortfall is placed as adults over the `guardrail.floor_cells` (3) best cells, best = lifeboat sources with affinity above 0 ordered by affinity descending then cell index, then any cell with affinity above 0. Tokenised species call `FoundHerd(s, cell, mass)` instead of writing density. Ledger `extinction_floor`; Info log once per event. Seasonal species are exempt: their floor is the reservoir.

**Decade recolonization** (`LifeboatRecolonization`). For each land cell `c` in index order with `ecology_state == Collapsed` and at least one neighbour in the lifeboat map, and for each **missing functional group** `g` (group tags from the compiled graph, in compiled order; missing = tagged density sum below `guardrail.group_epsilon` (1e-4)): draw `u` from the `ecology` stream. If `u < p`, found the species of group `g` with affinity above 0 for `biome(c)`, valid habitat, not seasonal, highest affinity first (ties lowest node index), with `guardrail.founding_mass` (0.05) adults. `p = off_map_recolonization_rate` (0.02), times `1 + guardrail.refugia_strength` (0.5) when the neighbour source is a refugia cell and not an edge cell; with several sources the largest `p` applies. Tokenised species: `FoundHerd`. Each founding appends a `GuardrailRecord {cell, species, mass, cause}`; Feature 6 turns them into `EcologyRecolonized` events.

**Century `LegacyRecolonization`.** The same rule, but the candidate set widens from direct neighbours to land cells within `guardrail.century_reach` (3) steps of a lifeboat source, found with `MultiSourceSteps` over land cells. It also clears `local_extinction_flags` after use.

### Decade seed drift

For each land cell not inundated whose biome carries the `succession` tag (`Scrub`, `BurnedAshland`, `DesertifiedPlain`) and `seed_bank < seed_drift.source_threshold` (0.3): `healthy` = number of neighbours (direction order, stable copy) with `seed_bank >= source_threshold`; if `healthy > 0`: `seed_bank = max(seed_bank, min(seed_bank + seed_drift.rate * healthy, seed_drift.max_accumulation))` (0.01 and 0.15). No draws. Drift alone never lifts a cell past `max_accumulation`; rain-driven recovery is the rule table's. Ledger `seed_drift`.

### Year history pass (`HistoryYear`)

- `years_since_fire += 1` (saturating at 65535; the fire pass sets 0).
- `drought_years`: `+= 1` when this Year's `drought_stress` at the pass is `>= history.drought_year_threshold` (0.5), else reset to 0.
- `years_low_herbivore_inflow`: inflow = sum over species tagged `history.inflow_group_tag` (default `herbivore`) of `migration_in` from the **Year band's step 8** ledger, juveniles and adults. If `inflow < history.low_inflow_threshold` (0.02): `+= 1`, else reset to 0. (The ledger holds only the last band, so this is the one place the Year band's inflow is read, and the counter itself is the saved state.)
- `local_extinction_flags`: bit `g` set when group `g`'s density at the cell is below `group_epsilon` and some species of `g` has affinity above 0 there; cleared at the Century pass.

### Hooks (`IEcologyBandHooks`, owned here)

```cpp
class IEcologyBandHooks {
public:
    virtual ~IEcologyBandHooks() = default;
    virtual void  OnBandStart(EcologyBand band, EcologyFields& fields) = 0;                       // T1
    virtual void  AfterPopulationSteps(EcologyBand band, EcologyFields& fields,
                                       const EcologyLedger& ledger) = 0;                          // T2
    virtual void  AfterMigration(EcologyBand band, EcologyFields& fields) = 0;                    // Season: T3 to T5; others: T4
    virtual float TokenisedMembers(NodeIndex species) const = 0;
    virtual void  FoundHerd(NodeIndex species, uint32_t cell, float mass) = 0;
    virtual void  ArriveAsHerds(NodeIndex species, float mass, const CellSpan& entryCells) = 0;
    virtual float DepartAsHerds(NodeIndex species, const EdgeSet& edges) = 0;                     // returns mass out
};
```
`AfterMigration` takes `EcologyFields&` (mutable): Herds' T4 and T5 write carrion, trampling and `route_memory` (audit A14). The hooks take `EcologyBand` (Feature 2, audit R3). All hooks run on the working set. `SetBandHooks(nullptr)` means no Layer 2: no calls, and tokenised flags in `species.json` are then ignored with one Warning at `Initialise` (every species is migrated and floored normally). Hook calls happen on the thread that runs `Run`, between passes, never inside a `ParallelFor`.

### Saved fields added by this feature (audit R11)

Feature 2 owns the Draoi saved-field list (`kSavedFixedCellFields`); Feature 8 saves whatever the list holds. This feature adds to it the **latest-value fields `passability` and `low_flow_weeks`** (written by `AccumulateWeek`, read by step 8 and by Feature 11), so a mid-Season save restores them. The Year counters (`drought_years`, `years_since_fire`, `years_low_herbivore_inflow`, `local_extinction_flags`) are Feature 4's state (audit R9) and are saved from the same list. Feature 2 declares the fields; this feature adds the list entries and the test in AC 54.

### Parameters read

Declared in Feature 1's sidecar (Curve kind for the two fit curves); defaults are the GDD's where it has one. Keys marked new have no GDD value (starting values, tuned in EcologyTestbed).

| Key | Default | Source |
|---|---|---|
| `migration.softmax_temperature` | 0.4 | GDD §5 |
| `migration.season_fraction` | 0.25 | new |
| `migration.herd_mobility_bonus` | 1.15 | GDD (`HERD_COHESION_MOBILITY_BONUS`) |
| `migration.corridor_concentration` | 0.25 | GDD §10 |
| `migration.river_friction_reduction` / `corridor_friction_reduction` | 0.4 / 0.35 | GDD §9, §10 |
| `migration.seasonal_bias` | 0.3 | new |
| `pressure.spread_factor` | 0.7 | GDD §9 figure |
| `pressure.gradient_decay` | 0.1 | new |
| `pressure.rain_washout_factor` | 0.3 | GDD §3 |
| `pressure.carrion_gain` | 1.0 | new |
| `coastal_reach` | 0.3 | GDD §14 |
| `fire.base_ignition` | 0.002 | GDD §14 |
| `fire.spread_rate` | 0.3 | GDD §8 |
| `fire.spread_min_intensity`, `fire.decay`, `fire.burn_fraction`, `fire.ash_yield` | 0.2, 0.6, 0.6, 0.5 | new |
| `fire.drought_fit`, `fire.temperature_fit` | Curve; ramps 0 to 1 over x in [0, 1] | GDD §14 (see GDD differences) |
| `guardrail.off_map_recolonization_rate` | 0.02 | GDD §8 |
| `guardrail.species_floor_total` | 0.01 | GDD §8 |
| `guardrail.refugia_strength` / `refugia_slope_threshold` / `refugia_tree_threshold` | 0.5 / 0.6 / 0.7 | GDD §8, §14 |
| `guardrail.founding_mass`, `floor_cells`, `century_reach`, `group_epsilon` | 0.05, 3, 3, 1e-4 | new |
| `seed_drift.rate` / `source_threshold` / `max_accumulation` | 0.01 / 0.3 / 0.15 | GDD §7 |
| `history.low_inflow_threshold` | 0.02 | GDD §14 |
| `history.inflow_group_tag` | `herbivore` | new (a tag id, validated at compile) |
| `history.drought_year_threshold` | 0.5 | new |

Species fields read (Feature 1's schema): `mobility`, `route_memory_weight`, `decision_weights {food, water, cover, predator_avoidance, dragon_avoidance}`, `social_structure {migration_as_group, herd_cohesion}`, `seasonal_activity`, `habitat`, biome affinity, `scent {contributes_to, emission_rate}`, `tokenised`, `seasonal`.

### Ledger causes this feature writes

`migration_in[d]`, `migration_out[d]`, `coastal_feed`, `predation` (water-side loss), `fire`, `seed_drift`, `lifeboat`, `extinction_floor`, `transition` (eviction to carrion). Feature 3 declares the cause enum; these names must be in it.

### Profile and observation

`EcologyStepProfile` holds wall time per pass id and per band (relaxed `fetch_add` per range, as Weather's does). `DIA_PROFILE_SCOPE` per pass, `DIA_TRACE_ZONE` per band. Channel `ECO`: Info for lifeboat founding, floor events and `Step` with non-prefix bands; Warning for clamped values and ignored tokenised flags. The Info logs are per event, never per cell per pass.

## Public API

```cpp
namespace Draoi::HexWorld::Ecology {

    // EcologyBand { Season, Year, Decade, Century } is Feature 2's (EcologyTypes.h, audit R3)
    struct BandSet { /* see Types */ };
    struct EcologyLatch { /* see Types */ };

    enum class PassId : uint8_t { Inputs, NaturalFire, WaterGradient, Producers, Foraging, CoastalFeedProducers,
        SeasonalPresence, Nutrients, Pressure, Migration, Scent, EcologyState, ResolverOnSeason, Evidence,
        Predation, CoastalFeedConsumers, Starvation, Reproduction, HistoryYear, Guardrails, SuccessionRules,
        Resolve, ResolverOnYear, SeasonalReservoirYear, SeedDrift, LifeboatRecolonization, LegacyRecolonization, Events };
    enum class HookId : uint8_t { OnBandStart, AfterPopulationSteps, AfterMigration };

    class IEcologyPassObserver {
    public:
        virtual ~IEcologyPassObserver() = default;
        virtual void OnPass(EcologyBand, PassId, bool begin) = 0;
        virtual void OnHook(EcologyBand, HookId) = 0;
    };

    struct GuardrailRecord { uint32_t cell; NodeIndex species; float mass; uint8_t cause; };   // lifeboat, extinction_floor, legacy
    class GuardrailRecords { /* DynamicArray<GuardrailRecord>, cleared at Capture */ };

    // Added to EcologySimulation (Feature 2 creates the class):
    //   void Step(const EcologyLatch&, const EcologyWeekInput&, Dia::ParallelExecutor::IParallelExecutor&);
    //   void Capture(const EcologyLatch&);
    //   void Run(const EcologyWeekInput&, Dia::ParallelExecutor::IParallelExecutor&);
    //   void Commit();
    //   void SetBandHooks(IEcologyBandHooks*);                 // nullptr = no Layer 2
    //   void SetPassObserver(IEcologyPassObserver*);
    //   void SetMigrationBias(NodeIndex species, float bias);  // Feature 11; -1, 0, +1
    //   const GuardrailRecords& GetLastGuardrails() const;     // committed view
    //   const EcologyStepProfile& GetLastProfile() const;
}
```
`StepCell`, `GetView`, `GetLastLedger`, `Initialise` and the other members stay as the parent spec lists them. The parent's indicative `Step(params, input, stepDay, executor)` becomes `Step(latch, input, executor)`, since `due` and the season must come in with the step.

## Acceptance Criteria

### Scheduler and lifecycle
1. `BandSet::IsPrefix`: empty, Season, Season..Year, Season..Century are prefixes; Year alone and Season+Decade are not. A non-prefix set asserts in Debug; in Release it runs the filled-in prefix and logs one Warning.
2. A week with no due bands runs only `AccumulateWeek`: no pass or hook event is observed, and every committed field outside the accumulator group is bit-identical after the step.
3. The observer sequence for Season-only, Year, Decade and Century steps equals the schedule table, band by band, smallest first (one expected-sequence constant per case, asserted entry by entry).
4. `Step` equals `Capture` / `Run` / `Commit` bit for bit over 40 years with a fixed pseudo-random input and every due-band combination the calendar can produce.
5. Between `Capture` and `Commit` committed fields, ledger, events, guardrail list, profile, lifeboat map and param-derived tables are unchanged, and the public getters return them (frozen views); after `Commit` they return the new values.
6. `Commit` swaps without allocating: data pointers and capacities of every field, scratch array and list are unchanged across a whole `Capture` / `Run` / `Commit` cycle.
7. DFS-002: after `Capture`, overwriting the source `EcologyParameters` object and the edit list with garbage changes nothing in `Run`'s result.
8. A pass id with no registered function is skipped, still appears in the observer sequence, and registering a function for it does not reorder any other entry.
9. `Step` / `Capture` before `Initialise` asserts in Debug and does nothing in Release; `Commit` without `Capture` asserts and does nothing. A second `Capture` before `Commit` restarts from committed state.

### Weekly accumulate
10. Over 13 weeks `soil_wetness_accumulator` equals the sum of the weekly `soilMoisture`, `river_flow_ratio_accumulator` (river cells only) the sum of `min(1, riverFlow / max(meanFlow, minMeanFlow))`, `flood_weeks_accumulator` the number of weeks with `flooded` or `inundated`.
11. Null inputs: with `soilMoisture` null `precipitation_accumulator` collects precipitation; null `riverFlow` adds 1 per week on river cells; null `flooded` and `inundated` add nothing; every other null array reads its parent-spec default.
12. The latest-value fields (`temperature`, `snow_covered`, `inundated`, `passability`, `low_flow_weeks`) hold the last week's value after any number of weeks.
13. Accumulators keep summing across weeks with no band, and after a Season band has run (step 1 of Feature 3 cleared them) the next Season starts from zero.

### Step 2 and pressure
14. A single inundated cell is 1.0; an Ocean or Lake role cell is 1.0 on every Season; a dry cell takes `clamp(water)`; no value leaves [0, 1].
15. A single source's field after k Seasons matches a hand-computed value at rings 1, 2, 3 (`spread_factor`, `gradient_decay`), and a reversed-range executor gives the same bytes.
16. Prey and predator scent equal the hand sum of `population * emission_rate` over contributing species plus the spread term, scaled by the rain and fire washouts; recomputed (not accumulated) each call; tokenised species contribute 0.
17. Carrion scent equals `carrion_gain * (detritus tagged carrion)` clamped; `dragon_scent` stays 0 through any number of steps.

### Migration
18. Step 8 conserves every species' total mass (adults and juveniles separately) to `1e-5` relative on a grid with no eviction; per-cell values never go negative.
19. The total outflow of a cell equals `mobility * seasonal_activity * bandShare * pop`; the Season band uses `migration.season_fraction`, the Year band 1.0; the direction weights equal a hand softmax at the stated temperature.
20. A group species sends `herd_cohesion` of its outflow to the best open neighbour and shares the rest by softmax; one open neighbour takes everything; no open neighbour means no movement.
21. A land species never enters an Ocean or Lake role cell or a `Deep` cell; an aquatic species never enters a dry non-aquatic cell; a neighbour whose biome affinity is 0 is closed; an inundated land cell is open to both.
22. A corridor or river neighbour gets a larger share than an otherwise equal neighbour (monotone in `corridor_concentration`, `river_friction_reduction`, `corridor_friction_reduction`); a higher `route_memory` neighbour gets a larger share; a higher `predator_scent` neighbour a smaller one; `dragon_scent` has no effect while 0.
23. Seasonal bias +1 moves net mass toward larger `edge_distance`, -1 toward smaller, 0 changes nothing; a tokenised species is skipped by step 8 whether or not hooks are set, and its flag is ignored with a Warning when no hooks are set.
24. Eviction: a land species on a cell turned to Lake moves out entirely to open neighbours at the next step 8 in both bands, regardless of `frac`; with no open neighbour it becomes carrion booked `transition`; mass out equals mass in plus carrion converted (within `1e-5`).
25. The ledger holds `migration_in[d]` and `migration_out[d]` per species and cell, and their sums match the population change.

### Coastal feeding
26. Total coastal gain equals total water-cell loss within `1e-5` relative on a coast grid, for producer targets and for consumer targets; no water cell loses more than its supply.
27. A land cell with no adjacent water gains nothing; `coastal_reach = 0` gains nothing and does no work; `reach: cell` edges are unchanged by the pass.
28. The result is bit-identical under reversed ranges and 1, 3 and 17 ranges.

### Fire
29. The ignition loop consumes exactly one draw per land cell with fuel above 0 that is not burning, in cell-index order (the stream position after the pass equals a reference loop's); zero fuel, Ocean and Lake cells draw nothing.
30. Ignition probability equals `base_ignition * drought_fit * fuel * temperature_fit` (checked through a test seam with a stubbed stream) and rises with drought, fuel and temperature.
31. Spread is a gather from the stable copy: a burning cell with fuel ignites its neighbours at `spread_rate` scaling; intensity decays by `fire.decay`; burning converts `burn_fraction * intensity` of each `fuel`-tagged producer into `ash_yield` ash and resets `years_since_fire`; `seed_bank` is unchanged.
32. The same seed gives the same fire map after 40 Seasons at 1, 3 and 17 ranges; the saved `ecology` stream state continues the sequence after `Restore`.

### Guardrails and drift
33. Lifeboat sources are exactly: map-edge land cells, cells with slope at or above the threshold, forest cells with enough cover, and `wet` cells; the map is rebuilt in the Year pass and is the committed copy after `Commit`.
34. Decade recolonization acts only on Collapsed land cells next to a source; draws are consumed per (cell, missing group) in order; with a stubbed stream below `p` the highest-affinity species of the missing group is founded with `founding_mass`; a refugia source raises `p` by `1 + refugia_strength`; a record is appended per founding.
35. Century recolonization reaches cells within `century_reach` steps of a source and clears `local_extinction_flags`.
36. A species with affinity somewhere and total below the floor is restored at lifeboat cells (best first) up to the floor; seasonal species are exempt; a tokenised species uses `TokenisedMembers` and `FoundHerd` and writes no density.
37. Seed drift raises only `succession`-tagged, non-inundated land cells below the source threshold, by `rate * healthy` capped at `max_accumulation`, uses no draw, and is order independent.
38. `years_since_fire`, `drought_years` and `years_low_herbivore_inflow` follow their rules over scripted Years (increment, reset, threshold edge exactly at the threshold); `local_extinction_flags` set and clear as described.

### Hooks
39. The hook sequence equals the table for Season-only, Year, Decade and Century steps; `AfterMigration` is called once per due band, and after `Migration` on Season and Year bands.
40. A recording fake sees, in a Season band, `OnBandStart` before `Producers` (step 3) and `AfterPopulationSteps` after `SeasonalPresence`, so the bracket covers steps 3 to 7 and S1; the Year band calls only `AfterMigration`; tokenised species density written in `OnBandStart` is zero again after `AfterPopulationSteps` and after `Commit`.
41. Changes the fake writes to `carrion`, `route_memory` and trampling-style fields in `AfterMigration` persist to the committed state; `AfterPopulationSteps` receives the ledger with the band's population deltas.
42. With hooks null no hook is called and results equal a run where every hook is a no-op.

### Determinism and performance
43. Over 40 years at Small and at Standard (80x52, large enough that the reversed executor splits into more than one range, asserted through `GetLastRangeCount`), `SerialExecutor`, 1, 3 and 17 fixed ranges and reversed ranges give bit-identical fields, ledger, guardrail records, stream states and profile counts after every band.
44. The `ecology` stream advances only by the draws described here; the `ecology.tokens` stream is never touched by Layer 1.
45. Steps 9 and 12 are no-ops: no field changes, observer events still appear.
46. `Run` allocates nothing (AC 6) and the per-pass profile has an entry for every pass id.
47. Perf (CoW test, Release, capped executor, shipped graph): the Season band, which now includes steps 5 to 7 (audit U5), at most 16 ms at Large, 6.7 ms Small, 10.0 ms Standard; Year, Decade and Century bands and the combined Season+Year+Decade+Century step are measured and printed (report only, no gate). The per-pass profile shows the `DiaScalarField` passes separately.

### Schedule and bands (audit U5, R3, R12)
48. The Season observer sequence is exactly the Season table: `Predation`, `CoastalFeedConsumers`, `Starvation`, `Reproduction` appear after `CoastalFeedProducers` and before `SeasonalPresence`; none of them appears in the Year, Decade or Century sequences; the Year sequence has no `OnBandStart` and no `AfterPopulationSteps`, only `AfterMigration`.
49. The package uses `EcologyBand` (Feature 2) everywhere in this feature's headers: no second band enum exists and no CoW `TimeBand` is included (a grep in the verification task).
50. A run with a Spring-breeding species over 40 years, through the real schedule, shows births in the Spring Season band only (observed from the ledger), not in the other three.

### Pressure fields through `DiaScalarField` (audit U8)
51. `OddQFieldTopology` satisfies `CFieldTopology` (compile check) and, for every cell of a 12 x 8, a 1 x N, an N x 1 and an odd-width grid, visits exactly the `HexTopology::NeighbourAt` cells in direction order 0..5, skipping `kNoCell` (6 inside, fewer at edges); a `DiaScalarField` over it reaches every cell (`GetCellCount` equals the world's count and a write to the last cell is readable).
52. Each of `water_gradient`, `prey_scent`, `predator_scent`, `carrion_scent` matches a plain reference loop of the spec's formula (written in the test, summing in direction order 0..5) within `1e-6` on the Standard grid after 40 Seasons of scripted inputs; a single source at rings 1, 2, 3 matches the hand values; a source cell holds exactly its source level.
53. The fields are scratch: replacing the `DiaScalarField` objects with fresh ones between two Seasons (after a `Restore`) gives bit-identical `EcologyFields` output; two runs of 40 years are bit-identical; `Run` after the first Season allocates nothing (data pointers and capacities unchanged).
54. **Saved fields (R11).** The Draoi saved-field list contains `passability` and `low_flow_weeks`, and a field snapshot taken mid-Season restores them; the Year counters are in the list.

## Files Touched

| File | Layer | Change |
|---|---|---|
| `Draoi/HexWorld/DraoiHexWorldEcology/EcologyBands.h` | Draoi | New: `BandSet`, `EcologyLatch` (`EcologyBand` is Feature 2's, in `EcologyTypes.h`; the saved-field list entries are added in `EcologyTypes.h`, R11) |
| `.../PressureFieldTopology.h`, `PressureFieldPolicies.h` | Draoi | New: `OddQFieldTopology` (satisfies `Dia::ScalarField::CFieldTopology`), `ScentPolicy`, `GradientPolicy` (audit U8) |
| `.../EcologySchedule.h/.cpp` | Draoi | New: `PassId`, `HookId`, the schedule table, `IEcologyPassObserver` |
| `.../EcologyStepper.cpp` | Draoi | New: `Step`, `Capture`, `Run`, `Commit`, frozen views |
| `.../WeeklyAccumulate.h/.cpp`, `WaterGradientPass.cpp`, `PressureFields.cpp`, `MigrationPass.cpp`, `CoastalFeeding.cpp`, `NaturalFire.cpp`, `Guardrails.cpp`, `SeedDrift.cpp`, `EcologyHistory.cpp` | Draoi | New: the passes |
| `.../IEcologyBandHooks.h`, `GuardrailRecords.h`, `EcologyStepProfile.h` | Draoi | New |
| `.../EcologySimulation.h/.cpp` | Draoi | Add the members listed under Public API |
| `.../Testing/RecordingBandHooks.h`, `Testing/RecordingPassObserver.h`, `Testing/EcologyTestExecutors.h` (alias of the Weather executors), `Testing/EcologyGridFixtures.h` (strip, ring, coast, corridor and river grids) | Draoi | New test helpers shipped with the library |
| `dia.draoi.hexworldecology.architecture.module.md`, the package `.vcxproj` references | Draoi | Add `DiaParallelExecutor`, `DiaPathfinding`, `DiaMaths`, `DiaScalarField` to dependencies; `dia check deps` and `dia check arch` must pass |
| `Draoi/Tests/DraoiTests/Ecology/TestEcologyGridScheduler.cpp`, `...Accumulate.cpp`, `...Pressure.cpp`, `...Migration.cpp`, `...Coastal.cpp`, `...Fire.cpp`, `...Guardrails.cpp`, `...Hooks.cpp`, `...Determinism.cpp`, `...ScalarField.cpp` | Draoi tests | New |
| `Cluiche/CoW/Tests/Ecology/TestEcologyGridPerf.cpp` | CoW tests | New: AC 47 (needs the shipped graph and `CappedParallelExecutor`) |
| `*.vcxproj` and `.filters` of `DraoiHexWorldEcology`, `DraoiTests`, `CoWTests` | | Via `dia docs vcxproj-add` |

Draoi edits are inside the new `DraoiHexWorldEcology` package, **pre-approved by the user 2026-12-18 (U4)**. No Dia file is touched. Draoi cannot depend on `DiaDeferredStep`, so the capped-executor perf test is a CoW test.

## Binding Decisions

| ID | Decision | How this feature complies |
|---|---|---|
| DFS-002 | `Run` reads only the captured working copy | Latch copy plus working set; the only external reads are the upstream stage working copies passed as `EcologyWeekInput` (AC 7) |
| PD-004 | No STL containers in public APIs | `DynamicArray` and raw pointers; scratch internals may use STL privately |
| PD-011 to PD-014 | Draoi layer | Pure package; no module, bus or scheduler; the adapter maps `TimeBand` to `EcologyBand` |
| AD-003 | GDD owns mechanics and constants | Constants come from the GDD where it has one; new ones are listed in the parameter table and under GDD differences |
| A10 (audit) | Package-owned streams | `ecology` stream used here; `ecology.tokens` untouched |
| A12, A14 (audit) | Step 12 no-op; Feature 4 owns hooks and call-order tests; `AfterMigration` takes `EcologyFields&` | As specified above |
| A3 (audit) | `Inundated()` is one week behind | The accumulator reads the input as given; no correction |
| U5 (audit) | Steps 5 to 7 run every Season | Season schedule rows 8 to 11; Year band has no population bracket; the Season band is measured against 16 ms |
| U8 (audit) | Pressure fields through `DiaScalarField`, odd-q adapter, serial, determinism tested | Section "Pressure and gradient fields through `DiaScalarField`"; ACs 51 to 53 |
| R3, R9, R11, R12 (audit) | `EcologyBand` is Feature 2's; Year counters are Feature 4's; Feature 4 adds `passability` and `low_flow_weeks` to the saved-field list; Season band brackets steps 3 to 7 and S1, Year band T4 only | Types, `HistoryYear`, "Saved fields added by this feature", the hook bracket rule |

## Test Plan

TDD per pass on hand-built grids (`EcologyGridFixtures.h`), in this order: bands and schedule shell with the observer, `Capture` / `Run` / `Commit` and frozen views, accumulate, the `DiaScalarField` spike (adapter, policies, cost), step 2, pressure, migration (scores, gather, group, eviction), coastal feeding, fire, guardrails and drift, history, hooks, then determinism, then perf. Suites share the prefix `EcologyGrid` so one filter covers the feature.

| File | Suites | ACs |
|---|---|---|
| `TestEcologyGridScheduler.cpp` | `EcologyGridScheduler`, `EcologyGridLifecycle` | 1 to 9, 45, 46, 48, 49, 54 |
| `TestEcologyGridAccumulate.cpp` | `EcologyGridAccumulate` | 10 to 13 |
| `TestEcologyGridPressure.cpp` | `EcologyGridWaterGradient`, `EcologyGridPressure` | 14 to 17 |
| `TestEcologyGridScalarField.cpp` | `EcologyGridScalarField` | 51 to 53 |
| `TestEcologyGridMigration.cpp` | `EcologyGridMigration`, `EcologyGridEviction` | 18 to 25 |
| `TestEcologyGridCoastal.cpp` | `EcologyGridCoastal` | 26 to 28 |
| `TestEcologyGridFire.cpp` | `EcologyGridFire` | 29 to 32 |
| `TestEcologyGridGuardrails.cpp` | `EcologyGridGuardrails`, `EcologyGridSeedDrift`, `EcologyGridHistory` | 33 to 38 |
| `TestEcologyGridHooks.cpp` | `EcologyGridHooks` | 39 to 42 |
| `TestEcologyGridDeterminism.cpp` | `EcologyGridDeterminism` | 4, 43, 44, 50 |
| `Cluiche/CoW/Tests/Ecology/TestEcologyGridPerf.cpp` | `EcologyGridPerf` | 47 |

Run with `dia run googletest --layer draoi --filter="EcologyGrid*" --shards 2`; the perf suite with `--layer cow`. Per pass the 40-year matrix runs once, in the determinism task. A Debug ballpark of the per-pass profile is printed by the Draoi determinism suite; the Release gate is AC 47. Cell data is compared from data, never screenshots. No mutation checks, no sanitizer.

## GDD differences

| Topic | GDD | This spec |
|---|---|---|
| Season migration | "Season (intent), Year (full move)", no numbers | Season applies `migration.season_fraction` (0.25) of the move, Year the full move; `bandShare` is new |
| Migration with no "stay" | Outflow is a fixed fraction of the population | Same: no stay candidate, so quality only steers where mass goes (Open Design Question 2) |
| `cover_value`, `route_affinity` | Named, never defined | `cover` = tag sum of producers tagged `cover`; route affinity = the `route_memory` field raised at init |
| Friction | `movement_friction *= (1 - reduction)` | Divides the softmax weight, so total outflow stays fixed |
| Prey and predator scent | Computed in step 9 (dragon pass) | Computed here before step 8 (Layer 1 migration reads them); step 9 stays the dragon-only no-op; carrion scent follows the detritus amount |
| Schedule of steps 5 to 7 | The Year band | Season-rate steps 5 to 7 (U5): they run every Season, so the Season band carries them and the Year band keeps migration, guardrails, rules and S2. Fold back via the GDD session (the cell-equations spec records the same row) |
| Pressure fields | A hand-written spatial pass | `DiaScalarField` through an odd-q adapter (U8); same formulas, same values; `carrion_scent` ticks a spread-0 policy, `dragon_scent` has an instance that is not ticked |
| Seed drift | `DESERTIFIED_PLAIN` only | Every land biome tagged `succession` (Scrub, BurnedAshland, DesertifiedPlain): their recovery rules also read `seed_bank` |
| Fire fuel, `drought_fit` | "grass + shrub + tree"; drought in seasons (1.0 at 4) | `fuel`-tagged producers; `drought_fit` is a curve over the [0, 1] `drought_stress` transient |
| Century step 11 "legacy" | Undefined | Recolonization within `century_reach` of a source, then clears `local_extinction_flags` |
| Recolonization trigger | "per missing functional group" | Highest-affinity species of the group; `founding_mass` 0.05 |
| `local_extinction_flags` | "groups that reached zero this century" | Set at Year `Guardrails`, cleared at the Century pass |
| Latest `passability` and `low_flow_weeks` | Not in the CellState schema | Two more "latest value" fields, needed by step 8 (`Deep`) and by Feature 11 (`Frozen`, `lowFlowWeeks`). Feature 2 declares them, Feature 8 saves them (a mid-Season save must restore them) |

## Open Design Questions

1. **What does the Century step cost?** (parent Open Question 1.) Season+Year+Decade+Century in one `Run` is never budgeted. AC 47 measures and prints it at Large in Release. Proposed rule: it runs once per 100 game years on an off-thread step and the result lands at day N+k, so it is not a frame hitch; investigate (split the channel, make the Century band incremental) only if it exceeds 8 times the Season gate (128 ms).
2. **Is a migration with no stay option stable?** Every cell sheds `mobility * pop` each move wherever it is, so quality only steers the direction and mass diffuses even in good habitat. If EcologyTestbed shows populations smearing out of good cells, add the cell itself as a seventh candidate (same score formula) and let `1 - w_stay` scale the outflow. The test seam for eviction and weights is built so that change is local to 8a.
3. **Is the Year band's inflow the right "migration routes severed" signal?** `years_low_herbivore_inflow` reads the Year step 8 only; the three Season shares are ignored because the ledger holds one band. If tundra triggers too easily, add a saved per-cell herbivore inflow accumulator (a new field in Features 2 and 8) summed over all four moves.

4. **Does `DiaScalarField` fit the Season budget?** It looks cells up through an `unordered_map` per neighbour, and its linear index is BFS order, so each tick costs a hash lookup per neighbour plus one per copy-in and copy-out. Four ticks per Season at Large (6,656 cells) is about 160,000 lookups. The spike measures it. Proposed rule: accept up to 2 ms of the 16 ms Season gate; above that, keep the formulas and write plain per-cell loops (the adapter and policies are then dropped), and report it to the user.
5. **S2 in the Year band.** The schedule keeps a Year-band S2 slot as a documented no-op because S2 has to run before S1 at a Year boundary (Feature 11). If the user prefers one place, move the S2 call out of the Season pass and run the Year band first at a Year boundary instead; that would change the "smallest first" rule.

## Status

**Status:** `Approved` (2026-12-18, user, batch approval U12). Plan: [ecology-grid-passes.plan.md](ecology-grid-passes.plan.md).
