# Feature Spec: DraoiHexWorldHydrology Presets & Regression

**Parent:** @docs/specs/applications/cow/systems/draoihexworldhydrology/draoihexworldhydrology.md (Feature 6)
**Status:** Done (2026-11-17, user, after the locked-GDD alignment)
**Design source:** the locked GDD `C:\GitHub\DesignDocs\COW\Output Docs\GDD\08_SystemsDeepDive\A5_Hydrology\` (locked 2026-11-17: `A5_AuthoringDebug.md` §5 presets and §6 regression, `A5_EdgeCaseMatrix.md` EC-15 to EC-19 reachability, `A5_TuningParameters.md` §11 pattern targets). The GDD owns design intent (AD-003). Aligned to it (aligned to locked GDD 2026-11-17). The user decisions of 2026-11-17 win where they differ (see "GDD differences").
**Depends on:**
- DraoiHexWorldHydrology Feature 1 (`HydrologyFields`, `HydrologyTerrain`, parameters, `Initialise`).
- DraoiHexWorldHydrology Feature 2 (`Step`, `WaterTotals`, `Passability`, `WaterInput`, `FixedWaterInput`, `RebaselineStorage`, the balance tolerance, golden AC 27). The loader, selectors and test-side field builder need only Feature 1 (built); the driver needs Feature 2's `WaterInput` task; `ApplyHydrologyPreset` needs its `RebaselineStorage` task; every scenario, balance and golden test needs Feature 2 Done.
- DraoiHexWorldHydrology Feature 3 (`hydrology-module.plan.md`, CoW) owns `BuildHydrologyTerrain` (readiness amendment D3). This feature only consumes it.
- World Generation (built): `ReachabilityValidator`, Small presets, `INavigationProfile`.
- World Generation consumer amendment 8 (basin table and bed elevation in the world record; `consumer-amendments.plan.md` row 14, Pending) for the real-world tests (R-Reach on generated worlds, generated-world R-Balance, goldens).
- Dia `Testing/CellLayerGolden.h` (built).
- The coupled test also needs DraoiHexWorldHydrology Feature 3 (DraoiHexWorldWeather Features 1-3 and 8 are built), and is `SLOW_` and blocked until Feature 3 is built.
**Amended 2026-11-18 (world-sim review, user decisions):** see "World-sim review amendment" below.

**Consumed by:** DraoiHexWorldHydrology Feature 5 (`cow.hydro.preset`), HydrologyTestbed (scenario files reference presets by name; not specced), FullWorldTestbed (R-Reach also runs there when the order includes `hydro`).

## Summary

Four scenario presets as data files (melt pulse, wet then dry, ice age, flash flood and fords), a pure `ApplyHydrologyPreset` that puts a `HydrologySimulation` into the preset's start state, and a **scripted input driver** that plays the preset's weekly inputs in place of DraoiHexWorldWeather. Then the regression suite:
- per-scenario numeric checks on hand-built grids;
- **R-Reach**, a 100-year reachability run on every World Generation Small preset (`SLOW_`, see "Readiness amendment");
- per-scenario layer goldens;
- the water balance over every scenario.

Presets are **scenarios** (forced inputs and a forced start state). None changes a tuning constant. Packs remain the tuning path (the same rule as DraoiHexWorldWeather's presets).

## Goals

1. Four preset files in a **selector-based** format that is world-independent, so the same file runs on the hand-built test grids and on World Generation Small worlds and HydrologyTestbed's worlds.
2. `ApplyHydrologyPreset` is deterministic and atomic, and reaches the same state whatever the simulation held before.
3. A `ScriptedWaterInput` plays a preset's weeks with no DraoiHexWorldWeather and no RNG. Real DraoiHexWorldWeather can drive the same presets in HydrologyTestbed.
4. Every scenario has numeric regression checks with named thresholds. Where no number exists yet the threshold is **TBD** and the first run records the real value.
5. **R-Reach** proves floods, ice and a four-decade cold phase never cut a region off and never make a corridor or crossing `Deep`.
6. Layer goldens exist for every preset × seed, so later changes to the pipeline show as a per-layer diff.
7. The water balance closes over every scenario.

## Non-Goals

- The `cow.hydro.preset` command, its help and registration (Feature 5). This feature supplies the loader and `ApplyHydrologyPreset`.
- Applying a preset at a capture boundary while a step is in flight (Feature 3). `ApplyHydrologyPreset` runs only when no step is in flight. The module schedules it.
- The HydrologyTestbed scenario files, check lines and walkthrough (HydrologyTestbed, using WeatherTestbed's `cow.scenario` envelope). A scenario names a preset, for example `cow.hydro.preset name=melt_pulse`. It does not embed one.
- New hydrology mechanics. If a check fails, only the allowed tuning levers below may change.
- The base golden of Feature 2 (AC 27). This feature adds scenario goldens and does not duplicate it.
- Performance gates. Run time is reported only.

## Design

### Preset format: DraoiHexWorldHydrology-owned files, not the scenario envelope

**Decision for this spec:** presets are DraoiHexWorldHydrology-owned files `Cluiche/Assets/CoW/Global/Hydrology/Presets/<id>.hydro_preset.json` with envelope `{"format": "draoi.hydro_preset", "version": 1}`. This follows DraoiHexWorldWeather's built pattern (`<id>.weather_preset.json`, `draoi.weather_preset`). The loader and types are Draoi; the files and catalogue are CoW (see "Readiness amendment").

Why not `.scenario.json`: WeatherTestbed's `cow.scenario` envelope holds a flat list of **command lines**, a watch text and checks. It cannot carry a weekly input script or a start-state recipe. HydrologyTestbed's scenario files (in the `cow.scenario` envelope) reference a preset by a setup line `cow.hydro.preset name=<name>`, exactly as WeatherTestbed's scenarios reference DraoiHexWorldWeather's presets. The directory name uses `Presets/` (matching DraoiHexWorldWeather), not the lower-case `presets/` in the brief (flagged).

Loaded through the same strict rules as Feature 1's parameter file: an unknown key is invalid and loading is all-or-nothing.

```json
{
    "format": "draoi.hydro_preset", "version": 1,
    "name": "melt_pulse",
    "startWeek": 0,
    "selectors": {
        "mountains": { "op": ">=", "slot": "terrain", "field": "elevation", "value": 0.6 },
        "rivers":    { "op": "==", "slot": "terrain", "field": "is_river", "value": 1 }
    },
    "fills": [
        { "field": "glacier", "value": 0.0, "where": "all" },
        { "field": "soilMoisture", "fraction": 0.8, "where": "all" }
    ],
    "phases": [
        { "weeks": 13, "temperature": { "base": 0.1 },
          "snowPack": { "base": 0.0, "where": [ { "selector": "mountains", "value": 0.9 } ] },
          "waterToGround": { "base": 0.02 } },
        { "weeks": 26, "temperature": { "base": 0.6 }, "waterToGround": { "base": 0.03 },
          "melt": { "where": "mountains", "perWeek": 0.15, "weeks": 6 } }
    ]
}
```

- **Selectors** are `CellSelectorSet` documents (`Draoi/HexWorld/DraoiHexWorld/CellSelector.h`): `ConditionExpr` JSON over `WorldCellFields` plus a `derived` block (the 2026-11-18 amendment and the "Readiness amendment" give the final vocabulary). `"all"` is predefined. Unknown slot, field or selector name, a derived cycle and `maxSteps` below 1 are rejected by `CellSelectorSet`; a selector that resolves to zero cells where a fill or phase uses it is invalid (checked at apply time, because it needs the terrain).
- **Fills** set a start-state field on a selector's cells, in file order: `soilMoisture`, `groundWater`, `surfaceWater`, `glacier`, `ice`, each as an absolute `value` or a `fraction` of the biome capacity (soil and ground only). `basinFill` sets selected basins to a fraction of their spill volume. Values are range-checked per field. Fills run after a fresh `Initialise`-seed of the terrain and clamp to capacity.
- **Phases** are played in order. Each has `weeks` and the four scripted inputs `waterToGround`, `temperature`, `snowPack`, `glacierInput` as `{ base, where: [{selector, value}] }` (later `where` entries win). `temperature` and `waterToGround` may add `seasonAmplitude`, which adds a seasonal swing from a **constant 52-entry table in code** (no libm, so results do not depend on the maths library). `melt` is a convenience for a forced warm pulse: `perWeek` extra `waterToGround` on a selector for `weeks` weeks. A preset's total length is the sum of `weeks`; the driver repeats the last week's inputs past the end unless the caller stops.
- **`startWeek`** (0–51) sets the season the script starts in. It is returned to the caller, not owned.

Limits (validated): at most 16 fills and 16 phases; total weeks ≤ 5,200 (100 years). Selector and derived-field counts follow `CellSelectorSet` (`kMaxSelectors` 32, `kMaxDerived` 16), not a preset-specific cap.

### `ScriptedWaterInput` (the driver)

Feature 2's `FixedWaterInput` supplies **scalar** per-week values (the same for every cell) and has no `snowPack` or `glacierInput`. That is not enough for "heavy mountain snow" or "extreme rain on one catchment" (flagged). So this feature adds its own driver and leaves Feature 2 unchanged:

```cpp
namespace Draoi::HexWorld::Hydrology {
    class ScriptedWaterInput {
    public:
        // Resolves the preset's selectors once, against the WorldCellFields read at build time.
        bool Build(const HydrologyPreset&, const CellSelectorSet&, const WorldCellFields&, String256& err);
        // Fills the per-cell arrays for this week and returns the WaterInput over them.
        // glacierInput is written only where sim.Fields().glacierEligible != 0.
        WaterInput ForWeek(uint32_t week, const HydrologySimulation& sim);
        uint32_t   TotalWeeks() const;
    };
}
```

It owns four per-cell float buffers and writes them each week. `extraWater` is null and `sinks` are neutral. No RNG anywhere. `glacierInput` follows DraoiHexWorldWeather's contract: it applies only on cells DraoiHexWorldHydrology has flagged glacier-eligible. In the cold phase the script keeps `snowPack` high so the glacier counters reach `glacier.onset_years`.

### `ApplyHydrologyPreset`

```cpp
struct HydrologyPresetResult { bool ok; uint8_t startWeek; HydrologyPresetError error; };   // error: key/path + reason, no STL
HydrologyPresetResult ApplyHydrologyPreset(HydrologySimulation& sim, const HydrologyPreset& preset,
                                           const CellSelectorSet& resolved, const HydrologyTerrain& terrain,
                                           const HydrologyParameters& params);
```

Precondition: the simulation is initialised and **no step is in flight**. A violation is an assertion failure in Debug and a returned error in Release.

1. **Validate** against the terrain: every selector used resolves to at least one cell; fills and phases are in range. Any failure returns `ok = false` and changes nothing.
2. **Reset** to a clean base: re-run Feature 1's seeding (lakes full, soil and ground at their init fractions). The result is the same whatever ran before.
3. Apply the fills in order, clamp to capacity, recompute the derived fields (levels, `openWater`, `passability`).
4. **Rebaseline** Feature 2's storage tracking (`HydrologySimulation::RebaselineStorage()`, built by Feature 2) so the first step's balance error does not include the fills.
5. Return `startWeek`.

### The four presets

All run on the fixed-input driver. HydrologyTestbed can also run them **coupled with real DraoiHexWorldWeather**: `cow.hydro.preset name=<n> mode=coupled` applies the **fills only**, and the scenario file's setup lines supply DraoiHexWorldWeather's weather (for example `cow.weather.load_preset name=spring_melt`). The scripted `phases` are then ignored and the reply says so.

| Preset | Start | Phases (provisional values, tuned in HydrologyTestbed) | What to watch |
|---|---|---|---|
| `melt_pulse` | Winter start; glacier 0, dry soil | Heavy snow on the mountain selector over a cold winter; then a warm spring where it melts over a few weeks | The flood moves down the main river over weeks; a flood flag appears at and below the confluence and clears after |
| `wet_then_dry` | Non-lake basins empty | **Wet year** (rain 1.5–2× the base, 52 weeks), then a **dry decade** (rain 0.2× the base, 520 weeks) | Basins fill and a dry basin forms a lake. Then lakes shrink, rivers fall to baseflow and some run dry, lakebeds are exposed |
| `ice_age` | Soil at its init fraction | Cold phase of **20 years** (temperature low, snow pack persistent so `snowYears` accumulates, rain reduced), then a warming ramp of 5 years, then a warm melt pulse | Rivers and lakes freeze, glacier mass grows, lakes fall; on warming the ice retreats and its melt makes a long pulse |
| `flash_flood_fords` | Wet soil on the catchment | 8 normal weeks, **2 weeks of extreme rain** on `upstreamOfCrossing`, 12 recovery weeks | Floods spread over the floodplain near the crossing, the crossing cell stays passable (`Fordable` at worst), floods clear |

The numbers live in the data files, so tuning needs no code change. The 20-year cold phase is the preset's own. The R-Reach test below uses a longer, separate 4-decade cold phase (not a preset).

### Selectors and world independence

The selectors resolve against any `WorldCellFields` built over a `HydrologyTerrain`. A preset that needs a feature a world lacks (`upstream {of: protected}` needs a river with a protected cell) fails apply with the selector named and changes nothing. It does not guess (the DraoiHexWorldWeather rule). Which World Generation seeds and presets give `flash_flood_fords` a valid world is checked in the seed spike (Open Question 2, closed by the fallback rule in the Readiness amendment).

### Terrain assembly for World Generation worlds

R-Reach and the goldens need a `HydrologyTerrain` from a generated Small world. `BuildHydrologyTerrain` is **owned by DraoiHexWorldHydrology Feature 3** (`hydrology-module.plan.md`, CoW; readiness amendment D3) and this feature only consumes it (its AC 30 is covered by Feature 3's own tests). The generated-world tasks need Feature 3's adapter and World Generation amendment 8's basin data on the generated world; until then the hand-built tests proceed.

### Regression suite (all GoogleTests; serial executor unless stated)

Numeric checks run on **hand-built grids** (`Draoi/HexWorld/DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h`: the grids Features 1-2 built, plus a dedicated `MakeRiverWithCrossing`, `MakeColdUplands` and `MakeWetBasin`). They use known geometry, so a failure points at the model. Thresholds are **provisional** and recorded on the first run.

| ID | Scenario | Numeric checks |
|---|---|---|
| R-Melt | `melt_pulse` on a 40-cell chain with a mountain head and a lowland mouth | (a) `riverFlow` at the mouth peaks at week `Wm`, at the head at week `Wh`, and `Wm − Wh = k` with `k ≥ 0` (`k` is **recorded on the first run**. The GDD's expectation (R-Travel and its "Flood travels" target) is a lowland peak 3–10 weeks after the mountain melt peak. Feature 2's release rule moves a pulse's centre of mass about `k / (1 − k)` cells per week: about 5.7 on steep reaches, under 1 on plains, and about 3 on a mixed river (the GDD session's expectation, to confirm on the first run). See Open Question 1); (b) the mouth's peak is lower than the head's (attenuation); (c) some river cell has `flooded = 1` during the pulse and none 10 weeks after the last melt week (**10 TBD**); (d) cumulative `seaOut` over the run equals the input water to tolerance once the tail has drained |
| R-Wet | `wet_then_dry` on a hand-built world with a dry basin and two lakes | (a) the dry basin's `level` rises above its lowest bed during the wet year and its `inundatedWeeks` reaches 104 (DraoiHexWorldEcologySuccession's first-run Lake threshold, `lake_inundation_weeks`; the test reads DraoiHexWorldEcologySuccession's value when DraoiHexWorldEcologySuccession is built); (b) in the dry decade the `level` of every basin at the end is below its value at the start of the decade; (c) lake cells are exposed: some cell has `exposedWeeks > 0`; (d) a river cell reaches `riverFlow < river.low_flow_fraction · meanFlow` (0.1, the same threshold as Feature 5's `river_dry`); (e) the wet-year mean mouth flow exceeds the dry-decade mean (**ratio TBD**) |
| R-Ice | `ice_age` on a cold-uplands grid | (a) during the cold phase some river cells have `ice ≥ freeze.ice_crossing_min` and some lake basins have `iceFraction ≥ freeze.ice_crossing_min`, and both show `Passability::Frozen`; (b) `glacier` mass summed over eligible cells is non-decreasing at each year's end during the cold phase and above zero after `glacier.onset_years + 1` years; (c) at least one cell's `glacierEligible` turns on; (d) in the warming phase the total glacier mass falls every year; (e) the mean mouth flow in the first year of warming exceeds the mean in the last year of the cold phase (**ratio TBD**); (f) a frozen lake does not evaporate, so its `level` stays pinned at its starting spill height for the whole cold phase (amended 2026-12-16; was "below its start") |
| R-Ford | `flash_flood_fords` on a grid with a river and a corridor crossing | (a) `floodedCells > 0` in at least one week of the extreme rain; (b) the crossing cell's `Passability` is never `Deep` in any week; (c) the crossing cell's passability is not `Dry` in at least one week (a guard so the test is not vacuous: the flood reached it); (d) every flood flag is clear `recovery_clear_weeks` after the rain ends (**TBD**, 12 in the script) |
| R-Balance | Every preset, every scenario, 100 simulated years on the World Generation Small worlds for seed 1 (`SLOW_`; hand-built grids for the whole preset length in the default run when under 10 simulated years) | `\|error\| ≤ 1e-4 · max(in, out, 1)` every week (Feature 2's tolerance). Cumulative `\|error\|` over the run stays under `1e-3 ·` cumulative throughput (Feature 2 AC 23) |
| R-Determinism | `melt_pulse` and `flash_flood_fords` on the hand-built grids | Bit-identical fields and totals at 1, 2, 7 and 16 ranges, and serial vs a 3-range executor, over the preset's first 104 weeks (or its whole length if shorter) |

Each check prints its **measured value** (not only pass/fail), so the margin is visible. A check that passes with under 10% margin prints a warning (the DraoiHexWorldWeather rule).

### R-Reach (`SLOW_`)

`ReachLongRun` runs, **for each World Generation Small preset** (the list comes from World Generation's shipped presets, read by the seed spike; seed 1):

1. Build a Small world, `BuildHydrologyTerrain`, `Initialise`, spin up on the driver for 52 weeks.
2. Play a **scripted wet/dry/cold cycle** for **100 simulated years (5,200 weeks)**: a wet year, a dry decade, a normal decade, a 4-decade cold phase (cold temperatures, persistent snow pack, reduced rain), a warm ramp and a melt pulse, then normal weather to the end (exact weeks fixed in the plan; the 4-decade phase is the longest in a row). `ScriptedWaterInput` plays it; `ice_age`'s shorter cold phase is not enough, so this is a dedicated script in the test (`Testing/ReachCycleScript`).
3. **Every week:** assert no `isProtected` cell (corridor, crossing, Hearth, Nexus and world-throne cells) has `Passability::Deep`, and no corridor-site cell is `Deep`.
4. **Every simulated year (week 52k):** run World Generation's `ReachabilityValidator::Validate` with a **test-only `INavigationProfile` decorator** that treats `Deep` cells as water (impassable) and `Frozen` cells as passable. Assert the validation result has the same findings as the unflooded world's own validation (zero new errors): every region is reachable and every protected guarantee holds.

The decorator is a test-only `INavigationProfile` wrapper: `ValidationParams` takes an `INavigationProfile*`, so a Deep-blocking decorator over the terrain-table cost provider expresses "`Deep` is water" with no World Generation amendment (Open Question 3, part 2, closed).

Run time is **reported** (5,200 steps per world), not gated. The suite is `SLOW_` by the 2026-11-17 user decision (see "Readiness amendment"; ACs 23 and 27 no longer say default).

### Coupled R-Reach (`SLOW_`)

`SLOW_ReachCoupledA4A5` runs the same assertions with **real DraoiHexWorldWeather** driving DraoiHexWorldHydrology through `WeatherRunner` + `HydrologyRunner` in World Step order, with the ice-age climate cycle on (DraoiHexWorldWeather Feature 8), 100 years at Small. It is skipped by default (`SLOW_`) and **blocked until DraoiHexWorldWeather Features 1–3 and 8 and DraoiHexWorldHydrology Feature 3 are built**. The plan marks it Blocked; it is not a gate for marking this feature Done.

### Goldens

`Draoi/Tests/DraoiTests/Golden/hydrology_layers.golden.json`, using `CellLayerGolden.h` (`HashLayer`, `GoldenStore::Check`, update with `DIA_UPDATE_GOLDEN=1`).

- **Scope:** the eight base layers (`hydro.soil_moisture`, `hydro.ground_water`, `hydro.surface_water`, `hydro.river_flow`, `hydro.flooded`, `hydro.ice`, `hydro.glacier`, `hydro.passability`) for each of the **4 presets x seeds 1-3 at Small**, fixed driver (`ScriptedWaterInput`), serial executor, after **52 weeks**: **96 hashes**.
- **Keys:** this feature owns the `scenario/<preset>/seed<N>/<layer>` keys; Feature 2 owns `pipeline/`. Add, never overwrite the other prefix.
- 52 weeks covers the whole of `melt_pulse` and `flash_flood_fords`, and only the first year of `wet_then_dry` (the wet year) and `ice_age` (the first cold year). The long behaviour is covered by R-Wet and R-Ice. That is a deliberate limit.
- A golden diff reports the preset, seed, layer, changed-cell count and first cell, and follows the repo's summary-only report.

## Public API

`Draoi::HexWorld::Hydrology` (pure sim, Draoi) and CoW content. No STL in public APIs (`DynamicArrayC`, `String64`/`String256`, fixed-capacity arrays):

| File | Contents |
|---|---|
| `Draoi/HexWorld/DraoiHexWorldHydrology/HydrologyPreset.h/.cpp` | `HydrologyPreset`, `LoadHydrologyPreset`, `kHydrologyPresetFormat`, the validation rules (no `ResolveSelector`) |
| `Draoi/HexWorld/DraoiHexWorldHydrology/HydrologyPresetApply.h/.cpp` | `ApplyHydrologyPreset`, `HydrologyPresetResult` |
| `Draoi/HexWorld/DraoiHexWorldHydrology/ScriptedWaterInput.h/.cpp` | The driver |
| `Draoi/HexWorld/DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h` | Gains `MakeRiverWithCrossing`, `MakeColdUplands`, `MakeWetBasin` (additive; shared with Features 1-2) |
| `Draoi/HexWorld/DraoiHexWorldHydrology/Testing/HydrologyTestFields.h` | Test-side builder of a `WorldCellFields` over a hand-built terrain and simulation (`terrain.*` and `hydro.*` via `RegisterHydrologyFields`) |
| `Draoi/HexWorld/DraoiHexWorldHydrology/Testing/ReachCycleScript.h/.cpp` | The R-Reach wet/dry/cold script and the `Deep`-blocking `INavigationProfile` decorator |

`BuildHydrologyTerrain` is Feature 3's (CoW). `HydrologySimulation::RebaselineStorage()` and `HydrologyFieldContribution.h` (`hydro.*` including `hydro.basin_kind`) are built. Preset files live under `Cluiche/Assets/CoW/Global/Hydrology/Presets/`.

## Acceptance Criteria

### Loader and selectors
1. All four shipped preset files load. A copy with each of these edits is rejected with the offending key named: unknown top-level key, unknown selector clause, unknown selector name, `min > max`, a field value out of range, an unknown fill field, an unknown phase input, a wrong `format`, a wrong `version`, more than the stated limits, a phase with `weeks` of 0.
2. Loading never partially succeeds: on failure no `HydrologyPreset` is produced. It does not touch a `HydrologySimulation`.
3. (Re-expressed in the kit vocabulary, 2026-12-13.) Boundaries are inclusive: `>=` and `<=` on `terrain.elevation`, `terrain.latitude` and a derived `distance {from: river}` select the boundary cells. Clauses AND together via `and`. `terrain.water_source`, `terrain.is_river`, `terrain.is_protected` and `hydro.basin_kind` (`== lake`, `== dry`, `!= none`) select the expected cells on a hand-built terrain. Every `hydro.*` field reads committed state by cell index.
4. (Re-expressed.) A derived `upstream {of: protected, maxSteps}` field with `== 1` selects exactly the cells whose downstream path reaches a `terrain.is_protected` river cell within `maxSteps` steps on a hand-built river with a protected cell, and nothing on a terrain with none.

### `ApplyHydrologyPreset`
5. After apply the state is bit-identical whether the simulation was fresh, had run 20 weeks first, or had earlier fills (one test per case).
6. Fills apply in file order (a later fill overwrites). A `fraction` fill equals fraction × biome capacity. Fields not named hold the seeded values. Values clamp to capacity.
7. `basinFill` sets the named basins to the fraction of their spill volume and the derived fields (levels, `openWater`, `passability`) are consistent.
8. A selector used by a fill or phase that resolves to zero cells makes apply fail with the selector named and the simulation byte-identical (atomicity).
9. Apply with a step in flight returns an error without mutating.
10. The same preset applied twice gives identical state. The first `Step` after apply has `|error|` within tolerance (the storage baseline is reset).

### `ScriptedWaterInput`
11. For a hand-built preset with known phases, `ForWeek` yields the expected per-cell `waterToGround`, `temperature` and `snowPack` in each phase, with a `where` override on its selector only and the base elsewhere. `melt` adds its extra water on its weeks only.
12. `glacierInput` is written only on cells with `glacierEligible != 0`, and is zero elsewhere.
13. The seasonal term is exactly the code's 52-entry table. Two runs give identical buffers. No RNG is used.
14. Past the last phase the last week's inputs repeat. `TotalWeeks` equals the sum of the phase weeks.

### Scenarios
15. **R-Melt**: checks (a)–(d) pass with their thresholds. The measured `k`, the attenuation and the flood weeks are printed.
16. **R-Wet**: checks (a)–(e) pass. The measured levels, exposure weeks and flow ratio are printed.
17. **R-Ice**: checks (a)–(f) pass. The measured freeze weeks, glacier mass at the cold phase end and the warming melt ratio are printed.
18. **R-Ford**: checks (a)–(d) pass. The measured peak flooded count and the crossing's worst passability are printed.
19. Every preset runs its whole length on its grid with no NaN, no infinity and every field inside its range (the Finish pass clamps).
20. **R-Balance**: every scenario holds the weekly tolerance and the cumulative drift limit of Feature 2 (AC 22 and 23) for its whole length.
21. **R-Determinism**: `melt_pulse` and `flash_flood_fords` are bit-identical at 1, 2, 7 and 16 ranges and with `SerialExecutor` over their first 104 weeks (or whole length if shorter).
22. A check that passes with under 10% margin prints a warning. Each scenario prints its measured values.

### Reachability
23. `SLOW_HydrologyReach.ReachLongRun` (skipped by default) plays the scripted cycle (including the 4-decade cold phase) for 100 simulated years at Small on each World Generation Small preset, seed 1.
24. In every week of every run, no `isProtected` cell and no corridor-site cell has `Passability::Deep`.
25. In every simulated year of every run, `ReachabilityValidator` with `Deep` cells as water and `Frozen` cells as passable reports the same findings as the unflooded world: every region reachable, no new guarantee failure.
26. The test's decorator treats `Deep` as blocked and `Frozen`, `Wet`, `Fordable` and `Dry` as passable (a unit test on a hand-built world proves a planted `Deep` ring cuts a region off and the validator reports it, so the assertion is not vacuous).
26a. **Version-1 worlds:** on a `basinsFromLakesOnly` world (lakes pinned, always `Deep`), no protected cell (corridor, crossing, Hearth, Nexus, world-throne) is `Deep`: they are `Fordable`. A hand-built lake-only world with a crossing on a lake cell proves it, and the validator still passes with `Deep` as water.
27. `SLOW_HydrologyReach.ReachCoupledA4A5` exists, is skipped by default, and is marked Blocked in the plan on DraoiHexWorldHydrology Feature 3 only.

### Goldens
28. The 96 layer hashes (4 presets x 3 seeds x 8 layers, 52 weeks, serial executor, `scenario/` keys) match the committed golden file. Changing a pipeline constant makes the failure name the preset, seed, layer, changed-cell count and first cell.
29. Every preset applies on each of the seeds 1–3 at Small (or the seed set is amended by the seed spike under Open Question 2).

### Terrain adapter
30. (Owned by Feature 3, consumed here; Feature 3's tests prove it. Here it is exercised through ACs 23-25 and 28.) `BuildHydrologyTerrain` on a generated Small world yields a terrain that `Initialise` accepts, with `isProtected` equal to the union of corridor sites, `Pass` cells, `RiverCrossesBarrier` cells and Hearth, Nexus and world-throne site cells (Feature 1 AC 14), and the basins from amendment 8. It is deterministic.

## Files Touched

| File | Change |
|---|---|
| `Draoi/HexWorld/DraoiHexWorldHydrology/{HydrologyPreset,HydrologyPresetApply,ScriptedWaterInput}.h/.cpp`, `Testing/HydrologyTestFields.h`, `Testing/ReachCycleScript.h/.cpp` | New (Draoi) |
| `Draoi/HexWorld/DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h` | Edited, additive: three new grids |
| `Cluiche/Assets/CoW/Global/Hydrology/Presets/{melt_pulse,wet_then_dry,ice_age,flash_flood_fords}.hydro_preset.json` | New (CoW) |
| `Draoi/Tests/DraoiTests/TestHydrologyPreset.cpp`, `TestHydrologyPresetApply.cpp`, `TestScriptedWaterInput.cpp`, `TestHydrologyRegression.cpp`, `TestHydrologyReach.cpp`, `TestHydrologyGolden.cpp` | New (Draoi tests, `DraoiTests.vcxproj`) |
| `Cluiche/CoW/Tests/Draoi/TestHydrologyPresetCatalogue.cpp`; `TestCoWHydrologyShipped.cpp` | New / edited (CoW): shipped files load and apply, catalogue and `PathStore` resolution |
| `Draoi/Tests/DraoiTests/Golden/hydrology_layers.golden.json` | Edited: adds the `scenario/` entries (Feature 2 owns `pipeline/`) |
| `DraoiHexWorldHydrology.vcxproj`, `DraoiTests.vcxproj`, `CoWTests.vcxproj`, `CoW.vcxproj` (+ filters) | Via `dia docs vcxproj-add` |
| CoW `pipeline.toml` | Deploys `Global/Hydrology/Presets/` (if not already covered) |

No Feature 2 amendments remain (`RebaselineStorage()` and the `pipeline/` prefix are built into Feature 2). No World Generation amendment (Open Question 3 closed). No Dia files are added or edited. A future need for a Dia change would stop and be flagged.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| PD-004 | No STL in public APIs | Preset, selector, result and driver types use Dia containers and string types. Test-only code may use STL privately, as World Generation's tests do |
| AD-001 | Ask permission before Dia edits | None. `CellLayerGolden.h` is built and only consumed |
| AD-002 / PD-011 to PD-014 | Layer boundary | Pure sim, loader, driver and test helpers in Draoi (no modules); preset files, catalogue and command wiring in CoW |
| AD-003 | GDD owns design intent | Scenario shapes follow the locked GDD (2026-11-17). Thresholds the GDD does not give stay provisional and are listed for fold-back |
| DFS-002 | `Run` reads only the captured working copy | Presets and the driver act on the committed state and the `WaterInput` between steps, never inside `Step`. The driver writes its own buffers, not module state |
| Parent R-Reach (Decision 3) | Floods are temporary, corridors and crossings stay fordable, ice never blocks | ACs 23–26 prove it every week and every simulated year |

## GDD differences

| GDD draft | This spec |
|---|---|
| Presets: `melt_pulse`, `wet_year`, `drought_decade`, `ice_age`, `chain_lakes`, `fixed_input` | Four presets (user decision): `melt_pulse`, `wet_then_dry` (the GDD's `wet_year` and `drought_decade` joined into one scenario), `ice_age`, and a new `flash_flood_fords`. `chain_lakes` is covered by Feature 2's hand-built chained-basin test (AC 14), and `fixed_input` is the driver itself, not a preset |
| `ice_age` pins DraoiHexWorldWeather's ice-age cycle to its cold phase for 20 years, then unpins | The preset scripts its own inputs (no DraoiHexWorldWeather). The DraoiHexWorldWeather-coupled cycle is covered only by the `SLOW_` R-Reach |
| R-Balance, R-Reach, R-Determinism, R-Golden, R-Travel | R-Balance, R-Reach, R-Determinism, R-Golden as listed. R-Travel becomes **R-Melt** with a different check (see below) |
| R-Travel: lowland peak 3–10 weeks after the mountain peak (the first run records the real value) | R-Melt also records `k` on the first run and asserts no number until it is known. The GDD expectation (3–10 weeks) is the target. On a short test chain the lag can be smaller, since it scales with river length (Open Question 1) |
| R-Reach covers "every preset" with the ice-age cycle on | R-Reach runs the World Generation Small presets with a scripted 4-decade cold phase. The coupled DraoiHexWorldWeather+DraoiHexWorldHydrology version is `SLOW_` and blocked |
| R-Determinism: deferred vs synchronous with DraoiHexWorldWeather, 104 weeks | Here: range counts only, on the pure simulation. Deferred-vs-synchronous with DraoiHexWorldWeather needs Feature 3 and DraoiHexWorldWeather, so it belongs to Feature 3's test plan (parent Test Strategy) |
| R-Golden: presets × seeds 1–3 at Small | As described, 52 weeks, with the prefix rule |

## Test Plan

TDD per the project rule, in this order:
1. Preset loader and selectors (no simulation).
2. `ScriptedWaterInput`.
3. `ApplyHydrologyPreset` (includes `RebaselineStorage`).
4. The terrain adapter (needs amendment 8 data).
5. R-Melt, R-Wet, R-Ice, R-Ford on hand-built grids, **recording the measured values on the first run and then fixing the thresholds from them**, with the user's sign-off on any threshold the spec leaves TBD.
6. R-Balance and R-Determinism.
7. The `Deep`-blocking decorator and its unit test, then `ReachLongRun`.
8. Goldens (`DIA_UPDATE_GOLDEN=1` once, reviewed).
9. The `SLOW_` coupled test as a skipped stub.

The scenario tests are integration-style and run serial. Scoped `--filter="*Hydrology*"` while iterating. One full run at the end with `--shards 2`. `SLOW_` tests are skipped by default. **No mutation checks.** The gap audit and edge pass is an explicit last plan task, and the Observation scan runs at verify.

### Allowed tuning levers if a check fails

In order: the preset data values; the `cow.hydro_params` sidecar defaults (`Global/Hydrology/hydro_parameters.schema.json`; Feature 1's table no longer exists); then **stop and flag** for the GDD owner (a mechanic in Feature 2). Every change is appended to a **Tuning log** in this spec's Status section (parameter, old, new, test that forced it). A changed default is a new GDD fold-back item.

## Open Design Questions

1. **Does a flood "travel for weeks" in Feature 2's model?** *Largely answered by GDD §7.2 (aligned to locked GDD 2026-11-17):* each cell passes on `k` of its water in the same week, so a pulse's centre of mass moves about `k / (1 − k)` cells per week (5.7 on steep reaches, under 1 on plains) and piles up in the lowlands. The lag therefore depends on river length and slope, and R-Melt still records it on the first run. The original worry follows. The cascade moves water down a whole river in one step: a head pulse reaches the mouth in the same week, attenuated by the release rates, with a tail over later weeks. The user's expected check is "the melt peak arrives at the mouth *k* weeks after the head". With high release rates, the peak at the mouth may land in the **same** week or one week later, so `k` could be 0 or 1. The melt itself (snow melting over several weeks, ground water baseflow) is what spreads the peak, not routing. This is the same worry as Feature 2's Open Question 3. R-Melt therefore records `k` and does not assume a value. If `k` is too small to show "floods take weeks", the answer is a tuning change (`r_max` lower), and if that is not enough, a Feature 2 design question (route a share of flow with a one-week delay).
2. **Does every World Generation Small preset × seed 1–3 have a river with a crossing for `flash_flood_fords`?** The preset needs one, and World Generation does not promise it for every seed. If a seed lacks one, options are: choose the nearest river-crossing site as a fallback, change the golden seed set for this preset (user decision, since seeds 1–3 are fixed), or accept "not applicable" for that cell of the golden grid. The seed spike reads the seeds before anything is built. **Closed 2026-12-13:** fallback site rule in the Readiness amendment.
3. **How long does R-Reach take, and can the validator treat `Deep` as water?** 5,200 weekly steps on a Small world for each World Generation preset is a lot for the default suite and its time is unmeasured (report-only per the parent, but a slow default test hurts every run). If it is too slow, the user decides: fewer simulated years, fewer presets in the default run, or `SLOW_`. Separately, the validator takes an `INavigationProfile`: if it cannot express a per-cell block, a CoW-side World Generation change is needed. Part 2 is closed (the decorator wraps the cost provider). Part 1 is moot: R-Reach is `SLOW_`.

## World-sim review amendment (2026-11-18)

**Each item supersedes any contradicting text in this spec.** Full list: @docs/specs/applications/cow/systems/draoihexworldhydrology/draoihexworldhydrology.md.

Selectors: @docs/specs/applications/cow/systems/worldstep/worldsim-kit.md section 4.

| # | Item | Supersedes |
|---|---|---|
| 1 | Preset `selectors` use **`CellSelectorSet`**: DiaCondition `ConditionExpr` over `WorldCellFields`, plus a `derived` block of computed spatial fields. The bespoke clause set and its AND-combiner are deleted | Goals 1 ("selector-based format"); Design "Selectors" bullet ("Allowed clauses ..."); the `selectors` block in the format example; `ResolveSelector` and `Build(...)` "resolves selectors once"; "Selectors and world independence" |
| 2 | Clause mapping below. DraoiHexWorldHydrology contributes its committed fields to `WorldCellFields` under slot `hydro`, including `hydro.basin_kind` | See table |
| 3 | `derived` fields use the DiaPathfinding helpers (`MultiSourceDistance`, `FloodRegion`); basin classification may use `PriorityFlood` / `ConnectedComponents` | Any local `distanceToRiver` / `upstreamOfCrossing` computation |
| 4 | Selector validation (unknown field, unknown selector, cycle) comes from `CellSelectorSet`. A selector that resolves to zero cells still fails apply with the selector named and the sim byte-identical | ACs "Loader and selectors" 1, 3, 4 and 8 (re-expressed in the new vocabulary) |
| 5 | HexWorldEditor's scenario editor validates presets with the same `WorldCellFields` vocabulary | New |

| Old clause | New expression |
|---|---|
| `river` / `crossing` | `terrain.is_river` / `terrain.is_crossing` |
| `basin` | `hydro.basin_kind` (DraoiHexWorldHydrology contributes it) |
| `distanceToRiver {min, max}` | `derived` `distance {from: river}` with `>=` / `<=` |
| `upstreamOfCrossing {maxSteps}` | `derived` `upstream {of: crossing, maxSteps}` `== 1` |

## Draoi layer amendment (2026-11-21)

The platform gained the Draoi layer (PD-011 to PD-014, @docs/specs/applications/draoi/draoi.md). This amendment follows the World-Sim Kit's "Draoi layer amendment" (@docs/specs/applications/cow/systems/worldstep/worldsim-kit.md). Design decisions and the status line are unchanged. Nothing was built, so no code moves. It supersedes contradicting text above, including file paths.

Presets and the regression suite stay in CoW (content data and commands): `Global/Hydrology/Presets/` files, the `cow.hydro.preset` loader, `cow.hydro_params` pack handling and the DraoiHexWorldAssetBundle pack participant.

**Moves.** The selector engine is `CellSelectorSet` and `WorldCellFields` in `DraoiHexWorld`. DraoiHexWorldHydrology's contribution (slot `hydro`, including `hydro.basin_kind`) is a registration function in `DraoiHexWorldHydrology` that CoW calls on `WorldGenerationComplete`. Scenario and regression tests that need only the sim (golden layer hashes via `CellLayerGolden.h`, pattern targets, R-Reach) run against the package; the coupled DraoiHexWorldWeather+DraoiHexWorldHydrology test is a CoW integration test (still `SLOW_`). `HydrologyTestGrids.h` and scenario helpers ship in `DraoiHexWorldHydrology/Testing/`. ACs are unchanged. No new open question.

**Plan.** Re-planned 2026-12-13 (see the Readiness amendment).

## Status

**Status:** Approved (2026-11-17, user, after the locked-GDD alignment). Written from the user's decisions of the same day:
- four shipped scenarios, all on the fixed-input driver, with HydrologyTestbed able to run them with real DraoiHexWorldWeather;
- per-scenario numeric checks with thresholds provisional where no number exists;
- the default R-Reach GoogleTest (100 years, wet/dry/cold cycles including a 4-decade cold phase, every World Generation Small preset, `Deep` as water, reachability re-run every year, corridors and crossings never `Deep`) and the `SLOW_` coupled DraoiHexWorldWeather+DraoiHexWorldHydrology test, blocked until DraoiHexWorldWeather is built;
- layer goldens via `CellLayerGolden.h` for the presets × seeds 1–3 at Small, 52 weeks;
- the water balance holding over every scenario.

Aligned to the locked GDD on 2026-11-17. Approval is a separate step. 
**Tuning log:**
- No parameters or preset data were changed. Tuning attempts on R-Wet (dry-phase waterToGround 0.004 -> 0.001 -> 0.0, and head source cleared) were all reverted and did not fix the lake checks.
- User-approved first-run thresholds (2026-12-15), with measured values:
  - R-Melt: k = 33 weeks vs GDD 3-10 (still asserts only k >= 0); flood clear gap 35 weeks vs spec 10.
  - R-Ford: the last flooded week is rain end + 17 (all flood flags clear from rain end + 18) vs spec 12 (cell 72 mouth); a flag is still set at rain end + 12.
  - R-Wet: wet/dry mean mouth flow ratio asserted > 2.0 (measured 2.63).
  - R-Ice: first-warming/last-cold mean mouth flow ratio asserted > 2.0 (measured 3.63); the glacier melts fully in the first warming year, so check (d) is a strict fall while the previous year end is > 0, then stays 0.
- R-Wet b, c, d resolved 2026-12-16 (two causes, both rig/preset data, no model change): (1) `wet_then_dry` omitted `temperature`, which reads as 0, so lake evaporation (`basin.evap_rate` x temperature) was 0 and lakes never receded; shipped file and `kWetThenDryJson` now set `temperature` 0.4 (wet year) and 0.8 (dry decade), measured wet/dry flow ratio 7.85; (2) `HydrologyTestFields` sets every biome to Grassland, so `exposedWeeks` (Lake-biome cells only) could never count; the R-Wet test now gives lake footprints the Lake biome and re-runs `Initialise`. b, c (max 243 weeks), d are asserted. Fold-back item 1 is closed.
- R-Ice f amended 2026-12-16 (user): confirmed `iceFraction` = 1.0 from week 2, so open-cell evaporation is 0 and the lake stays at spill 9.0 for all 1,040 cold weeks. Check (f) now asserts the level is pinned at its start (never above, end equal). R-Ice is fully asserted.
- Open GDD fold-back items:
  1. Closed 2026-12-16. R-Wet b, c, d were a missing preset temperature and a rig biome gap (see above). Fold-back for the GDD: a frozen lake does not evaporate and holds its level through an ice age (R-Ice f); lake drawdown needs temperature above freezing. `wet_then_dry` now sets temperature 0.4 / 0.8.
  2. k = 33 weeks vs GDD 3-10 (Open Question 1).
  3. Shipped presets omit temperature (reads as freezing) and use 0-1 elevation thresholds that select only 3-11 cells on non-highlands worlds.
  4. wet_then_dry is not applicable on archipelago and highlands (no dry basins).
  5. Continental and default worlds are bit-identical on seed 1.

Plan: [hydrology-presets-and-regression.plan.md](hydrology-presets-and-regression.plan.md) (re-planned 2026-12-13 for the Draoi layout, not started).

Amended 2026-11-18 (world-sim review decisions).

## Readiness amendment (2026-12-13)

Written against built code: F1 is built (`Draoi/HexWorld/DraoiHexWorldHydrology/`, namespace `Draoi::HexWorld::Hydrology`, `Testing/HydrologyTestGrids.h`, `Testing/HydrologyTestParams.h`, `HydrologyFieldContribution.h` with `RegisterHydrologyFields` including `hydro.basin_kind`). Weather's split is the template (Draoi: `WeatherPreset`, `WeatherPresetApply`, tests in `Draoi/Tests/DraoiTests/`, golden `weather_layers.golden.json`; CoW: preset files, catalogue, `TestWeatherPresetCatalogue.cpp`, `TestCoWWeatherShipped.cpp`). **Each item supersedes contradicting text above.**

### Decisions (user, 2026-12-13)

| # | Decision |
|---|---|
| D1 | **Layer split.** Loader, types, `ApplyHydrologyPreset`, `ScriptedWaterInput`, test grids, field builder, reach script and decorator, and all sim-only tests are Draoi. Preset JSON files, the catalogue/`PathStore` test and the shipped-file tests are CoW. |
| D2 | `HydrologyTerrain::isCrossing` is renamed `isProtected` (Feature 2 Task 0b). This feature uses `isProtected` everywhere; selectors read `terrain.is_protected`. |
| D3 | `BuildHydrologyTerrain` is owned by Feature 3 (`hydrology-module.plan.md`, CoW). This feature only consumes it. R-Reach on real worlds needs Feature 3 and World Generation amendment 8. The old AC 30 and the "Terrain assembly" task here are removed. |
| D4 | Preset format id is **`draoi.hydro_preset`** (was `cow.hydrology_preset` in this spec and `cow.hydro_preset` in the plan). Weather hard-codes `kWeatherPresetFormat = "draoi.weather_preset"`; hydrology exports `kHydrologyPresetFormat`. `WorldSimNames.h` `PresetFormat` still builds `cow.*` and is being fixed to `draoi.*` by Feature 3's first CoW task: the CoW catalogue code must use that helper (not a literal) and depends on that fix. File name is `<id>.hydro_preset.json` under `Cluiche/Assets/CoW/Global/Hydrology/Presets/`. |
| D5 | World Generation amendment 8 (`worldgeneration/consumer-amendments.plan.md` row 14) is Pending. Tasks needing a real generated world are marked "needs WorldGen amendment 8 (consumer-amendments row 14) Done". |
| D6 | **Seed fallback site rule.** If a Small preset x seed (1-3) has no river cell with a protected cell on it, `flash_flood_fords` applies its extreme rain to `upstream {of: protected}` computed with a fallback `protected` set: the river cell nearest (hex steps, ties to lowest cell index) to any `terrain.is_protected` cell. If the world has no river at all, that preset x seed is "not applicable" and absent from the golden (the golden count is then reduced and the seed spike records the list). The rule is data in the preset's `derived` block plus a test-side helper; it never changes the shipped selector semantics. |
| D7 | **R-Reach is `SLOW_`** (decision 2026-11-17, now in the spec): ACs 23 and 27 and the "R-Reach" section say so. `SLOW_HydrologyReach.ReachLongRun` and the coupled stub `SLOW_HydrologyReach.ReachCoupledA4A5`. Run with `dia run googletest --all --layer draoi --filter="SLOW_HydrologyReach*" --shards 2` (the CLI's `--all` includes SLOW_ suites; the default excludes them). The coupled stub is Blocked on DraoiHexWorldHydrology Feature 3 only (Weather Features 1-3 and 8 climate cycles are built). |
| D8 | **Validator.** `ValidationParams` takes an `INavigationProfile*`; a `Deep`-blocking decorator wraps the terrain-table cost provider. **No World Generation amendment is needed**; Open Question 3 (part 2) and old Task 0's flag are closed. |
| D9 | **Preset JSON key casing** follows Weather's built presets: camelCase keys (`soilMoisture`, `groundWater`, `surfaceWater`, `waterToGround`, `snowPack`, `glacierInput`, `seasonAmplitude`, `basinFill`, `startWeek`); selectors are `ConditionExpr` JSON (`op`, `slot`, `field`, `value`) with a top-level `derived` block, as in `spring_melt.weather_preset.json`. Layer ids are `hydro.<snake_case>`. |
| D10 | **Limits.** Selector and derived counts follow `CellSelectorSet` (32 selectors, 16 derived; checked in `CellSelector.h`); the "12 selectors" limit is gone. Fills <= 16, phases <= 16, total weeks <= 5,200 stay. |
| D11 | **`hydro.basin_kind`** is read from committed state (`none 0, lake 1, dry 2`, `HydrologyFieldContribution.h`). `ScriptedWaterInput::Build` resolves selectors once against the `WorldCellFields` at build time; presets should not select on time-varying `hydro.*` fields (the loader does not forbid it, the resolved set is a snapshot). `basinFill` takes a selector over cells and fills every basin containing at least one selected cell (a basin fill uses the basin's spill volume). |
| D12 | `fraction` fills use the multiplied capacity `soilCapacity[biome] * soilDepthMult` (the simulation's per-cell capacity array). |
| D13 | **Golden ownership.** `hydrology_layers.golden.json` is in `Draoi/Tests/DraoiTests/Golden/`. This feature owns `scenario/` keys, Feature 2 owns `pipeline/`; add, never overwrite. |

### Replacement and re-expressed acceptance criteria

| AC | Replacement |
|---|---|
| 1 | Unchanged, with the format id `draoi.hydro_preset`; rejected edits also include an unknown selector slot or field, a derived cycle, `maxSteps` below 1 and a fill or phase naming an unknown selector (named by `CellSelectorSet`). |
| 3, 4 | Re-expressed in the body above (kit vocabulary). |
| 23, 27 | `SLOW_` (body above). |
| 28 | Keys `scenario/...`, layer ids `hydro.soil_moisture` etc., file in `Draoi/Tests/DraoiTests/Golden/`. |
| 29 | Every preset applies on seeds 1-3 at Small, or the seed spike's "not applicable" list per D6. |
| 30 | Owned by Feature 3 (D3); covered here through ACs 23-25 and 28. |
| 31 (new) | The CoW catalogue test resolves each shipped preset file through `PathStore` using the format helper from `WorldSimNames.h`, and each file loads with format `draoi.hydro_preset`. Needs the `WorldSimNames.h` fix (D4). |

### Start order

Can start now (needs only F1, built): loader, test-side `WorldCellFields` builder, new grids, selector tests, the shipped preset files and their load test. Needs Feature 2's `WaterInput` task: `ScriptedWaterInput`. Needs Feature 2's `RebaselineStorage` task: `ApplyHydrologyPreset`. Needs Feature 2 Done: scenarios, balance, determinism and goldens. Needs Feature 3 and amendment 8: R-Reach on real worlds, generated-world balance, goldens on real worlds.
