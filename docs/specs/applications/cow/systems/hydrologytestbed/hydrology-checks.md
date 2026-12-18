# Feature Spec: HydrologyTestbed Hydrology Checks

**Parent:** @docs/specs/applications/cow/systems/hydrologytestbed/hydrologytestbed.md (Feature 2)  
**Status:** Approved (2026-12-14, user; rewritten the same day)  
**Design source:** `S2.6_RiversFloods.md` AD-04, AD-05, AD-09, §5 (Tests 1–10), §6  
**Pattern source:** @docs/specs/applications/cow/systems/weathertestbed/weather-checks.md  
**Depends on:**
- DraoiHexWorldHydrology Feature 1 (`HydrologySimulation` state, `HydrologyTerrain`, basin table, `Passability`) and its `Testing/HydrologyTestGrids.h`.
- DraoiHexWorldSimRunner's check types and `BaselineStore` (built).
- World Generation's `ReachabilityValidator` findings type (Test 6, as data).

**Consumed by:** Feature 3 (the run table feeds and evaluates the checks), Feature 4 (scenarios name checks), and the test-world tool (the prechecks).

**Rewritten 2026-12-14.** This version replaces the 2026-11-24 design and its 2026-12-04 tool-tier amendment. Superseded designs are under Resolved Design Decisions; earlier text is in git history.

## Summary

The ten GDD tests as **pure, named checks** over a compact **weekly summary series** of DraoiHexWorldHydrology's committed state. This feature also covers the helpers the checks share, and five shape prechecks that go into the Draoi runner's bake step.

A check reads the summary from the runner trace's run data and returns the runner's `CheckResult`. It never touches a module, a bus or a clock. Everything is TDD-able on scripted series and hand-built hydrology grids with known answers.

## Goals

1. Every GDD hard check and default magnitude is one named check with a stable id, kind, threshold and the DraoiHexWorldHydrology TechSpec section to reopen on a hard fail.
2. Checks are pure and deterministic: the same series gives the same `measured`, double for double.
3. A check that lacks the weeks it needs reports `Pending`, never a false pass or fail.
4. A default magnitude is judged against the GDD default until a baseline exists, then against the baseline within ±10% (cell counts: ±10% or ±1 cell, whichever is larger). A miss is a `MagnitudeMiss`, not a fail.
5. Test 1's lag and Test 2's "most rivers" are settled with explicit numbers, so a first-run surprise goes to the user rather than becoming a false reopen (CH-HydrologyTestbed-03).

## Non-Goals

- Running DraoiHexWorldHydrology, the adapter, the run table and the SLOW tests (Feature 3).
- Scenario files and the walkthrough (Feature 4).
- Equation correctness (DraoiHexWorldHydrology's own tests).

## Design

### Result model: the runner's types

The checks use `Draoi::HexWorld::SimRunner`'s `CheckKind` (`Hard`, `Default`), `CheckState` (`Pass`, `Fail`, `MagnitudeMiss`, `Pending`, `InvalidWorld`), `CheckResult`, `CheckRequirements` (`minWeeks`, `firstWeek`, `needsComparison`), `CheckInputs` and `ICheck`. They add **no new state or type to Draoi**.

- **`InvalidWorld`** means the world lacks what a check needs, for example no basin table for Test 3. That's a content problem, not a hydrology fail.
- **`Pending`** carries its reason in `detail` (`needs weeks 1..572, have 60`).
- **Coupled checks** (Test 8 and the `t4c`, `t6c`, `t10c` variants) are registered only when `RegisterChecks` is called for Coupled mode. The Scripted registry never holds them.

### The series (what checks read)

The checks span decades (Test 3 about 570 weeks, Test 4 over 1,000, Tests 5 and 6 1,300), so recording full fields for every week isn't affordable. A check reads a **weekly summary**:

```cpp
struct HydrologyTestbedWeekSummary {             // one per applied week, ~0.5 KB
    uint32_t week;                               // 1-based, as the runner's trace
    WaterTotals totals;                          // by store, in, seaOut, evap, error
    float headFlow, mouthFlow;                   // longest river (PickLongestRiver), committed riverFlow
    float meanRiverFlow;
    uint32_t riverCellsFlowing, riverCells, floodedCells;
    float glacierMass;                           // over glacierEligible cells
    uint32_t frozenRiverCells, frozenLakeBasins;
    FixedArray<float, kMaxBasins> basinLevel;
    FixedArray<uint16_t, kMaxBasins> basinInundatedWeeksMax;
    uint32_t maxExposedWeeks, maxLowFlowWeeks, maxGlacierWeeks, maxGlacierFreeWeeks;
    Passability crossingWorst;                   // worst over isCrossing cells
    uint32_t protectedDeepCells;                 // crossing + corridor-site cells that are Deep
    uint64_t layerHash;                          // hash of the eight base layers (Test 10)
};
struct HydrologyTestbedSeries { DynamicArray<HydrologyTestbedWeekSummary> weeks; HydrologyTestbedWorldInfo world; };
```

- **`SummariseWeek(const HydrologySimulation&, const HydrologyTestbedWorldInfo&, HydrologyTestbedWeekSummary&)`** is pure, and it is the **only** place that reads hydrology state for checks. Feature 3's adapter calls it through a summariser hook every week. The series ends up in the trace's run data (`IWorldSimTrace::RunData(kHydrologySimKind)`), and checks fetch it from there.
- **Run data missing.** If the run data is null (a misconfigured run), every check returns `InvalidWorld` with the reason.
- **`HydrologyTestbedWorldInfo`** holds:
  - the river pick (head, mouth, path);
  - the dry and lake basin ids;
  - the crossing and its upstream set;
  - the protected cells;
  - the **preset schedule** (phase boundaries in weeks: melt end, cold end, dry-decade start), which comes from the preset data, never from simulation state.
- **`Testing/HydrologyScriptedSeries.h`** lets a test state per-week values directly.

### Helpers (pure)

- **River pick.** `PickLongestRiver(const HydrologyTerrain&)` returns the head-to-sea or head-to-basin path with the most cells. The head is the cell with elevation ≥ 0.6 farthest upstream, and ties go to the lowest head index.
- **Flood lag.** `FindPeakWeek` gives the first maximum in a range. `FloodLag` gives `Wh`, `Wm` and `k = Wm − Wh`. The attenuation ratio is `mouthPeak / headPeak`.
- **Counter model.** `CounterModel` replays DraoiHexWorldHydrology's five counter rules over the series:
  - each counter rises by one per qualifying week and resets on its documented condition;
  - frozen weeks neither count nor reset `low_flow_weeks` (CH-A5-02).
- **Balance accumulator.** Weekly relative error `|error| / max(in, out, 1)` and cumulative drift over throughput, accumulated as `double` in week order.
- **Aggregates** are `double`, summed in ascending cell order, so results are bit-reproducible.

### Shape prechecks (Draoi, `Bake/Prechecks`)

The user confirmed this Draoi addition on 2026-12-14. These are five pure predicates over `HydrologyTerrain` and World Generation world data, next to the existing weather prechecks. They return the existing `PrecheckResult` (`passed`, `measured`, `threshold`, `margin`), and their thresholds are data. The test-world tool (`cow.world.testworld.bake`) runs them. Nothing runs them at load.

| Id | Passes when |
|---|---|
| `long_river` | a river path of 20 or more cells from elevation ≥ 0.6 to the sea or a basin |
| `river_crossing` | an `isCrossing` river cell with an upstream path of 6 or more cells |
| `dry_and_lake_basin` | one non-lake and one lake basin, both ≥ `MIN_BASIN_CELLS` (a lakes-only world fails, saying it needs a basin table) |
| `cold_high_cells` | 20 or more cells that DraoiHexWorldHydrology can mark `glacierEligible` under the cold phase |
| `corridors_and_sites` | World Generation's three guarantees hold on the unflooded world |

`PickLongestRiver` is shared by the long-river precheck and the summary, so it lives with the prechecks in Draoi. The CoW checks call it.

### The ten tests as checks

Weeks follow the runner's trace. `W` is the preset's schedule.

| Test | Id (prefix `hydrologytestbed.`) | Kind | Definition | Reopen |
|---|---|---|---|---|
| 1 | `t1.flood_not_early` | Hard | `Wm ≥ Wh` | A5 §7 |
| 1 | `t1.attenuation` | Hard | mouth peak flow < head peak flow | A5 §7 |
| 1 | `t1.flood_appears_and_clears` | Hard | `floodedCells > 0` in some week of the pulse, and 0 from `recovery_clear_weeks` after the last melt week on | A5 §9 |
| 1 | `t1.sea_balance` | Hard | cumulative `seaOut` equals cumulative input within 1e-3 once the tail has drained | A5 §7 |
| 1 | `t1.lag_weeks` | Default | `k` in 3–10. A `k < 3` is a `MagnitudeMiss` whose detail says "goes to the user: `RELEASE_MIN` / `RELEASE_SLOPE` or a DraoiHexWorldHydrology Feature 2 change" | |
| 1 | `t1.flood_is_local` | Default | peak `floodedCells` ≤ 5% of land cells: a modest flood, not a map-drowning one (user, 2026-12-14) | |
| 1 | `t1.attenuation_ratio`, `t1.peak_flooded_cells` | Default | recorded on the first run | |
| 2 | `t2.dry_year_falls` | Hard | mean river flow, weeks 40–52 of the dry year < the year before's mean | A5 §5, §7 |
| 2 | `t2.recovers_with_rain` | Hard | mean flow in the final 13 weeks after rain returns > that at the end of the dry year | A5 §5 |
| 2 | `t2.flow_survives` | Hard | at the end of the dry year `riverCellsFlowing / riverCells` **> 0.5** ("most", decided here) | A5 §5, §7 |
| 2 | `t2.low_flow_counter_climbs` | Hard | in the dry decade some river cell's `lowFlowWeeks` reaches ≥ 1 | A5 §5 |
| 2 | `t2.frozen_weeks_neutral` | Hard | in the cold-winter run the counter is unchanged across frozen weeks (CH-A5-02) | A5 §5 |
| 2 | `t2.surviving_fraction` | Default | ≥ 0.80 | |
| 3 | `t3.dry_basin_rises` | Hard | the dry basin's level in the wet years exceeds its lowest bed | A5 §8 |
| 3 | `t3.inundation_reaches_lake_threshold` | Hard | the dry basin's `inundatedWeeks` reaches the Lake threshold, read through an `ILakeThreshold` seam (104 until DraoiHexWorldEcologySuccession exists) | A5 §8 |
| 3 | `t3.basins_fall_in_dry_decade` | Hard | every basin's level at the end of the decade < at its start | A5 §8 |
| 3 | `t3.lakebed_exposed` | Hard | `maxExposedWeeks > 0` at some week | A5 §8 |
| 3 | `t3.wet_flow_gt_dry_flow` | Hard | mean mouth flow in the wet years > dry-decade mean | A5 §8 |
| 3 | `t3.flow_ratio`, `t3.wet_years_to_lake` | Default | recorded | |
| 4 | `t4.river_frozen`, `t4.lake_frozen` | Hard | some river cells / lake basins are `Frozen` in the cold phase | A5 §10 |
| 4 | `t4.glacier_nondecreasing_cold` | Hard | year-end `glacierMass` during the cold ≥ the previous year's | A5 §10, A4 §11.3 |
| 4 | `t4.glacier_present_after_onset` | Hard | `glacierMass > 0` after `glacier.onset_years + 1` years | A5 §10 |
| 4 | `t4.lake_lower_at_cold_end` | Hard | at least one lake lower at the end of the cold than at its start | A5 §8, §10 |
| 4 | `t4.glacier_falls_warming` | Hard | `glacierMass` falls at every year end once warming starts, until it reaches 0 | A5 §10 |
| 4 | `t4.great_thaw` | Hard | mean mouth flow in the first warming year > in the last cold year | A5 §10 |
| 4 | `t4.years_to_clear`, `t4.melt_flow_ratio`, `t4.peak_glacier_mass` | Default | years to clear about 10; the others recorded | |
| 4 | `t4c.*` | Hard, **Coupled** | the same checks on the Coupled `ice_age_40y` run | A5 §10 |
| 5 | `t5.weekly_balance` | Hard | every week `\|error\| ≤ 1e-4 × max(in, out, 1)`; the detail names the first breach week | A5 §2 |
| 5 | `t5.cumulative_balance` | Hard | `\|Σ error\| < 1e-3 × Σ throughput` | A5 §2 |
| 5 | `t5.worst_weekly_error` | Default | recorded | |
| 6 | `t6.no_protected_deep` | Hard | `protectedDeepCells == 0` every week | A5 §14 |
| 6 | `t6.validator_unchanged` | Hard | year-end reachability findings equal the unflooded world's (`Deep` counts as water, `Frozen` as passable) | A5 §14, EC-15..19 |
| 6 | `t6.lakes_only_safe` | Hard | on a lakes-only world no protected cell is ever `Deep` | A5 §14 |
| 6 | `t6c.*` | Hard, **Coupled** | the Coupled reach run | A5 §14 |
| 7 | `t7.flood_occurs` | Hard | `floodedCells > 0` in an extreme-rain week | A5 §9 |
| 7 | `t7.crossing_never_deep` | Hard | `crossingWorst != Deep` every week | A5 §9, §14 |
| 7 | `t7.crossing_reached` | Hard | `crossingWorst != Dry` in at least one week (the guard against a vacuous pass) | A5 §9 |
| 7 | `t7.floods_clear` | Hard | every flood flag clears `recovery_clear_weeks` after the rain | A5 §9 |
| 8 | `t8.wet_year_more_flow` | Hard, **Coupled** | the wettest year's mean mouth flow > the driest's | A4 §18 / A5 §6 |
| 8 | `t8.mouth_after_melt` | Hard, **Coupled** | the mouth peak comes after the mountain `waterToGround` peak | A4 §18 / A5 §6 |
| 8 | `t8.handoff_lossless` | Hard, **Coupled** | hydrology's input equals weather's published `waterToGround` every week | A5 §6 |
| 9 | `t9.inundated`, `t9.exposed`, `t9.low_flow`, `t9.glacier`, `t9.glacier_free` | Hard | the reported counter equals the `CounterModel` replay every week | A5 §12 |
| 10 | `t10.ranges_identical` | Hard | `layerHash` equal every week between the reference run and each of ranges 1, 2, 7, 16 and serial (`needsComparison`) | iteration / routing order |
| 10 | `t10.goldens_match` | Hard | week-52 `layerHash` of each preset × seed 1–3 equals DraoiHexWorldHydrology Feature 6's golden file | iteration order |
| 10 | `t10c.deferred_equals_sync` | Hard, **Coupled** | 104 Coupled weeks identical in both World Step modes (`needsComparison`) | |

**"Would trigger" readouts** for DraoiHexWorldEcologySuccession's thresholds (104 / 52 / 26 / 260 weeks) aren't checks. They are values in the report detail, and the card shows them once DraoiHexWorldEcologySuccession exposes a stats struct.

### Baseline

This uses the runner's `BaselineStore` (envelope `draoi.simrunner_baseline`), keyed by world **and preset**. The file is `Cluiche/Assets/CoW/Stages/HydrologyTestbed/baseline.json`, committed.
- **Count-valued checks** (`t1.peak_flooded_cells`) compare within ±10% or ±1, whichever is larger.
- **Other magnitudes** compare within ±10% relative, or ±0.01 absolute when the baseline is under 0.1.
- **No entry:** a check is judged against the GDD default. A recorded-only magnitude is `Pass`, with the detail "unrecorded".
- **Recording** is the runner's explicit, reviewed flag and never overwrites without force.

If the store can't key by preset, Feature 3 folds the preset into the world key (`coast_range/melt_pulse`). The store doesn't change.

## Public API

New, in `Cluiche/CoW/Testbeds/HydrologyTestbed/`:
- `HydrologyTestbedSeries.h/.cpp` (`HydrologyTestbedWeekSummary`, `SummariseWeek`, `HydrologyTestbedSeries`)
- `HydrologyTestbedWorldInfo.h`
- `HydrologyTestbedHelpers.h/.cpp`
- `HydrologyTestbedChecksT1`…`T10.h/.cpp`
- `HydrologyTestbedChecks.h/.cpp` (`RegisterChecks(registry, mode)`)
- `Testing/HydrologyScriptedSeries.h`

New in Draoi (`Bake/`): the five predicates, `PickLongestRiver`, and their thresholds.

## Acceptance Criteria

### Helpers and prechecks
1. `PickLongestRiver` returns the longest path on a hand-built grid with several rivers, breaks ties to the lowest head index, and returns none when there's no river.
2. `FloodLag` finds `Wh`, `Wm` and `k` on scripted series, takes the first maximum on a plateau, and gives `k = 0` when the peaks coincide.
3. `CounterModel` reproduces the five counter rules, including a frozen run that neither counts nor resets `lowFlowWeeks`.
4. The balance accumulator equals a reference `double` loop bit for bit.
5. Each precheck passes on a grid that has the feature and fails (naming itself) on one that lacks it, with measured value and margin:
   - `long_river` fails at 19 cells and passes at 20.
   - `river_crossing` fails at 5 and passes at 6.
   - `cold_high_cells` fails at 19 and passes at 20.
   - A lakes-only world fails `dry_and_lake_basin` with the basin-table message.

### Series
6. `SummariseWeek` on a hand-built simulation matches a reference computation for every field. Two calls give identical bytes, and the summary holds no pointers into the simulation.
7. `layerHash` changes when any of the eight base layers changes by one ULP in one cell, and is unchanged otherwise.
8. A check given a trace with no hydrology run data returns `InvalidWorld` with the reason.

### Checks: one pass case and one fail case each
9. For **every id** in the table, a scripted series that satisfies it gives `Pass` and one that violates it gives `Fail` (Hard) or `MagnitudeMiss` (Default), with `measured` and `detail` set. A Hard `Fail` carries its `reopenSection`. A registry-driven test fails if an id has no pass series and fail series.
10. A world missing what a check needs gives `InvalidWorld`, and too few weeks gives `Pending` with the reason.
11. `t1.lag_weeks` is a `MagnitudeMiss` for `k = 2` with the "goes to the user" text, and `Pass` for `k = 5`.
12. `t2.flow_survives` passes at 51% and fails at 50%. `t2.frozen_weeks_neutral` fails a series where a frozen week resets the counter.
13. `t3.inundation_reaches_lake_threshold` follows `ILakeThreshold` (a test sets it to 52).
14. Evaluating any check twice gives bit-identical `measured`.

### Registry and baseline
15. `RegisterChecks(registry, Scripted)` registers every non-Coupled id exactly once, and no Coupled id. `RegisterChecks(registry, Coupled)` registers the Coupled ids. A test compares both lists with this table.
16. A count-valued check passes at +1 cell on a baseline of 5 and misses at +2. At a baseline of 100 the band is ±10.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| AD-002 | Four-tier dependency model | Checks are feature-local; types and baseline come from the Draoi runner |
| PD-004 | No STL in public APIs | Summary and checks use Dia containers and fixed strings |
| PD-012 | No modules in Draoi | Prechecks and `PickLongestRiver` are plain Draoi code |
| GDD AD-04 / AD-05 | Directions hard, numbers default; checks numeric and scripted | Hard vs Default, baseline, pure checks |
| CH-HydrologyTestbed-03 | A lag miss goes to the user | `t1.lag_weeks` is Default, with the user-decision text |

## Test Plan

Pure GoogleTests only, with scripted series and hand-built grids (`--layer cow` for the checks, `--layer draoi` for the prechecks). TDD order: helpers, prechecks, summary, Tests 1 to 10, registry, baseline keying. Use scoped `--filter` while iterating and one full run at the end. The gap audit is the last plan task. Observation scan: nothing expected, since the code is pure.

## Open Design Questions

1. **Will the hard checks survive real output?** Several definitions are first guesses: the 13-week windows in Test 2, "most" as more than half, and the `recovery_clear_weeks` tail. Feature 3's first real run is the experiment. A hard fail there is a finding about the definition **or** about DraoiHexWorldHydrology, and the report shows the measured values so you can tell which.
2. **The summary limits what a check can see.** If a failing check needs a cell-level look, re-run live with the layers on, or ask Feature 3 for a short full-layer run. Adding a field is a summary change plus tests, not a rewrite.

## Resolved Design Decisions

1. **The runner's types, no `CoupledOnly`** (2026-12-14). *Replaced:* HydrologyTestbed's own `CheckKind`/`CheckState`/`CheckResult` with a sixth `CoupledOnly` state. *Why:* WeatherTestbed's types moved into the Draoi runner, and mode-aware registration does the same job without a new state.
2. **The series is runner run data** (2026-12-14). *Replaced:* an `IHydrologySeries` interface read outside the runner. *Why:* the checks stay on the shared runner (`CheckInputs`) while long runs stay small.
3. **Prechecks move to Draoi `Bake/`** (2026-12-14, user confirmed). *Replaced:* CoW `HydrologyTestbedPrechecks` called on world load (2026-11-24), then at bake time (2026-12-04). *Why:* the same home and result type as the weather prechecks.
4. **The baseline is the runner's store** (2026-12-14). *Replaced:* a CoW `BaselineStore` with envelope `cow.hydrology_testbed_baseline`.
5. **No live evaluation** (PD-015, 2026-12-04). *Replaced:* live check lines over a live series and the live-vs-headless check equality. Equality of the summaries themselves is Feature 3's test.

## Status

**Status:** `Approved` (2026-12-14, user). Rewritten the same day from the 2026-11-24 design. No code. Plan: hydrology-checks.plan.md. Next: implement (see the plan for the build order).
