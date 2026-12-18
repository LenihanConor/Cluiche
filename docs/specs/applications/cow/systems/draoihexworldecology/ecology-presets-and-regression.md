# Feature Spec: DraoiHexWorldEcology Presets & Regression

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (Feature 12)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `C:\GitHub\DesignDocs\COW\Output Docs\GDD\08_SystemsDeepDive\A1_Ecology\` (`A1_PrototypeTestbed.md` §3 tests 2, 3 and 10 and §6 failure conditions; `A1_TuningParameters.md` §2 `YEAR_QUALITY_GOOD_MODIFIER` 1.3 and `YEAR_QUALITY_BAD_MODIFIER` 0.7; `A1_TechnicalSpec.md` §1c note that GOOD/AVERAGE/BAD are pinned-climate slider values). The parent's Goals 9 to 11, Test Strategy ("Determinism", "Layer goldens") and Features row 12. The GDD owns design intent (AD-003).
**Depends on:**
- DraoiHexWorldEcology Features 1 to 5 (data, cell state, equations, ecology state, grid passes and the band scheduler `Step`), 6 (events), 10 (books and the conservation error) and 11 (reservoirs, visitors, runs). Referred to by name.
- Feature 2's hand-built grid helpers and `EcologyTestInputs.h` (`Draoi/HexWorld/DraoiHexWorldEcology/Testing/`).
- Built: `CellSelectorSet` and `WorldCellFields`/`CompositeCellFields` (`Draoi/HexWorld/DraoiHexWorld/`), Dia `Testing/CellLayerGolden.h`, `Dia/DiaParallelExecutor` (`SerialExecutor`, range executors), CoW `WorldSimNames.h` (`PresetFormat`, `PresetPath`), World Generation Small presets, `Draoi/HexWorld/DraoiHexWorldHydrology/HydrologyPreset.h` and `ScriptedWaterInput.h` (the pattern).

**Consumed by:** Feature 9 (nothing; the debug set has no `preset` command), EcologyTestbed (its scenarios, Controlled mode and headless runner consume the presets and the package runner; it owns no preset format), FullWorldTestbed.

## Summary

Eight scenario presets as data files (format `draoi.ecology_preset`), a pure **preset runner** in the package (state in, state out), a **pinned climate** input driver, per-preset layer goldens, and the regression suite: numeric scenario checks on hand-built grids, determinism, and `SLOW_` long-run checks (bounded populations, closed nutrient books over 100 years, determinism over 40 years, and a bad year shrinking later arrivals).

Presets are **scenarios** (a pinned climate script, a start-state recipe, timed events). None changes a tuning constant. Packs stay the tuning path.

## Goals

1. Eight preset files in a world-independent format: `climate_good`, `climate_average`, `climate_bad` (the GDD `YEAR_QUALITY` values 1.3, 1.0, 0.7), `drought_decade`, `overgrazing`, `fire_season`, `blocked_run`, `reservoir_crash`.
2. A pinned climate that needs no Weather and no Hydrology: it scales the ecology sidecar's per-biome seasonal baselines, with regional overrides and optional hydrology-side overrides (low flow, ice, passability) for the blocked run.
3. `ApplyEcologyPreset` is deterministic and atomic, and reaches the same state whatever the simulation held before.
4. `RunEcologyPreset` plays a preset over weekly steps in package code, with no module, no scheduler and no files.
5. Every scenario has numeric checks with named thresholds; where no number exists the threshold is TBD and the first run records it.
6. Layer goldens for every preset on a fixed hand-built grid, so later changes show as a per-layer diff.
7. `SLOW_` long runs prove the parent's goals 9 to 11: bounded populations, closed nutrient books over 100 years, determinism over 40 years, a bad year shrinking arrivals after `cohort_years`.

## Non-Goals

- Ownership of the testbed's scenario files, checks and walkthrough (EcologyTestbed). A scenario names a preset by id. The testbed consumes this feature's runner and does not define presets.
- The testbed's live pinned-climate sliders and the card that hosts them. They call the same `PinnedClimate` type defined here.
- A `cow.ecology.preset` command. The parent fixes the debug set at 15 names, none of which applies a preset (see Open Design Question 3).
- New mechanics. A failing check may change preset data or sidecar defaults and is then logged (see "Allowed tuning levers").
- The Layer 2 (token) scenarios and Succession's transition scenarios (their own features).
- Performance gates (Feature 4). Run time is reported.

## Design

### Placement

Package `Draoi/HexWorld/DraoiHexWorldEcology/` (namespace `Draoi::HexWorld::Ecology`, pre-approved by the user 2026-12-18, U4): `EcologyPreset.h/.cpp` (types, strict loader), `EcologyPresetApply.h/.cpp`, `PinnedClimate.h/.cpp`, `ScriptedEcologyInput.h/.cpp`, `EcologyPresetRunner.h/.cpp`, `Testing/EcologyRegressionChecks.h` (bounded, books, hash and compare helpers), `Testing/EcologyTestPresets.h` (inline JSON mirrors of the shipped files). Package tests `Draoi/Tests/DraoiTests/Ecology/`. CoW: preset files `Cluiche/Assets/CoW/Global/Ecology/Presets/<id>.ecology_preset.json` (path from `World::PresetPath("ecology", id)`, format from `World::PresetFormat("ecology")`), tests in `Cluiche/CoW/Tests/Ecology/`. The loader, types, runner and driver are Draoi because they need no module; content and catalogue are CoW (the Hydrology split).

### Preset format

Envelope `{"format": "draoi.ecology_preset", "version": 1}`. Strict: an unknown key at any level is invalid and loading is all-or-nothing. Keys are camelCase.

```json
{ "format": "draoi.ecology_preset", "version": 1,
  "name": "overgrazing", "startWeek": 0, "weeks": 780,
  "selectors": { "uplands": { "op": ">=", "slot": "terrain", "field": "elevation", "value": 0.4 } },
  "fills": [ { "target": "group:herbivore", "stage": "both", "scale": 3.0, "where": "uplands" } ],
  "reservoirs": [],
  "phases": [
    { "weeks": 780, "climate": { "quality": "AVERAGE" } } ],
  "events": [] }
```

- **Selectors** are `CellSelectorSet` documents over the composite cell fields the package builds (`terrain`, `biome`, `ecology`; `hydro` and `succession` only when registered). Unknown slot, field or selector name, a derived cycle and `maxSteps` below 1 are rejected by `CellSelectorSet`. A selector that resolves to zero cells where a fill, phase or event uses it fails at apply time, naming it (it needs the terrain).
- **Fills** set start state, in file order. `target` is `producer:<id or tag>`, `group:<tag>`, `species:<id>`, `pool:<id>`, `detritus:<id>` or `field:<name>` (`water`, `seed_bank`, `ash`, `drought_stress`, `disease_load`). `stage` (consumers only) is `juvenile`, `adult` or `both`. Exactly one of `value` (absolute) and `scale` (a factor on the current value). Results clamp to field range. A target that names no node or species in the roster fails apply, naming it. Group and tag targets keep presets independent of species ids.
- **Reservoirs** set a seasonal species' ready cohort: `{"seasonal": "visitor"|"run", "ready": 0.05}` (the first seasonal species of that kind), or `{"species": id, "ready": x}`; `ready` is a fraction of the species' `reservoir.cap`.
- **Phases** play in order. Each has `weeks` and a `climate`:
  - `quality`: `GOOD`, `AVERAGE` or `BAD` (the year scale 1.3, 1.0, 0.7), or a number `yearScale` (0.1 to 3.0).
  - `rainMultiplier` (default 1.0, 0 to 3), `temperatureOffset` (default 0, -0.3 to 0.3), `snowPack` (a `{base, where}` input, default 0).
  - `where`: `[{selector, rainMultiplier?, temperatureOffset?}]` regional overrides, later wins.
  - `hydro` (optional overrides for the Hydrology-side arrays, each `{base, where}`): `lowFlowWeeks`, `ice`, `flooded`, `inundated`, `passability` (0 to 4). Absent = null array = the documented default.
- **Events** are timed pokes: `{"week": n, "kind": "ignite", "where": selector, "intensity": 0.9}` (an ignition request, Feature 4), `"force_arrival"` and `"force_departure"` (`seasonal` kind or species, Feature 11). `week` is within the preset's length.
- `startWeek` (0 to 51) is the week of the year the script starts in. `weeks` is the total (the sum of phase weeks, checked).

Limits (validated): at most 16 fills, 16 phases, 16 events, 8 reservoirs; total weeks at most 5,200 (100 years); selector counts follow `CellSelectorSet`.

### Pinned climate and `ScriptedEcologyInput`

`PinnedClimate` (package, pure) is the one definition of the controlled-mode climate. Per cell and week:

```
season        = (week mod 52) / 13                       // 0..3, the calendar's 13-week seasons
precipitation = PrecipitationBaseline(biome, season) * rainMultiplier * yearScale * regional
temperature   = clamp01(TemperatureBaseline(biome, season) + temperatureOffset + regional)
snowPack      = the phase's input (default 0)
```

- The baselines are the sidecar's `ecology.biome.rainfall_baseline` and `temperature_<season>` maps (the same maps Feature 1 uses as null-input defaults, A5: normalised [0, 1]). `SeasonalTemperature` is Feature 2's; the precipitation twin is assumed from Feature 2 too.
- Year scales: `kYearScaleGood = 1.3f`, `kYearScaleAverage = 1.0f`, `kYearScaleBad = 0.7f`, the GDD `YEAR_QUALITY_*` values (tuning ranges 1.1 to 1.5 and 0.5 to 0.9 are guidance; they are code constants here because the GDD defines them as slider values, not fields). The EcologyTestbed's year-scale slider uses these constants.
- No RNG, no libm: the season is an integer index, so results do not depend on the maths library.

```cpp
namespace Draoi::HexWorld::Ecology {
    class ScriptedEcologyInput {
    public:
        // Resolves the preset's selectors once against the world's cell fields.
        bool Build(const EcologyPreset&, const CellSelectorSet&, const WorldCellFields&,
                   const EcologyParameters&, const WorldStructure&, String256& err);
        // Fills the per-cell arrays for this week and returns an EcologyWeekInput over them
        // (valid until the next ForWeek). Hydrology-side arrays stay null unless the phase overrides them.
        EcologyWeekInput ForWeek(uint32_t week);
        uint32_t TotalWeeks() const;
    };
}
```

Past the last phase the last week's inputs repeat. `minMeanFlow` is the sidecar default.

### `ApplyEcologyPreset`

```cpp
struct EcologyPresetResult { bool ok; uint8_t startWeek; EcologyPresetError error; };   // key + reason, no STL
EcologyPresetResult ApplyEcologyPreset(EcologySimulation& sim, const EcologyPreset& preset,
                                       const CellSelectorSet& resolved, const EcologyParameters& params);
```

Precondition: the simulation is initialised and **no band is in flight** (an error in Release and an assertion in Debug; neither mutates).
1. **Validate** against the roster and terrain: every selector used resolves to at least one cell; every target, species, seasonal kind and node id exists; values are in range. Any failure returns `ok = false` and changes nothing.
2. **Reset** to a clean base by re-initialising from the same world, records, parameters and seed (the result does not depend on what ran before).
3. Apply fills in order, then reservoirs, clamp, and recompute derived fields. `ecology_state` and `health` are not touched: the first Season band recomputes them.
4. **Rebaseline** the nutrient books (Feature 10) so the first band's error does not include the fills.
5. Return `startWeek`.

Applying needs `EcologySimulation` to re-initialise from its stored initialise arguments and to expose a committed-fields copy for `RestoreCommitted` (assumptions on Features 2 and 10, see the plan's inventory). Writes use `RestoreCommitted` and `SetReservoirReady`; no other sim edit API is added.

### `RunEcologyPreset`

```cpp
class IEcologyRunObserver {
public:
    virtual ~IEcologyRunObserver() = default;
    virtual bool AfterWeek(uint32_t week, const EcologySimulation&) = 0;   // false stops the run
};
EcologyRunResult RunEcologyPreset(EcologySimulation&, const EcologyParameters&, ScriptedEcologyInput&,
                                  const EcologyPreset&, Dia::ParallelExecutor::IParallelExecutor&,
                                  IEcologyRunObserver* observer);
```

For each week: fire events due this week (once each), `ForWeek(week)`, `Step(params, input, stepDay, executor)`, call the observer. `stepDay` is the last day of that week on the 364-day year. The loop is the package's only driver: the testbed runner and the tests call it; they do not re-implement it. A `Capture`/`Run`/`Commit` variant is covered by the same equality test as `Step` (Feature 4's executor tests prove it; here one preset proves it end to end).

### The eight presets

All run with the pinned climate (no Weather, no Hydrology). Numbers are provisional and live in the files, so tuning needs no code change.

| Preset | Weeks | Start | Climate | What to watch |
|---|---|---|---|---|
| `climate_good` | 260 | defaults | `GOOD` all phases | Producers and herbivores rise above `climate_average` |
| `climate_average` | 260 | defaults | `AVERAGE` | The control for the others and the golden baseline |
| `climate_bad` | 260 | defaults | `BAD` | Producers and herbivores fall below average; no extinction in 5 years |
| `drought_decade` | 780 | defaults | 10 years: `rainMultiplier` 0.5 with `BAD`, then 5 years `AVERAGE` | `drought_years` counters climb; producers fall; the drought succession counter rises; after rain, seed bank drives recovery with no manual help (GDD test 2) |
| `overgrazing` | 780 | herbivore groups scaled by 3 on the uplands selector | `AVERAGE` | Producers fall in the region, herbivores starve back, no species goes extinct, producers recover |
| `fire_season` | 260 | defaults | one hot dry year (`rainMultiplier` 0.6, `temperatureOffset` 0.1), then `AVERAGE`; an `ignite` event at week 20 on a fuel selector | Fire burns fuel and deposits ash; `years_since_fire` resets; burned cells recover faster than the unburned control (GDD test 3); a single burn does not trigger succession |
| `blocked_run` | 260 | defaults | `AVERAGE`; `hydro.lowFlowWeeks` above `run_low_flow_block` on a mid-river selector for the run Season | The run stops at the block, spawns nothing above it, dies off where it stopped, and `EcologyRunBlocked` is raised |
| `reservoir_crash` | 520 | the run and visitor reservoirs set to `ready` 0.05 | `AVERAGE` | The next arrival is far smaller than the control; the ready cohort recovers over several years |


### Regression suite

Numeric checks run on **hand-built grids** (Feature 2's helpers; about 20 by 20 as in the GDD tests, with a river, a coast and uplands), serial executor unless stated. Every check prints its **measured value** and warns when it passes with under 10 percent margin. Thresholds are provisional and recorded on the first run.

| ID | Scenario | Numeric checks |
|---|---|---|
| R-Quality | `climate_good`, `climate_average`, `climate_bad`, same grid and seed | Mean `producers_total` and mean herbivore mass after 5 years are strictly ordered GOOD > AVERAGE > BAD; no species extinct under BAD in 5 years (ratios TBD) |
| R-Drought | `drought_decade` | (a) `drought_years` reaches the drought rule's threshold on some cell; (b) `producers_total` at the end of the drought is below `0.8 x` its start (0.8 TBD); (c) the drought succession counter exceeds 0 and no resolver is needed; (d) `producers_total` recovers to `0.9 x` start within the 5 average years (0.9 TBD); (e) the dead-world guardrail never fires |
| R-Overgraze | `overgrazing` | (a) uplands producers fall below `0.7 x` control within 2 years (TBD); (b) herbivore mass in the region falls below its start within 5 years; (c) every species with affinity persists somewhere (extinction floor); (d) producers recover to `0.9 x` control by the end (TBD) |
| R-Fire | `fire_season` | (a) at least one cell has `fire_intensity > 0` after the ignite week and burned cell count is at most `0.5 x` fuel cells (TBD); (b) `years_since_fire` is 0 on burned cells and rises after; (c) pool `nutrient.soil` total exceeds the no-ignite control by a margin (TBD); (d) burned-cell producer recovery is faster than unburned control recovery on a planted comparison; (e) no biome transition from one burn |
| R-Blocked | `blocked_run` | (a) run mass is zero on every cell above the blocked reach in the run Season; (b) die-off books `run_import` where the run stopped; (c) `EcologyRunBlocked` is in `GetLastEvents()` for that Season; (d) a control without the block spawns above the reach |
| R-Reservoir | `reservoir_crash` | (a) the first arrival after the crash is at most `0.25 x` the control's (TBD); (b) the ready cohort reaches `0.8 x` control within `cohort_years + 3` years (TBD) |
| R-Determinism | `climate_average`, `fire_season`, `blocked_run` | Bit-identical fields, reservoirs and stream states at `SerialExecutor`, 1, 3 and 17 ranges and reversed range order over 4 years (the 40-year version is `SLOW_`); `Step` equals `Capture`/`Run`/`Commit` |

### `SLOW_` long-run checks

Run only with `--all` (the CLI includes `SLOW_` suites). Suite `SLOW_EcologyRegression`, on the hand-built reference grid unless stated, `climate_average` unless stated.

- **R-Bounded (100 years):** every fraction stays in [0, 1], no NaN, no infinity; every species with affinity above zero is present on at least one cell at every year's end (extinction floor); total herbivore mass over the last 50 years has `max / min` below a factor (TBD, recorded first run), proving no boom-bust blow-up (parent Open Design Question 4). A failure is reported with the species and year.
- **R-Books (100 years):** at every band, `abs(delta total - (weathering + ash + run_import - leaching - mouth outflow))` is within Feature 10's tolerance, and cumulative absolute error stays under `1e-3 x` cumulative throughput (the Hydrology rule). Runs for all eight presets over their length and for `climate_average` over 100 years.
- **R-Determinism40 (40 years):** the R-Determinism comparison over 40 years.
- **R-BadYear:** two runs from one seed, 8 years: the control is `AVERAGE`; the other has year 2 `BAD`. Arrivals before the affected cohort is ready are identical; the arrival in the year that cohort returns (offset read from the visitor's `cohort_years`) is strictly smaller than the control's (the parent's "a bad year gives smaller arrivals after `cohort_years`").
- **R-Generated (CoW):** each World Generation Small preset, seed 1, `climate_average`, 100 years: bounded and books closed as above; and a **not applicable** list (below) is recorded.

### Goldens

`Draoi/Tests/DraoiTests/Golden/ecology_layers.golden.json` (the folder the Weather and Hydrology goldens already use), through `CellLayerGolden.h` (`HashLayer`, `GoldenStore::Check`, `DIA_UPDATE_GOLDEN=1`). Keys `preset/<id>/<grid>/<layer>`. Scope: the four layers the parent names, `ecology.producers_total`, `ecology.group.herbivore`, `ecology.state`, `ecology.health` (the layer values are computed in the package from `GetView()` with the same definitions Feature 9's layer source uses, so the ids match), for each of the **8 presets** on the fixed hand-built grid after 52 weeks (four Season bands) and again after 260 weeks (the presets' five-year mark): **64 hashes**. A diff reports preset, layer, changed-cell count, first cell and largest delta (summary only). The shipped-world sibling in CoW (`TestEcologyScenarioGoldens.cpp`) hashes the same four layers on the `default` Small world, seed 1, after 52 weeks: **32 hashes**, keys `preset/<id>/small_default_seed1/<layer>`.

### Applicability

A preset that needs something the world or roster lacks fails apply with the selector, species or seasonal kind named and changes nothing. It never guesses (the Weather and Hydrology rule). Known cases: `blocked_run` needs a river and a run species; `reservoir_crash` needs a seasonal species; `fire_season` needs fuel cells. The shipped roster has one visitor and one run species (Feature 11), so all eight apply to the shipped graph on a world with a river. The generated-world tests list "not applicable" cells (a Small world with no river) and assert only that applying them fails cleanly.

### Allowed tuning levers if a check fails

In order: the preset data values; the `draoi.ecology_params` sidecar defaults and the records (`flow_graph.json` pool rates, `species.json`); then **stop and flag** for the GDD owner (a mechanic in Features 3 to 5, 10 or 11). Every change is appended to a **Tuning log** in this spec's Status (parameter, old, new, test that forced it). A changed default is a GDD fold-back item. Three failed attempts on one check: stop and report.

## Public API

As Placement. Draoi types with no STL in public APIs (`DynamicArrayC`, `String64`/`String256`, fixed arrays):

| File | Contents |
|---|---|
| `EcologyPreset.h/.cpp` | `EcologyPreset`, `LoadEcologyPreset(const Json::Value&, const WorldCellFields&, EcologyPreset&, PresetError&)`, `kEcologyPresetFormat = "draoi.ecology_preset"`, `kEcologyPresetVersion = 1`, limits |
| `EcologyPresetApply.h/.cpp` | `ApplyEcologyPreset`, `EcologyPresetResult` |
| `PinnedClimate.h/.cpp` | `PinnedClimate`, `kYearScaleGood/Average/Bad`, `FillPinnedWeek` |
| `ScriptedEcologyInput.h/.cpp` | The driver |
| `EcologyPresetRunner.h/.cpp` | `RunEcologyPreset`, `IEcologyRunObserver`, `EcologyRunResult` |
| `Testing/EcologyRegressionChecks.h`, `Testing/EcologyTestPresets.h` | Check helpers, inline preset JSON |

## Acceptance Criteria

### Loader and selectors
1. All eight shipped files load. A copy with each of these edits is rejected with the offending key named: unknown top-level key, unknown selector slot, field or name, a derived cycle, `maxSteps` below 1, a wrong `format` or `version`, an unknown `quality`, a `yearScale` outside 0.1 to 3.0, a `rainMultiplier` outside 0 to 3, a `temperatureOffset` outside -0.3 to 0.3, an unknown fill `target` kind, `stage` or `hydro` key, both or neither of `value` and `scale`, an unknown event `kind`, an event `week` past the preset length, phase weeks that do not sum to `weeks`, a phase with 0 weeks, and more than the stated limits.
2. Loading never partially succeeds: on failure no `EcologyPreset` is produced and no simulation is touched.
3. Selector boundaries are inclusive (`>=`, `<=`) on `terrain.elevation`, and `biome.tag.*` and `ecology.*` slot fields read by cell index on a hand-built world; the loader accepts a `hydro` or `succession` selector only when that slot is registered.

### `ApplyEcologyPreset`
4. After apply the state is bit-identical whether the simulation was fresh, had run 20 weeks, or had earlier fills (one test per case).
5. Fills apply in file order (a later fill overwrites); `scale` multiplies the current value and `value` sets it; results clamp; `group:` and `producer:` tag targets expand over every member; `stage` limits a consumer fill to juveniles or adults; fields not named hold their initial values.
6. A reservoir entry sets the ready cohort to `ready x cap`; `seasonal` kind and species forms both work; `ecology_state` and `health` are unchanged by apply.
7. A selector resolving to zero cells, an unknown target or species, or a seasonal kind absent from the roster fails apply naming it, and the simulation is byte-identical afterwards (atomicity). Apply with a band in flight returns an error without mutating.
8. Applying the same preset twice gives identical state. The first band after apply has a nutrient books error inside Feature 10's tolerance (the baseline was reset).

### Pinned climate and `ScriptedEcologyInput`
9. For a hand-built preset with known phases, `ForWeek` yields the expected per-cell precipitation (`baseline x rainMultiplier x yearScale`), temperature (`clamp01(baseline + offset)`) and snow in each phase; a regional override changes only its selector's cells; later overrides win.
10. The year scales are exactly 1.3, 1.0 and 0.7 for `GOOD`, `AVERAGE`, `BAD`; precipitation under GOOD exceeds AVERAGE exceeds BAD in every season on a cell with non-zero baseline.
11. Hydrology-side overrides (`lowFlowWeeks`, `ice`, `flooded`, `inundated`, `passability`) are non-null only when a phase sets them and are written on their selector's cells only; otherwise the pointer is null.
12. Two runs give identical buffers; no RNG is used; past the last phase the last week repeats; `TotalWeeks` equals the sum of phase weeks.

### Runner
13. `RunEcologyPreset` equals a hand-written loop of `Step` calls over the same weeks (bit-identical fields), and equals the `Capture`/`Run`/`Commit` form on one preset.
14. Each event fires on its week exactly once; an `ignite` event produces an ignition request that the next Season band's fire pass consumes; the observer is called once per week and `false` stops the run.

### Scenarios
15. **R-Quality**: GOOD > AVERAGE > BAD strictly for mean producers and herbivores after 5 years; no extinction under BAD; measured values printed.
16. **R-Drought**: checks (a) to (e) pass; measured counter, ratios and recovery time printed.
17. **R-Overgraze**: checks (a) to (d) pass; measured ratios printed.
18. **R-Fire**: checks (a) to (e) pass; burned count and ash margin printed.
19. **R-Blocked**: checks (a) to (d) pass; the blocked reach and die-off cell printed.
20. **R-Reservoir**: checks (a) and (b) pass; measured arrival ratio and recovery years printed.
21. Every preset runs its whole length on its grid with no NaN, no infinity and every field in range (the clamps hold).
22. **R-Determinism**: the three named presets are bit-identical across the stated executors and orders over 4 years, and `Step` equals `Capture`/`Run`/`Commit`.
23. A check that passes with under 10 percent margin prints a warning; each scenario prints its measured values.

### Long runs (`SLOW_`)
24. `SLOW_EcologyRegression.Bounded`: 100 years, no out-of-range or non-finite value, every affinity species present at each year's end, herbivore `max / min` under the recorded factor.
25. `SLOW_EcologyRegression.Books`: every band's conservation error within tolerance and cumulative error under `1e-3 x` throughput, for `climate_average` over 100 years and for each preset over its length.
26. `SLOW_EcologyRegression.Determinism40`: 40 years bit-identical across the executors and orders.
27. `SLOW_EcologyRegression.BadYear`: arrivals before the affected cohort is ready equal the control's; the arrival in the cohort's return year is strictly smaller.
28. `SLOW_EcologyRegressionGenerated`: bounded and books closed for each World Generation Small preset, seed 1, 100 years; presets that are not applicable on a world fail apply cleanly and are listed.

### Goldens
29. The 64 package hashes (8 presets x 4 layers x 2 times) match the committed golden file. Changing a constant in a scratch run is reported by preset, layer, changed-cell count, first cell and largest delta.
30. The 32 shipped-world hashes (8 presets x 4 layers, `default` Small, seed 1, 52 weeks) match, or the preset is on the not-applicable list.

### Catalogue (CoW)
31. Each shipped preset resolves through `PathStore` using `World::PresetPath("ecology", id)`, loads with the format from `World::PresetFormat("ecology")`, and its `name` matches its file name; the file set equals the eight ids.

## Files Touched

| File | Layer | Change |
|---|---|---|
| `Draoi/HexWorld/DraoiHexWorldEcology/{EcologyPreset,EcologyPresetApply,PinnedClimate,ScriptedEcologyInput,EcologyPresetRunner}.h/.cpp`, `Testing/EcologyRegressionChecks.h`, `Testing/EcologyTestPresets.h` | Draoi | New (pre-approved, U4: new package) |
| `Draoi/Tests/DraoiTests/Ecology/TestEcologyPreset.cpp`, `TestEcologyPresetApply.cpp`, `TestScriptedEcologyInput.cpp`, `TestEcologyPresetRunner.cpp`, `TestEcologyRegression.cpp`, `TestEcologyGolden.cpp` | Draoi tests | New (`DraoiTests.vcxproj`, `--layer draoi`) |
| `Draoi/Tests/DraoiTests/Golden/ecology_layers.golden.json` | Draoi tests | New (preset keys) |
| `Cluiche/Assets/CoW/Global/Ecology/Presets/{climate_good,climate_average,climate_bad,drought_decade,overgrazing,fire_season,blocked_run,reservoir_crash}.ecology_preset.json` | Assets | New |
| `Cluiche/CoW/Tests/Ecology/TestEcologyPresetCatalogue.cpp`, `TestCoWEcologyShipped.cpp`, `TestEcologyScenarioGoldens.cpp`, `TestEcologyRegressionGenerated.cpp` | CoW tests | New (`--layer cow`) |
| `Cluiche/CoW/Tests/Ecology/GeneratedEcologyWorld.h` | CoW tests | New (builds a `WorldStructure` from a Small preset, as `GeneratedHydrologyWorld.h`) |
| `DraoiHexWorldEcology.vcxproj`, `DraoiTests.vcxproj`, `CoWTests.vcxproj` (+ filters) | | Via `dia docs vcxproj-add` |
| CoW `pipeline.toml` | | Deploys `Global/Ecology/Presets/` if not covered |

No Dia files are added or edited (`CellLayerGolden.h` is only consumed). Any other Draoi edit stops and asks (U4 covers the new ecology packages only).

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| PD-004 | No STL in public APIs | Preset, result and driver types use Dia containers and string types; tests may use STL privately |
| AD-001 | Ask permission before Dia edits | None; `CellLayerGolden.h` and the executors are consumed |
| PD-011 to PD-014 | Pure sim, no modules in Draoi | Runner and driver are plain functions and classes; files and catalogue are CoW |
| AD-003 | GDD owns design intent | Scenarios follow GDD tests 2, 3 and 10; unknown numbers are provisional TBD |
| DFS-002 | `Run` reads only the captured copy | The driver writes its own buffers and presets act between steps |
| U4 | Draoi pre-approval for the new packages | All Draoi files here are in `DraoiHexWorldEcology` |
| Audit "Out of scope" | This feature owns presets and their runner; the testbed consumes them | Non-Goals; the testbed spec's "defined here" year-scale text points at `PinnedClimate` |
| Parent Test Strategy | Layer goldens on the four named layers; determinism at 1, 3, 17 ranges and reversed order | AC 22, 26, 29 |

## GDD differences

| GDD | This spec |
|---|---|
| `YEAR_QUALITY_GOOD/BAD_MODIFIER` are tuning parameters (A1 TuningParameters §2) | Constants of the pinned climate (1.3, 1.0, 0.7), not ecology fields (C6); the GDD's own note says they are slider values |
| Test 10 runs 50 years of RNG-driven year quality and extreme weather | Presets script GOOD, AVERAGE and BAD deterministically; random year quality is Weather's. Extreme-weather mortality is not an ecology field here (no checks) |
| Test 1 overhunting by a dragon | `overgrazing` stands in (a herbivore surplus); dragon pressure is step 9, deferred |
| Test 2 runs 3 years of drought | `drought_decade` runs 10 years, so the 8-year succession-pressure expectation is checked |
| Tests 4 to 9 (dragon scent, tokens, competition, breeding, age, packs) | Not presets here: dragon and tokens are deferred; competition, breeding, age structure and packs are unit tests in Features 3 and 4 |
| Failure conditions table (dead world, monoculture, extinction cascade, juvenile and adult traps) | R-Bounded covers dead world and extinction cascade; juvenile and adult traps and monoculture are noted as follow-up checks if the first runs show them |

## Test Plan

TDD per the project rule, in this order: loader valid path and rejection table; `PinnedClimate` and `ScriptedEcologyInput`; `ApplyEcologyPreset`; `RunEcologyPreset`; the shipped preset files and their catalogue test; R-Quality, R-Drought, R-Overgraze, R-Fire, R-Blocked, R-Reservoir (record measured values on the first run, then fix thresholds from them with the user's sign-off on every TBD); R-Determinism; goldens (`DIA_UPDATE_GOLDEN=1` once, summary reviewed); the `SLOW_` suites; the generated-world tests.

Scenario tests are integration-style and serial. Scoped `--layer draoi --filter="*Ecology*"` while iterating (CoW tasks use `--layer cow`); one `--shards 2` run per layer at the end. `SLOW_` tests are skipped by default and run with `dia run googletest --all --layer draoi --filter="SLOW_Ecology*" --shards 2` (and `--layer cow` for the generated-world suite). **No mutation checks.** The gap audit and edge pass is an explicit last plan task, and the Observation scan runs at verify. Cell data is compared from data, never screenshots.

| Test file | ACs |
|---|---|
| `TestEcologyPreset.cpp` | 1 to 3 |
| `TestEcologyPresetApply.cpp` | 4 to 8 |
| `TestScriptedEcologyInput.cpp` | 9 to 12 |
| `TestEcologyPresetRunner.cpp` | 13, 14 |
| `TestEcologyRegression.cpp` | 15 to 28 (default and `SLOW_`) |
| `TestEcologyGolden.cpp`, `TestEcologyScenarioGoldens.cpp` | 29, 30 |
| `TestEcologyPresetCatalogue.cpp`, `TestCoWEcologyShipped.cpp` | 1 (shipped half), 31 |
| `TestEcologyRegressionGenerated.cpp` | 28 |

## Open Design Questions

1. **Will the shipped graph stay bounded for 100 years?** Parent Open Design Question 4 asks the same. R-Bounded may fail on first run with a boom-bust that no preset data can fix. The levers are data (sidecar defaults, records), then a design change in Feature 3 or 4. The `max / min` factor is unknown and recorded on the first run; the user signs it off.
2. **Are the eight presets enough, and are the TBD thresholds meaningful before EcologyTestbed tunes the roster?** The numbers (0.8, 0.9, 0.7, 0.25) are first guesses. The first EcologyTestbed session is their tuning pass. The GDD's failure-condition table has traps (juvenile, adult, monoculture) with no preset; add them as checks only if the first runs show them.
3. **How is a preset applied to the live game?** The 15 `cow.ecology.*` names include none that loads a preset, so a developer cannot switch scenarios in a running stage. The testbed applies them at launch (a scenario names a preset) through the package runner. A 16th name would be a parent change (budget is fine at 192 per PU). Decide when EcologyTestbed Feature 1 is planned. Related: the EcologyTestbed text defines the GOOD/AVERAGE/BAD values itself; it should point at `PinnedClimate` instead, and the audit already says this feature owns presets.

## Status

**Status:** `Approved` (2026-12-18, user, batch approval U12).

Plan: [ecology-presets-and-regression.plan.md](ecology-presets-and-regression.plan.md) (not started).

**Tuning log:** none yet.
