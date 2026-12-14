# Feature Spec: WeatherTestbed Weather Checks

**Parent:** @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.md (Feature 2)
**Status:** Done (2026-12-06)
**Consolidated 2026-12-14.** Folds in: the gap-pass amendments of 2026-11-16 (items 1-7), amendments 8 and 9 (2026-12-06), the tool-tier amendment (2026-12-04, PD-015), the 2026-11-17 GDD alignment (CHANGE-048) and the Test 3 and Test 1 changes of 2026-12-11. Earlier text is in git history. The superseded designs are listed under Resolved Design Decisions.
**Design source:** `DesignDocs/COW/Output Docs/GDD/10_PrototypeStrategy/S2.5_WeatherPatterns.md` §4 (AD-06 to AD-09), §5 (Tests 1-9), §6 (pass/fail)
**Depends on:** DraoiHexWorldWeather Feature 1 (`WeatherFields`, `WeatherTerrain`); the pure `DroughtDetector` and `StormDetector` in `Cluiche/CoW/World/Weather/Debug/` (namespace `CoW::Weather`); DiaCore's `HexTopology` for distance; GameSpeedController's calendar (an agreement test only); DraoiHexWorldSimRunner, which owns the result types, the check guard, the registry and the baseline store.
**Consumed by:** the headless verdict (Feature 3, `SLOW_WeatherTestbedVerdict`), which runs every check over a recorded trace.

## Summary

The nine GDD tests as **pure, named checks** over a trace of DraoiHexWorldWeather's committed state, plus the helpers they share. A check takes a trace and returns a typed result; it never touches a module, a bus or a clock. The checks are evaluated by the `SLOW_` GoogleTest over the shared runner, not shown as live check lines. Everything is TDD-able on **scripted traces** over hand-built hex terrain with known answers. See @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.md ("Checks", "Verdict") for the rationale; this spec is authoritative for the exact check ids.

## Goals

1. Every GDD hard check and default magnitude is one named check with a stable id, kind, threshold and the DraoiHexWorldWeather TechSpec section to reopen on a hard fail.
2. Checks are pure and deterministic: the same trace gives the same result and the same `measured` double-for-double.
3. A check that lacks the data it needs reports **Pending**, never a false pass or fail.
4. A default magnitude is compared to the GDD default until a baseline exists, then to the baseline within ±10% relative; a miss is a **MagnitudeMiss**, not a fail.
5. Test 7's and Test 3's definitions are settled here with explicit numbers.

## Non-Goals

- Running DraoiHexWorldWeather, trace recording, the report and performance checks (Feature 3).
- Scenario files and walkthroughs (Feature 4).
- Graphs (Feature 5), world selection and prechecks (bake time, HexWorldTestWorlds).
- Equation correctness (DraoiHexWorldWeather's GoogleTests).

## Design

### Result model

The result types are the runner's, in `Draoi/HexWorld/DraoiHexWorldSimRunner/CheckTypes.h` (namespace `Draoi::HexWorld::SimRunner`). CoW defines none of them.

```cpp
enum class CheckKind  : uint8_t { Hard, Default };
enum class CheckState : uint8_t { Pass, Fail, MagnitudeMiss, Pending, InvalidWorld };

struct CheckResult {
    StringCRC  id;             // "weather_testbed.t1.moisture_monotonic"
    uint8_t    test;           // 1..9
    CheckKind  kind;
    CheckState state;
    double     measured;       // NaN when not a magnitude
    double     threshold;      // the GDD default, or the frozen baseline value
    String256  detail;         // "ocean 0.83 > coast 0.71 > inland 0.32"
    String32   reopenSection;  // "A4 §5" on a Hard Fail, else empty
};

struct CheckRequirements { LayerList layers; uint32_t minWeeks; uint32_t firstWeek; bool needsComparison; };
struct CheckInputs       { const IWorldSimTrace& primary; const IWorldSimTrace* comparison; const WorldInfo& world; };
class  ICheck            { Id(); Test(); Kind(); Requirements(); Evaluate(const CheckInputs&); };
```

- `InvalidWorld` means the bundle lacks a band or terrain feature the check needs (a bake or content problem), or the trace is not a weather trace. It is not a DraoiHexWorldWeather fail.
- `Pending` carries its reason in `detail` (`needs weeks 1..52, have 9`). The runner's `EvaluateWithGuards` (`CheckGuards.h`) returns `Pending` when the trace has fewer than `minWeeks` weeks, lacks a required layer in any week `firstWeek..minWeeks`, or the check needs a comparison and none is supplied.
- `WorldInfo` is `{ StringCRC world; const IWorldView* view; }`. Terrain, parameters and the storm setup do not travel in it; they come from the trace (below).

### The trace

Checks read the runner's `IWorldSimTrace` (`WorldSimTrace.h`): `WeekCount()`, `Has(layer, week)`, `Cell(layer, week, cell)`, `Regions()`, `World()`, and `RunData(simKind)` for sim-specific data. Weeks are 1-based; week 1 is the first published week.

`WeatherTestbedTrace.h` adds the weather flavour:

- `IWeatherTrace` extends `IWorldSimTrace` with `Terrain()` (`WeatherTerrain`), `Parameters()` and `Setup()` (`WeatherSetupInfo { stormReleaseWeek, stormSpawnCell, holdWeeks }`, used by Test 3 only and 0 elsewhere). `SimKind()` is `sim.weather`.
- `WeatherCheck` is the base class of every weather check. Its sealed `Evaluate` checks `SimKind` (a non-weather trace gives `InvalidWorld`), reads terrain, parameters and setup through `RunData(WeatherSimKind())` (no RTTI), and calls `EvaluateWeather(primary, comparison, inputs)`. A weather trace whose adapter supplied no run data gives `Pending` with the reason.
- Layer ids are `weather.<field>` (`WeatherLayerIds.h`): `moisture`, `temperature`, `pressure`, `wind_direction`, `wind_speed`, `precipitation`, `cloud_cover`, `water_to_ground`, `snow_pack`, `pressure_anomaly`.

The runner's `RecordingTrace` is the real implementer (the runner copies the committed fields of every week; 52 weeks of 9 fields at Large is about 12.5 MB, a 4-year run about 50 MB, headless only). `WeatherScriptedTrace` (`WeatherTestbed/Testing/`) is the test builder: a test states per-week values for named cell sets.

Every check declares `CheckRequirements`. Weeks are weeks after spin-up.

### Helpers (pure)

- **Season table (AD-08).** `SeasonOfWeek(week, out)` for 1-based week-of-year: Spring 1-13, Summer 14-26, Autumn 27-39, Winter 40-52; it returns false for weeks 0 and above 52. A test asserts agreement with GameSpeedController: for days 0-363, `week = day / 7 + 1` maps to `Season(SeasonOf(day) % 4)`.
- **Distance fields.** `ComputeDistance(terrain, SourcePredicate, out)` (`WeatherTestbedDistance.h`): multi-source hex-step BFS over `Dia::Geometry2D::HexTopology` from every cell the predicate selects. Predicates: `OceanOnly`, `AnyWater`, `MapEdge`. Unreachable cells hold `kUnreachable` and are excluded from bands. It returns false (out cleared) when the terrain is inconsistent.
- **Aggregates.** Global and per-region means and snow coverage % (cells with `snowPack > 0.1`), always accumulated in **double**, in ascending cell order, so results are bit-reproducible (`WeatherTestbedAggregates`).
- **Storm tracker.** `StormTracker` (`WeatherTestbedStorms.h`) uses `CoW::Weather::StormDetector` (connected cells with `pressure < 0.3`). Per week, the **cluster centroid** is the depth-weighted centroid (each cell's weight is `0.3 - pressure`, so the storm core dominates), snapped to the nearest cell (ties to the lowest index). Clusters link week to week by nearest centroid within 6 steps. A cluster lost for 1 week and found again keeps its track; a 2-week gap starts a new one.
- **Dry spells.** `ComputeDrySpells` uses `CoW::Weather::DroughtDetector` with `dry_threshold` 0.02 (precipitation strictly below it is dry), per World Generation region. One shared definition of "dry" with `cow.weather.find`.

### The nine tests as checks

Bands use Small-map thresholds, held as data in each test's `T<n>Thresholds` struct. All ids carry the prefix `weather_testbed.`. There are 31 checks.

| Test | Id | Kind | Definition | Reopen |
|---|---|---|---|---|
| 1 | `t1.moisture_monotonic` | Hard | 52-week mean moisture: ocean cells (distance 0 from **ocean**) > coast (land, distance 1-2) > inland (distance ≥ 8) | A4 §3-§4 |
| 1 | `t1.precip_weeks` | Hard | mean count of weeks with `precipitation > 0.02` per cell: windward coast > inland away from water. Windward coast = coast cells (1-2 from ocean) whose upwind walk along the snapped `weather.wind_direction` reaches ocean within 2 steps in at least half of weeks 1-52; inland = inland cells (≥ 8 from ocean) at least 3 steps from any water. Reads precipitation and wind direction | A4 §3-§4 |
| 1 | `t1.ocean_moisture` / `t1.coast_moisture` / `t1.inland_moisture` | Default | band means ≥ 0.6 / ≥ 0.2 / ≤ 0.4 (ocean and coast recalibrated 2026-12-14 from the GDD's 0.8 / 0.6; see Status) | |
| 2 | `t2.shadow_present` | Hard | among **crest cells**, at least `minShadowCrests` (default 3) are shadows: `windward > 0` and `leeward ≤ 0.5 × windward` (the `find rain_shadow` definition, the GDD §6.2 ratio) | A4 §5 |
| 2 | `t2.windward_gt_leeward` | Hard | sum of windward means > sum of leeward means over all crests | A4 §5 |
| 2 | `t2.shadow_repeatable` | Hard | the set of shadow crests is identical in two runs of the same seed (compared by sorted list; run B uses a different range count) | A4 §5 |
| 3 | `t3.centre_moves` | Hard | the centroid differs between at least two of the 6 weeks after release | A4 §2 |
| 3 | `t3.wind_converges` | Hard | at the storm's peak week, at least 4 of the centroid's 6 neighbours have wind within ±60° of the direction toward the centre | A4 §2 |
| 3 | `t3.not_stationary` | Hard | the centroid is not within 1 cell of the release centre for 10 consecutive weeks after release (a storm that ends sooner passes) | A4 §2 |
| 3 | `t3.ends_or_intensifies` | Hard | by the last tracked week the cluster has dissipated or its minimum pressure is lower than at release | A4 §2 |
| 3 | `t3.travel_5_cells` | Default | hex distance between the release centroid and the centroid at the end of the window ≥ the bar. The window is the storm's own unbroken life after release, at most 5 weeks; the bar is 5 cells per 5 weeks scaled to the window, rounded up | |
| 4 | `t4.temp_extremes` | Hard | the 3-week moving mean of global mean temperature peaks in weeks 14-26 and bottoms in weeks 40-52 | A4 §3 |
| 4 | `t4.temp_smooth` | Hard | at most 2 direction changes in the smoothed curve (steps smaller than 1e-4 ignored) | A4 §3 |
| 4 | `t4.winter_wetter` | Hard | mean global precipitation, Winter > Summer | A4 §3 |
| 4 | `t4.melt_crossing` | Hard | mean temperature of mountain cells (elevation ≥ 0.6) crosses from below to above `snow.melt_threshold` during weeks 1-13 | A4 §3 |
| 4 | `t4.winter_summer_ratio` | Default | Winter ÷ Summer precipitation ≥ 1.5 | |
| 5 | `t5.snow_builds_winter` | Hard | mountain mean `snowPack` at week 52 > at week 40 | A4 §7 |
| 5 | `t5.snow_falls_spring` | Hard | mountain mean `snowPack` at week 65 (end of the following Spring) < at week 52 | A4 §7 |
| 5 | `t5.flood_follows_melt` | Hard | the **mountain** `waterToGround` peak week in 53-65 has mean mountain snow below week 52's, and the peak value exceeds week 52's | A4 §7 |
| 5 | `t5.gw_peak_week` | Default | the mountain `waterToGround` melt peak lies in Spring (53-65); the measured value is the week number. The first run records it | A4 §7 |
| 6 | `t6.droughts_found` | Hard | `DroughtDetector` at 2 weeks finds at least one region | A4 §4-§6 |
| 6 | `t6.inland_drier` | Hard | mean precipitation of the most distant cells (within 2 of the maximum distance from water) < mean of cells within 2 of water | A4 §4-§6 |
| 6 | `t6.dry_spell_4w` | Default | at least one region has ≥ 4 consecutive dry weeks starting in weeks 14-39 | |
| 7 | `t7.years_differ` | Hard | over 4 years the largest pairwise relative difference in annual global precipitation is ≥ **0.5%** | none: goes to the user |
| 7 | `t7.seasonal_shape` | Hard | each year's 4 seasonal-mean precipitation values correlate with the 4-year mean pattern at r ≥ **0.9** | A4 §3 |
| 8 | `t8.toggle_effective` | Hard | upwind-edge cells' mean moisture, weeks 27-52, differs between on and off by ≥ 0.01 | DraoiHexWorldWeather boundary |
| 8 | `t8.edge_on_gt_off` | Hard | that mean is **higher with `edge_inflow` on** (upwind-edge cells keep their moisture; off loses it, DraoiHexWorldWeather Feature 2 AC 25-26) | DraoiHexWorldWeather boundary |
| 8 | `t8.interior_tolerance` | Default | mean absolute moisture difference over interior cells (≥ 8 from the map edge) ≤ 0.05 | |
| 9 | `t9.determinism` | Hard | committed fields byte-identical at weeks 13, 26, 39, 52 between a run with executor A and a run with a different range count; `detail` names the first differing week, field and cell | RNG/iteration order |

The reopen text is defined once in `WeatherTestbedReopen.h`. A Hard `Fail` sets `reopenSection`; Test 7's `years_differ` leaves it empty (the report text is "goes to the user: add a forcing, accept periodic weather, or drop the test"). `t7.seasonal_shape` reopens A4 §3 on a fail.

**Requirements** (`layers`, `minWeeks`, `firstWeek`):

| Checks | Layers | minWeeks | firstWeek | needsComparison |
|---|---|---|---|---|
| Test 1 | the one layer it reads (moisture, or precipitation for `precip_weeks`) | 52 | 1 | no |
| Test 2 | `weather.precipitation`, `weather.wind_direction` | 13 | 1 | `shadow_repeatable` only |
| Test 3 | `weather.pressure` (plus `weather.wind_direction` for `wind_converges`) | 23 (3 hold + 20) | 1 | no |
| Test 4 | temperature or precipitation | 52 (`melt_crossing`: 13) | 1 | no |
| Test 5 | `weather.snow_pack`, `weather.water_to_ground` | 65 | 40 | no |
| Test 6 | `weather.precipitation` | 52 | 1 | no |
| Test 7 | `weather.precipitation` | 208 | 1 | no |
| Test 8 | `weather.moisture`, `weather.wind_direction` | 52 | 27 | yes |
| Test 9 | every weather layer (compared) | 52 | 1 | yes |

**Test 2 crest cells.** A crest is a land cell (`WaterSource::None`) with elevation ≥ 0.6 whose elevation is ≥ both its prevailing-upwind and its downwind neighbour's and strictly greater than at least one of them (a local maximum along the wind line). The prevailing direction is read from the trace's `weather.wind_direction` layer at the **final week**, as Test 8 does, not recomputed from the default wind band and latitude. Windward and leeward means are taken over 3 cells each side of the crest across all trace weeks. A crest dry on both sides is not a shadow. If there are no crests the check is `InvalidWorld`.

**Test 3 timing.** The setup holds the storm for `holdWeeks`, then releases it. Every Test 3 check measures **only weeks after release**, from the cluster containing the spawn cell (else the one with the nearest centroid), read from `WeatherSetupInfo` (`stormReleaseWeek`, `stormSpawnCell`, `holdWeeks`). Before release the centre is held by the forcing and says nothing about DraoiHexWorldWeather. With no cluster at release the check is `InvalidWorld`; a zero release week (the storm setup failed) is `InvalidWorld` too.

**Test 4 and Test 5 windows.** `t4.melt_crossing` uses weeks 1-13, the first Spring after spin-up. `t5.*` use weeks 40, 52 and 65 exactly. Mountain cells are land with elevation ≥ 0.6.

**Test 7 thresholds.** 0.5% and r ≥ 0.9, tunable thresholds (not GDD values). `years_differ` is the check DraoiHexWorldWeather's known risk (no RNG) most likely fails. WeatherTestbed never invents variability.

**Upwind-edge cells** (Test 8) are cells within 2 of the map edge whose wind-snapped upwind neighbour is off-map in the final week of the on run (`NeighbourAt(c, (dirIndex+3)%6) == kNoCell`). The set is computed from the **on** run (primary) and used for both; the off run is the comparison.

### Baseline store

`BaselineStore` is the runner's (`DraoiHexWorldSimRunner/BaselineStore.h`). The file is `Cluiche/Assets/CoW/Stages/WeatherTestbed/baseline.json`, committed (envelope `draoi.simrunner_baseline`, version 1, `worlds` keyed by baked bundle; first recorded 2026-12-14 on `coast_range` (6 entries) and `dry_interior` (1); `t3.travel_5_cells` is deliberately left unrecorded so it keeps warning against the GDD default until storm transport is fixed). One entry per Default check per baked bundle at Small.

```cpp
bool          Load(const Json::Value&, BaselineError&);    // atomic, unknown keys invalid
bool          Lookup(StringCRC world, StringCRC check, double& out) const;
CompareResult Compare(const CheckResult& defaultCheck, StringCRC world) const;   // { state: Pass / MagnitudeMiss, recorded }
bool          Record(StringCRC world, const char* worldName, const DynamicArray<CheckResult>&,
                     const NameLookup& names, bool force, BaselineError&);
bool          Serialize(Json::Value& out) const;            // keys sorted by name, 17-digit doubles
```

- With **no baseline entry** the check is judged against the GDD default: `Pass` if met, `MagnitudeMiss` if not. `Pass` does not require a recorded baseline; `Compare` reports `recorded = false` and the report lists unrecorded Default checks as informational (`baseline.unrecorded[]`). `Record` freezes the measured value either way (the first run records "actual", AD-06).
- With an entry, the check passes when `measured` is within **±10% relative** of the baseline (absolute ±0.01 when the baseline is under 0.1, so a near-zero value can't make the band vanish). Beyond it is `MagnitudeMiss`.
- `Record` without `force` writes only absent entries and leaves existing ones byte-identical; with `force` it replaces all entries for that world. It records only Default results that are `Pass` or `MagnitudeMiss` with a finite `measured`, and needs a name for every id (`NameLookup`), else it records nothing.

### Check list

`WeatherTestbedWeatherChecks` (`WeatherTestbedWeatherChecks.h`) owns the list: `AllChecks()` (the concatenation of each `ChecksT<n>::All()` in test order, function-local statics, non-owning pointers valid for the process lifetime, the same pointers on every call), `NameOf(id, out)` and `NameLookupForChecks()` (both built from the registered checks, so they cannot drift), and `RegisterAll(registry)`, which adds every check once to any registry with `Add(const ICheck&)`. The runner's `CheckRegistry` is the real target.

## Public API

In `Cluiche/CoW/Testbeds/WeatherTestbed/`:
- `WeatherTestbedTrace.h/.cpp`: `IWeatherTrace`, `WeatherSetupInfo`, `WeatherCheck`, `WeatherTerrainView`.
- `WeatherTestbedChecksT1`..`T9.h/.cpp`: the checks and their `T<n>Thresholds`.
- `WeatherTestbedWeatherChecks.h/.cpp`: the check list.
- `WeatherTestbedReopen.h`: reopen text.
- `WeatherTestbedHelpers.h/.cpp` (season), `WeatherTestbedDistance.h/.cpp`, `WeatherTestbedAggregates.h/.cpp`, `WeatherTestbedStorms.h/.cpp` (tracker, dry spells), `WeatherTestbedStormCell.h/.cpp`.
- `Testing/WeatherScriptedTrace.h`.

Result types, the guard, the registry and `BaselineStore` live in `Draoi/HexWorld/DraoiHexWorldSimRunner/`. No Dia file is edited.

## Acceptance Criteria

### Helpers
1. `SeasonOfWeek` maps weeks 1-13/14-26/27-39/40-52 to the four seasons and rejects 0 and 53; for every day 0-363, the season agrees with GameSpeedController's `Season(SeasonOf(day) % 4)`.
2. `ComputeDistance` on a hand-built grid gives exact hex distances for `OceanOnly`, `AnyWater` and `MapEdge`, on odd and even columns; lakes and rivers are not sources for `OceanOnly`; unreachable cells hold `kUnreachable`.
3. Aggregates equal a reference double-precision loop bit for bit; snow coverage counts exactly `snowPack > 0.1`.
4. The storm tracker follows one scripted cluster across 8 weeks, keeps a track across a 1-week gap, and starts a new track when the gap is 2 weeks or more; centroid ties go to the lowest index.

### Checks: one pass case and one fail case each
5. For **every check id** in the table, a scripted trace that satisfies it returns `Pass` (or `Pass` against the GDD default for Default checks) and a trace that violates it returns `Fail` (Hard) or `MagnitudeMiss` (Default), with `measured` and `detail` populated; a Hard `Fail` carries its `reopenSection` (empty for `t7.years_differ`).
6. A band or feature a check needs being empty returns `InvalidWorld`, not `Fail`.
7. A trace missing a required layer, or with fewer than `minWeeks`, returns `Pending` with the reason, and never a pass or fail.
8. `t1.moisture_monotonic` fails when coast ≥ ocean, and when inland ≥ coast; each failing order is reported in `detail`.
9. `t2.*` read the wind from `weather.wind_direction`; a plateau (equal to both neighbours) is not a crest and a one-sided step is; a crest dry on both sides is not a shadow.
10. `t3.*` ignore every week up to release (a scripted trace whose held centre is stationary before release and moves after passes `centre_moves`); a storm that never leaves a 1-cell radius for 10 weeks fails `not_stationary`; `travel_5_cells` takes its window and bar from the storm's life.
11. `t4.temp_smooth` ignores a direction change below 1e-4 and counts one above it; a saw-tooth curve fails.
12. `t5.*` use weeks 40, 52 and 65 exactly as defined; a mountain `waterToGround` peak outside 53-65 fails `flood_follows_melt` and records the actual week in `gw_peak_week`.
13. `t7.years_differ` fails four bit-identical years and passes years differing by 0.6%; `t7.seasonal_shape` fails a year whose seasonal pattern is inverted.
14. `t8.edge_on_gt_off` fails when off is higher than on; `t8.toggle_effective` fails when the two runs are identical; the upwind-edge set is computed from the on run and reused for both.
15. `t9.determinism` passes identical traces and fails a trace differing in one ULP of one cell, reporting the first week, field and cell.
16. Every check is deterministic: evaluating twice gives bit-identical `measured`.

### Baseline
17. `Load` rejects an unknown key, a non-finite value and a wrong `format` or `version`, atomically.
18. With no entry a Default check is judged against the GDD default; with an entry, a value within ±10% (or ±0.01 under 0.1) passes and beyond it is `MagnitudeMiss`.
19. `Record` without `force` leaves existing entries byte-identical and adds absent ones; with `force` it replaces the world's entries; a `Record` followed by a `Compare` of the same results passes.
20. `Serialize` is stable (the same store gives the same bytes) and round-trips with `Load`.

### Check list
21. `AllChecks()` holds every id exactly once, each with a kind, requirements and a reopen section (or the documented empty), and the id list matches the table in this spec (a test compares the two).

## Files Touched

Checks, helpers and the check list in `Cluiche/CoW/Testbeds/WeatherTestbed/` (above). Tests in `Cluiche/CoW/Tests/Weather/`: `TestS25Helpers.cpp`, `TestS25Checks.cpp`, `TestS25ChecksEdges.cpp`, `TestS25ChecksT1.cpp` to `TestS25ChecksT9.cpp` (the shared harness is table-driven over the check list, so adding a check without both a pass and a fail trace fails the test), `TestS25Baseline.cpp`. Baseline store tests in `Draoi/Tests/DraoiTests/TestSimRunnerBaseline.cpp`. `Cluiche/Assets/CoW/Stages/WeatherTestbed/baseline.json`. Project wiring via `dia docs vcxproj-add`.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| AD-002 | Four-tier dependency model | Feature-local (`WeatherTestbed` prefix); checks reach the runner only through its public types |
| PD-004 | No STL in public APIs | Results, trace and store use Dia containers and fixed strings |
| AD-001 | Ask permission before Dia edits | None |
| GDD AD-06 / AD-07 | Directions hard, numbers default; checks numeric | Hard vs Default kinds, baseline store, checks pure and scripted |
| PD-015 | Tool tiers | Checks run in a `SLOW_` GoogleTest over the shared runner; the stage shows no check lines |
| Resolved Decision 3 (system) | Test 7 stays hard; a fail goes to the user | `t7.years_differ` reports the user-decision text |

## Test Plan

Pure GoogleTests only, no engine, no DraoiHexWorldWeather run: scripted traces over hand-built hex terrains, one pass and one fail per check by construction (a harness test enforces it). Real DraoiHexWorldWeather behaviour is Feature 3's `SLOW_` verdict. Scoped `--filter` while iterating, one full `--shards >= 2` run at the end. No mutation checks.

## Resolved Design Decisions

1. **`bool passed` replaced by a typed result (2026-11-16).** The system spec's `bool passed` and `float` magnitudes became `CheckResult` with `CheckState` (`Pass`, `Fail`, `MagnitudeMiss`, `Pending`, `InvalidWorld`), `double measured` and `threshold`, `detail` and `reopenSection`. A boolean could not say "not enough data" or "a magnitude drifted". Since the SimRunner extraction the types live in Draoi, not CoW.
2. **One trace replaced by `CheckInputs` (2026-11-16).** `Evaluate(const CheckInputs&)` carries a primary trace, an optional comparison trace and the world, with `needsComparison` in the requirements. Needed by `t2.shadow_repeatable`, `t8.*` and `t9.determinism`, which compare two runs. The `needsComparison` guard is the runner's.
3. **`WorldInfo` and the storm fields (2026-11-16, reworked by the SimRunner).** The planned `WorldInfo { world, size, terrain, stormReleaseWeek, stormSpawnCell, holdWeeks }` was replaced by `{ world, view }`. Terrain, parameters and the storm setup are read from the trace's run data (`WeatherSetupInfo`), so the check interface stays sim-neutral.
4. **`InvalidWorld` no longer means "re-pick the seed" (2026-12-04, PD-015).** Prechecks run once at bake time, so a missing band is a bake or content problem. `InvalidWorld` also covers a non-weather trace.
5. **Live check lines replaced by the `SLOW_` GoogleTest (2026-12-04, PD-015).** The original "same predicates run headless for the verdict and live for understanding" idea (`HistoryTrace` over DiaCellHistory, `HeadlessOnly` reporting, a live `CheckRegistry`, check-line UI, `cow.weathertestbed.baseline.record`) was dropped when the tool tiers split. Checks are evaluated by `SLOW_WeatherTestbedVerdict` over the runner's `RecordingTrace`; there is no `HistoryTrace`. The Open Question about grouping about 34 live check lines went with it; the check count is 31.
6. **Baseline store moved to the runner (2026-12-04, resolving system ODQ C).** The CoW `BaselineStore` with envelope `cow.weathertestbed_baseline` became `Draoi::HexWorld::SimRunner::BaselineStore` with envelope `draoi.simrunner_baseline`, keyed per baked bundle, not per curated world. `Record` takes a `NameLookup` and the world name.
7. **Check list owned by CoW, registry owned by the runner (2026-11-16, reworked).** Check objects are function-local statics with non-owning pointers valid for the process lifetime. `RegisterAll` is a template over any registry with `Add`; the runner's `CheckRegistry` is the target.
8. **Detectors in `CoW::Weather`, no `ComputeWaterDistance` (2026-12-06).** `DroughtDetector` and `StormDetector` live in `Cluiche/CoW/World/Weather/Debug/`, not in a Draoi package. DraoiHexWorldWeather's presets-and-regression amendment had deleted `ComputeWaterDistance`, so `ComputeDistance` is new standalone CoW code (hex BFS over `HexTopology`) and no Draoi file is edited. The planned "additive overload" never existed.
9. **Test 2 crest definition (2026-11-16).** "Lower than the prevailing-upwind neighbour's" was replaced by a local maximum along the wind line (≥ both neighbours, strictly above one), so a plateau is not a crest.
10. **Test 2 shadow guard and wind source (2026-12-06, user decision).** A crest counts as a shadow only when `windward > 0` (a crest dry on both sides is not one). The upwind direction is read from the trace's `weather.wind_direction` layer, not recomputed from the default `WesterlyBand` and latitude, so a test that changes the wind sees it. The check therefore requires that layer.
11. **Test 5 measures the mountain melt pulse (2026-11-17, CHANGE-048).** `t5.flood_follows_melt` and `t5.gw_peak_week` first measured `groundWater` and then lowland `waterToGround`. The locked GDD Test 5 measures the mountain `waterToGround` pulse; the downstream lowland flood moved to HydrologyTestbed. The ids are kept for GDD test-number stability (a rename is not planned).
12. **Test 3 is measured after release (2026-11-16).** Held-storm weeks say nothing about DraoiHexWorldWeather, so every Test 3 check reads only weeks after release. The storm centre is depth-weighted (clarified 2026-12-06, user).
13. **`t3.travel_5_cells` window from the storm's life (2026-12-11, visual-weathertestbed G2).** The fixed 5-week, 5-cell rule failed because storm anomaly decays and a storm can end first. The window is the storm's unbroken life after release (at most 5 weeks) and the bar scales with it at 5 cells per 5 weeks, rounded up. It is a Default check, so a short storm is a warning.
14. **Time windows (2026-11-16).** `t4.melt_crossing` uses weeks 1-13 (minWeeks 13), `t5.*` use minWeeks 65 and firstWeek 40, and the other Test 4 checks use 52. Test 5 needs a 65-week run, so Feature 3 runs it separately from the 52-week performance run.
15. **First run and `Pass` (2026-11-16).** A Default check with no baseline entry is judged against the GDD default and passes if met. `Pass` does not need a recorded baseline; unrecorded checks are listed as informational.
16. **Test 7 definitions (2026-11-16).** Thresholds 0.5% and r ≥ 0.9, recorded as tunable, not GDD values; a fail goes to the user.
17. **Terrain prechecks are bake-time (2026-12-04).** They are HexWorldTestWorlds', not this spec's or Feature 1's.
18. **`t1.precip_weeks` bands on real worlds (2026-12-14, user decision).** *Replaced:* coast (1-2 from ocean) against inland (≥ 8 from ocean), the same bands as the moisture checks. *Why:* on the baked `coast_range` it failed (coast 2.16 against inland 4.82 wet weeks). Cell data showed the band definitions, not the sim, were wrong: the wind flips with latitude, so two-thirds of the coast cells face a land wind (1.38 wet weeks against 3.64 for windward ones), and a 254-cell inland sea put rainy lake-shore uplands into "inland" (24 cells gave 73% of its wet weeks). The check now compares windward coast with inland away from any water; first real run 3.51 against 2.51. The moisture checks keep the ocean-distance bands.

## Open Design Questions

1. **Will the hard direction checks survive DraoiHexWorldWeather's real output?** Several definitions are first guesses (Test 2's crest set, Test 8's upwind-edge band, Test 3's ±60° and 4-of-6, the 0.01 and 0.05 numbers). A hard fail on a real run is a finding about the definition **or** DraoiHexWorldWeather; the report shows the measured values so you can tell which. The first real findings were `t3.wind_converges` (fixed by Living Weather's anomaly pull) and `t1.precip_weeks` (Resolved Design Decision 18).
2. **One Large world at all?** All checks are defined on Small bands. Checks at Large need scaling rules for the band thresholds (≥ 8 from ocean), which are not defined here.

## Status

**Status:** `Done` (2026-12-06). Verdict wiring: `SLOW_WeatherTestbedVerdict` (Feature 3). Plan: [weather-checks.plan.md](weather-checks.plan.md) (Done).

**Open findings** (same list as the system spec; none is WeatherTestbed check work):
- `t3.wind_converges` passes on the baked worlds (5 of 6 neighbours, 2026-12-14) since Living Weather's anomaly pull; the test no longer lists it as a known failure.
- `t3.travel_5_cells`: the storm travels 1 cell in its 5-week window on `coast_range` and needs 5. Owner: DraoiHexWorldWeather storm tuning (anomaly transport). Left out of the baseline on purpose (user, 2026-12-14) so the warning stays.
- `t1.coast_moisture` and `t1.ocean_moisture`: resolved 2026-12-14. The bars were wrong, not the sim: the rain threshold is 0.6, so a band mean at or above it means the band rains out every week, and the sim never met 0.8 / 0.6 (ocean 0.72, coast 0.38 before Living Weather; ocean 0.69, coast 0.28 after). Bars are now ocean ≥ 0.6, coast ≥ 0.2; `t1.moisture_monotonic` (Hard) still guards the ordering. Experiment: with storm genesis, fronts and smooth seasons all off the ocean reaches ≥ 0.8 but the coast only 0.40, so storms and fronts cost the ocean about 0.07 each.
- `baseline.json` recorded 2026-12-14 on the baked worlds after Living Weather (absorbs PARK-031) and reviewed by the user: 7 entries, `t3.travel_5_cells` left out.
- `t4.winter_summer_ratio` is 18.0 on `coast_range` (GDD ≥ 1.5): summers are nearly dry. Kept in the baseline as recorded; an open weather finding. Owner: DraoiHexWorldWeather seasonal precipitation (A4 §4).
- The GDD fold-back for CHANGE-058 (storm rain) is open with the GDD session.
