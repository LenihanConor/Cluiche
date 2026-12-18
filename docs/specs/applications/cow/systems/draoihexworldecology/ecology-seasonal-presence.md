# Feature Spec: DraoiHexWorldEcology Seasonal Presence

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (Feature 11)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `A1_Ecology/A1_TechnicalSpec.md` §13.7 (Seasonal Presence, DECISION-138, CHANGE-051), §14 (events), §15.1; `A1_EcologySystem.md` §8.5; `A1_TuningParameters.md` §18; `A1_EdgeCaseMatrix.md` §1 (zero-population cases). System spec sections "Seasonal presence", "Layer 2 hooks" item 7 and Open Design Question 3.
**Depends on:** Ecology Feature 1 (species roster, `SeasonalSpec` parse, flow graph, `EcologyParameters`, `CompositeCellFields`), Feature 2 (`EcologyFields`, `river_mouth`, `upstream_order`, `downstream`, `edge_distance`, reservoir init, the two `RandomStream`s), Feature 3 (equations; steps 5 to 7 run every Season, audit U5), Feature 4 (scheduler S1 slot, step 8 migration, `IEcologyBandHooks`, saved-field list), Feature 6 (`EcologyEvents` container), Feature 10 (`nutrient.run_import` cause, books). Built code: `Draoi/HexWorld/DraoiHexWorldHydrology/HydrologyTypes.h` (`Passability`, `lowFlowWeeks`), `Cluiche/CoW/Shared/CoWCalendar.h`, `Draoi/HexWorld/DraoiHexWorldWeather/WeatherTypes.h` (`Season`).

## Summary

Some species are only on the map part of the year. This feature builds the **seasonal presence** pass:

- **Visitors** arrive from the map edges, push inland, leave to the edges and go home. Stragglers die or stay.
- **Fish runs** enter at river mouths, climb the river tree (splitting at forks by flow), stop at ice or low water, spawn where the data says, die, and leave a nutrient pulse upstream. Their young drift to the sea.
- **Off-map reservoirs** supply the arrivals. What returns next year is what left the map healthy, so one bad year shows up as a smaller arrival a year or more later.

```
             S2 (each Year, first)                       S1 (each Season)
 reservoir ring  r[0] r[1] ... r[n]                arrive ─► present ─► depart
   ready cohort ──────────────► arrives            visitors: edge cells ─inland─► ... ─homeward─► edge cells
   adults back ──► r[0]    young back ──► r[n]     runs:     mouth ─upstream (run_reach)─► spawn ─► die
```

Seasonal species are ordinary consumers with ordinary edges. While present they breed, starve and are hunted in Feature 3's Season steps 5 to 7 like any other species (audit U5). What this feature adds is who is on the map when, and where the biomass comes from and goes.

## Goals

1. Exact, testable S1 and S2 semantics for visitors and runs, in cell-index and node order, with seeded jitter from the `ecology` stream.
2. Bad years carry over: an empty or blocked year gives smaller arrivals after `cohort_years`.
3. Runs obey ice and low flow; with null inputs nothing blocks.
4. Die-off books `nutrient.run_import`, so the nutrient books (Feature 10) close.
5. Tokenised visitors arrive and depart through Feature 4's hooks instead of splitting mass over cells.
6. One shipped visitor and one shipped run species show the whole loop.
7. Bit-identical at any executor (the pass is serial, fixed order).
8. No special rules for present seasonal species in steps 5 to 7: one ordinary-consumer path.

## Non-Goals

- **Population tokens and herd logic**: Layer 2 (Herds). Only the two hook calls here.
- **Weekly run advance.** One step per Season (system Open Design Question 3 stays open: if runs read as jumps, add a weekly pass later).
- **A feast pass or any special predation, breeding or exemption for present species** (dropped by audit U5; the Season steps 5 to 7 cover them).
- **Visitor and run models beyond the GDD** (multiple arrivals per year, mid-season re-entry, hibernation).
- **Messages, the `seasonal` command, the `ecology.runs` overlay, the card, saving**: Features 7 to 9 and 8 (listed under Follow-on).
- **Run mass in Lake-to-Lake systems** (runs enter from a mouth into rivers only).

## Design

### Boundaries, years and presence

S1 runs at every Season boundary. At a boundary, `sDone` is the season just completed and `sNext = (sDone + 1) mod 4` the one starting (order Spring, Summer, Autumn, Winter; a Year boundary completes Winter). The current year is `stepDay / 364`.

- `arrive: {season: X}` fires at the boundary where `sNext == X` (the species is present for all of X).
- `depart: {season: X}` fires at the boundary where `sDone == X` (present through the end of X).
- `arrive: {temperature_above: t}` fires when the species is Away, has not arrived this year (`arrivedYear != year`), and the mean `temperature` over its entry cells, read at the boundary, is `>= t`. `depart: {temperature_below: t}` fires when Present and that mean is `< t`. Temperatures are normalised [0, 1] (A5); values outside [0, 1] fail the load.
- At most one arrival per species per year. The state per species is `{present, arrivedYear, arrivalSeason}`, saved.

### The `seasonal` block (record schema)

Feature 1 parses the block into `SeasonalSpec`; this feature fixes the semantics and adds the fields marked new (task 1 reconciles any missing ones; same package, pre-approved).

| Field | Meaning | Default |
|---|---|---|
| `kind` | `visitor` or `run` | required |
| `arrive`, `depart` | `{season}` or `{temperature_above}` / `{temperature_below}` | required |
| `entry` | visitor: `{edges: [N,S,E,W]}`; run: `{water: Ocean|Lake|any}` | required |
| `reservoir` | `{initial, cap, offmap_survival, offmap_growth, cohort_years}` | 0.6, 1.0, 0.85, 1.0, 1 visitor / 3 run |
| `reservoir.mass_scale` (new) | map mass (sum of cell densities) that a ready value of 1.0 stands for | `seasonal.default_capacity_fraction × HabitatCapacity` |
| `stragglers` | `die` or `stay` (visitors) | `die` |
| `run_reach` (new, runs) | cells climbed per Season | 12 (3 to 40) |
| `spawn` | `{conditions, die_after, young_fraction (new), carcass (new)}` | `die_after` true, `young_fraction` 0.5, `carcass` required when `die_after` |

`HabitatCapacity` is `Σ_c affinity(species, biome_c) × density(biome_c)` over land cells (visitors) or river cells (runs), computed at `Initialise` from the starting biomes. The GDD gives reservoir values with no unit (`initial 0.6, cap 1.0`); `mass_scale` fixes one.

**Parameters** (Feature 1 sidecar keys; task 1 adds any missing): `seasonal.bias` 0.5 (0 to 2), `seasonal.arrival_jitter` 0.2 (0 to 1), `seasonal.run_low_flow_block` 4 weeks (1 to 13), `seasonal.run_frozen_block_weeks` 2 (1 to 13), `seasonal.default_capacity_fraction` 0.05, `seasonal.inland_seasons` 1, `seasonal.homeward_seasons` 1.

**Validation (load fails, R1):** unknown `kind`; missing `arrive`, `depart` or `entry`; a temperature outside [0, 1]; `edges` empty or unknown; `cohort_years` outside 0 to 6; `cap <= 0`; `offmap_survival` outside 0.5 to 1; a `spawn.conditions` leaf unknown in a registered slot (a leaf naming an unregistered slot disables the species' spawning with one Warning, U1); `carcass` not a detritus node; a run species whose `entry.water` is not `Ocean|Lake|any`; a species with `seasonal` and no `eats` edge (existing rule); a `run` species with a non-empty `breedingWindow` or `birthRate` above 0 (its young come from `spawn`, so ordinary births would count twice).

### Reservoir ring and S2

Per seasonal species a ring `r[0..n]`, `n = cohort_years`; `r[0]` is the **ready cohort** (arrives next), `r[n]` the youngest. Units: ready value 1.0 stands for `mass_scale` map mass. `Initialise` sets every `r[i] = reservoir.initial` (Feature 2 owns the init; AC1 checks it).

**S2 runs first at every Year boundary, before that boundary's S1** (see Open Design Question 1: one `Run` runs the whole Season band, which holds S1, before the Year band, so S2 placed in the Year band would age the ring after arrival and off-map survival would never hit the cohort that arrives that year):
```
for i in 0..n:            r[i] *= offmap_survival
r[0] += r[1]              (if n >= 1)         // the next cohort joins the ready cohort
for i in 1..n-1:          r[i] = r[i+1]        // shift down
r[n] = 0                  (if n >= 1)
r[0] *= offmap_growth
for i in 0..n:            r[i] = clamp(r[i], 0, cap)
```
With `n = 0` the ring is the single cohort: survival, growth, clamp. Feature 4's schedule table keeps a Year-band S2 entry as a documented no-op slot and says so; the call is made from `RunSeason` (the S1 entry, Season band row 12, after step 7) when the due set contains Year.

Returns during the year: **adults** that leave the map healthy are added to `r[0]`; **young** that leave are added to `r[n]` (`n = 0`: `r[0]`). A species with `n = 3` therefore shows a bad year four boundaries later.

### Visitors (S1)

**Arrival** (species Away and the arrive rule fires):
1. `ready = r[0]`; `M = ready × mass_scale`; `r[0] = 0`.
2. Candidate cells: cells on the listed edges (y = 0 for N, y = height − 1 for S, x = 0 for W, x = width − 1 for E; corner cells once) that are land (`biome.tag.land`) with `affinity(species, biome) > 0`, in index order.
3. Weight `w_c = affinity × foodScore_c`, `foodScore_c = Σ over the species' eats edges of preference × efficiency × stock(food, c)` (producer biomass, detritus amount, or consumer juvenile plus adult). One draw `u_c` per candidate from the `ecology` stream in index order (fixed draw count, whatever the weights), `w_c *= 1 + arrival_jitter × (2u_c − 1)`. If `Σ w == 0`, use `affinity × (1 + jitter)` instead.
4. `share_c = M × w_c / Σ w`; `take_c = min(share_c, 1 − density_c)` where `density_c` is the species' juvenile plus adult; `adult += take_c`. Unplaced mass `M − Σ take` returns to `r[0]` (arrival books it back; the event reports placed mass only).
5. Tokenised species (`tokenised: true`): call `hooks->ArriveAsHerds(species, M, entryCells)` and treat everything as placed; no cell writes.
6. Record `Arrival{species, mass = placed, cells = placed cells}`; set `present`, `arrivedYear`, `arrivalSeason`.

**Migration bias** (consumed by Feature 4's step 8 through its bias seam; Feature 4 owns the interface, see Cross-feature needs):
`score(neighbour n of c) += seasonal.bias × dir × (edge_distance[n] − edge_distance[c])`.
- `dir = +1` (inland pull) in the step 8 of the boundary ending season `arrivalSeason`, for `inland_seasons` boundaries.
- `dir = −1` (homeward push) in the step 8 of the boundary ending `depart.season − homeward_seasons` (one Season before departure by default), only for season-keyed departures. Temperature-keyed visitors get the inland pull only.
- Tokenised species are skipped by the seam (Feature 4 item 2). The GDD wrote `−∇edge_distance` for both; the sign here is the direction of travel (inland = larger `edge_distance`).

**Departure** (Present and the depart rule fires):
1. Edge cells = the species' entry cells (land, listed edges). For each edge cell: `leaving += adult + juvenile` and the cell is zeroed. Adults add to `r[0]`; juveniles to `r[n]`. Tokenised: `mass_out = hooks->DepartAsHerds(species, edges)`, added to `r[0]` (the herd system decides adult versus young).
2. **Young come from the ordinary steps.** A visitor breeds on the map through Feature 3's step 7 in each Season of its breeding window, so the juveniles that reach the edge cells are the species' own. No births are booked at departure; a hard year gives few juveniles because step 6 and step 7 already ran on the map.
3. **Stragglers** = visitor mass left in non-edge cells. `die`: adults and juveniles go to the species' detritus (`carcass` if given, else the first detritus node tagged `carcass`; Task 0 confirms the tag), ledger cause `seasonal.straggler_death`; the cell is zeroed. `stay`: the mass stays and the species runs the Season steps as a resident until its next arrival.
4. Record `Departure{species, mass_out, stragglers}`; `present = false`.

`mass_out` and the returns to the ring are in map-mass units divided by `mass_scale` when added to the ring.

### Runs (S1)

**State.** A run species keeps its mass in the ordinary arrays: adults on river cells while climbing, juveniles (young) while drifting. `passage[c]` (per river cell, per run species, not saved) is the mass that passed or stood in `c` this Season (overlay only).

**Blocked cells.** `AccumulateWeek(input)` (called from Feature 4's weekly accumulate) keeps, per river cell, `frozenWeeks` (+1 when `passability == Frozen`) and `lowFlowMax` (max of `lowFlowWeeks`), both reset after S1 each Season and saved (a mid-Season save restores them). A cell is **blocked** when `frozenWeeks >= run_frozen_block_weeks` or `lowFlowMax > run_low_flow_block`. Null `passability` or `lowFlowWeeks` accumulate nothing, so nothing blocks.

**Arrival** (rule fires): `M = r[0] × mass_scale`, `r[0] = 0`. Mouths = `river_mouth` cells whose downstream neighbour's role matches `entry.water`. Weights = `flow_ratio[mouth]` (Season mean; 1.0 with null hydrology; equal if all 0). Place at mouths with the per-cell cap; unplaced returns to `r[0]`. Record `Arrival` with the mouth cells.

**Climb** (each Season boundary while Present, after arrival, `run_reach = R` rounds):
```
cur[c] = adult mass on river cells; held[c] = 0
repeat R times, visiting cells in upstream_order (mouth side first):
    for each cell c with cur[c] > 0:
        passage[c] += cur[c]
        kids = river cells u with downstream(u) == c;   w_u = flow_ratio[u]  (all 0 -> equal)
        if no kids: next[c] += cur[c]; continue                          // headwater: stays
        move to unblocked kids: next[u] += cur[c] × w_u / Σw
        blocked share:          held[c] += cur[c] × Σ_{blocked kids} w_u / Σw
    cur = next
adult[c] = cur[c] + held[c]            (per-cell cap 1.0; excess to r[0], reported once)
```
For each cell with `held[c] > 0` record `RunBlocked{species, cell = c, mass = held[c]}`. Held mass retries next Season while Present.

**Spawn** (after the climb, conditions read on the working-field composite): for each cell with adult mass `m > 0` and `spawn.conditions` true:
- adults `m` leave the adult array (ledger `seasonal.run_spawn`);
- juveniles `+= m × young_fraction` (per-cell cap 1.0, ledger `seasonal.run_spawn`);
- `die_after`: `m` adds to the `carcass` detritus node, ledger `nutrient.run_import` (the adult biomass came from off-map, so it is an inflow to the nutrient books). Without `die_after`, the spent adults drift down like young and, on leaving at a mouth, return to `r[0]`.
Record one `RunSpawned{species, cells, mass = Σ m}` per Season with spawning.

**Drift** (each Season, after spawn): each cell's juvenile mass walks `downstream` up to `R` cells; mass that reaches or passes a mouth leaves the map and adds to `r[n]`. Moves are computed in cell-index order into a scratch array, then applied (serial, deterministic).

**Departure** (rule fires, window end): adults still on the map die where they stand (carcass, `nutrient.run_import`; "stopped short"); juveniles still on the map leave to `r[n]`; `present = false`. Record `Departure{species, mass_out = young returned, stragglers = adult mass that died}`. Departure mass is in the same units as above.

### Present species are ordinary consumers (audit U5)

Steps 5 to 7 run every Season and S1 runs after them in the same Season band. A species that is Present therefore takes part in steps 5, 6 and 7 of each Season it is on the map, at the GDD's per-Season rates, with no skip and no special path:

- **Hunted.** A predator with an `eats` edge to a present visitor or run species kills it in step 5 like any prey. The step needs no filter or time fraction.
- **Breeds and starves.** Step 6 and step 7 apply to it. A visitor's young are born on the map in the Seasons of its breeding window and leave at departure (juveniles to `r[n]`). A run species has an empty breeding window by validation; its young come from `spawn`.
- **Order inside one Season band.** Steps 5 to 7 act on the species' mass before S1 moves it, so a species that departs at this boundary was hunted and bred through the season it is leaving (`sDone`). A species that arrives at this boundary is first hunted at the end of the next Season. Away, a species has no mass (except `stay` stragglers), so the steps change nothing for it.

### Public API (indicative)

```cpp
namespace Draoi::HexWorld::Ecology {
    struct SeasonalReservoir { Dia::Core::Containers::DynamicArray<float> ring; };   // size cohort_years + 1, ring[0] = ready
    struct SeasonalSpeciesState { bool present = false; int32_t arrivedYear = -1; uint8_t arrivalSeason = 0; };
    struct SeasonalView {                                                           // read by the overlay and card
        const SeasonalSpeciesState& State(NodeIndex) const;
        const float* RunPassage(NodeIndex) const;                                   // per cell
        const uint32_t* SpawnCells(NodeIndex, uint32_t& count) const;
        uint32_t BlockedCells(NodeIndex, const uint32_t*& cells) const;
    };
    class SeasonalPresence {
    public:
        void Initialise(const EcologyRecords&, const EcologyGeography&, const EcologyParameters&);
        void AccumulateWeek(const EcologyWeekInput&);                              // blocked-run accumulators
        void RunSeason(EcologyFields&, const EcologyParameters&, uint64_t stepDay, bool yearBoundary,
                       RandomStream& stream, IEcologyBandHooks* hooks, EcologyEvents&, EcologyLedger&);   // S2 (if year) then S1
        float MigrationBias(NodeIndex species, uint32_t cell, uint32_t neighbour, uint8_t sEndedSeason) const;
        const SeasonalReservoir& Reservoir(NodeIndex) const;
        void SetReservoirReady(NodeIndex, float value);                            // debug
        bool ForceArrival(NodeIndex);  bool ForceDeparture(NodeIndex);             // debug, used by the `seasonal` command
    };
    // EcologySimulation: GetReservoir(NodeIndex) -> const SeasonalReservoir&, SetReservoirReady, GetSeasonalView()
}
```

### Cross-feature needs (recorded, not designed here)

- **Feature 4:** a step 8 bias seam (an optional per-neighbour score term, e.g. `IMigrationBias`); the weekly accumulate calling `AccumulateWeek`; the Season-band S1 slot (row 12, after `Reproduction`) calling `RunSeason` with `yearBoundary`; a Year-band S2 entry that is a documented no-op; and the two saved-field list entries below.
- **Feature 3:** nothing. Steps 5 to 7 treat seasonal species as ordinary consumers (U5); there is no filtered kernel, no exemption and no `food_satisfaction` read here.
- **Feature 2:** reservoir init sets every cohort to `initial`; `edge_distance`, `river_mouth`, `upstream_order`, `downstream` as used above (mouths first in `upstream_order`).
- **Feature 1:** `SeasonalSpec` fields marked new; `carcass` and `ConditionExpr` for `spawn.conditions`.
- **Feature 2 (saved-field list):** this feature adds `frozenWeeks` and `lowFlowMax` (per river cell, audit R11) to Feature 2's `kSavedFixedCellFields`; Feature 8 saves whatever the list holds.
- **Feature 6:** `EcologyEvents::AddSeasonal` (arrival, departure, spawned, blocked).
- **Herds:** `DepartAsHerds` returns mass out; straggler handling for herds is theirs (the hook has no straggler argument).

## Acceptance Criteria

### Reservoir (S2)
- AC1. `Initialise` sets every cohort to `reservoir.initial` for every seasonal species.
- AC2. One S2 with `n = 1`, survival 0.85, growth 1.0, ring `[0.6, 0.6]` gives `[0.6×0.85 + 0.6×0.85, 0]`, clamped to `cap`.
- AC3. Young added to `r[n]` reach `r[0]` after exactly `n` Year boundaries (n = 0, 1, 3).
- AC4. `offmap_growth` above 1 raises `r[0]` after the join; the clamp to `cap` applies to every cohort.
- AC5. S2 runs once per Year boundary and **before** S1: with `arrive: Spring` a ready cohort aged by survival arrives at the Winter-to-Spring boundary (test: survival 0.5 halves the arrival that boundary).
- AC6. A season-by-season step with no Year boundary never ages the ring.

### Visitors
- AC7. Arrival fires at the boundary where `sNext` is the arrive season, and only for a species that is Away; `temperature_above` fires once per year and not again after a departure in the same year.
- AC8. Placed mass plus unplaced mass equals `ready × mass_scale`; `r[0]` is 0 after arrival except returned unplaced mass.
- AC9. Placement only on listed-edge land cells with affinity above 0, in index order; a corner cell counts once; N lists y = 0, S the last row.
- AC10. The same seed gives the same placement; a different seed changes it; the jitter stream consumes the same number of draws whatever the weights.
- AC11. With `seasonal.bias` above 0 the inland pull raises step 8 neighbour scores toward larger `edge_distance` in the arrival-season boundary only, and the homeward push lowers them in the boundary before departure; zero bias changes nothing; temperature-keyed departure gets no push.
- AC12. Departure empties the listed edge cells: adults to `r[0]`, juveniles to `r[n]`; the departure record's `mass_out` equals the sum.
- AC13. No births are booked at departure: a visitor leaving with no juveniles adds nothing to `r[n]`; juveniles that stand on the edge cells at departure add exactly their mass to `r[n]`.
- AC14. Stragglers `die`: inland mass becomes carcass detritus (ledger `seasonal.straggler_death`) and is gone from the arrays; `stay`: mass remains and the species is subject to ordinary Year steps afterwards.
- AC15. A tokenised visitor calls `ArriveAsHerds` and `DepartAsHerds` with the right arguments (fake hooks), writes no cell densities, and counts `mass_out` into `r[0]`.
- AC16. A bad year gives a smaller arrival later: a year with no food (step 7 gives no births and step 6 starves) returns few juveniles, so the arrival `n + 1` boundaries later is smaller, and recovers when food returns (driven through the real Season steps).

### Runs
- AC17. Arrival places the ready mass at matching mouths, split by flow ratio; `entry.water` Ocean excludes Lake mouths and the reverse; `any` includes both.
- AC18. A straight river: the run climbs exactly `run_reach` cells per Season and stops at the headwater.
- AC19. At a fork, mass splits by `flow_ratio`; equal ratios split equally; the total is conserved each round.
- AC20. A cell with `frozenWeeks >= run_frozen_block_weeks` or `lowFlowMax > run_low_flow_block` blocks entry: the share stays and `RunBlocked` records cell and held mass; the run proceeds once unblocked.
- AC21. With null `passability`, `lowFlowWeeks` and `flow_ratio`, nothing blocks and splits are equal.
- AC22. Spawning happens only at cells where `spawn.conditions` is true; young equal `m × young_fraction`.
- AC23. Die-off writes `m` into the carcass detritus with ledger `nutrient.run_import`; Feature 10's run closure check passes with it.
- AC24. Young drift `run_reach` cells downstream per Season; mass reaching a mouth joins `r[n]`, and nothing is lost: young mass in cells plus returned equals spawned young.
- AC25. At the window end, adults stopped short die where they stand (carcass, `run_import`) and remaining young leave to `r[n]`.
- AC26. `die_after: false` spent adults drift to the mouth and join `r[0]`.
- AC27. A run blocked for the whole season spawns nothing; the reservoir shows the loss `n + 1` boundaries later (reservoir-crash scenario at unit level).
- AC28. The accumulators reset after each S1 and round-trip through `Capture`/`Run`/`Commit`.

### Integration
- AC29. A Present seasonal species is an ordinary consumer: in a Season of its breeding window a present visitor with food gains juveniles from step 7, a present species starves without food, and a run species gains none (empty window); an Away species with no mass is unchanged by steps 5 to 7, and a `stay` straggler runs them.
- AC30. A predator with an `eats` edge to a present run or visitor species lowers its mass in step 5 of the Season (predation ledger by edge); with no such predator nothing changes. The package has no seasonal-specific predation, exemption or feast code path (grep in the verification task).
- AC31. The four event kinds are appended in the Feature 6 order, with the cells and masses above.
- AC32. `Step` and `Capture`/`Run`/`Commit` give identical state; `SerialExecutor` and 1, 3, 17 ranges give identical state over 40 years including the reservoirs.
- AC33. Nutrient closure (Feature 10 AC16) holds over 40 years with the shipped graph including the run.
- AC34. `SetReservoirReady`, `ForceArrival` and `ForceDeparture` act at the next S1 or immediately as documented and are reflected in `GetReservoir` and the state.

### Shipped data
- AC35. The shipped roster has one visitor and one run species that validate, and a 10-year Small-map run shows each arrive, spread, leave or spawn, and return (arrival mass in the reservoir ring is non-zero in year 10).
- AC36. The shipped predators and scavengers have `eats` edges to the run species (`reach: cell`), and the shipped graph still passes Feature 1 validation (every consumer eats, no orphan).

### Saved fields and validation
- AC37. `frozenWeeks` and `lowFlowMax` are in the Draoi saved-field list (audit R11) and a mid-Season snapshot restores them.
- AC38. A `run` species with a non-empty breeding window or `birthRate` above 0 fails load; a `visitor` with both is valid.

## Follow-on work owned by later features (explicit)

| ID | Owner | Work |
|---|---|---|
| FO1 | Feature 7 | Publish `EcologySeasonalArrival`, `Departure`, `RunSpawned`, `RunBlocked` from `GetLastEvents()`, once each |
| FO2 | Feature 8 | Save, per seasonal species, the ring and `SeasonalSpeciesState`, and (from the saved-field list this feature extends) per river cell `frozenWeeks` and `lowFlowMax`; round-trip mid-Season and mid-run. `passage` is not saved |
| FO3 | Feature 9 | `seasonal` command (read reservoirs, `SetReservoirReady`, `ForceArrival`/`ForceDeparture`); the `ecology.runs` overlay from `GetSeasonalView()`; card lines per species (reservoir, present or away); `ecology.species.<id>` layers already cover density |
| FO4 | Feature 12 | Presets "blocked run" (frozen river season) and "reservoir crash"; a `SLOW_` multi-year arrival check |
| FO5 | Feature 4 | Documented no-op Year-band S2 entry; bias seam; weekly accumulate hook |

## Files Touched

| File | Layer | Notes |
|---|---|---|
| `Draoi/HexWorld/DraoiHexWorldEcology/SeasonalPresence.h/.cpp` | Draoi | state, S2, S1 orchestration |
| `Draoi/HexWorld/DraoiHexWorldEcology/SeasonalVisitors.cpp`, `SeasonalRuns.cpp` | Draoi | visitor and run passes |
| `Draoi/HexWorld/DraoiHexWorldEcology/SeasonalSpec.h/.cpp` | Draoi | reconcile Feature 1's block (new fields, validation) |
| `Draoi/HexWorld/DraoiHexWorldEcology/EcologySimulation.cpp`, `EcologyTypes.h` | Draoi | S1 slot, bias seam, `frozenWeeks` and `lowFlowMax` in the saved-field list (Feature 2/4 files, small edits). No edits to Feature 3's step files |
| `Draoi/HexWorld/DraoiHexWorldEcology/Testing/SeasonalTestGrids.h` | Draoi | hand-built river tree, fork, edge strip |
| `Draoi/HexWorld/DraoiHexWorldEcology/Testing/Data/ecology_parameters.schema.json`, `Cluiche/Assets/CoW/Global/Ecology/ecology_parameters.schema.json` | Draoi test data, Assets | `seasonal.*` keys |
| `Cluiche/Assets/CoW/Global/Ecology/species.json`, `flow_graph.json` | Assets | one visitor, one run species, edges (predators to the run species) |
| `Draoi/Tests/DraoiTests/Ecology/TestSeasonalReservoir.cpp`, `TestSeasonalVisitors.cpp`, `TestSeasonalRuns.cpp`, `TestSeasonalIntegration.cpp` | Tests | |

Draoi edits are inside the new package, pre-approved (U4). No Dia edits.

## Binding Decisions

| ID | How it applies |
|---|---|
| PD-001, PD-004 | Species and edge ids are `StringCRC`; `DynamicArray` in public API |
| PD-011 to PD-014 | Pure package; no bus, no files |
| U1 | A `spawn.conditions` leaf naming an unregistered slot disables spawning for that species with a Warning |
| A5 | Arrival and departure temperatures are normalised [0, 1] |
| A10 | Jitter draws come from the package's `ecology` stream, saved in `cow.ecology` |
| U5 | Steps 5 to 7 run every Season; present species are ordinary consumers (no feast, no exemption, no births at departure) |
| R3 | `EcologyBand` is Feature 2's; used in `RunSeason` and the schedule slot |
| R11 | `frozenWeeks` and `lowFlowMax` are added to the Draoi saved-field list by this feature |
| A14 | Tokenised arrival and departure go through `IEcologyBandHooks` (`ArriveAsHerds`, `DepartAsHerds`) |
| System spec Layer 2 hooks 2 and 7 | Tokenised species skip the bias seam; reservoirs count members returned |

## Test Plan

`dia run googletest --layer draoi --filter="SeasonalReservoir*:SeasonalVisitors*:SeasonalRuns*:SeasonalIntegration*" --shards 2`.

| File | ACs |
|---|---|
| `TestSeasonalReservoir.cpp` | 1 to 6, 16, 27 |
| `TestSeasonalVisitors.cpp` | 7 to 15 |
| `TestSeasonalRuns.cpp` | 17 to 28 |
| `TestSeasonalIntegration.cpp` | 29 to 38 (29 and 30 use Feature 3's steps 5 to 7; 33 uses Feature 10's check; 35 and 36 use the shipped data; 37 the saved-field list; 38 the validator) |

Hand-built grids: an edge strip, a straight river, a fork, a lake mouth and an ocean mouth. Fake `IEcologyBandHooks` for AC15. Null inputs through `OwnedEcologyWeekInput`.

## GDD differences

1. **Reservoir unit** is `mass_scale` (new field) because the GDD gives values with no unit.
2. **S2 before S1** at a Year boundary, so survival hits the cohort that is about to arrive.
3. **Adults return to `r[0]`, young to `r[n]`.** The GDD says only that "young" go to the youngest cohort.
4. **Seasonal species are ordinary consumers while present** (U5, "Season-rate steps 5 to 7, fold back via GDD session", recorded in Feature 3 and 4): they breed, starve and are hunted in the Season steps. No feast pass and no births booked at departure. A run species' young come from `spawn` (GDD DECISION-138), and its ordinary breeding window must be empty.
5. **Blocking** uses per-Season accumulators (`frozenWeeks`, `lowFlowMax`), not a single end-of-Season sample.
6. **Migration bias sign** is the direction of travel, with a one-Season window each way.
7. **Run windows** (arrive to depart) bound the climb; stopped-short adults die at the window end.

## Open Design Questions

1. **S2 placement.** Feature 4's schedule runs the Season band (S1) before the Year band, so S2 in the Year band would run after S1. This spec runs S2 first at a Year boundary (called from the S1 entry) so the survival term applies before arrival; Feature 4's table keeps a documented no-op S2 entry and states this. Alternative: leave S2 in the Year band and accept that the ring ages after arrival (adults then return with no off-map winter loss). Which?
3. **Run reproduction.** A run species' young come from `spawn` and its ordinary breeding window is empty (validated), so step 7 gives it no births. If the user prefers one rule, spawn could read step 7's births instead; that changes the GDD's spawn semantics (DECISION-138) and Feature 3's window handling.
2. **Weekly or Season presence.** One step per Season makes a run jump `run_reach` cells at once. If the testbed shows jumps, a weekly climb in `RunStep` (system Open Question 3) replaces rounds-per-Season with rounds-per-week. The state here (accumulators, `held`) is already per Season and would move to weekly with no format change.

## Status

`Approved` (2026-12-18, user, batch approval U12). Plan: `ecology-seasonal-presence.plan.md`.
