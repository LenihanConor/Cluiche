# Plan: HydrologyTestbed Hydrology Checks (HydrologyTestbed Feature 2)

**Spec:** @docs/specs/applications/cow/systems/hydrologytestbed/hydrology-checks.md
**Status:** Not Started
**System plan:** @docs/specs/applications/cow/systems/hydrologytestbed/hydrologytestbed.plan.md (row 2)

Pure code only: a CoW check set over a weekly summary, and five Draoi shape prechecks with `PickLongestRiver`. Needs DraoiHexWorldHydrology Feature 1 and the Feature 2 water pipeline (`HydrologySimulation`, `HydrologyTerrain`, `WaterTotals`, `Passability`, `Testing/HydrologyTestGrids.h`), all built. **No row waits on Hydrology F3, F5, F6 or Bake row 6**, with one exception: the real golden file for `t10.goldens_match` is Hydrology F6's (row 24 there). The check is built here against a scripted pair of hash series, and Feature 3 wires the real golden. Nothing is committed by this session; the user commits.

## Implementation Patterns

- **Draoi side** (plain library, no modules, no logging): `Draoi/HexWorld/DraoiHexWorldSimRunner/Bake/`. The five predicates go beside the weather prechecks in a new `Bake/HydrologyPrechecks.h/.cpp`, and `PickLongestRiver` in `Bake/RiverPick.h/.cpp` (proposed split; the spec says only "next to the existing weather prechecks"). They join the single `kPrecheckTable` in `Bake/Prechecks.cpp` so `ValidateRecipe` accepts the five new ids and `RunPrecheck` dispatches them. Namespace `Draoi::HexWorld::SimRunner::Bake`; qualify other Draoi sims as `::Draoi::HexWorld::...`. Result type is the existing `PrecheckResult` (`passed`, `measured`, `threshold`, `margin`), thresholds are data in `Thresholds`.
- **Package wiring:** `DraoiHexWorldSimRunner.vcxproj` currently references `DraoiHexWorld`, `DraoiHexWorldTerrain`, `DraoiHexWorldWeather`. It needs a `DraoiHexWorldHydrology` ProjectReference and a module.md dependency (downward, Draoi to Draoi). `corridors_and_sites` uses `GuaranteeSpec.h` and `ReachabilityValidator.h` from `DraoiHexWorldTerrain` (Draoi, so no layer problem).
- **CoW side:** `Cluiche/CoW/Testbeds/HydrologyTestbed/` (`HydrologyTestbedSeries`, `HydrologyTestbedWorldInfo`, `HydrologyTestbedHelpers`, `HydrologyTestbedChecksT1`..`T10`, `HydrologyTestbedChecks`), `Testing/HydrologyScriptedSeries.h`. Namespace `CoW::HydrologyTestbed`. Tests in `Cluiche/CoW/Tests/Hydrology/` (existing folder) and `Draoi/Tests/DraoiTests/TestSimRunnerBakeHydrologyPrechecks.cpp`.
- Check types come from the runner (`CheckTypes.h`: `CheckKind`, `CheckState`, `CheckResult`, `CheckRequirements`, `CheckInputs`, `ICheck`), plus `CheckGuards.h` for `Pending`. No new state or type in Draoi. Follow the structure of `WeatherTestbedChecksT1..T9` and `TestS25Checks*.cpp` (registry-driven pass and fail series harness).
- The series reaches checks as run data: `IWorldSimTrace::RunData(kHydrologySimKind)` with the pattern in `Adapters/Weather/WeatherRunData.h`. The kind constant and `IHydrologyWeekObserver` are Feature 3's; this feature defines the series type and reads it through a small `GetSeries(const CheckInputs&)` that Feature 3 binds to the real run data. Tests feed it scripted series.
- **Spec naming note:** the spec says `isCrossing`; the real `HydrologyTerrain` member is `isProtected` (renamed by Hydrology F2 task 0b). Use the real name, keep the check ids from the spec.
- Hand-built grids: `Draoi/HexWorld/DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h`. Scoped runs: `dia run googletest --layer cow --filter="HydrologyTestbed*" --shards 2` and `--layer draoi --filter="SimRunnerBake*"`. Doubles summed in ascending cell order for bit-reproducibility.
- TDD: every GREEN row states its RED. Batch the pass and fail series of one test's checks into one row.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | **Scaffold.** Create the empty file pairs and test files listed above; `dia docs vcxproj-add` each to `CoW`, `CoWTests`, `DraoiHexWorldSimRunner`, `DraoiTests`; add `Testing/` entries | Build compiles with empty files | Not Started | haiku | Do not add the SimRunner to Hydrology reference yet (row 1) |
| 1 | **Read-only header confirmation and package wiring.** Confirm the real signatures: `HydrologyTerrain` (`isRiver`, `isProtected`, basin table, `MIN_BASIN_CELLS`, `glacierEligible` rule), `HydrologySimulation` committed fields, `WaterTotals` in `WaterInput.h`, `Passability`, `kMaxBasins` (not found in the tree yet, so define a local constant if absent), `CheckGuards.h`, how `PrecheckResult` and `Thresholds` are laid out. Add the SimRunner ProjectReference to `DraoiHexWorldHydrology` and the module.md dependency; `dia check deps`, `dia check arch` | Notes list every signature that differs from the spec; deps and arch clean | Not Started | sonnet | Record `isCrossing` vs `isProtected`. If `kMaxBasins` is missing, record the constant chosen. Escalate if a Dia edit appears needed |
| 2 | **RED then GREEN: `PickLongestRiver(const HydrologyTerrain&)`**: longest head-to-sea or head-to-basin path, head = elevation >= 0.6 farthest upstream, ties to lowest head index, none when no river | AC 1 (longest of several, tie to lowest index, none) | Not Started | sonnet | RED = missing header. Hand-built grids with 2-3 rivers and a tie |
| 3 | **RED then GREEN: prechecks `long_river`, `river_crossing`, `cold_high_cells`** with thresholds as data, in `kPrecheckTable`; `ValidateRecipe` accepts the ids | AC 5 (`long_river` 19 fails and 20 passes; `river_crossing` 5 fails and 6 passes; `cold_high_cells` 19 fails and 20 passes; each names itself with measured and margin) | Not Started | sonnet | Thresholds: 20 cells at elevation >= 0.6; crossing upstream path 6; 20 `glacierEligible`-able cells under the cold phase. Pass and fail grid for each |
| 4 | **RED then GREEN: prechecks `dry_and_lake_basin` and `corridors_and_sites`.** A lakes-only world fails the first with the basin-table message; the second evaluates World Generation's three guarantees on the unflooded world through `GuaranteeSpec` | AC 5 (lakes-only fails `dry_and_lake_basin` with the basin-table message; a world with both basin kinds passes; `corridors_and_sites` passes and fails on hand-built worlds) | Not Started | sonnet | Hand-built unit tests only. Running this on real worlds needs World Generation amendment 8 (basin table, bed elevation); that is a real-world step, not a unit-test one (see Feature 3) |
| 5 | **Result types: `HydrologyTestbedWorldInfo`, `HydrologyTestbedWeekSummary`, `HydrologyTestbedSeries`, `Testing/HydrologyScriptedSeries.h`** (per-week scripted builder: set, ramp, plateau, spike) and its own builder tests. Also the registry-driven harness and meta test (every registered id has a pass series and a fail series; registry empty at this point so the meta test is RED until row 15 registers) | AC 9 (harness and meta test in place), AC 14 (determinism sweep skeleton) | Not Started | sonnet | Mirrors `WeatherScriptedTrace.h` and `TestS25Checks.cpp`. Series carries the preset schedule (melt end, cold end, dry-decade start) in `WorldInfo` |
| 6 | **RED then GREEN: helpers `FindPeakWeek`, `FloodLag`** (`Wh`, `Wm`, `k`, attenuation ratio) | AC 2 (finds Wh, Wm, k; first maximum on a plateau; k = 0 when peaks coincide) | Not Started | sonnet | |
| 7 | **RED then GREEN: `CounterModel` and the balance accumulator.** Five counter rules replayed over a series, frozen weeks neither count nor reset `lowFlowWeeks` (CH-A5-02); balance accumulator in `double` in week order | AC 3 (five rules, frozen run), AC 4 (equals a reference double loop bit for bit) | Not Started | sonnet | Counter rules come from the real Hydrology F2 code (read in row 1); do not invent them |
| 8 | **RED then GREEN: `SummariseWeek` and `layerHash`.** Pure; the only place that reads hydrology state for checks; no pointers into the simulation | AC 6 (matches a reference computation for every field; two calls give identical bytes; no pointers), AC 7 (one ULP in one cell of any of the eight base layers changes `layerHash`; unchanged otherwise) | Not Started | sonnet | Hand-built `HydrologySimulation` from `HydrologyTestGrids.h`. Aggregates in ascending cell order. Worst crossing passability over `isProtected` crossing cells |
| 9 | **RED then GREEN: run-data lookup and guards.** `GetSeries(CheckInputs)`; null run data gives `InvalidWorld` with the reason; missing weeks give `Pending` with "needs weeks A..B, have N"; a world missing what a check needs gives `InvalidWorld` | AC 8, AC 10 | Not Started | sonnet | Uses `CheckGuards.h` (`EvaluateWithGuards`) as the weather checks do |
| 10 | **RED then GREEN: Test 1 checks** `t1.flood_not_early`, `attenuation`, `flood_appears_and_clears`, `sea_balance` (Hard); `lag_weeks`, `flood_is_local`, `attenuation_ratio`, `peak_flooded_cells` (Default) | AC 9 (T1 ids), AC 11 (`k = 2` is a MagnitudeMiss with the "goes to the user" text; `k = 5` passes) | Not Started | sonnet | `reopenSection` A5 §7 / §9 per the table. `t1.lag_weeks` text: "goes to the user: `RELEASE_MIN` / `RELEASE_SLOPE` or a DraoiHexWorldHydrology Feature 2 change" |
| 11 | **RED then GREEN: Test 2 checks** `t2.dry_year_falls`, `recovers_with_rain`, `flow_survives` (> 0.5), `low_flow_counter_climbs`, `frozen_weeks_neutral`, `surviving_fraction` (>= 0.80) | AC 9 (T2 ids), AC 12 (`flow_survives` passes at 51%, fails at 50%; `frozen_weeks_neutral` fails a series where a frozen week resets the counter) | Not Started | sonnet | 13-week windows as in the table; these are first-guess definitions (spec ODQ 1) |
| 12 | **RED then GREEN: Test 3 checks** `t3.dry_basin_rises`, `inundation_reaches_lake_threshold` (through an `ILakeThreshold` seam, default 104), `basins_fall_in_dry_decade`, `lakebed_exposed`, `wet_flow_gt_dry_flow`, `flow_ratio`, `wet_years_to_lake` | AC 9 (T3 ids), AC 13 (a test sets `ILakeThreshold` to 52 and the check follows it), AC 10 (no basin table gives `InvalidWorld`) | Not Started | sonnet | `ILakeThreshold` is feature-local until DraoiHexWorldEcologySuccession exists |
| 13 | **RED then GREEN: Test 4 checks** `t4.river_frozen`, `lake_frozen`, `glacier_nondecreasing_cold`, `glacier_present_after_onset`, `lake_lower_at_cold_end`, `glacier_falls_warming`, `great_thaw`, three Defaults, and the Coupled `t4c.*` mirror | AC 9 (T4 and `t4c` ids) | Not Started | sonnet | `t4c.*` is registered only for Coupled (row 17). Reads `glacier.onset_years` from `WorldInfo` |
| 14 | **RED then GREEN: Tests 5, 6, 7 checks.** T5: `weekly_balance` (<= 1e-4 x max(in,out,1), names the first breach week), `cumulative_balance`, `worst_weekly_error`. T6: `no_protected_deep`, `validator_unchanged` (year-end reachability findings equal the unflooded world's; Deep counts as water, Frozen as passable), `lakes_only_safe`, `t6c.*`. T7: `flood_occurs`, `crossing_never_deep`, `crossing_reached`, `floods_clear` | AC 9 (T5, T6, T7 ids) | Not Started | sonnet | T6 reads the `ReachabilityValidator` findings type as data (from `DraoiHexWorldTerrain`); the series carries per-year findings. `t7.crossing_reached` is the vacuous-pass guard |
| 15 | **RED then GREEN: Tests 8, 9, 10 checks.** T8 (Coupled): `wet_year_more_flow`, `mouth_after_melt`, `handoff_lossless`. T9: five counter checks against `CounterModel`. T10: `ranges_identical`, `goldens_match` (against a supplied golden hash list), `t10c.deferred_equals_sync` | AC 9 (T8, T9, T10 ids) | Not Started | sonnet | `ranges_identical` and `deferred_equals_sync` use `needsComparison`. The real golden file is Hydrology F6 row 24; wire it in Feature 3. Test the check against a scripted golden list here |
| 16 | **RED then GREEN: `RegisterChecks(registry, mode)`** in `HydrologyTestbedChecks.h/.cpp`; Scripted registers every non-Coupled id once and no Coupled id; Coupled registers the Coupled ids. A test compares both lists with the spec table; the meta test from row 5 now goes green | AC 15, AC 9 (registry-driven: every id has pass and fail series; fails if one is missing) | Not Started | sonnet | Kind, requirements and `reopenSection` set per id. Sweep: every check evaluated twice gives bit-identical `measured` (AC 14) |
| 17 | **RED then GREEN: baseline keying and bands.** Confirm whether `BaselineStore` keys by preset (Feature 3 ODQ 2); if not, fold the preset into the world key (`coast_range/melt_pulse`). Count-valued checks: +1 passes on a baseline of 5, +2 misses, band ±10 at 100; other magnitudes ±10% or ±0.01 under 0.1; no entry judged against the GDD default and recorded-only magnitudes `Pass` with "unrecorded" | AC 16, AC 14 | Not Started | sonnet | No change to the runner. The shipped empty `baseline.json` is created by Feature 1 row 17 |
| 18 | **Exhaustive test pass: gap audit.** Map every AC 1-16 and every id in the table to a test; edge pass: 0-week and 1-week series, all-NaN series (Hard `Fail` "non-finite data", Default `MagnitudeMiss`, as WeatherTestbed), empty basin list, no river, week index boundaries, plateau peaks, maximum-size series (1,300 weeks). No mutation checks | Gap list in Notes; every AC mapped | Not Started | sonnet | Say per gap: fix now, promote, or drop |
| 19 | **Observation Opportunity Scan** over touched files across the five pillars | Scan result in Notes (expected: nothing; the code is pure) | Not Started | haiku | Draoi prechecks stay log-free by package rule |
| 20 | **Scoped verification.** `dia run googletest --layer cow --filter="HydrologyTestbed*" --shards 2`; `dia run googletest --layer draoi --filter="SimRunnerBake*" --shards 2`; `dia check deps`; `dia check arch`; `dia check sln-sync`; `dia docs precommit` | Pass or fail, failing names only | Not Started | haiku | No full suite, Release or SLOW_ here |
| 21 | **Feature close-out.** `dia docs plan` rows to Done. `dia docs spec-done` waits for the system close-out | Rows 0-20 Done | Not Started | haiku | |

## AC coverage

| AC | Row(s) |
|---|---|
| 1 | 2 |
| 2 | 6 |
| 3 | 7 |
| 4 | 7 |
| 5 | 3, 4 |
| 6 | 8 |
| 7 | 8 |
| 8 | 9 |
| 9 | 5, 10-16 |
| 10 | 9, 12 |
| 11 | 10 |
| 12 | 11 |
| 13 | 12 |
| 14 | 5, 16, 17 |
| 15 | 16 |
| 16 | 17 |

## Speed-ups applied

- One row per test (10-15), each batching its pass and fail series, not one row per check.
- Draoi and CoW rows are independent after row 1, so rows 2-4 can run in parallel with 5-9.
- Registry harness first (row 5) so every later check row only adds series and ids.
- Iterate with `--filter="HydrologyTestbedChecksT<N>*"`; the wider filter runs once in row 20.

## Open items

- Spec ODQ 1 (hard checks may not survive real output): settled by Feature 3's first SLOW run, not here.
