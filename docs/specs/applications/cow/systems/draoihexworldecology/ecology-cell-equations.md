# Feature Spec: DraoiHexWorldEcology Cell Equations

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (Feature 3)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** the locked GDD `C:\GitHub\DesignDocs\COW\Output Docs\GDD\08_SystemsDeepDive\A1_Ecology\`: `A1_TechnicalSpec.md` §3 (clamping), §4 (producers), §5 (consumers, predation), §13.4 and §13.5 (water from hydrology, inundated cells), §15.1 (water cells), §15.8 (ledger); `A1_EcologySystem.md` §6, §7 (tick pipeline, schedule), §8; `A1_TuningParameters.md` §1, §2, §9, §16. The GDD owns mechanics and constants (AD-003). Decisions in @docs/specs/applications/cow/systems/draoihexworldecology/ecology-readiness-audit.md (A5, A12, S7).
**Depends on:** Ecology Feature 1 (`EcologyParameters`, species roster, `CompiledFlowGraph`, `Curve`-kind fit curves) and Feature 2 (`EcologyFields`, `EcologyGeography`, `BiomeTraits`, `EcologySimulation::Initialise` and its `BuildTables()` seam, `EcologyBand`). Ecology Feature 4 owns the weekly accumulate, the scheduler and the Year-band counters.

## Summary

The per-cell equations of DraoiHexWorldEcology, as pure logic over the compiled flow graph. No code names a species, producer, pool or trophic role. The GDD's role-based equations become formulas over graph nodes and edges.

| Step | Band | What | Here |
|---|---|---|---|
| 1 | Season | Season means from the accumulators: `water`, river floor, drought stress | Season means only; the weekly accumulate is Feature 4 |
| 3 | Season, Decade | producer growth, uptake booking, wilt, seed bank | yes |
| 4 | Season | foraging and grazing, food satisfaction | yes |
| 5 | Season | predation, carrion, scavenging | yes |
| 6 | Season | starvation, base mortality, Allee, disease | yes |
| 7 | Season | births, maturation, competition and capacity | yes |
| 12 | Season..Century | visible evidence | declared no-op (A12) |

It also owns the **change ledger** (`EcologyLedger`: cause taxonomy, layout, always on), `StepCell`, and the **role-equivalence golden** that proves the generic code with a GDD-shaped graph matches the GDD's role-based equations. Boundedness tests cover graphs the GDD never had (omnivore, scavenger that hunts, two-pool producer, cannibal).

## Goals

1. **The GDD equations over edges.** Growth with Michaelis-Menten uptake, food satisfaction, age-weighted predation (juveniles 2x), carrion, starvation, disease, births in the breeding window, maturation, the Allee effect, competition, the pack bonus and `returns` edges, all from the compiled graph (CSR `FoodOf` / `EatersOf`, evaluation order).
2. **Pure per-cell logic.** One cell, no neighbour reads, no inputs beyond that cell's fields and the band context. `StepCell` runs the same code the grid passes run.
3. **Always-on ledger.** Every equation writes its terms as it computes, so the ledger closes: for each slot, the sum of its causes equals the field's change over the band.
4. **Bounded and deterministic.** Every field stays in range after every step; float sums run in a fixed order; the result does not depend on how Feature 4 splits cells into ranges.
5. **Proven equivalent.** A GDD-shaped graph reproduces the role-based equations step by step within a stated tolerance.

## Non-Goals

- **The weekly accumulate and the band scheduler.** Feature 4 adds each week into the Season accumulators and calls the steps. This feature reads the accumulators.
- **Grid passes.** Step 2 (`water_gradient`), step 8 (migration), step 11 (guardrails), natural fire, coastal feeding, seed drift and pressure fields read neighbours and are Feature 4. Nutrient decay, ash, weathering, leaching, transport and flood silt (N1) are Feature 10. Seasonal presence (S1, S2) is Feature 11. Ecology state and succession are Feature 5.
- **Dragon pressure (step 9).** Declared no-op. `dragon_scent` stays in the equations as a factor that is 0 until S-4.
- **Mass accounting between biomass and nutrients.** Biomass is a fraction of local capacity, pools are in their own unit. This feature books flows in node units. How the conservation test converts them is Feature 10 (see Open Design Question 2).
- **Writing `drought_years`, `years_since_fire`, `years_low_herbivore_inflow`, `local_extinction_flags`.** The Year counters are owned by Feature 4 (`HistoryYear`, audit R9); this feature neither writes nor claims them.
- **Year-band steps.** Steps 8 and 11 are Feature 4, Year rules and `OnYear` Feature 5, S2 Feature 11; steps 5 to 7 are Season steps (audit U5).

## Design

### Placement and what needs neighbours

Package `DraoiHexWorldEcology`, namespace `Draoi::HexWorld::Ecology`, files under `Draoi/HexWorld/DraoiHexWorldEcology/`. Scheduler-agnostic: the steps take a `cell` and read the `EcologyBandContext` that Feature 4's scheduler (or a test) sets with `BeginBand`.

| Per-cell only (this feature) | Needs neighbours (other features) |
|---|---|
| Steps 1, 3, 4, 5, 6, 7 on `reach: cell` edges; the ledger; capacity and competition | Step 2, step 8 migration, coastal feeding (`reach: coastal` edges, gather from a stable copy, Feature 4); natural fire and spread, seed drift, lifeboats (4); flood silt and transport (10) |

`reach: coastal` edges are skipped by every loop below. Feature 4 adds their gain and loss in a gather pass between this feature's step 5 and step 6, writing `food_satisfaction` and the ledger.

### What this feature reads from Features 1 and 2

Names are indicative; Feature 1 owns them and task 0 of the plan confirms each. Nothing here changes Feature 1's schema except where listed under "Cross-feature assumptions" in the plan.

| From | What |
|---|---|
| `CompiledFlowGraph` | node counts per kind and per-kind index; `FoodOf(eater)`, `EatersOf(food)` as CSR edge spans; `EvaluationOrder()` (consumers by trophic level, ties by node index); per edge: `eater`, `food`, `preference`, `efficiency`, `lifeStage`, `reach`; `uptake` edges (`pool`, `rate`, `halfSaturation`); `returns` edges (`detritus`, `fraction`, `basis`: `loss` default or `intake`); `decay` edges are Feature 10's |
| Producer record | `band` (Season or Decade), `habitat` (`land` or `aquatic`), `growthRate`, `biomeGrowth(biome)` (default 1), `seasonFactor[4]` (default 1), `wiltFactor` (default 1), tags |
| Species roster | `birthRate`, `maturationSeasons`, `juvenileMortalityMult`, `adultMortalityRate`, `seasonalActivity[4]`, `breedingWindow` (start, end season, wrapping), `minViable`, `socialType`, `packHuntBonus`, `affinity(biome)`, `habitat`, `competitors` (species, coefficient), `tokenised`, `seasonal`, tags |
| `EcologyParameters` | the keys in "Parameters" below, the sidecar maps `water_optimum`, `consumer_target` per biome, and the `Curve` values `fit.water`, `fit.temperature` |
| Feature 2 | `EcologyFields`, `EcologyGeography::neighbours` (not read here), `BiomeTraits` (`isWater`, `isLand`, `isAquaticTag`), `EcologyBand`, `SeasonAccumulatorMeta` |

**Edge class** is derived from the food node's kind and fixed at build: `Graze` (food is a producer), `Hunt` (a consumer), `Scavenge` (a detritus). `w_e = preference_e * efficiency_e`; the shipped graph has `preference = 1`, so `w_e` is the GDD's single efficiency. `lifeStage` names the **eater's** stages that use the edge (`adult`, `juvenile`, `both`); it sets how much of the eater's population presses on the food. `food_satisfaction` is per species, not per stage.

### Band context

```cpp
struct EcologyBandContext {
    const EcologyParameters* params;
    Weather::Season season;     // the Season that just completed (Winter on a Year boundary)
    EcologyBand band;           // owned by Feature 2 (audit R3)
};
void EcologySimulation::BeginBand(EcologyBand band, Weather::Season season, const EcologyParameters& params);
```

**Steps 5 to 7 run every Season** (audit U5), at the GDD's per-Season rates, so no rate is aggregated or rescaled. For the Season that just completed (`season`):

- `act(s) = seasonalActivity[s][season]`, the species' activity that Season. It scales hunting, starvation and base mortality.
- `InWindow(s, season)` is 1 when `season` lies in the species' `breedingWindow` (start, end; the window may wrap, for example Autumn to Spring), else 0. Births happen only in a Season inside the window, so a Spring breeder breeds in Spring and not in the other three.
- Maturation takes `1 / maturationSeasons` of the juveniles each Season.

`act` and `InWindow` are tables per species and Season, built in `BuildTables()`. A Year or Century band runs none of steps 5 to 7. Seasonal visitors and runs (Feature 11) are ordinary consumers while they are on the map, so these steps cover them too.

### Parameters

All are sidecar rows owned by Feature 1 (`ecology.*`); defaults here are the values Feature 1 ships. GDD source in the last column; "prov." means no GDD value (tuned in EcologyTestbed).

| Key | Default | Meaning | Source |
|---|---|---|---|
| `growth.snow_suppresses` | true | land producers do not grow on `snow_covered` cells | TechSpec §13.1 |
| `drought.dry_fraction` | 0.5 | a Season is dry when `water < dry_fraction * water_optimum` | prov. |
| `drought.full_seasons` | 4 | `drought_stress` rises `1 / full_seasons` per dry Season (1.0 at 4 Seasons) | Tuning §14 |
| `drought.wilt_rate` | 0.08 | producer biomass lost per dry step, times the producer's `wiltFactor` | Tuning §1 |
| `seed.gain` | 0.1 | seed bank growth from land producer cover | prov. |
| `seed.loss_dry` | 0.1 | seed bank loss fraction per dry Season | prov. |
| `seed.resilience` | 0.6 | regrowth gate on a cell with no land biomass: `seed_bank * resilience` | Tuning §1 |
| `forage.graze_scale` | 1.0 | multiplies grazing pressure (the GDD has no constant; this is a tuning knob) | prov. |
| `predation.rate` | 0.08 | `PREDATION_RATE` | Tuning §2 |
| `predation.juvenile_vulnerability` | 2.0 | `JUVENILE_VULNERABILITY_MULTIPLIER` | Tuning §2 |
| `predation.detritus_rate` | 0.08 | scavenging pressure on detritus | prov. |
| `hunt.dragon_suppression` | 0.7 | `1 - dragon_scent * this` scales hunting | Tuning §4 |
| `hunt.pack_bonus_default` | 1.25 | used when a pack species omits `packHuntBonus` | Tuning §2 |
| `allee.rate` | 0.5 | `ALLEE_EFFECT_PENALTY_RATE` | Tuning §2 |
| `competition.strength` | 1.0 | `COMPETITION_EFFECT_STRENGTH` | Tuning §2 |
| `inundated.land_capacity` | 0.2 | land species capacity on inundated cells | Tuning §16 |
| `river.floor_min`, `river.floor_max` | 0.2, 0.6 | `RIVER_FLOOR_MIN/MAX` | Tuning §16 |
| `river.aquatic_ceiling` | 0.9 | ceiling for aquatic producers on land cells with river overlay, `aquatic` tag or inundation | Tuning §9 |
| `river.disease_multiplier` | 1.4 | disease growth on river overlay cells | Tuning §9 |
| `disease.spread_rate` | 0.15 | per crowded Season | Tuning §8 |
| `disease.decay` | 0.3 | share of `disease_load` that clears each Season | prov. |
| `disease.mortality` | 0.1 | mortality at `disease_load` 1 | prov. |
| Curves `fit.water`, `fit.temperature` | linear clamp; bell (centre 0.55, half-width 0.45) | `ResponseCurve` values (Dia curve kind) | TechSpec §4.1 |

### Habitat and capacity helpers

For a cell `c` with biome `b`:
- `water cell` = `BiomeTraits[b].isWater` (Ocean, Lake).
- `AquaticHabitat(c)` = water cell, or `river_overlay`, or `isAquaticTag`, or `inundated`.
- A **land species** may live on land cells (`isLand`); an **aquatic species** on `AquaticHabitat` cells. A species' `habitat` comes from the roster.
- `EffectiveCapacity(s, c)` = `affinity(s, b)` times `max(0, 1 - competition.strength * sum_k total_k * coef(s, k))` over the species `k` that `s` competes with (`total_k = juvenile + adult`), times `inundated.land_capacity` for a land species on an inundated cell, times 0 where the species may not live. Exported for Features 4 (migration targets) and 11.

### Step 1: Season means

Reads the accumulators Feature 4 filled; `weeks = accum.weeks`. If `weeks == 0` the step holds `water` and the accumulators (nothing to average).

```
water cell:                    water = 1.0
else with hydrology (accum.hasSoilWetness):   water = soil_wetness_accumulator / weeks
else (null hydrology):         water = clamp(precipitation_accumulator / weeks, 0, 1)      // the Season mean of precipitation
river cell (river_overlay) and hasRiverFlow:
      ratio = river_flow_ratio_accumulator / weeks
      floor = river.floor_min + (river.floor_max - river.floor_min) * clamp(ratio, 0, 1)
      water = max(water, floor)
river cell without river flow input:  water = max(water, river.floor_max)                  // GDD "A5 absent": fixed floor
inundated:                     water = 1.0
water = clamp(water, 0, 1)
```
The temperature, `snow_covered` and `inundated` fields already hold the latest weekly values (Feature 4). Then:
```
dry = !water cell and water < drought.dry_fraction * water_optimum[b]
drought_stress = dry ? min(1, drought_stress + 1 / drought.full_seasons) : 0           // "resets when water returns"
```
The step resets `precipitation_accumulator`, `soil_wetness_accumulator`, `river_flow_ratio_accumulator` and `accum`. It does **not** reset `flood_weeks_accumulator`: nutrient flood silt (Feature 10) runs later in the same Season band and clears it.

### Step 3: producers

For every producer node `p` whose `band` equals the current band (Season producers in the Season band, Decade producers in the Decade band; the Year and Century bands run no growth):

```
gate (land producers only):  cover = sum of land producer biomass
      growthGate = cover > 0 ? 1 : seed_bank * seed.resilience
may_grow = land producer:   isLand and !inundated and not (snow_covered and growth.snow_suppresses)
           aquatic producer: AquaticHabitat(c)
ceiling  = aquatic producer on a land cell: river.aquatic_ceiling ; else 1.0
crowding = clamp( sum of biomass of the producers with the same habitat as p , 0, 1)       // GDD grass + shrub + tree
water_fit = Curve fit.water( clamp(water / water_optimum[b], 0, 1) )     // water_optimum 0 -> input 1
temp_fit  = Curve fit.temperature( temperature )
nutrient_fit = min over p's uptake edges e of  N_e / (N_e + K_e)          // Michaelis-Menten, K = half_saturation; no edge -> 1
raw = growthRate_p * biomeGrowth_p(b) * water_fit * temp_fit * nutrient_fit * seasonFactor_p[season] * (1 - crowding) * growthGate
```
`may_grow` false gives `raw = 0`. Then:
```
limited = raw
for each uptake edge e with rate_e > 0:   limited = min(limited, N_e / rate_e)           // cannot take more than the pool holds
g = min(limited, ceiling - biomass_p)  (>= 0)                                        // realised growth
biomass_p += g ;  N_e -= g * rate_e for each uptake edge ;  ledger: Growth(p) += g, Uptake(pool e) -= g * rate_e
```
With two uptake edges (two-pool producer) growth needs both nutrients (Liebig minimum), and each pool pays `rate_e` per unit grown.

**Wilt.** If `dry` (step 1 set it this Season; a Decade producer reads the current state): `wilt = biomass_p * drought.wilt_rate * wiltFactor_p` (<= biomass), `biomass_p -= wilt`, ledger Wilt, and `detritus_d += wilt * fraction` for each of `p`'s `returns` edges (`basis` `loss`), ledger `DeathInflow(d)`.

**Seed bank** (land cells, Season band, after the producers):
```
seed_bank += seed.gain * cover * (1 - seed_bank) - (dry ? seed.loss_dry * seed_bank : 0)       // clamp [0, 1]
```
Fire and drift change it elsewhere (Feature 4); this is the only growth source.

Producers run in node-index order. The crowding sum reads biomass **before** any producer of this step changed (one snapshot per cell and step), so the result does not depend on the order.

### Step 4: foraging and grazing (Season band)

Per cell, with the biomass after step 3 as the snapshot `B`.
```
for each consumer s (EvaluationOrder):
    grazeAccess_s = sum over s's Graze edges (reach cell) of  w_e * B_food(e)
    if s has a Graze edge:  food_satisfaction[s] = clamp(grazeAccess_s, 0, 1)      // otherwise unchanged
    pressure_e = w_e * stageTotal(s, lifeStage_e) * forage.graze_scale             // stageTotal: juvenile, adult or both
for each producer f:   D_f = sum of pressure_e over its eaters;   R_f = min(D_f, B_f)
    removal along e = pressure_e * R_f / D_f   (D_f = 0 -> none)
    biomass_f -= R_f ; ledger Grazing(edge) -= removal
for each consumer s:   intake_s = sum of its removals;
    for each `returns` edge of s with basis `intake`:  detritus_d += fraction * intake_s    // dung and litter
```
Food access reads the **stock** before grazing, as the GDD does; the removal is capped by what is there. The satisfaction written here is the plant part: step 5 adds the hunt and scavenging parts.

### Step 5: predation and carrion (Season band)

One snapshot per cell: juvenile `J0`, adult `A0` of every consumer, and every detritus `D0`.

1. **Hunt access.** For each consumer `s`: `H_s = sum over s's Hunt edges (reach cell) of w_e * total0(food)`, where `total0 = J0 + A0`. Then
   ```
   pack = (socialType == pack and total0_s > minViable_s) ? packHuntBonus_s : 1
   dragonSupp = 1 - dragon_scent * hunt.dragon_suppression
   huntPart_s = H_s * pack * dragonSupp * act(s)
   ```
   The terrain-fit factor of GDD §5.3 has no data (the species schema carries no terrain) and is 1.
2. **Kills.** For each consumer `q` and stage `st` (`juvenile` vulnerability `predation.juvenile_vulnerability`, `adult` 1):
   ```
   pressure_{q,st} = vuln_st * sum over the Hunt edges e (eater s -> q) of  stageTotal0(s, lifeStage_e) * w_e * predation.rate
   loss_{q,st} = min(pressure_{q,st}, pop0_{q,st})
   ```
   The loss is split over the eating edges in proportion to each edge's pressure; ledger `Predation(edge, stage) -= part`. `J_q -= loss_J`, `A_q -= loss_A`. For every `returns` edge of `q` (basis `loss`), `detritus_d += loss * fraction` (this is carrion). Eaters read `pop0`, so the kills do not depend on the order species are visited.
3. **Scavenging.** `D1 = D0 + this step's deposits`. For each consumer `s`: `scavAccess_s = sum over Scavenge edges of w_e * D1_d`; `pressure_e = w_e * stageTotal(s) * predation.detritus_rate`; `R_d = min(sum pressure_e, D1_d)`; `detritus_d -= R_d`; ledger `Consumed(edge)`. Carrion made in this step is therefore eaten in this step.
4. **Satisfaction.** For every consumer with a Hunt or Scavenge edge: `food_satisfaction[s] = clamp(plantPart + huntPart_s + scavAccess_s, 0, 1)`, where `plantPart` is the value step 4 left (0 if none).

An `eats` edge whose eater and food are the same species (cannibalism) works like any Hunt edge: the species is its own prey in step 2.

### Step 6: starvation and disease (Season band)

Uses the populations after step 5. For `s` and stage `st` (multiplier `m_J = juvenileMortalityMult`, `m_A = 1`), with `sat = food_satisfaction[s]`, `act = act(s)`:
```
starvation_st = pop_st * adultMortalityRate * m_st * (1 - sat) * act
baseDeaths_st = pop_st * adultMortalityRate * m_st * act
disease_st    = pop_st * disease.mortality * disease_load * m_st                 // disease_load already updated, below
total = J + A ;  if total < minViable:  alleeTotal = (minViable - total) * allee.rate ;  allee_st = alleeTotal * pop_st / total
deaths_st = min(pop_st, starvation_st + baseDeaths_st + disease_st + allee_st)      // causes scaled by deaths/sum when capped
```
Each cause writes its ledger term (scaled when capped). The dead go to detritus through `q`'s `returns` edges (`DeathInflow`).

**Disease load** (run first in the step, once per cell):
```
crowd = clamp( consumers_total / consumer_target[b] - 1, 0, 1 )                  // consumers_total = sum of all juvenile + adult
riverMult = river_overlay ? river.disease_multiplier : 1
disease_load = clamp( disease_load * (1 - disease.decay) + disease.spread_rate * crowd * (0.5 + 0.5 * water) * riverMult, 0, 1)
```
The GDD names the spread rate, the river multiplier and the bloom thresholds but gives no equation (provisional, see GDD differences). Fire's reduction of disease is Feature 4.

### Step 7: reproduction, maturation, capacity (Season band)

Uses the populations after step 6.
```
waterTerm = s has a Graze edge ? water : 1
births   = A * birthRate * food_satisfaction[s] * waterTerm * act(s) * InWindow(s, season)   // adults only; only in a Season inside the breeding window
matured  = J * min(1, 1 / maturationSeasons)                                            // J measured before this step's births
J' = J - matured + births ;  A' = A + matured
cap = EffectiveCapacity(s, c)
if J' + A' > cap:  scale both by cap / (J' + A') ;  ledger CapacityClamp(J) and (A) record the removed part
```
Maturation moves mass between stages and changes no total. A species with `cap = 0` on the cell (a land species on a water cell) loses its whole population here, booked `CapacityClamp`, with no carrion: land-to-water role changes are handled with detritus by Feature 5, and migration out by Feature 4. Competition reads the totals after step 6 (one snapshot).

### Step 12 and clamping

`Step12Evidence(cell)` is declared and does nothing (A12). It exists so the schedule numbers stay stable.

**Clamping (TechSpec §3).** At the end of each step every field that step modified is clamped to its range (Feature 2's table: [0, 1] for biomass, populations, detritus, transients; [0, pool max] for pools). When a clamp changes a value, the difference is booked as `RangeClamp` so the ledger still closes.

### Order, snapshots, determinism

- Within a step all reads of another node use the start-of-step snapshot, except where this section says a deposit counts (carrion eaten in step 5).
- Consumers are visited in `EvaluationOrder()`, producers and detritus by node index, edges in CSR order; every sum runs in that order, so float results are fixed. The snapshot rule makes the **result** independent of the visit order for everything except float summation; a test permutes the species order of an equivalent graph and compares within tolerance.
- No step allocates: scratch is stack arrays sized by the limits `kMaxConsumerNodes` and `kMaxProducerNodes` (Feature 2).
- A step is a function of one cell's fields and the band context, so grid and `StepCell` execution agree bit for bit.

### The ledger

`EcologyLedger` holds, for the last band only, signed changes per cell, slot and cause. It is built from the compiled graph at `Initialise`, cleared at the start of each band, never saved, never read by an equation.

- **Slots:** one per producer, two per consumer (juvenile, adult), one per detritus node, one per pool node.
- **Causes** (`LedgerCause`, the full taxonomy so no other feature forks it; "writer" is the feature that writes it):

| Slot kind | Causes | Writer |
|---|---|---|
| Producer | `Growth`, `Grazing` (by eating edge), `Wilt`, `RangeClamp`; `Fire` (4); `Trampling` (Herds); `Transition` (5) | 3 |
| Consumer stage | `Births`, `Maturation`, `Starvation`, `Predation` (by edge and prey stage), `Disease`, `Allee`, `BaseMortality`, `CapacityClamp`, `RangeClamp`; `MigrationIn`, `MigrationOut` (4, by direction in Feature 4's own channels), `LifeboatFounding` (4), `SeasonalArrival`, `SeasonalDeparture`, `SeasonalStraggler`, `RunSpawn`, `RunDieOff` (11), `Transition` (5) | 3 |
| Detritus | `DeathInflow` (returns edges), `Consumed` (by scavenging edge), `RangeClamp`; `Decay` (10) | 3 |
| Pool | `Uptake`, `RangeClamp`; `Decay`, `Ash`, `Weathering`, `Leach`, `TransportIn`, `TransportOut`, `FloodSilt`, `RunImport` (10, 11) | 3 |

- **Layout.** A **channel** is a valid `(cause, slot)` pair or an edge channel (`Grazing`, `Predation`, `Consumed` per edge, `Predation` per prey stage). `Build(graph, cellCount)` creates the channel table from the graph; each channel is a dense `float[cellCount]` block (struct of arrays). Other features append their own channels with `ReserveChannels` before `Initialise` returns, so migration by direction (Feature 4) and arrivals (Feature 11) add theirs. With the shipped graph (about 330 F3 channels) the ledger is about 9 MB at Large; clearing it is one `memset` per band.
- **API:** `Add(cause, slot, cell, delta)`, `AddEdge(cause, edge, stage, cell, delta)`, `Get`, `GetEdge`, `NetChange(slot, cell)` (the sum over causes; Layer 2's gather reads this), `SlotTotal(slot, cause)` (sums edge channels). Writes are per cell, so a range owns its channels' cells and needs no lock. A write to a pair that is not a channel asserts in debug and is ignored in release.
- **Sign.** The stored delta is the change in the slot's field: losses are negative.
- **Always on.** There is no off switch (Layer 2 hook 3).

### `StepCell`

```cpp
void EcologySimulation::StepCell(uint32_t cell, EcologyBand band);   // BeginBand must have set the context
```
Runs the band's per-cell steps for one cell, in order: Season: 1, 3, 4, 5, 6, 7; Year: none; Decade: 3; Century: none. It reads and writes only `cell`'s entries. `SetIsolated` and `isolate_cell` (Feature 9) call it. Feature 4's scheduler calls the per-step entry points (`RunCellStep(StepId, cell)`) as full-grid passes, step-outer, with the grid steps in between. Running every cell through step N before step N+1 and running each cell through all its steps give identical fields, because no per-cell step reads another cell.

### Role-equivalence golden

**Goal.** The generic code, given a graph that encodes the GDD roles, produces the same state as a straight implementation of GDD §4 and §5.

**Reference implementation (tests only).** `Draoi/Tests/DraoiTests/Ecology/RoleReference/RoleReferenceEcology.h/.cpp` implements the GDD equations with role names (`grass_biomass`, herbivore, carnivore, `food_sources`, `prey_groups`), written from TechSpec §4 and §5 as the GDD states them, in the schedule's staging (below). It may name roles; the package may not. It is never linked into the package.

**Reference graph.** `RoleReferenceGraph()` in the same folder builds a hand-made `CompiledFlowGraph` and roster mirroring the shipped roster's shape: one pool; producers `grass` and `aquatic` (Season) and `shrub`, `tree` (Decade); detritus `carrion`, `waste`; consumers `grazer` (eats grass 0.8, shrub 0.6, tree 0.2; `juvenile_maturation_seasons` 4; competes with `browser` 0.7), `browser` (shrub 0.8, grass 0.3), `mesopredator` (a pack species, eats grazer 0.6 and browser 0.9, `minViable` 0.15, pack bonus 1.5), `apex` (eats mesopredator 0.5 and grazer 0.4, solitary) and `fish` (aquatic, eats aquatic 0.7). No scavenger (the GDD has no scavenging equation; it is tested on its own). No prey is matched by two of one predator's groups.

**Reference grid.** A hand-built 12 x 8 world with: three land biomes with different `water_optimum`, one lake, an ocean edge, a river line with the overlay, two inundated cells, two cells with `snow_covered`, a cell with a pack just above and one just below `minViable`, a juvenile-heavy cell, and a competing pair in the same cell.

**Procedure (lock-step).** For each band of a 10-year run (every Season band, steps 1 and 3 to 7, and one Decade step per ten years): copy the state; set the per-cell inputs the way the test script says (dry and wet Seasons alternate, temperature follows a seasonal table); run the generic steps over all cells; run the reference over the copy; compare every field the band's steps write; continue from the **generic** state. Lock-step stops float differences from compounding.

**Tolerance.** `|generic - reference| <= 1e-5 + 1e-5 * |reference|` per field and cell.

**Documented adaptations the reference shares.** These are the places where the GDD's per-tick, role-based form cannot be taken literally, and the reference is written to match them (listed under "GDD differences"):
1. Steps 5, 6, 7 run staged, each on the previous step's clamped output, not from one start-of-tick state.
2. Steps 5 to 7 run every Season at per-Season rates (audit U5), with breeding windows by season.
3. Food access is clamped to [0, 1].
4. Only adults reproduce; the capacity clamp acts on the total (the GDD clamps each stage).
5. The terrain-fit factor is 1.

**Shipped data variant.** If Feature 1 shipped `species.json` and `flow_graph.json`, a second test loads them (through the Draoi test asset path helper) and runs the same procedure with the reference reading roles from functional-group tags (`herbivore`, `carnivore`). Species the reference cannot classify (omnivores, scavengers) are excluded and listed in the test output; a precondition test asserts that no shipped prey is matched by two of one predator's groups. If it is, Feature 1's graph generator must sum the efficiencies.

### Non-GDD graphs

Hand-built graphs with no GDD equivalent, each run for 200 years on a 6 x 4 grid with a scripted wet/dry and warm/cold cycle, asserting: every field finite and in range after every step, pools never negative, populations never above `EffectiveCapacity`, the ledger closes every step, and two runs are byte-identical.

| Graph | What it checks |
|---|---|
| **Omnivore** | a consumer with Graze, Hunt and Scavenge edges: satisfaction is the clamped sum of the parts; the hunt modifiers touch only the hunt part |
| **Scavenger that hunts** | eats carrion and live prey: carrion made in step 5 is eaten in step 5; a hand-computed one-cell step matches |
| **Two-pool producer** | two uptake edges: growth is limited by the scarcer pool (Liebig minimum); each pool pays `rate_e`; either pool at 0 stops growth |
| **Cannibal** | an edge from a species to itself: it is its own prey, juveniles are hit 2x harder, the population stays bounded |
| **Intake waste** | a `returns` edge with `basis: intake` makes detritus from grazed mass, not from deaths |

## Public API

Files under `Draoi/HexWorld/DraoiHexWorldEcology/` (namespace `Draoi::HexWorld::Ecology`):

| File | Contents |
|---|---|
| `EcologyLedger.h/.cpp` | `LedgerCause`, `LedgerSlot`, `EcologyLedger` |
| `EcologyCellEquations.h/.cpp` | `EcologyBandContext`, `StepId`, the per-step functions (`Step1Season`, `Step3Producers`, `Step4Foraging`, `Step5Predation`, `Step6Starvation`, `Step7Reproduction`, `Step12Evidence`), `EffectiveCapacity`, edge classification and the equation tables (`BuildEquationTables`) |
| `EcologySimulation.h/.cpp` | additions: `BeginBand`, `StepCell`, `RunCellStep`, `GetLastLedger()`, `BuildTables()` filled |

```cpp
class EcologySimulation {
public:
    void BeginBand(EcologyBand band, Weather::Season season, const EcologyParameters& params);
    void StepCell(uint32_t cell, EcologyBand band);
    void RunCellStep(StepId step, uint32_t cell);
    float EffectiveCapacity(uint32_t speciesIndex, uint32_t cell) const;
    const EcologyLedger& GetLastLedger() const;
};
```

## Acceptance Criteria

### Ledger
1. `Build` creates one channel per valid `(cause, slot)` pair and per edge channel; the count matches the formula for a hand-built graph. `Clear` zeroes every channel. A write to a non-channel pair is ignored in release.
2. **Closure:** for every slot after each of steps 3, 4, 5, 6, 7 and after a whole Season band on an isolated cell, `field_after - field_before` equals the sum of that slot's ledger deltas (edge channels included) within `1e-6`, on the role reference graph and on each non-GDD graph.
3. `NetChange` equals that sum; `SlotTotal` sums edge channels; two cells' ledgers are independent.

### Step 1
4. With hydrology: `water = soil_wetness_accumulator / weeks`; with 13 weeks of 0.4 the result is 0.4. Without it: `water` is the Season mean of precipitation, clamped.
5. River floor: ratio 0, 0.5 and 1 give `floor_min`, the midpoint and `floor_max`; `water` is the larger of the floor and the soil water; a river cell with no flow input gets `floor_max`; an inundated cell and a water cell get 1.0.
6. `weeks == 0` leaves `water` and the accumulators unchanged. After a normal step the three accumulators and `accum` are 0; `flood_weeks_accumulator`, temperature and snow are untouched.
7. `drought_stress`: a dry Season adds `1 / full_seasons`; a wet one resets it to 0; it stops at 1; a water cell is never dry.

### Step 3
8. Growth on one hand-built cell matches the formula computed by hand: water fit, temperature fit, nutrient fit (`N / (N + K)`), season factor, crowding and gate; a linear and a bell fit curve both tested.
9. Uptake: the pool falls by `g * rate`; when the pool holds less than `raw * rate`, growth is limited to `pool / rate` and the pool reaches 0 exactly; pool 0 gives no growth; `Uptake` and `Growth` are booked.
10. Band gating: a Season producer grows only in the Season band, a Decade producer only in the Decade band; the Year and Century bands grow nothing. Steps 5 to 7 run in the Season band only: a Year, Decade or Century band changes nothing they write.
11. Habitat gating: no land growth on an inundated, water or snow-covered cell (and growth on snow when `growth.snow_suppresses` is false); an aquatic producer grows only on `AquaticHabitat` cells; its ceiling is `river.aquatic_ceiling` on a land cell and 1.0 on a water cell.
12. Wilt: only when dry; `biomass * wilt_rate * wiltFactor`; each `returns` edge receives `wilt * fraction` as `DeathInflow`; biomass stays >= 0.
13. Seed bank: gain and dry loss follow the formula; with no land biomass the growth gate is `seed_bank * resilience`, so a cell with a seed bank regrows and one without does not.

### Step 4
14. Food access is the sum of `w_e * stock` over Graze edges, clamped; `lifeStage` changes the pressure but not the access; a species with no Graze edge keeps its satisfaction.
15. Grazing removes `min(demand, stock)` from each producer, split over eaters in proportion to pressure; booked `Grazing` by edge; `forage.graze_scale` scales it.
16. A `returns` edge with `basis: intake` adds `fraction * intake` to its detritus.

### Step 5
17. Kills follow the formula on hand-built numbers: juveniles take 2x the adult loss pressure, a loss never exceeds the stage's population, several predators add, the ledger splits by edge.
18. The pack bonus applies only above `minViable`; dragon suppression scales hunting with `dragon_scent`; `act(s)` (the completed Season's activity) scales the hunt part; terrain fit is 1.
19. Kills use the start-of-step snapshot: permuting the order species are visited gives the same populations within `1e-6`.
20. Carrion: each killed prey's `returns` edges deposit `loss * fraction`; scavengers eat carrion made in the same step (the detritus after the step is `D0 + deposits - eaten`); a scavenger with no carrion and no prey keeps satisfaction.
21. `food_satisfaction` after step 5 is the clamped sum of plant, hunt and scavenging parts.
22. A cannibal edge removes a species' own animals, juveniles first at 2x.

### Step 6
23. Starvation, base mortality and Allee deaths match the formulas, with `act(s)` and the juvenile multiplier; a species at satisfaction 1 has no starvation; the Allee penalty applies only below `minViable` and is shared by stage; deaths never exceed the population and the causes are scaled when capped.
24. Disease: load rises with crowding above the consumer target, falls by `disease.decay`, is multiplied on a river cell, stays in [0, 1]; mortality is 0 at load 0.
25. Dead animals go to detritus through the `returns` edges, booked `DeathInflow`.

### Step 7
26. Births are adults only, scale with satisfaction, the water term (only for species with a Graze edge) and `act(s)`, and only in a Season inside the breeding window: a Spring breeder has births in the Spring Season step and none in Summer, Autumn or Winter; a window that wraps (Autumn to Spring) has births in all three of its seasons; a species with an empty window has none; zero adults give zero births.
27. Maturation moves `J * min(1, 1 / maturationSeasons)` to adults each Season (`maturationSeasons` 1 moves all, 4 moves a quarter) and leaves `J + A` unchanged when births are 0.
28. `EffectiveCapacity` follows the formula: affinity, asymmetric competition (a coefficient of 0.7 of a competitor at 0.6 gives 0.58), the inundated land factor, 0 where the species may not live. A population over capacity is scaled to it and the excess booked `CapacityClamp`; a land species on a water cell goes to 0.

### General
29. After every step, on fuzzed extreme but valid inputs (all fields at their range limits, empty cells, full cells), every field is finite and inside its range.
30. `StepCell` over all cells equals the step-outer grid run (`RunCellStep` in two orders) byte for byte, and changing a neighbour's fields changes nothing in a cell (isolation).
31. `Step12Evidence` leaves every field and the ledger unchanged. `reach: coastal` edges contribute nothing to any step here.
32. No step allocates (a counting allocator or the array capacities are unchanged across a run).

### Role-equivalence and non-GDD graphs
33. **Golden:** the lock-step run on the reference graph and grid matches the reference within the tolerance for every written field, every band, for the 10-year script, including dry Seasons, inundated cells, snow, a pack above and below `minViable`, and competition.
34. The reference implementation itself reproduces three hand-calculated one-step values (a grass cell, a herbivore cell, a predator cell) so the golden does not compare two copies of one mistake.
35. If the shipped roster exists: the shipped-data variant matches within the tolerance for the species it can classify, lists the excluded ones, and the double-group precondition holds.
36. Each non-GDD graph passes its checks and the boundedness assertions over 200 years; the omnivore, scavenger-that-hunts, two-pool and cannibal one-step values match hand calculations.

## Files Touched

| File | Layer | Change |
|---|---|---|
| `Draoi/HexWorld/DraoiHexWorldEcology/EcologyLedger.h/.cpp`, `EcologyCellEquations.h/.cpp`, `EcologySimulation.h/.cpp` | Draoi | New and extended (pre-approved, U4) |
| `Draoi/HexWorld/DraoiHexWorldEcology/Testing/EcologyTestGraphs.h` | Draoi | New: hand-built graphs and rosters (reference graph, the four non-GDD graphs) |
| `Draoi/Tests/DraoiTests/Ecology/TestEcologyLedger.cpp`, `TestEcologyStep1.cpp`, `TestEcologyProducers.cpp`, `TestEcologyForaging.cpp`, `TestEcologyPredation.cpp`, `TestEcologyMortality.cpp`, `TestEcologyReproduction.cpp`, `TestEcologyStepCell.cpp`, `TestEcologyRoleEquivalence.cpp`, `TestEcologyNonGddGraphs.cpp` | Tests | New |
| `Draoi/Tests/DraoiTests/Ecology/RoleReference/RoleReferenceEcology.h/.cpp` | Tests | New (the reference implementation, tests only) |
| `Draoi/Tests/DraoiTests/DraoiTests.vcxproj` (+ filters), the package project | | Via `dia docs vcxproj-add` |

No Dia files and no other Draoi edits.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| PD-001 | `StringCRC` ids | Nodes by `StringCRC`; fields by index |
| PD-004 | No STL in public APIs | `DynamicArray` / `DynamicArrayC`; scratch on the stack |
| PD-011 to PD-014 | Draoi layer | Pure library, no module, no scheduler type, no CoW type |
| AD-003 | GDD owns mechanics and constants | Equations and defaults from GDD A1; differences listed below |
| Goal 1 (system) | Data-only roster and flow graph | No species, producer, pool, biome or role name in the package; a verification-task grep enforces it |
| Layer 2 hook 3 | The ledger is always on | No off switch |
| A12 | Step 12 is a declared no-op | `Step12Evidence` |
| U5 | Steps 5 to 7 run every Season at the GDD's per-Season rates | No year aggregation; `act` and `InWindow` by Season; `StepCell` runs 5 to 7 in the Season band |
| R3 | `EcologyBand` (Feature 2) is the band enum | Used in `EcologyBandContext`, `BeginBand`, `StepCell`; CoW's `TimeBand` is not named |
| R9 | Year counters are Feature 4's | Not written or claimed here |
| S7 | `drought_stress` is a [0, 1] transient | Normalised, 1.0 at `drought.full_seasons` dry Seasons |

## Test Plan

All GoogleTests in `Draoi/Tests/DraoiTests/Ecology/` (`--layer draoi`), on hand-built graphs and cells, no file I/O except the optional shipped-data variant. Written test-first (RED, then GREEN), in this order:
1. Ledger layout and closure harness (AC 1 to 3)
2. Step 1 (AC 4 to 7)
3. Step 3 producers (AC 8 to 13)
4. Step 4 foraging (AC 14 to 16)
5. Step 5 predation and carrion (AC 17 to 22)
6. Step 6 mortality and disease (AC 23 to 25)
7. Step 7 reproduction and capacity (AC 26 to 28)
8. Bounds, `StepCell`, isolation, step 12, no allocation (AC 29 to 32)
9. Reference implementation and golden (AC 33, 34), shipped variant (AC 35)
10. Non-GDD graphs (AC 36)

Scoped filters `EcologyLedger*`, `EcologyStep*`, `EcologyProducers*`, `EcologyForaging*`, `EcologyPredation*`, `EcologyMortality*`, `EcologyReproduction*`, `EcologyRoleEquivalence*`, `EcologyNonGdd*`. Byte identity uses `memcmp`. Performance of the per-cell steps is measured by Feature 4's gates, not here.

## GDD differences

| Topic | GDD | This spec |
|---|---|---|
| Staging | §5.1 computes births, deaths, predation and migration from one start-of-tick state | Steps 5, 6, 7 run staged on each other's clamped output (CHANGE-035 step-outer passes) |
| Step 5 to 7 band | the schedule table puts predation, starvation and reproduction in the Year band | Season-rate steps 5 to 7 (U5): they run every Season at the GDD's per-Season rates, with breeding windows by season. Fold back via the GDD session |
| Births | adults, in the breeding season, times the current season's activity | the same, per Season. Predators breed from adults too (§5.3 used total population) |
| Food access | unclamped, so `1 - food_access` can go negative | clamped to [0, 1] |
| Capacity clamp | each stage clamped to the effective maximum | the stage total is scaled to it (populations are fractions, C14) |
| Terrain fit | `get_terrain_fit` | 1 (the species schema carries no terrain) |
| Predation vulnerability | line 239 says the juvenile multiplier applies to predation; §5.4 and Tuning §13.8 differ | §5.4: only `predation.juvenile_vulnerability` (2.0) applies to predation; the species multiplier applies to starvation, base and disease deaths |
| `reproduction_lag_seasons` | a step 7 concept with no equation | parsed by Feature 1, unused here; maturation is the only delay |
| Temperature fit | `1 - |T - T_opt| * sensitivity` with per-biome constants | a `Curve` value `fit.temperature`; per-biome differences go through `biomeGrowth` (Open Design Question 1) |
| Rainfall without hydrology | `water = min(water + rainfall_accumulator, 1)` | the Season mean of precipitation (it needs no decay and matches the pinned-climate baselines, which are per-week-scale) |
| Disease | named, no equation | the formula above (provisional; rates are per Season, tuned in EcologyTestbed) |
| Seed bank | named, no equation | gain, dry loss and a regrowth gate (provisional) |
| Scavenging | carrion scent only | scavenging is an `eats` edge to detritus (system spec) with `predation.detritus_rate` (provisional) |
| Dung and waste | §8.4, no mechanism | `returns` edges with `basis: intake` (needs a Feature 1 field) |

## Open Design Questions

1. **Where do per-biome producer constants live?** The GDD gives each biome its own `grass_growth_rate`, `temp_optimum` and `temp_sensitivity`. The system spec's per-biome maps have `water_optimum`, `producer_target` and the rest, not these. This spec uses a per-producer `biomeGrowth(biome)` multiplier (default 1, a map on the producer record like `weathering` on a pool) and one global `fit.temperature` curve. Feature 1 must expose `biomeGrowth`, or the per-biome temperature optimum is lost. A per-biome temperature shift on the curve input is the other option.
2. **How does nutrient mass relate to biomass and detritus?** Biomass and populations are fractions of local capacity, pools are in their own unit, and the GDD's conservation test treats "nutrient total" as one number. This spec books flows in node units (`Uptake` takes `g * rate` from the pool, `returns` moves `loss * fraction` to detritus). The conversion that makes Feature 10's conservation test close (a per-node `nutrientContent`) is Feature 10's and needs a Feature 1 field if it is not just `rate`.

## Status

**Status:** `Approved` (2026-12-18, user, batch approval U12). Plan: [ecology-cell-equations.plan.md](ecology-cell-equations.plan.md).
