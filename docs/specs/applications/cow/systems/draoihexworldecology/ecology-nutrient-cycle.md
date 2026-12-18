# Feature Spec: DraoiHexWorldEcology Nutrient Cycle

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (Feature 10)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `A1_Ecology/A1_TechnicalSpec.md` §13.6 (Nutrient Cycle, DECISION-137, CHANGE-051) and §4 (uptake booked from growth, line 539 to 540); `A1_EcologySystem.md` §8.4; `A1_TuningParameters.md` §17 (defaults); `A1_EdgeCaseMatrix.md` §12.4 (flood in desert). System spec section "Nutrient cycle".
**Depends on:** Ecology Feature 1 (pool records with per-pool rates, `CompiledFlowGraph`, `EcologyParameters`), Feature 2 (`EcologyFields`, derived geography `downstream`, `river_mouth`, `upstream_order`, `river_overlay`), Feature 3 (`EcologyLedger`, step 3 uptake, `StepCell`), Feature 4 (scheduler slot for N1, executor use, step 1 Season means). Built code: `Dia/DiaParallelExecutor/IParallelExecutor.h`, `Dia/DiaPathfinding/HexNeighbours.h`.

## Summary

Soil fertility is a set of nutrient **pools** that life, fire, rain and rivers move around. This feature builds **N1**, the Season-band nutrient pass: detritus rots into pools, ash is released, bedrock weathers, rain leaches, rivers carry nutrients downstream to the sea or a lake, and floods lay silt on flooded cells. It also builds the **books**: every change to a pool or detritus value has a ledger entry, and a conservation check proves it, every band.

```
 detritus ──decay──► pool ◄──ash── ash transient        weathering ──► (land cells)
                      │  ▲                              
        leach ◄───────┘  └── flood silt (from river)     uptake: pool ──► producers (step 3, booked)
        river transport: cell ──► downstream cell … ──► mouth: Ocean = leaves the map, Lake = enters
```

Pools are flow-graph nodes, so a new nutrient is a data change (U3). All rates live on the pool records in `flow_graph.json`. N1 reads fields Feature 4's step 1 already produced (`water`, `flow_ratio`, `flood_weeks`) and so runs with or without Weather and Hydrology.

## Goals

1. N1 sub-steps run in the fixed order below, each as a full-grid pass, gather-only, from a stable copy: results do not depend on cell order or range count.
2. Closed books: `Δ total = weathering + ash + run import − leaching − mouth outflow` holds exactly for N1 (to the stated float tolerance), and every other change to a pool or detritus value is also booked.
3. Per-pool rates are data: two pools with different rates behave differently with no code change.
4. Null inputs give defined behaviour: no water, no flow data, no floods still run.
5. Bit-identical at any executor and range count.

## Non-Goals

- **Uptake maths and growth**: Feature 3 (step 3). N1 only books it.
- **Fish-run die-off**: Feature 11 adds the `run_import` carrion; this feature owns the cause id and the identity that includes it.
- **Fire and ash production**: Feature 4. N1 only releases `ash`.
- **Hydrology feedback and nutrient-driven weather**: none (Hydrology is read, never extended).
- **Layers, card, save fields, world-board totals**: Features 7 to 9 (see Follow-on).
- **Lake outflow and sedimentation**: a Lake cell keeps what reaches it (Open Design Question 3).

## Design

### Inputs and units

- **Pool amount** `N[p][c]` is an unbounded non-negative float per pool node and cell. **Detritus** `D[d][c]` is a fraction in `[0, 1]`. One unit of detritus is one unit of pool (decay is 1:1) and one unit of producer or consumer biomass fraction is one unit of nutrient (uptake and `returns` are 1:1). The GDD never states this equivalence; this spec fixes it so the books can close (see GDD differences).
- **Read by N1:** `water[c]` (Season mean wetness, 1.0 on inundated cells, Feature 4 step 1), `temperature[c]`, `flow_ratio[c]` (river cells: Season mean of `min(1, riverFlow / max(meanFlow, minMeanFlow))`, 1.0 with no hydrology), `flood_weeks[c]` (the `flood_weeks_accumulator`, 0 with no hydrology), `ash[c]`, `biome[c]` and its tags and role, `river_overlay[c]`, `downstream[c]` (direction `0..5` or `kNoDirection`), `river_mouth` and `upstream_order` lists.
- **Pool record fields** (Feature 1; defaults if a field is absent): `leach_rate` 0, `transport_rate` 0, `flood_silt_rate` 0, `weathering` map keyed by biome id (absent biome = 0, one Warning per pool at load), and `receives_ash: true` on exactly one pool (below).
- **Parameters** (Feature 1's sidecar; keys needed here are listed in Files Touched): `nutrient.ash_nutrient_fraction` (default 0.5, range 0 to 1), `nutrient.decay_water_fit` and `nutrient.decay_temperature_fit` (Curve kind, default linear on `water` and `temperature`), `nutrient.books_tolerance` (default 1e-6, relative).
- **Ash target (audit R1).** The ash target pool is the one pool record with `"receives_ash": true`, not a parameter: a sidecar cannot hold a string (`AttributeKind` is Float, Int, Bool, Enum, and pool ids are data, so no fixed enum fits). Feature 1 owns the field and its compile validation (exactly one pool carries it, so zero or two fails the load, R1). The shipped `nutrient.soil` carries it. This feature reads `CompiledFlowGraph`'s ash pool accessor and adds no second validation; its test only asserts the shipped graph and a two-pool graph route ash to the flagged pool.

### N1 sub-steps (Season band, after S1, before step 8)

All sub-steps run for every pool node in compiled order. "Land" means `biome.tag.land` on the live biome. Every written value is clamped to `>= 0` and must be finite.

**A. Local pass (one `ParallelFor` over cell ranges; no neighbour reads, so the four sub-steps fuse per cell in this order).**

1. **Decay.** For each detritus node `d` with a `decay` edge `(rate, → pool p)`:
   `fit = clamp01(waterFit(water[c]) × temperatureFit(temperature[c]))`, `moved = D[d][c] × clamp01(rate × fit)`, `D[d][c] -= moved`, `N[p][c] += moved`. Ledger `nutrient.decay`: `-moved` on `d`, `+moved` on `p`. Runs on all cells, water cells included.
2. **Ash.** `rel = ash[c] × clamp01(ash_nutrient_fraction)`; `N[ashPool][c] += rel`; `ash[c] = 0`. Ledger `nutrient.ash` `+rel` on the ash pool. The remaining `ash[c] × (1 − fraction)` leaves the books (it was never in a pool).
3. **Weathering.** Land cells only: `N[p][c] += pool.weathering[biome[c]]`. Ledger `nutrient.weathering`.
4. **Uptake (booking only).** Step 3 already moved `pool → producer`. N1 sums the ledger's `nutrient.uptake` entries into the books. No cell write.
5. **Leaching.** Land cells only: `lost = N[p][c] × clamp01(pool.leach_rate × water[c])`; `N[p][c] -= lost`. Ledger `nutrient.leach`.

**B. River transport (one gather pass per pool, then a serial reduction).**

`S` is a copy of `N[p]` taken after pass A. For a river cell `u` with `downstream[u] != kNoDirection` and neighbour `q = NeighbourAt(u, downstream[u]) != kNoCell`:
```
out[u] = S[u] × clamp01(pool.transport_rate × flow_ratio[u])
```
Each cell `c` computes its new value by **gather** from `S`:
```
N[p][c] = S[c] − out[c] + Σ_{u in neighbours of c, in direction order 0..5, with downstream(u) == c} out[u]
```
(`out[c] = 0` for non-river cells.) The inflow term skips a neighbour whose own downstream neighbour is not `c`. Single hop per Season: a parcel moves one cell downstream per Season, so results do not depend on the order cells are visited. The serial outflow reduction visits river cells in **reverse `upstream_order`** (headwaters first) so double sums are bit-identical.

- **Mouth.** A river cell whose downstream neighbour `q` has role Ocean: `out[u]` is **not** added anywhere. It is the mouth outflow, ledger `nutrient.mouth_outflow` (`-out[u]`). If `q` has role Lake, `q` gathers `out[u]` like any downstream cell (it is a river-less cell, so `q`'s own `out` is 0); ledger `nutrient.transport_out` on `u` and `nutrient.transport_in` on `q`.
- A river cell with `kNoDirection` or `kNoCell` downstream (terminal land sink, or a map edge with no neighbour) holds its nutrients: `out = 0`.

**C. Flood deposition (two gather passes per pool).**

A cell `c` with `flood_weeks[c] > 0` has silt share `f[c] = clamp01(pool.flood_silt_rate × flood_weeks[c] / 13)`. Its **donors** are river cells `r != c` adjacent to `c` such that, if `c` is itself a river cell, `downstream(r) == c` (its upstream river neighbour); if `c` is not a river cell, any adjacent river cell. A cell with no donors takes nothing. The silt comes from the donors' pool, split equally among a cell's donors (`dc` donors):

1. Pass C1, per donor `r` (gather over `r`'s neighbours in direction order): `demand[r] = Σ_{c flooded, r donor of c} f[c] / dc`; `scale[r] = demand[r] > 1 ? 1 / demand[r] : 1`.
2. Pass C2, per cell: `gain[c] = Σ_{donors r, direction order} S2[r] × (f[c] / dc) × scale[r]` for a flooded cell, and `loss[r] = S2[r] × min(1, demand[r])` for a donor, where `S2` is the pool copy after pass B. `N[p][c] += gain − loss`.

A donor never gives more than it holds (`scale`), and total gain equals total loss exactly in the double sums, so flood deposition moves nutrient and never creates it. Ledger `nutrient.flood_silt` with signed delta on each side. With no hydrology `flood_weeks` is 0 and C is skipped.

### Books

Per pool and per band, `NutrientBooks` records (doubles, summed in cell-index order inside each range, ranges reduced in range order):

| Term | From ledger cause |
|---|---|
| `decayMoved` (internal), `ashIn`, `weathering`, `uptake`, `leach` | `nutrient.decay`, `.ash`, `.weathering`, `.uptake`, `.leach` |
| `transportMoved` (internal), `mouthOutflow` | `nutrient.transport_out`, `.mouth_outflow` |
| `floodSilt` (internal, nets to 0) | `nutrient.flood_silt` |
| `runImport` | `nutrient.run_import` (written by Feature 11) |
| `totalBefore`, `totalAfter` | `T = Σ pools + Σ detritus` over all cells, measured at the start and end of the **Run** |

Ledger cause ids live in the cause table Feature 3 defines; Feature 10 registers the `nutrient.*` ids it needs.

**Conservation checks (every band that runs N1; run in the test suite on every step of the long runs and, because they are cheap, computed in the sim every band and exposed as `GetLastNutrientBooks()`):**

- **N1 identity (exact GDD form).** Measured around the N1 pass only: `ΔT_N1 = weathering + ashIn − leach − mouthOutflow`.
- **Run closure.** For every pool and detritus node `n`: `Σ_cells (after − before) = Σ ledger deltas on n` (all causes, including Feature 3's returns, eating and transitions and Feature 11's `run_import`). This proves no equation changes a pool or detritus without booking it.
- **Tolerance.** `|residual| <= books_tolerance × (T_before + Σ|booked terms|)`, default `1e-6`. Justified for float32 cell arrays: one rounding per cell per sub-step is at most half an ulp, `6e-8` relative to the value. With about 6 float operations per cell per band on 6,656 cells the worst-case linear drift is `6,656 × 6 × 6e-8 ≈ 2.4e-3` relative to a mean cell value of 1, i.e. `3.6e-7` of `T`; `1e-6` leaves a 2.8x margin. Sums are in double. Hand-built grids of a few cells use the same relative tolerance, so they are far tighter in absolute terms.
- A failed check is **not** fatal: the sim sets `booksBalanced = false` and logs at Error once per band. Feature 7 maps it to health Degraded; the long-run tests fail on it.

### Null-input defaults

| Missing | N1 behaviour |
|---|---|
| Weather and Hydrology both (null arrays) | `water` from the precipitation default (Feature 4), `flow_ratio` 1.0 on the static course, `flood_weeks` 0: A, B run, C skipped |
| Pool with `transport_rate` 0, `leach_rate` 0, `flood_silt_rate` 0 | the sub-step is skipped for that pool (no ledger rows) |
| No `decay` edge for a detritus node | rejected at compile (Feature 1: every detritus decays), not an N1 case |
| No river cells | B and C skipped |

### `StepCell` and isolation

Feature 3's `StepCell(cell, band)` calls the **local pass A** for the cell (`isolate_cell` needs no neighbours). B and C are grid passes and are skipped for an isolated cell: it neither gives nor receives transport or silt, and `isolate_cell` documents that. This task edits `StepCell`.

### Public API (indicative)

```cpp
namespace Draoi::HexWorld::Ecology {
    struct PoolBooks { double decayMoved = 0, ashIn = 0, weathering = 0, uptake = 0, leach = 0,
                       transportMoved = 0, mouthOutflow = 0, floodSilt = 0, runImport = 0,
                       totalBefore = 0, totalAfter = 0; };
    struct NutrientBooks {
        Dia::Core::Containers::DynamicArray<PoolBooks> pools;      // by pool index
        double residual = 0;  bool balanced = true;                  // run closure
        double n1Residual = 0;                                       // N1 identity
    };
    class NutrientCycle {
    public:
        static void RunSeason(EcologyFields&, const CompiledFlowGraph&, const EcologyGeography&,
                              const EcologyParameters&, EcologyLedger&, Dia::ParallelExecutor::IParallelExecutor&, NutrientBooks&);
        static void StepLocal(uint32_t cell, EcologyFields&, const CompiledFlowGraph&, const EcologyParameters&, EcologyLedger&);   // pass A
        static double Total(const EcologyFields&, const CompiledFlowGraph&);                                                          // pools + detritus
    };
    // EcologySimulation addition:  const NutrientBooks& GetLastNutrientBooks() const;
}
```

## Acceptance Criteria

### Local sub-steps
- AC1. Decay moves `rate × fit` of a detritus into its pool, 1:1: pool gain equals detritus loss; a rising `water` and `temperature` raise the move through the curves; fit 0 moves nothing.
- AC2. Ash releases `ash_nutrient_fraction` into the `receives_ash` pool and clears `ash` to 0; fraction 0 gives no pool change and still clears `ash`; the unreleased share is not booked into any pool; in a two-pool graph only the pool flagged `receives_ash` gains.
- AC3. Weathering adds the pool's per-biome value on land cells only; Ocean and Lake cells gain nothing; a biome absent from the map gives 0.
- AC4. Leaching removes `N × leach_rate × water` on land cells only; it rises with `water`; an inundated cell (`water` 1.0) leaches at `leach_rate`.
- AC5. Two pools with different rates in one graph move independently (a data-only second pool, no code change).

### River transport
- AC6. On a straight 10-cell river, one Season moves `transport_rate × flow_ratio` of each cell's pool one cell downstream; the sum over the river changes only by the mouth outflow.
- AC7. At an Ocean mouth the outflow leaves the map and equals the ledger `nutrient.mouth_outflow`; at a Lake mouth the lake cell gains exactly what the mouth cell lost.
- AC8. A fork (two upstream cells into one) gathers both inflows; the result is identical with `downstream` visited in any order (shuffled `upstream_order` test).
- AC9. `flow_ratio` 0 stops transport; `flow_ratio` 1.0 with null hydrology moves at the full rate.
- AC10. A terminal river cell (no downstream) holds its pool.

### Flood deposition
- AC11. Only flooded cells gain silt; a cell with `flood_weeks` 13 and `flood_silt_rate` 0.3 takes `0.3` of its donor's pool; 6 weeks takes `0.3 × 6/13`.
- AC12. Total gain equals total loss (to double precision) in every flood case, including one donor feeding five flooded neighbours at `flood_silt_rate` 1.0 (`scale` caps the donor at its full pool).
- AC13. A flooded cell with no river neighbour takes nothing. A flooded river cell takes from its upstream neighbour only.
- AC14. With null hydrology no cell floods and pass C does nothing.

### Books and determinism
- AC15. The N1 identity `ΔT_N1 = weathering + ashIn − leach − mouthOutflow` holds on a hand-built grid with every sub-step active, within `books_tolerance`.
- AC16. Run closure holds over 40 simulated years on a small map with the shipped graph: every Season, every pool and detritus node, `balanced == true`.
- AC17. A deliberately unbooked write (test-only) makes `balanced == false` and names the node.
- AC18. Run closure holds with Feature 11's `run_import` entries present (a unit test injects a carcass write and its ledger row).
- AC19. Results are bit-identical with `SerialExecutor` and 1, 3 and 17 ranges, and with `upstream_order` reversed or shuffled.
- AC20. Pools never go negative or non-finite for any rate in range (property test over 200 random parameter sets on a small map).

### Integration
- AC21. `StepCell` runs pass A for the cell; `isolate_cell` cells skip B and C and give and take nothing.
- AC22. N1 runs once per Season boundary, after S1 and before step 8, and not on non-boundary weeks (Feature 4 call-order test extended).
- AC23. Shipped pool rates equal the GDD defaults (leach 0.02, transport 0.1, flood silt 0.3, weathering 0.005) and `ash_nutrient_fraction` 0.5.
- AC24. N1 at Large (6,656 cells, one pool, Release, serial and capped executor) is measured and reported; ballpark target 1.6 ms (10 % of the 16 ms Season budget).

## Follow-on work owned by later features (explicit)

These are **not** tasks of this feature. Each is listed in the owning feature's spec as a dependency on this one.

| ID | Owner | Work |
|---|---|---|
| FO1 | Feature 9 | Layers `ecology.nutrient.<pool>` and alias `ecology.soil_fertility` over the pool arrays Feature 2 owns; a `CellLayerGolden` row |
| FO2 | Feature 9 | Card "nutrient total with this band's books" from `GetLastNutrientBooks()`; a visible warning when `balanced` is false |
| FO3 | Feature 8 | Pool arrays are saved (they are Feature 2 fields, saved by node palette); a round-trip test that N1 continues identically after load. Books and ledger are not saved |
| FO4 | Feature 7 | Health Degraded when `balanced` is false; `EcologyWorldSummary` nutrient total from `Total()`; metric `cow.ecology.nutrient_total` |
| FO5 | Feature 12 | `SLOW_` 100-year closed-books run on the shipped graph |

## Files Touched

| File | Layer | Notes |
|---|---|---|
| `Draoi/HexWorld/DraoiHexWorldEcology/NutrientCycle.h/.cpp` | Draoi | N1 passes, books |
| `Draoi/HexWorld/DraoiHexWorldEcology/NutrientBooks.h` | Draoi | books structs, conservation check |
| `Draoi/HexWorld/DraoiHexWorldEcology/EcologyLedger.h/.cpp`, `StepCell.cpp`, `EcologySimulation.cpp` | Draoi | `nutrient.*` cause ids, `StepCell` call, scheduler N1 slot, `GetLastNutrientBooks` (Feature 3/4 files, small edits) |
| `Draoi/HexWorld/DraoiHexWorldEcology/FlowGraphCompile.cpp` | Draoi | none expected: Feature 1 validates `receives_ash`; edit only if task 1 finds the accessor or validation missing (pre-approved package file, U4) |
| `Draoi/HexWorld/DraoiHexWorldEcology/Testing/Data/ecology_parameters.schema.json` and `Cluiche/Assets/CoW/Global/Ecology/ecology_parameters.schema.json` | Draoi test data, Assets | keys `nutrient.ash_nutrient_fraction`, `nutrient.decay_water_fit`, `nutrient.decay_temperature_fit`, `nutrient.books_tolerance` if Feature 1 has not already added them |
| `Cluiche/Assets/CoW/Global/Ecology/flow_graph.json` | Assets | confirm pool `nutrient.soil` carries the four rates and `"receives_ash": true` |
| `Draoi/Tests/DraoiTests/Ecology/TestNutrientLocal.cpp`, `TestNutrientTransport.cpp`, `TestNutrientFlood.cpp`, `TestNutrientBooks.cpp` | Tests | |

Draoi edits are inside the new package, pre-approved (U4). No Dia edits.

## Binding Decisions

| ID | How it applies |
|---|---|
| PD-001, PD-004 | Pool and node ids are `StringCRC`; `DynamicArray` in public API |
| PD-011 to PD-014 | Pure package; no bus, no files |
| U3 | Per-pool rates and the per-biome `weathering` map are fields on pool records, tuned by `records reload`; no params |
| A19 | Same as U3 |
| A5 | Temperatures in the fit curves are normalised [0, 1] |
| System spec "step-outer, gather from the stable copy" | Every sub-step pass reads a stable copy; no scatter writes |
| System spec "Every modified field is clamped at the end of its step" | Pools clamped `>= 0` |

## Test Plan

`dia run googletest --layer draoi --filter="NutrientLocal*:NutrientTransport*:NutrientFlood*:NutrientBooks*" --shards 2`.

| File | ACs |
|---|---|
| `TestNutrientLocal.cpp` | 1 to 5, 21 |
| `TestNutrientTransport.cpp` | 6 to 10, 19 (transport part) |
| `TestNutrientFlood.cpp` | 11 to 14 |
| `TestNutrientBooks.cpp` | 15 to 20, 22 to 24 |

Hand-built grids and `OwnedEcologyWeekInput` null inputs (Feature 2's `Testing/EcologyTestInputs.h`); a hand-built river with a fork, a lake and an ocean mouth. AC16 uses the shipped graph on a Small map. AC22 extends Feature 4's call-order test.

## GDD differences

1. **Unit equivalence.** The GDD does not say what one unit of detritus, biomass and pool is. This spec fixes 1:1 so the books can close.
2. **Identity.** The GDD identity `Δtotal = weathering + ash + run import − leaching − mouth outflow` is exact here for N1 alone with total `T = pools + detritus`. Over a whole Run the GDD omits uptake, returns and eating; the run closure check covers them through the ledger.
3. **Ash.** `ash_nutrient_fraction` of ash enters the pool and the rest leaves the books (GDD §13.6 says only "goes to nutrient.soil"). The ash target is the pool record flag `receives_ash`, not a parameter.
4. **Transport.** One hop per Season, from a stable copy (GDD: "gathered mouth-last so order doesn't matter").
5. **Flood silt donors.** The GDD says "its upstream river cell" for any flooded cell. Donors are defined here (upstream neighbour for river cells, adjacent river cells otherwise) with a conserving cap.
6. **Lake pools** have no outlet and no weathering or leaching (GDD silent).

## Open Design Questions

1. **Ash target as a record flag (`receives_ash`).** U3 said the ash target pool stays a parameter, but a sidecar value cannot be a string; audit R1 settled it as the `receives_ash` flag on exactly one pool record, validated at compile by Feature 1. Alternatives (an enum kind with a fixed pool list, or a new string kind in DiaAttribute) were rejected: the first breaks "a new pool is a data change", the second is a Dia change.
2. **One-hop transport.** With `transport_rate` 0.1 a parcel crawls one cell per Season, so a 30-cell river takes decades to carry headwater nutrients to the sea, while a fish-run pulse upstream decays into the soil in place. If EcologyTestbed tuning shows rivers do too little, N1 can cascade within the Season (visit in `upstream_order`), at the cost of the stable-copy rule for this sub-step. Keep one hop until tuning says otherwise?
3. **Lakes accumulate forever.** A Lake cell receives mouth inflow and loses nothing but uptake and `eats`. Succession can create Lakes from flooded land, so this can concentrate fertility with no way back. Options: a `lake_outflow` rate on pool records, or accept. Accepted for now; revisit after the 100-year run.

## Status

`Approved` (2026-12-18, user, batch approval U12). Plan: `ecology-nutrient-cycle.plan.md`.
