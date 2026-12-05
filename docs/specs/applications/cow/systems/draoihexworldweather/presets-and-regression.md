# Feature Spec: DraoiHexWorldWeather Presets & Regression

**Parent:** @docs/specs/applications/cow/systems/draoihexworldweather/draoihexworldweather.md (Feature 6)
**Status:** Done (2026-11-24; Approved 2026-11-16). Amended 2026-11-17 (aligned to locked GDD, CHANGE-047; row 6d): `ApplyPreset` also clears the influence book and disables every climate cycle before applying the optional `climate` block; ten-field fills and goldens (50 hashes).
**Design source:** `DesignDocs/COW/Output Docs/GDD/08_SystemsDeepDive/A4_Weather/A4_AuthoringDebug.md` §5 (presets), §6.1–6.4 (regression), `A4_TuningParameters.md` §12 (emergent pattern targets), `A4_TechnicalSpec.md` §19 (cycles can be switched off or pinned; locked 2026-11-17)
**Depends on:** DraoiHexWorldWeather Feature 1 (types, parameters, `Initialise`, seeding); DraoiHexWorldWeather Feature 2 (`Step`, forcings, `RegisterCellSet`). Both must be **built**, not only specced: the loader, predicates and fills need only Feature 1, but forcings and every regression test need Feature 2's `Step`.
**Consumed by:** DraoiHexWorldWeather Feature 5 (`cow.weather.load_preset`), WeatherTestbed Feature 4 (scenarios reference presets by name), WeatherTestbed Feature 1 (curated worlds).

**Amended 2026-11-18 (world-sim review, user decisions):** see "World-sim review amendment" below.

## Summary

The five GDD scenario presets as data files, a pure `ApplyPreset` that puts a `WeatherSimulation` into the preset's state, and the four GDD regression scenarios as GoogleTests over hand-built hex terrains with the GDD's success ratios. It also owns the shared hand-built test terrains and the DraoiHexWorldWeather layer goldens.

The presets are **scenarios** (forced state), not weather packs (decided 2026-11-16, closing DraoiHexWorldAssetBundle Open Q1). None changes a tuning constant. Packs remain the tuning path.

## Goals

1. Five preset files (`coastal_storm`, `rain_shadow`, `winter_snow`, `spring_melt`, `drought`) in a **region-predicate recipe** format that is world-independent: the same file runs on the hand-built test terrains and on WeatherTestbed's `weather_testbed_coast_range`.
2. `ApplyPreset(WeatherSimulation&, const WeatherPreset&)` is deterministic, atomic, and reaches the same state regardless of what the simulation held before.
3. The four GDD regression scenarios pass with the GDD's ratios on the default parameters.
4. A shared, deterministic test-terrain builder (`MakeCoastRange`) that every later DraoiHexWorldWeather and WeatherTestbed test can reuse.
5. DraoiHexWorldWeather's layer goldens exist, so later changes to the pipeline show up as a per-layer diff.

## Non-Goals

- The `cow.weather.load_preset` command, its help text and sim-hosted registration (Feature 5). This feature supplies `ApplyPreset` and the preset loader it calls.
- Applying a preset *at the next capture boundary* while a deferred step is in flight (Feature 3). `ApplyPreset` itself runs only when no step is in flight; the module schedules it.
- The WeatherTestbed scenario format, check lines and walkthrough (WeatherTestbed Feature 4). A scenario names a preset; it does not embed one.
- Any new weather mechanics. If a ratio fails, only the allowed tuning levers below may change.

## Design

### Preset file

`Assets/CoW/Global/Weather/Presets/<name>.weatherpreset.json`, envelope `{"format": "cow.weather_preset", "version": 1}`. Loaded through the same strict rules as Feature 1's parameter file (unknown key = invalid; all-or-nothing).

```json
{
    "format": "cow.weather_preset", "version": 1,
    "name": "rain_shadow",
    "season": "Autumn",
    "selectors": {
        "ranges": { "elevation": { "min": 0.6 } },
        "ocean":  { "waterSource": ["Ocean"] }
    },
    "fills": [
        { "field": "moisture", "value": 0.8, "where": "all" },
        { "field": "snowPack", "value": 0.0, "where": "all" }
    ],
    "forcings": [
        { "kind": "WindOverride", "where": "ranges", "angleDegrees": 270, "speed": 0.7, "weeks": 0 }
    ]
}
```

- **Selectors** are named predicates over the immutable terrain. Allowed clauses, AND-combined: `waterSource` (list of `None|Ocean|Lake|River`), `elevation` / `latitude` `{min, max}` (inclusive, [0, 1]), `distanceToWater` `{min, max}` in hex steps (multi-source breadth-first over the hex topology from every water-source cell; water cells are 0). `"all"` is predefined. An unknown clause, an unknown selector name, an empty-result selector used by a fill or forcing, or `min > max` is invalid.
- **Fills** set one `WeatherFields` field to a value on a selector's cells. Values are range-checked per field ([0, 1]; `windDirection` [0, 2π); `pressureAnomaly` [−0.5, 0.5], amended 2026-11-17, row 6d). Fills apply in file order, so a later fill overwrites an earlier one.
- **Forcings** name a Feature 2 `ForcingKind` and a selector. The selector's cells are registered as one **cell set** and the forcing is one record (this is the Feature 2 amendment of 2026-11-16). `WindOverride` takes `angleDegrees` as an **on-screen counter-clockwise angle in y-down world space**, the same convention as the system spec's wind snap, and `speed` in [0, 1]; the loader converts to radians. `weeks` is 0 for "until cleared" on wind overrides, and required > 0 for the other kinds.
- **`season`** is returned to the caller. `ApplyPreset` does not own the clock (Feature 3 and the runner pass the season to `Step`).
- **`climate`** (optional; amended 2026-11-17, row 6d; Feature 8): `"climate": { "cycles": { "<id>": { "enabled": true, "pinned_phase_days": 364 } } }`. Every cycle is **disabled first**, so a preset without the block is cycle-free whatever ran before. A listed id is then set as written: `enabled` (default true) and an optional `pinned_phase_days` (the GDD's way to freeze a cycle at one point). An id the loaded cycle file does not define makes the preset invalid at apply (validate-first step), naming the id.

### `ApplyPreset`

```cpp
struct PresetResult { bool ok; Season season; PresetError error; };   // error: key/path + reason, no STL types
PresetResult ApplyPreset(WeatherSimulation& sim, const WeatherPreset& preset,
                         const WeatherParameters& params, const IBiomeSeasonalBaseline& baseline,
                         InfluenceBook* book = nullptr, ClimateCycles* climate = nullptr);   // amended 2026-11-17, row 6d: null in pure tests
```

Precondition: the simulation is initialised and **no step is in flight** (`Capture` called without `Commit` is an assertion failure in debug and a returned error in release).

1. **Validate** against the simulation's terrain: every selector resolves to at least one cell where used; forcing count after the call is ≤ 64; cell sets ≤ 16. Any failure returns `ok = false` and changes nothing.
2. **Reset** to a clean base: clear forcings and cell sets, then reseed fields exactly as `Initialise` does (Feature 1's seeding function, called with the **preset's season** instead of Spring; `pressureAnomaly` reseeds to 0), and reset the week counter to 0. **Amended 2026-11-17 (row 6d):** also `book->Clear()` (Feature 7: the influence book; one Info log) and `climate->DisableAll()` (Feature 8), when those are passed. Result: a preset reaches the same state whatever ran before it, including earlier influences and cycle flags.
3. Apply fills in order, then register cell sets and add forcings in order, then the `climate` block.
4. Return the season.

`Reseed` is a new public method on `WeatherSimulation` that Feature 1's `Initialise` also calls internally.

### Preset content

| Preset | Season | Fills | Forcings |
|---|---|---|---|
| `coastal_storm` | Autumn | moisture 0.8 on ocean and `distanceToWater` ≤ 3; pressure 0.2 on ocean and `distanceToWater` ≤ 3 | `PressureHold` 0.2, 6 weeks, over the ocean selector within `distanceToWater` ≤ 3; `WindOverride` toward land (angle chosen per terrain: see Open Q3), 6 weeks |
| `rain_shadow` | Autumn | moisture 0.8 everywhere | `WindOverride` 270°, 0.7, until cleared, over the `elevation ≥ 0.6` selector widened by 4 hex steps (see Open Q3) |
| `winter_snow` | Winter | temperature from the seasonal baseline (reseed does this); moisture 0.7 on `elevation ≥ 0.4` | none |
| `spring_melt` | Spring | snowPack 0.8 on `elevation ≥ 0.6`; snowPack 0.0 elsewhere (the `groundWater 0.1` lowland fill is deleted: ground water is DraoiHexWorldHydrology's; amended 2026-11-17, DraoiHexWorldHydrology) | none |
| `drought` | Summer | moisture 0.05 on `distanceToWater ≥ 6` (the `groundWater 0.0` fill is deleted, amended 2026-11-17, DraoiHexWorldHydrology) | `PressureHold` 0.8, 8 weeks, over `distanceToWater ≥ 6`; `WindOverride` away from the nearest coast, 8 weeks (Open Q3) |

The numbers are starting points, tuned by the regression tests. They live in the data files, so tuning needs no code change.

### Test terrains (`Cluiche/CoW/Shared/Weather/Testing/WeatherTestTerrains.h`)

`WeatherTerrain MakeCoastRange(uint32_t width, uint32_t height)`: deterministic, no RNG. West third ocean, a one-cell-wide coast, a lowland plain, a north-south mountain ridge (elevation ramp to 1.0) at about 60% of the width, a leeward interior to the east with elevation 0.3, a lake-free interior. Biome per cell from elevation and `waterSource` (Ocean, GrasslandSteppe, TemperateForest, AlpineMountain). Latitude ramps with `y`. It also returns named cell lists (`coastal`, `inland`, `windward`, `leeward`, `mountain`, `lowland`) so tests read their sets from the builder, not from re-derived predicates. Sizes tested: the preset size (66 × 42) for goldens and a 40 × 24 for fast scenario tests.

Test helpers ship with the library (project rule), so they are under `Shared/Weather/Testing/`, not in GoogleTests.

### Regression scenarios (GDD §6.1–6.4)

| Test | Setup | Pass condition (GDD ratio) |
|---|---|---|
| Coastal rain | Default parameters, no preset, Spring start, 52 weeks, `coastal` (≤ 2 hex steps from ocean) versus `inland` (≥ 6) | mean precipitation(coastal) > 1.5 × mean precipitation(inland) |
| Rain shadow | `rain_shadow` preset, 13 weeks | mean precipitation(windward) > 2.0 × mean precipitation(leeward) |
| Snow accumulation | `winter_snow` preset, 13 weeks of Winter | more than 70% of cells with elevation > 0.6 have `snowPack > 0.1` |
| Spring melt | `winter_snow`, 13 Winter weeks to accumulate (**this accumulation step is added; the GDD pseudocode reads the snow before any has fallen**), then 13 Spring weeks | final snow < 30% of the accumulated snow; lowland (elevation < 0.4) cumulative `waterToGround` over the 13 Spring weeks > 0.5 × the accumulated snow sum (amended 2026-11-17, DraoiHexWorldHydrology: `waterToGround` is a per-week output, so the test sums it over the weeks; was a `groundWater` sum) |

Additionally: every preset loads and runs 13 weeks on the terrain without a non-finite value and without a range violation (Finish pass clamps).

### Allowed tuning levers if a ratio fails

In order: the preset data values; the default baseline table; `cloud_decay`; then **stop and flag** for the GDD owner (any of the 19 GDD constants DraoiHexWorldWeather still owns, a mechanic). Every change is appended to a **Tuning log** in this spec's Status section (parameter, old, new, test that forced it), and a changed default is a new GDD deviation.

### Goldens

`Tests/GoogleTests/CoW/Golden/weather_layers.golden.json`, using `CellLayerGolden.h` (`HashLayer`, `GoldenStore::Check`, update with `DIA_UPDATE_GOLDEN=1`): all 10 fields (`waterToGround` replaces `groundWater`, amended 2026-11-17, DraoiHexWorldHydrology; `pressureAnomaly` is the tenth, amended 2026-11-17, row 6d) of `MakeCoastRange(66, 42)` after 13 weeks for each of the 5 presets (50 hashes), serial executor, with no cycles and no influences. Golden diffs follow the repo's summary-only report.

## Public API

New in `Cluiche/CoW/Shared/Weather/`: `WeatherPreset.h/.cpp` (struct, `LoadWeatherPreset`, `ResolveSelector`, distance field), `WeatherPresetApply.h/.cpp` (`ApplyPreset`), `Testing/WeatherTestTerrains.h/.cpp`. `WeatherSimulation` gains `Reseed(Season, const WeatherParameters&, const IBiomeSeasonalBaseline&)` and `ClearForcings()`. Preset files under `Assets/CoW/Global/Weather/Presets/`.

## Acceptance Criteria

### Loader
1. All five shipped preset files load. A copy with each of these edits is rejected with the offending key named: unknown top-level key, unknown clause, unknown selector name, `min > max`, field value out of range, unknown field, unknown forcing kind, wrong `format`, wrong `version`, `weeks` missing on a non-wind forcing.
2. Preset loading never partially succeeds: on failure no `WeatherPreset` is produced.
3. Loading is allocation-light and does not touch `WeatherSimulation`.

### Selectors and distance
4. `distanceToWater` is 0 on every water-source cell and increments by 1 per hex step on a hand-built row, on both odd and even columns. A grid with water only at one corner gives the expected maximum.
5. Clauses AND together. `waterSource`, `elevation`, `latitude` boundaries are inclusive.
6. A selector used by a fill or forcing that resolves to 0 cells makes `ApplyPreset` fail with the selector named.

### `ApplyPreset`
7. After `ApplyPreset(P)` the state is bit-identical whether the simulation was fresh, ran 20 weeks first, or had earlier forcings (a test per case).
7a. (amended 2026-11-17, row 6d) The same holds with earlier influences in the book (the book is empty after the call, one Info log) and with cycles enabled or pinned beforehand (every cycle is disabled after the call unless the preset's `climate` block enables it). With a null `book` and `climate` the pure call behaves as before.
7b. A `climate` block enables and pins as written (`pinned_phase_days` gives the pinned wave on every day); an unknown cycle id fails in the validate-first step naming the id and changes nothing; a malformed block (non-object, unknown key, negative or non-integer `pinned_phase_days`) is rejected at load naming the key.
8. Fills apply in file order (a later fill overwrites). Fields not named hold the seed values for the preset's season.
9. Each preset leaves the week counter at 0, returns its season, and leaves no forcing from a prior preset.
10. A preset that would exceed 64 forcings or 16 cell sets fails and leaves the simulation byte-identical (atomicity).
11. `ApplyPreset` with a step captured and not committed returns an error without mutating.
12. The same preset applied twice gives identical state.

### Forcings from presets
13. A `WindOverride` preset forcing covers exactly its selector's cells: wind there is the override, and wind outside is computed.
14. An `until cleared` forcing outlives 52 weeks. A timed forcing expires after its `weeks`.

### Regression scenarios
15. Coastal rain, rain shadow, snow accumulation and spring melt (table above) pass on `MakeCoastRange(40, 24)` with default parameters, each with at least the stated ratio.
16. For each scenario the test prints the measured ratio (not only pass/fail) so margin is visible. A scenario that passes with less than 10% margin is reported as a warning in the test output.
17. All five presets run 13 weeks with no NaN, no infinity, and every field inside its range.
18. Results are identical with a serial executor and a 3-range executor (the F2 determinism guarantee, re-asserted at preset level once).

### Goldens
19. The 50 layer hashes (5 presets × 10 fields; was 45) match the committed golden file. Changing a pipeline constant makes the failure name the preset, the layer, the changed-cell count and the first cell.

### Performance
20. `ApplyPreset` at Large (6,656 cells) takes under 5 ms in Release (reported, not gated in Debug).

## Files Touched

New: the `WeatherPreset*` and `Testing/WeatherTestTerrains*` pairs, five preset JSON files, `Tests/GoogleTests/CoW/Weather/{TestWeatherPreset,TestWeatherPresetApply,TestWeatherRegression}.cpp`, the golden file. Edited: `WeatherSimulation` (Feature 1/2's class: `Reseed`, `ClearForcings`), vcxproj entries via `dia docs vcxproj-add`. No Dia files are added or edited.

**Amends Approved Feature 2** (done 2026-11-16 alongside this draft, to be re-approved with this spec): `WeatherForcing` gains `cellSet`, `WeatherSimulation` gains `RegisterCellSet` / `ClearCellSets`, a Region forcings paragraph and acceptance criterion 36a.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| PD-004 | No STL in public APIs | Preset, selector and result types use `DynamicArrayC` and Dia string types |
| AD-001 | Ask permission before Dia edits | None. `CellLayerGolden.h` is built and only consumed |
| AD-003 | GDD owns design intent | Ratios and preset intent are the GDD's. The added accumulation step in the spring-melt test and any tuned default are listed as deviations |
| DFS-002 | `Run` reads only the captured working copy | Presets act on the committed state and cell sets between steps, never inside `Run`. Cell sets and forcings are latched at `Capture` by Feature 2 |

## GDD Deviations Introduced (for the system spec's list)

- **D-6.1.** Presets are scenarios (forced state), not packs.
- **D-6.2.** The spring-melt test adds 13 Winter weeks of accumulation before measuring initial snow.
- **D-6.3.** Region forcings (cell sets) replace per-cell wind overrides: the GDD's `set_wind_region` needs a region.
- **D-6.4.** Defaults changed to meet a ratio: `snow.melt_threshold` 0.15, `snow.melt_rate` 3.0, snow/melt constraint removed (Tuning log).
- **D-6.5.** The spring-melt scenario is redefined: low snow melts by week 10, alpine persists through Spring and clears by week 20.
- **D-6.6.** The winter-snow per-cell bar is 0.05, not 0.1 (leeward rain shadow), with a windward-over-leeward assertion.
- **D-6.7.** Lapse-rate retune: Alpine baselines, `snow.melt_rate` 4.5, `rain_shadow` preset moisture 0.7 and speed 0.5 (Tuning log item 5).

## Test Plan

TDD per the project rule: loader, selectors and distance first (no simulation), then `ApplyPreset`, then the four scenarios and the goldens. The regression tests are integration-style GoogleTests and run serial. Scoped `--filter` while iterating, one full run at the end with `--shards >= 2`. No mutation checks. The gap audit and edge pass is an explicit last plan task.

## Open Design Questions

1. **Will the GDD ratios hold on a 40 × 24 hand-built terrain?** The ratios were written against generated 200 × 200 worlds. A small terrain with a one-cell coast and a single ridge may give a narrow inland band, so coastal-over-inland can fail from geometry rather than from the model. If so, enlarge the fixture before touching tuning levers; the fixture is cheap and the levers change defaults for every world.
2. **Is `cloud_decay` = 0.5 enough of a lever?** It is Feature 2's open question and this feature is where it is answered. If rain shadow fails by a wide margin, the cause is more likely the orographic pass than cloud decay, which would be a mechanic flag to the GDD owner and not a tuning change.
3. **How is "toward land" / "away from the coast" expressed in a world-independent preset?** An angle in degrees is terrain-specific. `coastal_storm` and `drought` need a direction derived from the terrain (for example, the gradient of `distanceToWater`). The cleanest option is a `direction` of `"towardLand"` / `"awayFromWater"`, resolved once per cell set to the mean gradient direction snapped to a wind angle. Absolute angles stay available for `rain_shadow`. Decide when writing the plan; the fixture's geometry (ocean on the west) means a fixed 0° would work for tests but break on `weather_testbed_coast_range`.

## Gap-pass amendments (2026-11-16)

Found by the plan-writing pass; each item below **supersedes** any contradicting text above. Numbering is stable.

1. **Direction expression (closes Open Question 3).** A preset `WindOverride` takes either an absolute `angleDegrees` or a `direction` of `"inland"` or `"seaward"`. `"inland"` is the on-screen direction of increasing distance from water: at each selector cell the gradient vector is the sum over its six neighbours of `unitVector(d) * (distance(n) - distance(c))`, the vectors are summed over the selector's cells and snapped with `SnapWindDirection`. `"seaward"` is its opposite. A zero vector makes the preset invalid ("no inland direction") at load. `coastal_storm` uses `"inland"`; `drought` uses `"inland"` (away from the coast and from water is the same direction).
2. **"Mean precipitation" in the regression ratios** is the mean over every cell in the set and over **every week of the scenario** (for the 52-week coastal test, all 52 weeks; for the 13-week shadow test, all 13).
3. **Golden file ownership.** This feature owns `weather_layers.golden.json`; Feature 2's entries use the `pipeline/` prefix (see Feature 2's amendment 6). The goldens are recorded at `MakeCoastRange(66, 42)`; "at Small" in the system spec means that size.
4. **Wind-override timers** follow Feature 2's amendment 1: `weeks` of 0 is until cleared; `coastal_storm` (6 weeks) and `drought` (8 weeks) wind overrides therefore expire, and criterion 14 holds.
5. **`ClearForcings()` is added by this feature** to `WeatherSimulation` (Feature 2's class), as Feature 2's amendment 3 says; it is not part of Feature 2's own delivery. `ApplyPreset` step 2 calls it. The earlier wording "Feature 2's API" is superseded.
6. **The `direction` zero-vector check (item 1) is made in `ApplyPreset`'s validate-first step**, not at preset load, because the gradient needs the terrain. A preset with an unresolvable direction returns `ok = false` and changes nothing.

7. (amended 2026-11-17, DraoiHexWorldHydrology) **No preset or fill touches ground water.** A fill on `waterToGround` is legal but has no lasting effect, because the field is zeroed at the start of each step. Scenario tests run with no DraoiHexWorldHydrology (`HydrologyInputs.present == false`): primary evaporation uses `waterSource` and secondary evaporation is zero, so DraoiHexWorldWeather's regression ratios hold without DraoiHexWorldHydrology. A preset that needs ground water, soil moisture or floods belongs to DraoiHexWorldHydrology's presets (DraoiHexWorldHydrology Feature 6).
8. (amended 2026-11-17, row 6d) **Storm presets.** `coastal_storm` keeps using `PressureHold` (a debug hold, applied through the Feature 2 hooks) and is otherwise unaffected by the carried anomaly: the hold overrides pass 2's pressure, and the anomaly is 0 after the reseed. The regression scenarios run with no cycles and no influences, so the GDD ratios do not depend on Features 7–9.

## World-sim review amendment (2026-11-18)

User decisions from the world-sim review. Each item **supersedes** any contradicting text in this spec. Sources: [summary](../../../../../research/worldsim_data_driven/summary.md) §0, §0.1; [parameter-files](../../../dia/systems/diaattribute/parameter-files.md); [biome-registry](../worldgeneration/biome-registry.md); [worldsim-kit](../worldstep/worldsim-kit.md); [grid-search-helpers](../../../dia/systems/diapathfinding/grid-search-helpers.md); [blackboard-scopes](../../../dia/systems/diablackboard/blackboard-scopes.md).

1. **Selectors (system item 12).** Supersedes the Selectors bullet in Design, the Loader and Selectors and distance ACs (including the `distanceToWater` AC 4) and the preset file's `selectors` clauses (`waterSource`, `elevation`, `latitude`, `distanceToWater {min,max}`). Selectors are `CellSelectorSet`: DiaCondition `ConditionExpr` over `WorldCellFields`, with `derived` fields. `distanceToWater` is derived `distance {from: water}` plus `>=` / `<=`. The hand-built hex distance helper and its test are deleted.
2. **Parameter overrides (items 1, 2).** A preset's parameter block is a pack: applied lenient and atomic through `ParameterFile::ApplyPack`. `ApplyPreset` still clears the influence book and disables cycles first.
3. **Presets in the catalogue (item 11).** Preset files are catalogued; paths through `PathStore`.
4. **Biomes (item 13).** Preset content that names a biome uses registry ids; an unknown id resolves to the fallback biome with a warning.
5. **Goldens.** Re-record only if the selector rewrite changes a selected set; otherwise the 50 hashes hold.

## As built (2026-12-04)

A preset `climate` block can enable, disable and pin cycles but has no start key; the start spec comes from the module config `climate.start` or the default warm start.

## Status

**Status:** `Done` (2026-11-24; Approved 2026-11-16). Amended 2026-11-17 (user decisions: DraoiHexWorldHydrology hand-off, Features 7–9). Amended 2026-11-17 (aligned to locked GDD, CHANGE-047; row 6d). Plan: [presets-and-regression.plan.md](presets-and-regression.plan.md) (done 2026-11-24; AC 7a/7b deferred to Features 7/8). **Tuning log (2026-11-24):**
1. `rain_shadow.weather_preset.json` `angleDegrees` 270 to 0 (preset data lever). 270 on-screen counter-clockwise is south; the wind must blow east from the west-coast ocean. Rain shadow went 0.56 to 2.03 (threshold 2.0, 1.4% margin).
2. Not kept: `MakeCoastRange` at 66x42 for snow and melt; Alpine Spring baseline 0.22 to 0.4; Alpine only on the crest (e >= 0.85). None changed the result; all reverted.
3. **Snow melt rebalanced (user decision 2026-11-24, deviation D-6.4):** `snow.melt_threshold` 0.35 to 0.15 (range 0.3-0.45 to 0.1-0.45), `snow.melt_rate` 0.3 to 3.0 (range 0.2-0.5 to 0.2-5.0), and the constraint `precipitation.snow_threshold <= snow.melt_threshold` removed (snow and melt can overlap between 0.15 and 0.3). A `melt_rate` sweep at threshold 0.30 plateaued at 0.30 low snow and 0.63 alpine, so the threshold had to move. Forced by the redefined spring-melt test (D-6.5: snow below elevation 0.6 under 10% of its Winter amount by Spring week 10, alpine 70%+ retained at week 13 and under 15% by week 20). Measured 0.048 / 0.84 / 0.088. Pipeline goldens (`weather_pipeline`, `weather_layers`) re-recorded.
4. **Winter-snow bar (user decision 2026-11-24, deviation D-6.6):** `winter_snow` accumulation measured 0.615 against > 0.70 with the 0.1 per-cell bar: the leeward flank (half the elevation > 0.6 cells) is in a rain shadow and holds 0.07-0.08 snow. The per-cell bar is now `snowPack > 0.05`, and the test also asserts windward mean snow exceeds leeward. Measured 90 of 96 cells (0.9375), windward 0.451, leeward 0.232.
5. **Lapse-rate retune (user decision 2026-11-24, deviation D-6.7):** with `solar.lapse_rate` 0.15 added (ca-pipeline amendment), the D-6.4 melt constants no longer held (low@10 0.119, alpine@20 0.748; rain shadow 1.63). Re-tuned in order: Alpine biome baseline raised to remove the double count (spring 0.22 to 0.36, summer 0.40 to 0.58, autumn 0.24 to 0.38, winter 0.08 to 0.22); `snow.melt_rate` 3.0 to 4.5 (`melt_threshold` stays 0.15; returning toward 0.35/0.3 fails low@10 by a wide margin); `rain_shadow` preset moisture fill 0.8 to 0.7 and wind speed 0.7 to 0.5 (at 0.8 moisture the ratio plateaued near 1.85; at 0.7 and speed 0.5 it is 2.62). Final: coastal 5.19, rain shadow 2.62, snow fraction 0.958 (windward 0.454 > leeward 0.257), spring melt low@10 0.079, alpine@13 0.81, alpine@20 0.054 (no margin under 15%). Both goldens re-recorded.

**Amended 2026-11-18 (world-sim review).** Status stays `Approved`. Amended 2026-11-18 (world-sim review decisions; user-approved designs in the specs referenced below).

## Draoi layer amendment (2026-11-21)

The pure-simulation part of this feature moves into `DraoiHexWorldWeather` with the rest of the DraoiHexWorldWeather sim; the stage adapter, commands, save participant, debug wiring and content data stay in CoW. The split follows the "Draoi layer amendment" in @docs/specs/applications/cow/systems/draoihexworldweather/draoihexworldweather.md. The detailed section-by-section split is written when this feature is planned (#6 in the build order), not now.
