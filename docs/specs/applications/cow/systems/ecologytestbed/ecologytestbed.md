# System Spec: EcologyTestbed

**Parent:** @docs/specs/applications/cow/cow.md  
**Testbed:** required  
**Design source:** `Output Docs/GDD/10_PrototypeStrategy/S2_SingleCellEcology.md` and `S3_LivingEcology.md` (DesignDocs repo, both Locked 2026-10-11). **Merged here 2026-10-18** (see Deviations).  
**System under test:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (DraoiHexWorldEcology owns the tools; this testbed hosts them)
**Amended 2026-11-18 (DraoiHexWorldEcology expansion):** three new guided scenarios (Nutrient flow, Seasonal visitors, Fish run) and a Herds scenario set once DraoiHexWorldEcology DraoiHexWorldEcologyHerds is built; `ecology.nutrient.soil` joins the default tracked layers. Without DraoiHexWorldHydrology (Controlled mode) river transport runs at base rate and no run is blocked.

**Amended 2026-12-04 (tool tiers, PD-015):** EcologyTestbed is a debug testbed with no authoring or verdicts: tuning and cell edits are ephemeral, saving moves to CluicheEditor (HexWorldEditor), and scenario and long-run checks become `SLOW_` GoogleTests over the shared runner (DraoiHexWorldSimRunner, to be specced; see @docs/research/tool_tiers_hexworld_worldsim/summary.md). Live-only cards (amended 2026-12-04, PD-015 live-only cards): EcologyTestbed is a stage plus launch presets (world bundle, scenario) plus the systems' own cards (DraoiHexWorldEcology's ecology card); the mode switch, size and world pickers and the scenario section leave the card. World, size and scenario are chosen at launch; history and graphs are the Inspector's. Audit (amended 2026-12-04, audit): the DraoiHexWorldEcology card keeps climate pokes, readouts and parameters; mode, world, size and scenario pickers are launch; the change ledger moves to the Inspector; tuning write-back moves to the Editor; paint is deferred. World, clock, health, layer picker and cell inspector are the shared sections. Shared sections (`world`, `clock`, `health`, `viewer`) are registered once by the CoWTestbedHost host and cards declare `uses`; see CoWTestbedHost multi-panel-layout-v2.html.

**Gameplay Domains:** debug

## Summary

EcologyTestbed is the testbed for CoW's **ecology layer**. The world is built in layers, and each testbed is the tool for understanding and tuning its own layer, with the layers below it as inputs:

```
Dragons / game   S-4+         later
Ecology          EcologyTestbed          ← this testbed (DraoiHexWorldEcology, then DraoiHexWorldEcologySuccession)
Weather          WeatherTestbed        DraoiHexWorldWeather
Rivers & floods  HydrologyTestbed        DraoiHexWorldWeather + DraoiHexWorldHydrology (DraoiHexWorldHydrology; own spec, not written yet)
Terrain          World Generation          live terrain editor
```

**Map sizes** (amended 2026-10-19, product review; amended 2026-10-19, consistency pass): Small 66×42 (2,772 cells, default), Standard 80×52 (4,160 cells), Large 104×64 (6,656 cells). EcologyTestbed provides a size picker (amended 2026-12-04, PD-015 live-only cards): size is the launch bundle's, not a card control (amended 2026-12-04, PD-015): a debug-menu control only if it loads a baked bundle of that size; see Questions for HexWorldTestWorlds) (DiaAPI command: `cow.worldgen.set_size <Small|Standard|Large>`; World Generation owns world size) and keeps long-run default Small with Large opt-in.

EcologyTestbed loads an World Generation world and runs DraoiHexWorldEcology on it in one of two modes, chosen from a panel inside the stage (AD-005):

- **Controlled:** the weather is pinned to a climate you set, and DraoiHexWorldEcologySuccession is optional. This mode is for understanding and tuning: inspect why values changed, edit cells, tune constants live, isolate a cell (edits and tuning are ephemeral and never saved; amended 2026-12-04, PD-015). The GDD's S-2 tests run here as guided scenarios.
- **Living:** DraoiHexWorldWeather is live, DraoiHexWorldHydrology joins once it is built (amended 2026-11-17, DraoiHexWorldHydrology): World Step `["weather", "hydro", "ecology"]`, a soft dependency like DraoiHexWorldWeather and DraoiHexWorldEcologySuccession), and DraoiHexWorldEcologySuccession joins when it exists. This mode is for emergence and long-run stability. The GDD's EcologyTestbed tests run here, as guided scenarios plus a headless long-run report.

The inspector, change ledger, overlays, graphs, tuning, painting and `isolate_cell` all belong to DraoiHexWorldEcology (DraoiHexWorldEcology Feature 9). EcologyTestbed adds the stage, the modes, the pinned climate, the scenarios and the long-run runner.

## Goals

1. **Understand ecology.** Every ecology value can be seen on the map, inspected per cell, and explained by cause through DraoiHexWorldEcology's change ledger.
2. **Tune ecology.** Constants and species data are changed live against a known, repeatable climate. The changes are ephemeral; saving a tuned pack is a CluicheEditor (HexWorldEditor) workflow, not a stage action (amended 2026-12-04, PD-015).
3. **Control the inputs.** Choose the world (any World Generation world) and the weather source (pinned climate or live DraoiHexWorldWeather). Switch DraoiHexWorldEcologySuccession on or off once it exists.
4. **Show the GDD tests.** The old S-2 tests run as guided scenarios that set up the situation and show the watch text, with no pass/fail lines in the panel. The verdicts, and EcologyTestbed's measurable long-run checks, are `SLOW_` GoogleTests over the shared world-sim runner (DraoiHexWorldSimRunner, to be specced; see @docs/research/tool_tiers_hexworld_worldsim/summary.md) (amended 2026-12-04, PD-015).
5. **Grow layer by layer.** Controlled mode ships first and needs neither DraoiHexWorldWeather nor DraoiHexWorldEcologySuccession. Living mode works with DraoiHexWorldWeather alone, and DraoiHexWorldEcologySuccession's parts switch on when DraoiHexWorldEcologySuccession is built.

## Non-Goals

- **Equation correctness.** DraoiHexWorldEcology's GoogleTests prove the equations (DraoiHexWorldEcology Test Strategy). The scenarios here show the behaviour, not the maths.
- **Authoring or judging content (amended 2026-12-04, PD-015).** The stage loads shared baked `.cowworld` test worlds and runs them. It saves no packs or worlds and shows no verdicts.
- **Shaping terrain.** That's World Generation's job. EcologyTestbed loads worlds and never edits terrain. Painting a biome is an ecology edit, done through DraoiHexWorldEcology.
- **Proving weather.** That's WeatherTestbed's job, and WeatherTestbed must pass before Living-mode results count.
- **Dragons.** No step 9 input. S-4 adds dragons to this layer later.
- **Replay from file.** Still an unbuilt CoWTestbedHost Dia need. The long-run runner covers EcologyTestbed's determinism check without it.
- **Real tile art (amended 2026-10-19, DiaCellLayers/DiaCellHistory).** World Generation's terrain layers (Relief, Biome, Region …) are registered when the world loads, so they are available as debug base layers in the DiaCellLayers picker. Real tile art is still StrategicMapTestbed's job, and every layer stays debug-grade.

**Launch-out from FullWorldTestbed (amended 2026-10-19, FullWorldTestbed):** at stage start, EcologyTestbed reads DraoiHexWorldAssetBundle's session hint (`out/CoW/session/next_bundle.json`). If one is present, it loads that bundle instead of its configured world, so "Open in EcologyTestbed" from FullWorldTestbed continues with the same world.

## Architecture

### Placement

**Feature-local** (AD-002): the stage, modes, climate inputs, scenarios and runner live with the testbed, in `Cluiche/CoW/Modules/` (with `S3` prefixes) and `Cluiche/Assets/CoW/Stages/EcologyTestbed/`. If S-4 needs the pinned climate, it's promoted to CoW-Shared then.

```
SimPU (EcologyTestbed stage; amended 2026-10-19, DiaCellLayers/DiaCellHistory)
  ├─ WorldGenerationModule  loads the stage's world (SD-S1-010: .wld.json or preset + seed)
  ├─ GameSpeedControllerModule, RandomStreamModule, SaveLoadModule
  ├─ EcologyModule          DraoiHexWorldEcology, with EcologyDebugDomain (all tools)
  ├─ WeatherModule          DraoiHexWorldWeather, Living mode only
  ├─ (HydrologyModule)      DraoiHexWorldHydrology, Living mode, once built; World Step order ["weather", "hydro", "ecology"] (amended 2026-11-17, DraoiHexWorldHydrology; Controlled mode may optionally run it)
  ├─ (SuccessionModule)     DraoiHexWorldEcologySuccession, when it exists
  ├─ SuccessionDebugDomain  DraoiHexWorldEcologySuccession's debug tools (hosted by EcologyTestbed; amended 2026-10-19, product review)
  └─ EcologyTestbedModule        mode switch, climate input, scenarios, long-run runner, S3 panel card, size picker (amended 2026-12-04, PD-015 live-only cards): mode, scenario and size are chosen at launch; the card keeps live climate pokes and readouts
                             hosts viewer and timeline cards; default tracked layers in .diastage:
                             ecology.producers_total, ecology.group.herbivore, weather.precipitation, ecology.nutrient.soil (added 2026-11-18)
                             (amended 2026-11-16, HexWorldInspector: also every functional group and every species
                              aggregate, and the weather layers incl. wind_east/wind_north, see below)
```

**HexWorldInspector recording amendment (2026-11-16).** HexWorldInspector's health and species views (World health Feature 11, species view) only cover what DiaCellHistory records. EcologyTestbed's `.diastage` therefore lists, as **aggregate-recorded** layers (not per-cell tracked, so the per-cell budget is unchanged): `ecology.state`, `ecology.health`, `ecology.producers_total`, every `ecology.group.<tag>`, every `ecology.species.<id>` in the roster, and the nine `weather.*` layers. Per-cell tracking stays the three defaults above plus whatever the user opts into. If the roster plus these layers would pass DiaCellHistory's 64-layer cap, species are dropped first (groups are always kept) and the panel shows "N of M species recorded". Acceptance: with the shipped roster all species aggregates are present in `cells.history.aggregates`.

### Modes

| | Controlled | Living |
|---|---|---|
| Weather input | `EcologyTestbedClimateInput` (pinned) | DraoiHexWorldWeather through `WeatherSnapshotInput` |
| Water input (amended 2026-11-17, DraoiHexWorldHydrology) | pinned climate only (hydrology optional) | DraoiHexWorldHydrology `HydrologySnapshot` once built: soil moisture, river flow, flooded, ice replace DraoiHexWorldWeather's `rainfall` accumulator as cell water in DraoiHexWorldEcology |
| DraoiHexWorldEcology steps on | `SimulationTick` `band >= Season` (stub mode) | the frame after week 13 (DraoiHexWorldEcology C5) |
| DraoiHexWorldEcologySuccession | off by default, switchable once it exists | on once it exists |
| Purpose | understand, tune, guided S-2 tests | emergence, guided EcologyTestbed tests, long-run report |

Switching mode reinitialises the ecology from the world: weather and populations restart, and tuned constants are kept. DraoiHexWorldEcology's `cow.ecology.*` tools work in both modes.

The panel shows which layers are present: World (preset and seed, or file), Weather (pinned or DraoiHexWorldWeather), DraoiHexWorldEcologySuccession (present or absent). If DraoiHexWorldWeather isn't built, Living mode is disabled and the panel says why. If DraoiHexWorldEcologySuccession is absent, Living mode runs without it: triggers are counted, and no biome changes except through `cow.ecology.apply_transition`.

### Pinned climate (Controlled mode)

`EcologyTestbedClimateInput` implements DraoiHexWorldEcology's `IEcologyWeatherInput`. It is deterministic and has no RNG.

- **Base:** each cell's weekly temperature is DraoiHexWorldEcology's biome seasonal baseline (`IBiomeSeasonalBaseline`) for the current season. Its weekly rainfall is `biome.rainfall_baseline[season] / 13`, a `biomes.json` field that DraoiHexWorldEcology Feature 1 adds.
- **Global sliders:** a rain multiplier, a temperature offset, and a year scale (GOOD 1.3 / AVERAGE 1.0 / BAD 0.7). These values are defined here and referenced by DraoiHexWorldEcology (amended 2026-10-19, product review).
- **Region overrides:** the same three values per World Generation region, painted from the panel, for gradients such as a dry interior or a wet coast. These need World Generation Feature 9; without it there's one region.
- **Snow:** `SnowCover` is true while the temperature is below `snow_threshold`.

**Climatology (added once DraoiHexWorldWeather is built):** `EcologyTestbedClimatologyInput` runs DraoiHexWorldWeather's `WeatherSimulation` for a chosen number of years over the loaded world, headless. It stores per-cell weekly means for each week of the year (52 × cells × 3 values) and replays them. Pinned rainfall then has realistic coasts, rain shadows and snow melt, but the same weather every year. The global and region sliders scale it in the same way. It's cached per world and DraoiHexWorldWeather parameter hash.

### Guided scenarios

**Format** (amended 2026-10-19, product review): EcologyTestbed Feature 3 uses the CoW-Shared scenario format from WeatherTestbed Feature 4. A scenario is a data file in `Stages/EcologyTestbed/scenarios/` using envelope `"format": "cow.scenario", "version": 1` and extension `.scenario.json` (amended 2026-10-19, DraoiHexWorldAssetBundle):

```json
{ "format": "cow.scenario", "version": 1,
  "id": "s2_breeding_seasons", "mode": "Controlled", "world": "sandbox_small_temperate",
  "setup":  ["cow.s3.climate.set rain=1.0 year=GOOD", "cow.ecology.set_species cell=412 species=deer adult=0.5",
             "cow.ecology.set_species cell=412 species=elk adult=0.5", "cow.ecology.isolate_cell cell=412 on"],
  "watch":  "Step one season at a time. Deer breed in Spring only; elk in Spring and Fall.",
  "checks": ["births_only_in_breeding_season"] }
```

- **Setup** is a list of DiaAPI commands, so a scenario does nothing the panel can't (feedback: editor actions are DiaAPI commands).
- **Checks** are named C++ predicates over DraoiHexWorldEcology's view and change ledger. **(amended 2026-12-04, PD-015):** they stay as scenario test logic and run in the `SLOW_` GoogleTests over the shared runner (DraoiHexWorldSimRunner, to be specced; see @docs/research/tool_tiers_hexworld_worldsim/summary.md); the panel shows no live pass/fail lines. **Validation and vocabulary (amended 2026-10-20, HexWorldEditor Feature 5):** the loader validates a scenario with the shared `ScenarioValidator` (`CoW/Shared/WorldAssets/Core/`, the same one the HexWorldEditor scenario editor calls) against the live command registry and the registered checks and overlays. The testbed keeps `Stages/<Stage>/scenarios/vocabulary.json` (format `cow.scenario_vocabulary`: modes, checks and overlays with ids, labels and descriptions) and a GoogleTest that fails when a registered check or overlay is missing from it, or it names one that is not registered. `ScenarioValidator` is built by WeatherTestbed Feature 4 (decided 2026-11-16); EcologyTestbed only calls it.
- **Running a scenario** loads its world and mode, runs the setup and shows the watch text (amended 2026-12-04, PD-015: no check lines are pinned in the panel).

| Scenario | GDD source | Mode | Checks (examples) |
|----------|------------|------|-------------------|
| Producer/consumer states | S-2 Test 1 | Controlled | state only moves one tier; matches the health bands |
| Age structure | S-2 Test 2 | Controlled | maturation after N seasons; no births without adults |
| Breeding seasons | S-2 Test 3 | Controlled | births only in breeding season |
| Competition | S-2 Test 4 | Controlled | capacity drops with competitors |
| Pack/herd | S-2 Test 5 | Controlled | Allee below `min_viable`; pack bonus above |
| Year quality | S-2 Test 6 | Controlled | GOOD growth > AVERAGE > BAD |
| Pressure effect | S-2 Test 7 | Controlled | prey avoids high predator/dragon scent (ledger: migration out) |
| Succession counters | S-2 Test 8 | Controlled | counter rises and decays per rule; trigger at 1.0 |
| Events | S-2 Test 9 | Controlled | cluster events fire at the minimum size (multi-cell now) |
| Functional groups | S-2 Test 10 | Controlled | group total = sum of tagged species |
| Emergence | EcologyTestbed Test 2 | Living | by eye; event counts shown |
| DraoiHexWorldEcologySuccession across biomes | EcologyTestbed Test 3 | Living | DraoiHexWorldEcologySuccession transitions follow staging (needs DraoiHexWorldEcologySuccession) |
| Visual tracking | EcologyTestbed Test 4 | Living | by eye with species/group overlays and arrows |
| Weather response | EcologyTestbed Test 6 | Living | accumulator = sum of 13 weeks; wet cells grow more grass; spring melt boom |
| Nutrient flow (added 2026-11-18) | DraoiHexWorldEcology Feature 10 | Controlled | nutrient books close every band; overgrazed cells lose `nutrient.soil`; floodplain cells gain silt; a burn leaves a fertility pulse |
| Seasonal visitors (added 2026-11-18) | DraoiHexWorldEcology Feature 11 | Controlled | arrival only on listed edges; departure returns to the reservoir; a hunted year gives a smaller arrival after `cohort_years` |
| Fish run (added 2026-11-18) | DraoiHexWorldEcology Feature 11 | Living | run splits at forks by flow; stops at ice or low flow; die-off raises upstream `nutrient.soil`; river predators' births rise that Season |
| Herds (added 2026-11-18, needs DraoiHexWorldEcology DraoiHexWorldEcologyHerds) | Tokens spec | Living | a route becomes a tradition over three years; a drought splits and loses a herd; a wolf wave follows a deer herd |

### Long-run runner (Living mode)

> **Amended 2026-10-19 (DiaCellLayers/DiaCellHistory):** The long-run runner writes the `dia.cell_history` export next to its report, so the inspector can read both live and offline data the same way. Snapshots are E1 files. **History driver (amended 2026-10-20, FullWorldTestbed Feature 1):** history samples come from the CoW-Shared `HistoryDriverModule` (`Cluiche/CoW/Shared/History/`, specced in FullWorldTestbed Feature 1), not from testbed-local code; this testbed adopts it when built.

`cow.s3.longrun seed=<n> seasons=<n> species=<n>` runs headless on a worker job. **(amended 2026-12-04, PD-015):** the verdict over this report is a `SLOW_` GoogleTest on the shared runner (DraoiHexWorldSimRunner, to be specced; see @docs/research/tool_tiers_hexworld_worldsim/summary.md); **decided 2026-12-04 (user): the long-run becomes a `SLOW_` GoogleTest; the in-stage worker job and `cow.s3.longrun` are removed.** The text below describes the run the test performs. It drives the pure simulations directly (DraoiHexWorldWeather `WeatherSimulation`, DraoiHexWorldEcology `EcologySimulation`, and DraoiHexWorldEcologySuccession's logic when present) in the same band order as the live modules, not through `SimulationTick`, so 10,000 seasons don't need 910,000 frames.

- **Budget: the whole report finishes in ≤ 5 minutes wall-clock** (decided 2026-10-18). The default run is Small, 10,000 seasons, about 15 species. Estimated at about 3 minutes per run: DraoiHexWorldWeather about 1.5 min (130,000 weeks at about 0.7 ms) plus DraoiHexWorldEcology about 1–1.5 min. The two determinism runs go on separate worker jobs in parallel. Large is opt-in (`map=Large`, about 6.5 minutes per run) and isn't held to the budget.
- The report records the elapsed time. If the default run goes over 5 minutes, the report flags it and the default season count is cut to fit. The new count goes to the GDD fold-back. Optimising the code is the first fix; the season count is the last.
- The species-scaling check uses short runs (100 seasons each at 5, 10 and 15 species, at Large), so it stays inside the budget.
- It shows progress in the panel and can be cancelled.
- It writes `out/CoW/s3/longrun_<seed>.json` with EcologyTestbed Test 5's measurable checks, and `longrun_<seed>.cell_history.json` (amended 2026-10-19, DiaCellLayers/DiaCellHistory):

| Check | Pass |
|-------|------|
| Determinism | two runs of the same seed are byte-identical (hash of the final saved state) |
| Species diversity | ≥ 50% of starting species present at the end |
| No runaway values | no species above 10× carrying capacity |
| Tick time | season band time at season 10,000 within 10% of season 1,000 |
| Succession | ≥ 10% of cells transitioned at least once (needs DraoiHexWorldEcologySuccession; otherwise reported as skipped) |
| Species scaling | season band time is roughly linear in species count (5, 10, 15) at Large, against DraoiHexWorldEcology's 16 ms gate |

The runner and the live modules share the band-order code. If the runner and a live run of the same length disagree, that's a bug: a short version of this comparison is an integration test.

### Worlds

The stage names its default world in its `.diastage` (SD-S1-010). The panel's world picker lists World Generation presets and `.wld.json` files (amended 2026-12-04, PD-015 live-only cards): removed; the world is a launch preset (`world_bundle`, or the stage's default). Two small sandbox worlds ship with the stage as World Generation preset + seed: `sandbox_small_temperate` (grassland, forest, lake, river) and `sandbox_small_gradient` (a wet coast to a dry interior). They're for the guided scenarios. Hand-built test grids stay in DraoiHexWorldEcology's GoogleTests only.

## Public Interface

### Stage

`Cluiche/Assets/CoW/Stages/EcologyTestbed/s3_ecology.diastage`, launched from CoWTestbedHost's debug menu. It holds the default world (preset + seed, `.wld.json` or `world_bundle`; amended 2026-10-19, DraoiHexWorldAssetBundle), the default mode (Controlled) and the scenario list.

### Module

```cpp
namespace CoW::S3 {
    enum class EcologyMode : uint8_t { Controlled, Living };

    class EcologyTestbedClimateInput final : public CoW::Ecology::IEcologyWeatherInput { /* biome baseline × sliders, region overrides */ };
    class EcologyTestbedClimatologyInput final : public CoW::Ecology::IEcologyWeatherInput { /* DraoiHexWorldWeather weekly means, after DraoiHexWorldWeather */ };

    class EcologyTestbedModule : public Dia::ApplicationFlow::SimModule {
    public:
        void SetMode(EcologyMode mode);                 // reinitialises ecology; keeps tuning
        void RunScenario(Dia::Core::StringCRC id);
        const EcologyTestbedCheckResults& GetCheckResults() const;
        EcologyTestbedLongRunHandle StartLongRun(const EcologyTestbedLongRunParams& params);
    };
}
```

### Commands (DiaAPI)

`cow.s3.mode`, `cow.s3.world.load`, `cow.worldgen.set_size <Small|Standard|Large>` (amended 2026-10-19, consistency pass), `cow.s3.climate.set`, `cow.s3.climate.region`, `cow.s3.climate.source` (`stub` or `climatology`), `cow.s3.scenario.run`, `cow.s3.scenario.list`, `cow.s3.checks`, `cow.s3.longrun`, `cow.s3.longrun.cancel`. The S3 panel card calls the same commands. All ecology tools are DraoiHexWorldEcology's `cow.ecology.*`.

## Features

| # | Feature | Description | Spec | Status |
|---|---------|-------------|------|--------|
| 1 | Stage & Modes | `.diastage`, CoWTestbedHost menu entry, world load and picker (SD-S1-010: preset + seed, `.wld.json`, or `world_bundle`; amended 2026-10-19, DraoiHexWorldAssetBundle), `EcologyTestbedModule`, Controlled/Living switch and reinitialise (amended 2026-12-04, PD-015: the DraoiHexWorldAssetBundle authoring loop is no longer exposed in the S3 card; the stage only loads bundles, and save_as workflows are HexWorldEditor's), layer-presence panel card, time controls (GameSpeedController), size picker via `cow.worldgen.set_size` (amended 2026-10-19, consistency pass), the two sandbox worlds. HTML mockup of the S3 card + DraoiHexWorldEcology tool panel first (amended 2026-10-19, product review) | TBD | Draft |
| 2 | Pinned Climate | `EcologyTestbedClimateInput`: biome baseline, global sliders, year scale (GOOD 1.3 / AVERAGE 1.0 / BAD 0.7 values defined here, referenced by DraoiHexWorldEcology), region overrides, snow threshold; `cow.s3.climate.*`. Pure logic, TDD (amended 2026-10-19, product review) | TBD | Draft |
| 3 | Guided Scenarios | Uses the CoW-Shared scenario format, loader (the check-line panel is dropped, (amended 2026-12-04, PD-015)) from WeatherTestbed Feature 4 (hard dependency; amended 2026-10-19, product review); setup as DiaAPI command lists, named check predicates over DraoiHexWorldEcology's view and ledger, check logic run by `SLOW_` GoogleTests, no live check lines (amended 2026-12-04, PD-015); the 10 Controlled scenarios and 4 Living scenarios | TBD | Draft |
| 4 | Long-Run Runner | (amended 2026-12-04, PD-015, user) A `SLOW_` GoogleTest over the shared runner (DraoiHexWorldSimRunner): band order as the live modules, report JSON with the six checks and the `dia.cell_history` export, live-vs-runner integration test. No in-stage worker job | TBD | Draft |
| 5 | Climatology Source | `EcologyTestbedClimatologyInput`: headless DraoiHexWorldWeather years, per-cell weekly means, cache by world + parameter hash, `cow.s3.climate.source`. Needs DraoiHexWorldWeather Features 1–2 | TBD | Draft |

**Build order:** 1 → 2 → 3 gives a working Controlled mode with no DraoiHexWorldWeather or DraoiHexWorldEcologySuccession. Feature 4 follows DraoiHexWorldWeather (Living). Feature 5 follows DraoiHexWorldWeather Features 1–2. Living-mode scenarios light up with DraoiHexWorldWeather, and DraoiHexWorldEcologySuccession's checks with DraoiHexWorldEcologySuccession.

## Inherited Binding Decisions

| ID | Decision | How it applies |
|----|----------|----------------|
| PD-002 | ProcessingUnit/Phase/Module architecture | `EcologyTestbedModule` is a SimModule on SimPU, and game logic stays on SimPU. It reaches DraoiHexWorldEcology, DraoiHexWorldWeather and World Generation through `ModuleRef` |
| PD-004 | No STL containers in public APIs | Climate fields and results use `DynamicArrayC` |
| AD-002 | Four-tier dependency model | Feature-local. Promote the pinned climate to CoW-Shared if S-4 needs it |
| AD-003 | GDD owns design intent | Merging S-2 and EcologyTestbed changes the GDD roster. Deviations are listed below |
| AD-005 | One stage per testbed | One stage. Controlled and Living are modes chosen in its panel, not separate stages |

## Deviations from GDD S-2 and EcologyTestbed

For the DesignDocs owner to fold back into `TestbedRoster.md`, `S2_SingleCellEcology.md` and `S3_LivingEcology.md`:

1. **S-2 and EcologyTestbed merge into EcologyTestbed**, a single stage with Controlled and Living modes. S-2 retires from the roster. The numbering follows the layers: World Generation terrain, WeatherTestbed weather, EcologyTestbed ecology, S-4 dragons.
2. **Each layer's testbed is the tool for understanding and tuning that layer.** DraoiHexWorldEcology owns the tools (inspector, change ledger, tuning with write-back, painting, graphs), and EcologyTestbed hosts them. DraoiHexWorldEcologySuccession's `SuccessionDebugDomain` is also hosted by EcologyTestbed (amended 2026-10-19, product review).
3. **No single-cell world.** The S-2 tests run on small World Generation worlds, with `isolate_cell` where one cell has to be alone. The equations are proven in DraoiHexWorldEcology's GoogleTests.
4. **Logging** (amended 2026-10-19, consistency pass). EcologyTestbed logs on the `S3` channel: **Info** (mode switch, scenario start/finish, long-run results; **Error** (failed scenario checks, long-run check failures).
4. **Year quality GOOD 1.3 / AVERAGE 1.0 / BAD 0.7 values are defined in EcologyTestbed's pinned climate** (amended 2026-10-19, product review), not an DraoiHexWorldEcology field (DraoiHexWorldEcology C6).
5. **S-2's ecology states:** "Depleted" is Collapsed, and "Recovering" is a flag (DraoiHexWorldEcology C4).
6. **S-2 Test 9's cluster events are multi-cell scenarios now.** On one cell they couldn't fire.
7. **Long-run checks run headless over the pure simulations**, not by fast-forwarding the clock. EcologyTestbed Test 5.1's determinism check doesn't need the replay reader.
8. **EcologyTestbed Test 5.6's 200×200 target becomes DraoiHexWorldEcology's ≤ 16 ms at Large (6,656 cells).** The long-run report has a ≤ 5-minute budget at Small. If 10,000 seasons doesn't fit, the season count drops.
9. **EcologyTestbed's DraoiHexWorldEcologySuccession stage names** (Barren→Pioneer→Established→Mature→Ancient) are replaced by DraoiHexWorldEcologySuccession's real transitions and recovery stages (DraoiHexWorldEcology C8).
10. **EcologyTestbed's pressure overlay** shows DraoiHexWorldEcology's real pressure fields (prey, predator, dragon and carrion scent, water gradient) rather than "predator pressure and climate stress".
11. **Map sizes** (amended 2026-10-19, product review): World Generation now builds and tests all three sizes (Small, Standard, Large). EcologyTestbed adds a size picker and keeps long-run default Small with Large opt-in. (amended 2026-12-04, PD-015: the size picker picks a baked bundle per size, e.g. `coast_range_standard`; the long-run test runs Small by default with Large opt-in.)

## Dependencies

**Requires:**
- **DraoiHexWorldEcology**, Features 1–7 and 9 (Feature 8 for save/load).
- **World Generation**, Features 1 (Terrain) and 8 (Biome Classification), for worlds and the world hand-off. Feature 9 (regions) is soft: without it there's one climate region.
- CoWTestbedHost (debug menu, debug host), GameSpeedController, `RandomStreamModule`, E1. All Done.
- Dia CellField (dia-needs #14), through DraoiHexWorldEcology's overlays.

**Soft (modes and checks light up as they arrive):**
- **DraoiHexWorldWeather:** Living mode, Feature 4 (runner) and Feature 5 (climatology). WeatherTestbed should pass before Living-mode results are trusted.
- **DraoiHexWorldHydrology (amended 2026-11-17, DraoiHexWorldHydrology)):** Living mode's water input (`["weather", "hydro", "ecology"]`). Without DraoiHexWorldHydrology, Living mode runs on DraoiHexWorldWeather alone as today. DraoiHexWorldHydrology's HydrologyTestbed should pass before Living-mode water results are trusted. The long-run runner gains `HydrologySimulation` in band order when DraoiHexWorldHydrology exists (its time cost is TBD; the 5-minute budget is re-measured then).
- **DraoiHexWorldEcologySuccession:** transitions in Living mode, the DraoiHexWorldEcologySuccession scenario, and the succession long-run check. DraoiHexWorldEcologySuccession's `SuccessionDebugDomain` is hosted by EcologyTestbed (amended 2026-10-19, product review).
- **WeatherTestbed Feature 4** (CoW-Shared scenario format, loader and check-line panel): hard dependency for Feature 3 (amended 2026-10-19, product review).

**Required by:** S-4 Dragon (its live mode runs in this world, GDD roster), and StrategicMapTestbed for real tile art.

## Test Strategy

- **Unit (Feature 2):** the baseline matches DraoiHexWorldEcology's `IBiomeSeasonalBaseline`; the sliders and year scale multiply as specified; region overrides apply only inside their region; the input is deterministic.
- **Unit (Feature 3):** scenario files load and validate (bad commands and unknown checks are rejected); every named check gets a pass case and a fail case on a hand-built grid.
- **Integration (Features 1, 4):** switching mode reinitialises the ecology and keeps tuning. The runner and a live run of 40 seasons on the same seed give identical DraoiHexWorldEcology state. Cancel stops cleanly.
- **Proof:** the 14 scenarios walked through on the sandbox worlds, and long-run reports on 10 seeds (EcologyTestbed metrics). These are recorded in the plan when they run.

## Resolved Design Decisions

1. **Long-run budget: ≤ 5 minutes for the whole report** (2026-10-18). Default Small, 10,000 seasons, determinism runs in parallel; see Long-run runner.
   - Rejected: accepting a long run (more than 20 minutes) as a background job. Too slow to use while tuning.
   - Rejected: cutting the GDD's 10,000 seasons up front. The estimate fits; cut only if measured time says so.
2. **A mode switch keeps tuning but resets edits and paint** (2026-10-18). A "carry the ecology over" option waits until it's needed in practice. (amended 2026-12-04, PD-015 live-only cards): superseded; the mode is chosen at launch, so there is no in-session switch to carry over.

## Open Design Questions

1. **Scenario check ownership.** Moved to Questions for DraoiHexWorldSimRunner in @docs/research/tool_tiers_hexworld_worldsim/summary.md (amended 2026-12-04, PD-015). (item 7)
2. (amended 2026-12-04, PD-015 live-only cards) **Controlled vs Living at launch.** If the two modes change which modules run (Living adds DraoiHexWorldWeather and optionally DraoiHexWorldEcologySuccession), PD-010 makes them two `.diaapp`/`.diastage` variants, not a launch preset. If Controlled only pins the climate input on the same module set, a launch preset parameter is enough. Which one is it?

Feature-level questions go in each feature spec.

## Status

**Status:** `Approved` (2026-10-18). **Amended 2026-11-17 (DraoiHexWorldHydrology):** Living mode composes `["weather", "hydro", "ecology"]` once DraoiHexWorldHydrology is built (soft dependency); Controlled mode is unchanged (hydrology optional). Interview done the same day (name, pinned climate, proof style, Living-mode growth, 5-minute long-run budget). No open system-level questions. No plan yet; create `ecologytestbed.plan.md` when implementation starts (Controlled mode, Features 1–3, needs DraoiHexWorldEcology Features 1–7 and 9 plus World Generation Features 1 and 8).
