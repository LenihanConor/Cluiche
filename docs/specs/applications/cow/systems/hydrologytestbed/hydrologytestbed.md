# System Spec: HydrologyTestbed

**Parent:** @docs/specs/applications/cow/cow.md  
**Testbed:** required  
**Design source:** `Output Docs/GDD/10_PrototypeStrategy/S2.6_RiversFloods.md` (DesignDocs repo, Locked 2026-11-17 after a Tier 2 Challenge Pass; DECISION-135, CHANGE-050)  
**System under test:** @docs/specs/applications/cow/systems/draoihexworldhydrology/draoihexworldhydrology.md (DraoiHexWorldHydrology owns the tools and presets; this testbed hosts them). DraoiHexWorldWeather is the weather source in Coupled mode only.  
**Sibling testbed (pattern source):** @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.md

**Gameplay Domains:** debug

**Amended 2026-12-04 (tool tiers, PD-015):** Testbeds load baked terrain-only bundles; the verdict is the `SLOW_HydrologyTestbedVerdict` GoogleTest over a shared runner, not an in-stage job, DiaAutomation or live check lines (see "Tool-tier amendment" at the end). Live-only cards (amended 2026-12-04, PD-015 live-only cards): the hydrology card is DraoiHexWorldHydrology's and works in any stage that runs DraoiHexWorldHydrology; the bundle, scenario and mode are chosen at launch; history, graphs and export are the Inspector's. Audit (amended 2026-12-04, audit): HydrologyTestbed hosts the DraoiHexWorldHydrology card plus the shared sections; its own world, time, health, layer picker and cell inspector blocks are removed in favour of `world`, `clock`, `health`, `viewer`. The DraoiHexWorldHydrology card keeps water input presets, forced wet/dry year, parameters, readouts (water by store, balance error as a plain number, DraoiHexWorldEcologySuccession counters) and flow/basin/flood overlays; the climate-cycle pin (`cow.hydrologytestbed.cycle`) is DEFERRED (slow re-spin; editor runs); history hint row cut. Shared sections (`world`, `clock`, `health`, `viewer`) are registered once by the CoWTestbedHost host and cards declare `uses`; see CoWTestbedHost multi-panel-layout-v2.html.
**Mockup (audit 2026-12-04):** [mockups/hydrologytestbed-card.html](mockups/hydrologytestbed-card.html) is v5: the DraoiHexWorldHydrology card holds only water input, parameters and readouts; shared sections are drawn by the host ([multi-panel-layout-v2.html](../cowtestbedhost/mockups/multi-panel-layout-v2.html)). Awaiting user sign-off.  

## Summary

HydrologyTestbed is the testbed for CoW's **water layer**. It runs DraoiHexWorldHydrology on WeatherTestbed's two curated World Generation worlds, with no ecology, no succession and no dragons. It proves the six DraoiHexWorldHydrology success criteria before DraoiHexWorldEcology and DraoiHexWorldEcologySuccession read DraoiHexWorldHydrology water: floods travel, rivers shrink in drought but do not vanish, lakes breathe, the ice age shows then retreats, water balances, and nothing is cut off. (amended 2026-12-04, PD-015): the "two curated World Generation worlds" are the shared baked bundles `coast_range` and `dry_interior` (WeatherTestbed renamed them).

```
Dragons / game   S-4+         later
Ecology          EcologyTestbed          DraoiHexWorldEcology, then DraoiHexWorldEcologySuccession (reads DraoiHexWorldHydrology water)
Water            HydrologyTestbed        ← this testbed (DraoiHexWorldHydrology)
Weather          WeatherTestbed        DraoiHexWorldWeather
Terrain          World Generation          live terrain editor
```

DraoiHexWorldHydrology's debug domain, the eleven layers, cell inspector, `cow.hydro.*` commands, the four presets, the `ScriptedWaterInput` driver and the R-* regression tests belong to DraoiHexWorldHydrology (Features 5 and 6). HydrologyTestbed adds the stage, the curated-world prechecks, ten verdict tests as numeric checks, the headless runner and report, the guided walkthrough, the baseline file and the history export.

**Checks are the verdict; overlays explain** (same rule as WeatherTestbed). Each GDD test is a numeric predicate over DraoiHexWorldHydrology's committed state. The same predicate runs in a **headless runner** (the verdict, reported through DiaAutomation) and as a **live check line** in the stage. (amended 2026-12-04, PD-015): superseded. The predicates are evaluated by the `SLOW_HydrologyTestbedVerdict` GoogleTest over the shared world-sim runner (DraoiHexWorldSimRunner, to be specced; see @docs/research/tool_tiers_hexworld_worldsim/summary.md); there is no in-stage runner job, no DiaAutomation verdict and no live check line.

**Two modes, one stage** (GDD AD-02, AD-05 of the roster):
- **Scripted:** DraoiHexWorldHydrology alone on a preset's `ScriptedWaterInput`. No DraoiHexWorldWeather, no RNG. Deterministic and fast. Every hard verdict check runs here, so an DraoiHexWorldWeather change cannot fail an DraoiHexWorldHydrology check.
- **Coupled:** DraoiHexWorldWeather and DraoiHexWorldHydrology live in World Step order. A preset applies its fills only; DraoiHexWorldWeather supplies the weather. Hosts Test 8, the climate-cycle scrubber and the `SLOW_` coupled run.

## Goals

1. **Prove DraoiHexWorldHydrology in isolation.** Tests 1–10 run as numeric checks and produce a pass/fail report. A hard fail names the DraoiHexWorldHydrology TechSpec section to reopen.
2. **Understand water.** Every hydrology layer can be seen on the map, inspected per cell, scrubbed back through DraoiHexWorldHydrology's recorded history and graphed over years, on a known world.
3. **Fast, repeatable verdicts.** The Scripted headless runner finishes the plan without rendering, so it runs in automation on every DraoiHexWorldHydrology change. (amended 2026-12-04, PD-015): by the `SLOW_` GoogleTest.
4. **Honest thresholds.** Direction and ordering checks are hard. Magnitudes the GDD does not state are recorded on the first run and frozen (±10%). A magnitude miss goes to the user, not straight to an DraoiHexWorldHydrology reopen (WeatherTestbed AD-06 lesson, CH-HydrologyTestbed-03).
5. **Shared guided scenarios.** Walkthroughs use the CoW-Shared scenario format WeatherTestbed Feature 4 builds.

## Non-Goals

- **No ecology and no succession.** DraoiHexWorldEcologySuccession-facing counters (`inundated_weeks`, `exposed_weeks`, `low_flow_weeks`, `glacier_weeks`, `glacier_free_weeks`) are checked as numbers only. The DRY_RIVERBED marker, Lake and Wetland conversion are EcologyTestbed's job (CH-HydrologyTestbed-02).
- **No dragons and no event-subscriber checks.** DraoiHexWorldHydrology's events are shown through `cow.hydro.find`.
- **No tuning of DraoiHexWorldHydrology defaults.** `set_param` exists for understanding. HydrologyTestbed records first-run values.
- **No water rendering.** Debug-grade layers only; look is StrategicMapTestbed.
- **No new presets** (user decision 2026-11-17). The four DraoiHexWorldHydrology presets cover it.
- **Small map only for verdicts** (SD-S1-006). Standard and Large step time is report-only.
- **Equation correctness.** DraoiHexWorldHydrology's GoogleTests own that on hand-built grids. HydrologyTestbed checks behaviour on real World Generation worlds.
- **Designing an `s26_*` world.** If both curated worlds fail a precheck, the test reports "no valid world" and the user decides. (amended 2026-12-04, PD-015): if a bundle lacks a feature the tests need, that is found at bake time, not at run time.

**Launch-out from FullWorldTestbed:** at stage start HydrologyTestbed reads DraoiHexWorldAssetBundle's session hint (`out/CoW/session/next_bundle.json`) as WeatherTestbed does, so "Open in HydrologyTestbed" continues with the same world. Needs FullWorldTestbed Feature 4 to list HydrologyTestbed as a target; confirm at Feature 1.

## Architecture

### Placement

**CoW feature-local** (AD-002), user decision 2026-11-24: the stage, checks, runner and report live in `Cluiche/CoW/Modules/` (with `HydrologyTestbed` prefixes) and `Cluiche/Assets/CoW/Stages/HydrologyTestbed/`. The scenario format, `ScenarioValidator`, `CheckRegistry` and check-line panel are **reused from CoW-Shared** (built by WeatherTestbed Feature 4). Nothing is added to Dia or Draoi, and no CoW-Shared helpers are added (only HydrologyTestbed needs the flood and balance checks; promote if EcologyTestbed or FullWorldTestbed asks).

```
SimPU (HydrologyTestbed stage)
  ├─ WorldGenerationModule     loads the stage's world (SD-S1-010: preset + seed)
  ├─ GameSpeedControllerModule, RandomStreamModule
  ├─ WorldStepModule           Scripted: ["hydro"]   Coupled: ["weather", "hydro"]; synchronous by default, Sync/Deferred switch
  ├─ WeatherModule             Coupled mode only
  ├─ HydrologyModule           DraoiHexWorldHydrology stage, debug domain, history block (ScriptedWaterInput drives it in Scripted mode)
  └─ HydrologyTestbedModule     world and mode picker (amended 2026-12-04, PD-015 live-only cards): both removed from the card; world, scenario and mode are launch preset values (mode only changes the World Step order, same modules); live check lines, run controls, forced years, climate scrubber, HydrologyTestbed card (amended 2026-12-04, PD-015): no live check lines or run controls; the card is visualisation and debug controls.
                               └─ HydrologyTestbedHeadlessRunner (worker job; its own HydrologySimulation, Scripted only) (amended 2026-12-04, PD-015): removed from the stage; pure pieces move to the shared runner.
```

No `EcologyModule` or `SuccessionModule`. Switching mode reloads the world and clears history (GDD AD-02).

### Worlds and prechecks

Reuses WeatherTestbed's two curated World Generation preset + seed worlds (`weather_testbed_coast_range`, `weather_testbed_dry_interior`). Each test runs only on a world that passes its **precheck**. A failed precheck means "invalid world, re-pick the seed or change the test's world", not an DraoiHexWorldHydrology failure. (amended 2026-12-04, PD-015): superseded. It loads WeatherTestbed's shared baked terrain-only bundles (`coast_range`, `dry_interior`) from `Cluiche/Assets/CoW/Global/Worlds/`, terrain hash recorded. Prechecks (table below) run once at bake time; there is no per-load precheck and no "invalid world, re-pick the seed".

| Precheck | Needed by | Check |
|---|---|---|
| Long river | Tests 1, 8 | a river path ≥ 20 cells from a cell with elevation ≥ 0.6 to the sea or a basin |
| River with a crossing | Test 7 | at least one `isCrossing` river cell with a river path upstream ≥ 6 cells (`upstreamOfCrossing`) |
| Dry basin and a lake basin | Test 3 | one non-lake and one lake basin, both ≥ `MIN_BASIN_CELLS` |
| Cold high cells | Test 4 | at least 20 cells DraoiHexWorldHydrology can mark `glacierEligible` under the preset's cold phase |
| Corridors and protected sites | Test 6 | World Generation's three guarantees hold on the unflooded world |

Default assignment: `weather_testbed_coast_range` for Tests 1, 2, 3, 4, 7, 8; `weather_testbed_dry_interior` for Tests 2 (drought), 3 (dry basin) and 6. Version 1 world files import lakes-only, so Test 3 needs a world with a basin table.

### Checks

A check is a named pure C++ predicate over DraoiHexWorldHydrology's committed state and the world, in `HydrologyTestbedHydrologyChecks`, using the same `CheckResult` / `CheckKind` / `CheckState` shape as WeatherTestbed (`CoW::HydrologyTestbed` namespace). Kind is `Hard` or `Default` (first-run magnitude). Each failing hard check carries a `reopenSection` naming the DraoiHexWorldHydrology TechSpec section.

| Test | Scope | Hard checks (summary) | Default magnitudes |
|---|---|---|---|
| 1 Floods Travel | Scripted, `melt_pulse` | `Wm ≥ Wh`; mouth peak < head peak; flood flag appears and clears `recovery_clear_weeks` after the last melt week; cumulative sea outflow equals input within tolerance | `Wm − Wh` 3–10 weeks (a `k` under 3 goes to the user, CH-HydrologyTestbed-03) |
| 2 Rivers Shrink, Not Vanish | Scripted, dry year and `wet_then_dry` decade | mean flow falls in the dry year and recovers with rain; `low_flow_weeks` climbs in the dry decade; frozen weeks neither count nor reset it (CH-A5-02) | ≥ 80% of river cells keep flow > 0 |
| 3 Lakes Breathe | Scripted, `wet_then_dry` | dry basin level rises in the wet year; `inundated_weeks` reaches 104 (read from DraoiHexWorldEcologySuccession's `lake_inundation_weeks`); every basin lower at the end of the dry decade; some cell has `exposed_weeks > 0`; wet mean flow > dry mean | wet/dry flow ratio; wet years to a Lake |
| 4 Ice Age Shows | Scripted, `ice_age`; Coupled variant pins `ice_age_40y` | rivers and lakes `Frozen` in cold; glacier mass non-decreasing in cold and > 0 after onset + 1 years; a lake lower at cold end; glacier mass falls every warming year; first warming year's flow > last cold year's (Great Thaw) | years to clear (about 10); melt-flow ratio |
| 5 Water Balances | Scripted, every preset, 100 years | weekly `\|error\| ≤ 1e-4 × max(in, out, 1)`; cumulative `\|error\| < 1e-3 ×` throughput | worst weekly error (recorded) |
| 6 Nothing Is Cut Off | Scripted, R-Reach cycle, per world; one `SLOW_` Coupled run | no `isCrossing` or corridor cell `Deep` any week; World Generation validator findings unchanged every year; lakes-only worlds have no `Deep` protected cell | run time (reported) |
| 7 Flash Flood and Fords | Scripted, `flash_flood_fords` | `floodedCells > 0` in an extreme week; crossing never `Deep`; crossing not `Dry` at least one week (non-vacuous); all flood flags clear `recovery_clear_weeks` after | — |
| 8 Weather Drives Water | Coupled, `oscillation_4y`, 8 years, plus WeatherTestbed `spring_melt` | wettest year's mouth flow > driest's; mouth peak after the mountain melt peak; DraoiHexWorldHydrology's `water_to_ground` input equals DraoiHexWorldWeather's published value each week | — |
| 9 DraoiHexWorldEcologySuccession Counters | Scripted, runs of Tests 2, 3, 4 | the five counters rise by exactly one per qualifying week and reset on the documented condition; DraoiHexWorldEcologySuccession thresholds (104 / 52 / 26 / 260) shown as "would trigger" lines | — |
| 10 Determinism | Scripted, `melt_pulse` + `flash_flood_fords`; Coupled 104 weeks | bit-identical layers and totals at ranges 1, 2, 7, 16 and serial; Coupled deferred vs synchronous identical; layer goldens match | — |

The exact check ids, the state machine (`Pass`, `Fail`, `MagnitudeMiss`, `Pending`, `InvalidWorld`) and the live-vs-headless split are defined in Feature 2, which is authoritative once written.

### Baseline

`Stages/HydrologyTestbed/baseline.json`, one value per world × preset. Frozen after the first run: `k` and head-to-mouth attenuation (Test 1), peak flooded cells for `melt_pulse` and `flash_flood_fords`, dry-year surviving-river fraction (Test 2), wet/dry flow ratio and wet years to a Lake (Test 3), peak glacier mass, years to clear and Great Thaw ratio (Test 4), worst weekly balance error (Test 5). Later runs compare within **±10% relative** (cell counts: ±10% or ±1 cell, whichever is larger). `cow.hydrologytestbed.baseline` records, and refuses to overwrite a frozen value without `force`. `step_ms` and the largest river-tree size are recorded for information and never compared. The file is committed so a change shows in review.

### Headless runner

`HydrologyTestbedHeadlessRunner` drives DraoiHexWorldHydrology's pure `HydrologySimulation` directly through DraoiHexWorldHydrology's pure `HydrologyRunner` (the same initialise → spin-up → step sequence `HydrologyModule` uses, so the runner cannot drift), on a worker job with progress and cancel. Presets and forced years are applied through **DraoiHexWorldHydrology's command executor bound to the runner's own simulation**, so a scenario means the same live and headless.

- **Scripted only.** The verdict never depends on DraoiHexWorldWeather. Coupled checks (Test 8, the `SLOW_` coupled Test 6, the Coupled Test 4 variant) are live-stage or `SLOW_` GoogleTest runs, and the report lists them as `CoupledOnly`. (amended 2026-12-04, PD-015): Coupled checks remain `SLOW_` GoogleTest runs; "live-stage" runs no longer give checks, only visualisation.
- **Performance is report-only** (DECISION-130, A5 §9): `cow.hydro.step_ms` per map size and the largest river-tree size go in the report and baseline file. The panel warns, but does not fail, when DraoiHexWorldHydrology's step plus DraoiHexWorldWeather's step exceeds the World Step slack.
- **Report:** `out/CoW/hydrology_testbed/report_<world>_<seed>.json` (PD-009): one `CheckResult` per check, prechecks, performance, edge-case coverage.
- **Edge cases:** `Stages/HydrologyTestbed/edge_cases.json` maps each DraoiHexWorldHydrology edge case (`A5_EdgeCaseMatrix.md`) to the scenario that exercises it or to `untested` with a reason, so nothing is silently skipped.
- **Automation:** DiaAutomation triggers `cow.hydrologytestbed.run` and reads the result (F-2 pattern). (amended 2026-12-04, PD-015): REMOVED; the `SLOW_` GoogleTest is the verdict path.

### Panel and tools

All hosted tools are DraoiHexWorldHydrology's or the stage's, and the HydrologyTestbed card calls the same DiaAPI commands (editor-actions rule).

- **Time controls:** F-2's Normal/Fast/Fastest, pause, single-step at weekly cadence, plus a **year-step** (52 weeks).
- **Presets:** `melt_pulse`, `wet_then_dry`, `ice_age`, `flash_flood_fords` via `cow.hydro.preset`.
- **Forced wet year / forced dry year** (52 weeks): Scripted scales the scripted rain; Coupled uses DraoiHexWorldWeather's influence API, so DraoiHexWorldWeather's weekly per-field caps apply. Tools for understanding, never verdicts (CH-HydrologyTestbed-04).
- **Climate-cycle scrubber (Coupled):** pins DraoiHexWorldWeather's `ice_age_40y` and `oscillation_4y` to a phase `u` (or lets them run); re-runs from spin-up.
- **Layers** (shared layer picker, flow arrows on top): the 8 `hydro.*` cell layers plus `hydro.river_state`, `hydro.basins`, `hydro.flow_dir`.
- **Click-to-inspect:** every `HydroCell` field, basin, counters and this week's per-pass deltas (DraoiHexWorldHydrology debug).
- **Readouts:** water totals by store, the balance-error gauge, `cow.hydro.step_ms` per size, largest river tree, DraoiHexWorldEcologySuccession-facing counters with "would trigger" lines, live check lines (amended 2026-12-04, PD-015): check lines dropped).
- **Step-back and events:** DiaCellHistory scrub (`cells.history.view`) and restore (`cells.snapshot.restore`) over DraoiHexWorldHydrology's recorded history. HydrologyTestbed requires only that a flood can be scrubbed from peak back to onset. Events (flood start/end, river runs dry, lake level record, freeze-up) are markers in the history export.
- **Graphs:** as WeatherTestbed Feature 5, there is **no in-game graph panel**. Series (water totals by store, balance error, mouth and head flow of the longest river, selected basin levels, flooded cell count, glacier mass) are DiaCellHistory aggregates exported as `dia.cell_history` from the HydrologyTestbed card and by each headless run, and drawn in the HexWorldInspector Inspector.

### Scenarios and walkthrough

Reuses the CoW-Shared `cow.scenario` format (`.scenario.json`, setup as DiaAPI commands, checks registered by the host, `cow.scenario.list|run|walk`). HydrologyTestbed registers its `hydrologytestbed.*` checks and overlays, keeps `Stages/HydrologyTestbed/scenarios/vocabulary.json` with the matching GoogleTest, and ships one scenario per test plus the four presets as guided setups. Coupled scenarios set up DraoiHexWorldWeather with lines such as `cow.weather.load_preset name=spring_melt`.

## Public Interface

### Stage

`Cluiche/Assets/CoW/Stages/HydrologyTestbed/hydrology_testbed_rivers_floods.diastage`, launched from CoWTestbedHost's debug menu (AD-005, one stage; modes and presets are panel state). Holds the default world (`weather_testbed_coast_range` as preset + seed, or a terrain `world_bundle`), the scenario list, the `HydrologyModule` config (parameter file, spin-up weeks, history block) and the World Step order per mode. Stage id for DraoiHexWorldHydrology is `hydro`. (amended 2026-12-04, PD-015): the default world is a bundle id (`coast_range`), not preset + seed.

### Module

```cpp
namespace CoW::HydrologyTestbed {
    class HydrologyTestbedHydrologyChecks {                       // pure; one function per named check
    public:
        static void RegisterAll(CoW::Scenarios::CheckRegistry& registry);
    };

    enum class HydrologyTestbedMode : uint8_t { Scripted, Coupled };
    struct HydrologyTestbedRunParams { Dia::Core::StringCRC world; uint32_t seed; bool recordBaseline; };
    struct HydrologyTestbedRunReport { DynamicArrayC<CheckResult> checks; /* prechecks, perf, edge-case coverage */ };

    class HydrologyTestbedHeadlessRunner {
    public:
        HydrologyTestbedRunHandle Start(const HydrologyTestbedRunParams& params);   // worker job; progress + cancel
    };

    class HydrologyTestbedModule : public Dia::ApplicationFlow::SimModule {
    public:
        void SetMode(HydrologyTestbedMode mode);                       // reloads the world, clears history
        void LoadWorld(Dia::Core::StringCRC world);
        void RunScenario(Dia::Core::StringCRC id);
        const DynamicArrayC<CheckResult>& GetLiveChecks() const;
        HydrologyTestbedRunHandle StartRun(const HydrologyTestbedRunParams& params);
    };
}
```

### Commands (DiaAPI)

`cow.hydrologytestbed.world`, `cow.hydrologytestbed.mode`, `cow.hydrologytestbed.run` (`action`: start/cancel/status; `world=`, `seed=`, `size=`), `cow.hydrologytestbed.report`, `cow.hydrologytestbed.baseline` (`record [force]`), `cow.hydrologytestbed.forced_year` (`wet|dry`), `cow.hydrologytestbed.year_step`, `cow.hydrologytestbed.cycle` (Coupled; pin phase), `cow.hydrologytestbed.livesmoke`. Reused: `cow.worldgen.set_size`, `cow.scenario.*`, all `cow.hydro.*` (`state`, `basins`, `find`, `set_param`, `reload`, `preset`, `balance`, `set`) and `cow.weather.*` (Coupled). Final names are fixed in Feature 1 and Feature 3. (amended 2026-12-04, PD-015): `cow.hydrologytestbed.run`, `cow.hydrologytestbed.report`, `cow.hydrologytestbed.baseline` and `cow.hydrologytestbed.livesmoke` are removed from the stage (livesmoke only if kept as a shared command); `cow.hydrologytestbed.world` takes a bundle id; `cow.worldgen.set_size` is no longer reused.

## Features

Mirrors WeatherTestbed. Feature specs to be written (`/spec-feature`), all Draft.

| # | Feature | Description | Spec | Status |
|---|---------|-------------|------|--------|
| 1 | Stage & World | `.diastage`, CoWTestbedHost menu entry, `HydrologyTestbedModule`, mode switch, world load and size picker, the prechecks, DraoiHexWorldHydrology (and in Coupled mode DraoiHexWorldWeather) hosting, time controls and year-step, forced years, climate-cycle scrubber, layers, click-to-inspect, step-back, HydrologyTestbed card. **HTML mockup of the HydrologyTestbed card first** (extend WeatherTestbed's) | [stage-and-world.md](stage-and-world.md) | Approved | (amended 2026-12-04, PD-015): no prechecks or size picker in the stage.
| 2 | Hydrology Checks | Pure helpers (river-tree and head/mouth lookup, flood-lag and attenuation, basin level series, counter tracking, balance accumulator), the ten tests as `Hard`/`Default` checks with `reopenSection`, baseline record/compare. TDD over hand-built hydrology grids with known answers | [hydrology-checks.md](hydrology-checks.md) | Approved |
| 3 | Headless Runner & Report | `HydrologyTestbedHeadlessRunner` on `HydrologyRunner` + the DraoiHexWorldHydrology command executor, test plan and run table, worker job with progress and cancel, report JSON, edge-case coverage table, performance reporting, DiaAutomation trigger, live-vs-runner integration test | [headless-runner.md](headless-runner.md) | Approved | (amended 2026-12-04, PD-015): reduced to the pure runner pieces plus `SLOW_HydrologyTestbedVerdict`; worker job, cancel, DiaAutomation and stage commands dropped.
| 4 | Scenarios & Walkthrough | HydrologyTestbed scenarios (one per test plus presets), vocabulary file and its GoogleTest, check and overlay registration over the CoW-Shared format | [scenarios-and-walkthrough.md](scenarios-and-walkthrough.md) | Approved |
| 5 | History & Graphs | DiaCellHistory block for DraoiHexWorldHydrology layers and events, `dia.cell_history` export from the card and each run, flood scrub-from-peak-to-onset | [history-and-graphs.md](history-and-graphs.md) | Approved |

**Build order:** 2 can start once DraoiHexWorldHydrology Feature 1 exists (it needs only DraoiHexWorldHydrology's data types and hand-built grids). 3 follows DraoiHexWorldHydrology Features 2, 5 and 6. 1 needs DraoiHexWorldHydrology Feature 3 and World Generation Features 1 and 8. 4 needs WeatherTestbed Feature 4 (the shared format and validator). 5 follows 1. **Scripted first (user decision 2026-11-24):** Features 2, 3, 4 and 5 deliver the Scripted verdict with no DraoiHexWorldWeather. The Coupled parts (Test 8, the Coupled Test 4 variant, the cycle scrubber, the `SLOW_` Coupled Test 6, Coupled determinism) are tasks inside Features 1, 2 and 3 marked **blocked on DraoiHexWorldWeather Features 1–3 and 8**, and do not gate marking a feature Done.

## Inherited Binding Decisions

| ID | Decision | How it applies |
|----|----------|----------------|
| PD-002 | ProcessingUnit/Phase/Module architecture | `HydrologyTestbedModule` is a SimModule on SimPU; game logic stays on SimPU. It reaches DraoiHexWorldHydrology, DraoiHexWorldWeather and World Generation through `ModuleRef`. The runner owns its own `HydrologySimulation` |
| PD-004 | No STL containers in public APIs | Check results, reports, series and baselines use `DynamicArrayC` and `String64`/`String256` |
| PD-009 | Non-binary output under `Cluiche/out/<AppName>/` | Reports and history exports go to `out/CoW/hydrology_testbed/` |
| AD-002 | Four-tier dependency model | Stage, checks, runner feature-local. The scenario format is reused from CoW-Shared and HydrologyTestbed adds nothing there |
| AD-003 | GDD owns design intent | Deviations from the GDD doc are listed below for the GDD session |
| AD-005 | One stage per testbed | One stage; modes and presets are panel state |

## Deviations from GDD HydrologyTestbed

For the GDD session to fold back into `S2.6_RiversFloods.md` (never edit the GDD in parallel; send exact text to the CoW/GDD session):

1. **Graphs are a DiaCellHistory export drawn in the HexWorldInspector Inspector, not an in-game graph panel.** The GDD §2 "Time-series graphs and history scrubber" bullet and §5a imply an in-game graph; this follows WeatherTestbed Feature 5.
2. **Coupled-only checks are not part of the headless verdict.** Test 8, the Coupled Test 4 variant, the Coupled determinism run and the `SLOW_` Coupled Test 6 run live in the stage or as `SLOW_` GoogleTests (GDD AD-03 allows one Coupled smoke test; this lists exactly which).
3. **Stage module and command names** (`HydrologyTestbedModule`, `cow.hydrologytestbed.*`) are fixed here; the GDD does not name them.
4. **Roster text is stale:** `TestbedRoster.md` HydrologyTestbed row says "spec not yet written (needs its own interview)". The GDD doc itself is locked (2026-11-17).

## Dependencies

**Requires:**
- **DraoiHexWorldHydrology**, Features 1–3, 5 and 6 (data, pipeline, module, debug, presets and regression with `ScriptedWaterInput`).
- **DraoiHexWorldWeather**, Features 1–3 and 8, for Coupled mode only.
- **World Generation**, Features 1 and 8, plus amendment 8 (basin data) for real worlds.
- **WeatherTestbed**, Feature 4 (CoW-Shared scenario format, `ScenarioValidator`, `CheckRegistry`) and its two curated worlds.
- CoWTestbedHost, F-2, GameSpeedController, `RandomStreamModule`, DiaAutomation, DiaCellHistory, DiaCellLayers (Done).
- DraoiHexWorldAssetBundle for `world_bundle` and the launch-out hint.

**Required by:** EcologyTestbed Living mode reading DraoiHexWorldHydrology water (A1 §13.4–13.5 constants tuned here), FullWorldTestbed Run mode with hydrology, DraoiHexWorldEcologySuccession's five DraoiHexWorldHydrology-driven rules (thresholds are first-run defaults, tuned here).

## Test Strategy

- **Unit (Feature 2):** each helper against hand-built hydrology grids with known answers; every check gets a pass and a fail case; the precheck predicates are tested on grids that satisfy and violate them.
- **Unit (Feature 4):** scenarios load and validate; the vocabulary test fails when a registered check or overlay is missing from `vocabulary.json`.
- **Integration (Features 1, 3):** the runner and a live run on the same world give byte-identical committed fields; cancel stops cleanly; the baseline refuses to overwrite without `force`.
- **Proof:** the full Scripted plan on both curated worlds; first run records the baseline and each default magnitude; results go in the plan.

## Resolved Design Decisions

1. **Feature split mirrors WeatherTestbed, five features** (2026-11-24). Rejected: folding graphs into Stage & World (WeatherTestbed F5 became an export only, but keeping the slot matches the sibling and keeps the history block separately testable); a sixth Coupled feature.
2. **CoW feature-local placement** (2026-11-24). Rejected: pre-emptive CoW-Shared helpers, with no second consumer yet.
3. **Scripted first, Coupled later** (2026-11-24). Scripted carries every hard verdict check, so HydrologyTestbed is useful before DraoiHexWorldWeather exists.
4. **Verdict runs Scripted** (GDD AD-03), so an DraoiHexWorldWeather change cannot fail an DraoiHexWorldHydrology check. (amended 2026-12-04, PD-015): still true, now inside the GoogleTest.
5. **Baseline tolerance ±10% relative** (GDD §6, same as WeatherTestbed).
6. **No new presets** (GDD AD-08, user decision 2026-11-17).

## Open Design Questions

1. **R-Reach run time.** Test 6 plays 5,200 weeks per world and is expected to be the longest default check. Cluiche DraoiHexWorldHydrology Feature 6 Open Question 3 decides default vs `SLOW_`; HydrologyTestbed follows that answer (CH-HydrologyTestbed-06). Revisit when the first measurement exists.
2. **Test 1 lag on Small.** The GDD's 3–10 week lag may be unreachable on a 66 × 42 map (CH-HydrologyTestbed-03). If the first run records `k < 3`, it is a tuning question (`RELEASE_MIN` / `RELEASE_SLOPE`, or an DraoiHexWorldHydrology Feature 2 design change) for the user, not an DraoiHexWorldHydrology reopen.
3. **Shared session hint.** Whether FullWorldTestbed's launch-out lists HydrologyTestbed as a target needs a check against FullWorldTestbed Feature 4 at Feature 1 spec time.

## Status

**Status:** `Approved` (2026-11-24, user). Five feature specs written the same day, all `Approved` (2026-11-24, user). No plan, no code. Cannot be built until DraoiHexWorldHydrology and WeatherTestbed Feature 4 exist (backlog order #4 → #9 → #11).

**Design points the feature specs settled (each supersedes contradicting text above):**
- Checks read a compact **per-week series** (`HydrologyTestbedWeekSummary`), not full fields; the live module and the runner build it with one function, so live equals headless (Feature 2).
- A new check state `CoupledOnly` marks the Coupled checks in a Scripted context (Feature 2); a Scripted `Pass` report lists them under `coupledOnly[]` (Feature 3).
- Forced years in Scripted mode use a feature-local `ScaledWaterInput` (rain only); Test 5 plays 5,200 weeks per preset with a base-weather tail (Features 1, 3).
- Command names: Feature 1 owns `cow.hydrologytestbed.{world,mode,year_step,forced_year,cycle,status}`; Feature 3 owns `cow.hydrologytestbed.{run,report,baseline,livesmoke}` (amended 2026-12-04, PD-015): run, report and baseline removed; livesmoke open). `cow.hydrologytestbed.baseline` takes `{"action":"record","force":false}`.
- Graphs: `hydro.totals` and a new `hydrologytestbed.series` event per week plus layer aggregates, exported as `dia.cell_history` (Feature 5).

## Tool-tier amendment (2026-12-04, PD-015)

Each item supersedes contradicting text above. Research: `docs/research/tool_tiers_hexworld_worldsim/summary.md`.

1. **No verdict in the stage.** It loads a baked bundle and runs it; it neither authors nor judges.
2. **Verdict = `SLOW_HydrologyTestbedVerdict`** (already the Feature 3 direction) over the shared runner (DraoiHexWorldSimRunner, to be specced; see @docs/research/tool_tiers_hexworld_worldsim/summary.md). Scripted mode carries the hard checks; Coupled checks stay `SLOW_` runs.
3. **Scripted mode is the "world without a system" pattern:** hydrology alone with scripted input and no weather module, by `.diaapp` wiring plus scripted inputs. It stays in the stage as a debug mode.
4. **Cards keep** layers, timeline and history, inspector, param sliders, the Scripted/Coupled switch, presets, forced years, year-step. Check lines, run controls and report buttons go. Export history may stay as a debug convenience writing to `out/` (not content); graphs belong in the Inspector (HexWorldInspector).
5. (amended 2026-12-04, PD-015 live-only cards) **Live-only card.** The card shows the loaded world read-only (bundle id, size, hash), layers and overlays, click-a-cell values, live DraoiHexWorldHydrology sliders (ephemeral, with reset), live pokes (presets, forced wet/dry year, year-step, climate-cycle scrub in Coupled, speed and time controls) and readouts (balance gauge, `step_ms`, health). Moved out: the world and bundle picker (launch preset or `.diastage` `world_bundle`; from the editor "Open in testbed with this bundle"), the Scripted/Coupled switch (Scripted and Coupled chosen at launch as a preset value (both modes run the same modules and differ only in World Step order, so PD-010 allows a preset; the Inspector or a scenario setup line can switch it with `cow.hydrologytestbed.mode`, which reloads the world).), history, scrub, graphs, compare and Export history (Inspector, HexWorldInspector), the guided scenario section (launch `scenario=<id>`; the Inspector can trigger a scenario's setup commands), and saving tuned values (Editor, HexWorldEditor). Item 4's "timeline and history", "Scripted/Coupled switch" and "Export history" are superseded.
5a. **Shared sections (amended 2026-12-04, audit).** HydrologyTestbed hosts the DraoiHexWorldHydrology card plus the shared `world`, `clock`, `health`, `viewer` sections; the climate-cycle pin is deferred. See CoWTestbedHost multi-panel-layout-v2.html.
6. **Mockup.** `mockups/hydrologytestbed-card.html` must be redone to match before Feature 1 is approved for build; the HTML is not edited here. **Done 2026-12-04 (audit): redone as v5 (live-only card; shared sections in the CoWTestbedHost host v2), awaiting user sign-off.**

### Open Design Questions (amendment)

A. **Bundle size.** Moved to Questions for HexWorldTestWorlds in @docs/research/tool_tiers_hexworld_worldsim/summary.md (amended 2026-12-04, PD-015). (item 2)
B. **Bake-time precheck ownership.** Moved to Questions for HexWorldTestWorlds in @docs/research/tool_tiers_hexworld_worldsim/summary.md (amended 2026-12-04, PD-015). (item 3)
C. **Plans.** Any plan rows for the scout-less precheck wiring, `cow.hydrologytestbed.run`, check lines and DiaAutomation need re-planning.
