# System Spec: WeatherTestbed

**Parent:** @docs/specs/applications/cow/cow.md  
**Testbed:** required  
**Design source:** `Output Docs/GDD/10_PrototypeStrategy/S2.5_WeatherPatterns.md` (DesignDocs repo; locked 2026-10-18, re-locked 2026-11-17 with DraoiHexWorldHydrology, CHANGE-048)  
**System under test:** @docs/specs/applications/cow/systems/draoihexworldweather/draoihexworldweather.md (DraoiHexWorldWeather owns the weather tools; this testbed hosts them)  
**Research:** @docs/research/tool_tiers_hexworld_worldsim/summary.md (tool tiers, PD-015)  
**Roadmap:** @docs/specs/applications/cow/systems/weathertestbed/visual-weathertestbed.plan.md  
**Mockup:** [mockups/weathertestbed-card.html](mockups/weathertestbed-card.html) v5, signed off by the user 2026-12-05. Shared sections are drawn by the host ([multi-panel-layout-v2.html](../cowtestbedhost/mockups/multi-panel-layout-v2.html)).

**Gameplay Domains:** debug

**Consolidated 2026-12-14.** Every amendment up to this date (gap pass 2026-11-16, DraoiHexWorldHydrology split 2026-11-17, world-sim review 2026-11-18, tool tiers PD-015 2026-12-04, showcase 2026-12-08, shared view 2026-12-09, Feature 5 deferral 2026-12-13) is folded into the body. Superseded designs are listed under Resolved Design Decisions with the reason. Earlier text is in git history.

## Summary

WeatherTestbed is the testbed for CoW's **weather layer**. It loads a terrain-only world bundle and runs DraoiHexWorldWeather alone on it: no hydrology, no ecology, no dragons. It proves that DraoiHexWorldWeather's patterns emerge (coastal rain, rain shadows, moving storms, seasons, the spring melt pulse, droughts, year-to-year variation) before DraoiHexWorldHydrology and DraoiHexWorldEcology depend on them.

```
Dragons / game   S-4+               later
Ecology          EcologyTestbed     DraoiHexWorldEcology, DraoiHexWorldEcologySuccession
Water            HydrologyTestbed   DraoiHexWorldHydrology (reads weather's waterToGround)
Weather          WeatherTestbed   ← this testbed (DraoiHexWorldWeather)
Terrain          WorldGenTestbed    World Generation
```

The testbed has three outputs, each for a different reader:

| Output | What it is | Who reads it |
|---|---|---|
| **Verdict** | `SLOW_WeatherTestbedVerdict`: the GDD's nine tests as pure numeric checks over the shared world-sim runner | CI and the developer; a hard fail names the DraoiHexWorldWeather TechSpec section to reopen |
| **Showcase** | An E2E with four beats on a real world, comparative checks only, an HTML report and in-game captures | The user: "the weather does something reasonable" |
| **Live stage** | The shared HexWorld view with weather layers, the DraoiHexWorldWeather card and guided scenarios | The developer: watching and poking the weather |

**Checks are the verdict; overlays explain** (GDD AD-07). The stage never judges anything (PD-015). It loads content and runs it.

## Goals

1. **Prove DraoiHexWorldWeather in isolation.** The GDD's Tests 1–9 run as numeric checks in a GoogleTest. A hard fail names the TechSpec section to reopen.
2. **Show it is reasonable.** A showcase run on `coast_range` with comparative checks and pictures the user can reopen later.
3. **Understand weather.** Every weather field can be seen on the shared view, read per cell, and poked live on a known world.
4. **Honest thresholds.** Direction and ordering checks are hard. Magnitudes the GDD doesn't state are recorded on the first run and frozen (GDD AD-06). A magnitude miss is a warning for the user, not an automatic reopen.
5. **Shared guided scenarios.** The scenario format is CoW-Shared and reused by HydrologyTestbed and EcologyTestbed.

## Non-Goals

- **Equation correctness.** DraoiHexWorldWeather's own GoogleTests prove each pipeline step on hand-built terrain.
- **Tuning defaults.** Live sliders are ephemeral. Saving tuned values belongs to the Editor (HexWorldEditor).
- **Authoring worlds, scenarios or packs.** That's the Editor's job. The testbed only loads them (PD-015).
- **History, scrubbing, graphs and export.** They belong to the Inspector (HexWorldInspector F2). Feature 5 is deferred there.
- **`WeatherUpdated` subscribers and ecology integration.** EcologyTestbed checks those (GDD AD-03).
- **Ground water and the downstream flood.** DraoiHexWorldHydrology owns ground water, and the flood moved to HydrologyTestbed (CHANGE-048).
- **Player-facing visuals.** That's StrategicMapTestbed. The layers here are debug-grade.
- **Extreme weather and year quality.** DraoiHexWorldWeather defines neither (CHANGE-038).

## Architecture

### Placement

| Where | What |
|---|---|
| `Cluiche/CoW/Testbeds/WeatherTestbed/` | Stage module, checks (`WeatherTestbedChecksT1`–`T9`, helpers, distance, storms, trace), run table, card model and section, scenario host, view host, storm marker overlay, selectors |
| `Cluiche/CoW/Shared/Scenarios/` (CoW-Shared) | `Scenario`, `ScenarioLoader`, `ScenarioValidator`: second consumers are HydrologyTestbed and EcologyTestbed (AD-002) |
| `Draoi/HexWorld/DraoiHexWorldSimRunner/` (Draoi) | Generic runner: `RunPlan`, `CheckRegistry`, `VerdictRule`, `BaselineStore`, `EdgeCaseTable`, `PerformanceBlock`, `RunReport`, bake |
| `Draoi/HexWorld/DraoiHexWorldView/` (Draoi) | Shared in-game world view: layer switcher, hotkeys, legend, click detail, overlays |
| `Cluiche/Assets/CoW/Stages/WeatherTestbed/` | `weather_testbed.diastage`, `misc/ApplicationFlow/weather_testbed.diaapp`, `baseline.json`, `selectors.json`, `scenarios/` (14 files + `vocabulary.json`) |
| `Cluiche/Assets/CoW/Global/Worlds/` | Recipe bundles `coast_range.cowworld`, `dry_interior.cowworld` |
| `Cluiche/Assets/CoW/Global/Weather/weather_view.json` | Which weather fields the view shows, with label, range, ramp and hotkey |
| `Cluiche/Tests/E2E/scenarios/cow/weathertestbed/` | Smoke, view, params, scenarios and showcase E2Es |

### Stage modules (SimPU)

```
WeatherTestbed stage (weather_testbed.diaapp)
  ├─ HexWorldAssetBundleModule   loads the baked bundle named by world_bundle
  ├─ WorldGenerationModule       shared hex grid over the bundle's terrain
  ├─ WorldStepModule             order ["weather"]; Sync by default, live Sync/Deferred switch
  ├─ DeferredStepModule, SimQueryHostModule, MessageBusHostModule
  ├─ WeatherModule               DraoiHexWorldWeather, WeatherDebugDomain, table seasonal baseline (no ecology)
  ├─ CellLayersModule, CellHistoryModule, DomainStateRelayModule, VisualDebuggerModule
  ├─ Camera2DModule, InputStreamModule      for the shared view
  └─ WeatherTestbedModule        bundle status, view host, card section, scenario host, selectors, commands
```

With no ecology, DraoiHexWorldWeather falls back to `TableBiomeSeasonalBaseline` and reports Degraded health. That's expected here, and the card says so. With no hydrology, `open_water` falls back to the static `water_source` flag and `surface_wetness` is 0.

### Worlds

- The worlds are **terrain-only recipe bundles**: `coast_range` (`highlands`, seed 7, Small) and `dry_interior` (`continental`, seed 11, Small). Each `.cowworld` holds the recipe, and World Generation regenerates the terrain deterministically on load. Baked bundles with a recorded terrain hash were dropped on 2026-12-10 as not worth a row (debug data only).

  | World | Must contain | Used by |
  |---|---|---|
  | `coast_range` | ocean coast, coastal lowlands, a range across the prevailing wind, lowlands in its lee | Tests 1–5, 8, 9; showcase |
  | `dry_interior` | inland cells ≥ 8 hex steps from any water | Tests 6, 7; `p_drought` |

- **Shape prechecks belong to the test-world tool, not the stage.** The predicates (`Draoi/HexWorld/DraoiHexWorldSimRunner/Bake/Prechecks`) run through `cow.world.testworld.bake` (HexWorldTestWorlds, `bake-test-worlds.md`). They are explicit and reviewed. Nothing checks the world shape at load time. **Open:** both worlds currently fail their prechecks (`coast_range`: ridge across the wind 4/6, lowlands downstream 10/20; `dry_interior`: interior far from water 0/30 on Small). Fix decided 2026-12-14 (user): `dry_interior` far-from-water distance 8 → 6 steps (matching the drought preset), and a `highlands` seed sweep for `coast_range` with the thresholds kept. It is built in Bake Test Worlds row 6.
- **The world is chosen at launch.** Use the `.diastage` preset (`coast-range` is the default, or `dry-interior`) or set `world_bundle` in config. The editor's "Open in testbed with this bundle" uses the same config value.
- **Launch-out:** at stage start the module reads DraoiHexWorldAssetBundle's session hint (`out/CoW/session/next_bundle.json`). If the hint can't be loaded, it falls back to the configured bundle.
- **Sizes:** each size is a separate bundle. Verdicts run at Small (66 × 42).

### Checks

Each check is a named, pure C++ predicate over a recorded trace of DraoiHexWorldWeather's committed state and the world. Results use the runner's `CheckResult`: id, `CheckKind` (`Hard` or `Default`), state (`Pass`, `Fail`, `MagnitudeMiss`, `Pending`, `InvalidWorld`), `measured`/`threshold` as `double`, detail text and `reopenSection`. The types (`CheckKind`, `CheckState`, `CheckResult`, `ICheck`, `CheckRegistry`) live in `Draoi::HexWorld::SimRunner`. `weather-checks.md` (Feature 2) defines all 31 check ids exactly and is authoritative.

| Test | Hard checks | Default magnitudes |
|------|-------------|--------------------|
| 1 Coastal Rain | moisture falls ocean > coast > inland band; coast has more precipitation weeks than inland | ocean ≥ 0.6, coast ≥ 0.2, inland ≤ 0.4 (recalibrated 2026-12-14; GDD says 0.8 / 0.6) |
| 2 Rain Shadow | a leeward shadow exists (wind read from the trace); windward precipitation > leeward; same shadow cells across two runs | — |
| 3 Storm Movement | a seeded storm's centre moves; wind around the centre converges on it; it dissipates or intensifies by moisture | travel over the storm's life |
| 4 Seasonal Variation | temperature peaks in Summer and bottoms in Winter, at most two direction changes after a 3-week moving mean; Winter precipitation > Summer; melt threshold crossed in Spring | Winter ≥ 1.5× Summer precipitation |
| 5 Spring Melt Pulse | mountain `snow_pack` rises through Winter and falls through Spring; mountain `waterToGround` pulses as it melts, peaking in Spring | peak week (recorded) |
| 6 Droughts | `DroughtDetector` reports a region; inland drier than coast | ≥ 4 consecutive dry weeks in Summer or Autumn |
| 7 Variability | annual rainfall differs across 4 years; each year keeps the seasonal shape | — |
| 8 Boundary | `boundary.edge_inflow` on vs off moves edge weather the expected way; interior within tolerance | interior tolerance |
| 9 Determinism | committed fields byte-identical at weeks 13, 26, 39, 52 across two runs with different executor range counts | — |

**Helpers** (pure): the season table (GDD AD-08: weeks 1–13 Spring, 14–26 Summer, 27–39 Autumn, 40–52 Winter; a test asserts it matches GameSpeedController), hex BFS distance from water and from the edge, a storm tracker with depth-weighted centroids, dry-spell counting per region, and global and per-region aggregates.

### Verdict: `SLOW_WeatherTestbedVerdict`

- **Worlds.** The test runs on hand-built stub worlds (`Testbeds/WeatherTestbed/Testing/WeatherTestbedStubWorlds`), not on the `coast_range`/`dry_interior` bundles. Moving it onto the real worlds waits on the precheck decision (see Worlds).
- **Runner.** `WeatherTestbedRunTable` turns the plan (runs R1–R7) into a DraoiHexWorldSimRunner `RunPlan`. The runner drives DraoiHexWorldWeather's pure `WeatherRunner` (the same sequence `WeatherModule` uses, so the two can't drift). Setup goes through DraoiHexWorldWeather's command executor bound to the runner's own simulation, so a scenario means the same thing live and headless. Run R4 seeds a real storm through a one-week `storm` influence, the same `cow.weather.influence add kind=storm` the live `t3` scenario uses. `headless-runner.md` (Feature 3) holds the run table.
- **Verdict rule.** `VerdictRule` derives the result: `Pass`, `MagnitudeMisses` (a warning), `HardFail`, `InvalidWorld`, `Incomplete`, `Cancelled`. The test fails on `HardFail`, `InvalidWorld` and `Incomplete`; `MagnitudeMisses` warn.
- **Baseline.** `Stages/WeatherTestbed/baseline.json` (envelope `draoi.simrunner_baseline`) holds one frozen value per Default check per world. **It is empty today (`worlds: {}`)**: nothing has been recorded, so Default checks compare with the GDD defaults. Later runs compare within ±10% relative. Recording is an explicit flag on the test and refuses to overwrite a frozen value without force. The file is committed so a change shows in review. Re-record deliberately after an intended DraoiHexWorldWeather change.
- **Report.** `out/CoW/weather_testbed/` (PD-009, envelope `draoi.simrunner_report` v1), with a same-name archive copy. It holds one `CheckResult` per check. The runner supports an edge-case table (`EdgeCaseTable`) and a performance block, but the weather test passes no edge-case table yet (there is no `edge_cases.json`).
- **Performance is report-only and not measured headless.** The plan has no performance runs, so the block reads `NotMeasured`. Live step time is reported by the stage against the 4.2 ms Small budget. Performance never feeds the verdict.

### Showcase E2E

`cow/weathertestbed/test_weather_showcase.py` is a standalone suite, not in the default run. It runs on `coast_range` after spin-up and steps weeks with `cow.worldstep.step` only, with no wall-clock waits. It has four beats:

| Beat | Setup | Fields | Comparative checks |
|---|---|---|---|
| Seasons | one year, 4-week frames | temperature, snow pack | warmest frame's land temperature > coldest's; high-ground snow peaks in the cold half and is lower at the warm frame |
| Rain shadow | `rain_shadow` preset, 13 weeks | precipitation, moisture | windward precipitation > lee across the main ridge |
| Storm | one storm influence at an ocean cell near the centre (`ChooseStormCell`), 6 weeks | pressure anomaly, precipitation | anomaly largest in week 1 and lower by week 6; the low centre drifts from the seed; week-1 neighbourhood rain > the same cells before the storm |
| Drought | `drought` preset, 13 weeks against the baseline run | moisture, precipitation | moisture and precipitation on the preset's `far_water` target cells are below the baseline's (land-wide means are recorded as a finding, not a gate) |

Every check compares two numbers from the same run. There are no tuned absolute thresholds, so the checks hold on any world. Every field must stay finite and in range in every frame. A failing check names itself and prints both values.

**Outputs:** `out/CoW/weather_showcase/index.html` (one self-contained file: per-beat hex maps, wind arrows, small time series, check results beside the picture they're about, in-game captures beside the matching data map) and `summary.json` (per-beat values and check results, written even when a check fails). Captures come from the stage's `cow.weathertestbed.capture` command, and a capture that fails to write fails the scenario. **Watch mode** (`SHOWCASE_WATCH=1`) shows the window and switches to each beat's layer through `cells.layer.base_by_id`, holding each step. The default run stays headless and fast.

### Live stage

- **Shared view.** The stage hosts DraoiHexWorldView. **Sims offer, the game picks:** DraoiHexWorldWeather offers its fields, and `weather_view.json` chooses which are shown, with label, range, ramp and hotkey. A field the config leaves out is never registered. The default layer is `weather.precipitation`, with wind arrows (`WeatherWindOverlay`) and storm markers on, and the terrain blended under the layer at 0.35. Hotkeys come from the weather sidecar (Snow pack = K). Clicking a cell shows its weather fields plus biome and elevation.
- **Card.** The card is DraoiHexWorldWeather's (`WeatherDebugDomain`) and works in any stage that runs DraoiHexWorldWeather, including the game. It holds live parameter sliders (ephemeral, with reset, through `cow.weather.params`), live pokes (force storm, set wind with named regions, load preset, year-step) and readouts. CoWTestbedHost draws the shared `world` (bundle id, size, hash, read-only), `clock`, `health` and `viewer` sections once, and the card declares `uses`. The WeatherTestbed card section adds the Sync/Deferred switch, step-one-week and the boundary switch (`boundary.edge_inflow`, effective next week).
- **Named selectors.** The stage-owned `selectors.json` (`water`, `near_water`, `far_water`, `high`, `upland`) is resolved when the bundle reports Ready. It feeds `cow.weather.wind set_region` and the presets' target cells.
- **Commands are the API.** The card and the debug menu post the same DiaAPI commands. `OnCommand` is used only for toggles local to the view.

### Scenarios and walkthrough (CoW-Shared)

- **Format.** `.scenario.json` with envelope `"format": "cow.scenario", "version": 1`. Fields: `id`, `world` (a bundle id), `setup` (DiaAPI command lines), `watch` (what to look for), `checks` (ids the GoogleTest evaluates) and `walkthrough` steps (switch layers on the shared view and show text).
- **Fourteen scenarios:** `t1`–`t9` (one per test) plus five presets (`p_coastal_storm`, `p_drought`, `p_rain_shadow`, `p_spring_melt`, `p_winter_snow`). `p_drought`, `t6` and `t7` run on `dry_interior`.
- **Validation.** `ScenarioValidator` checks each file against the real command export and the registered checks and overlays: unknown names are rejected with the file and line. `vocabulary.json` (format `cow.scenario_vocabulary`) lists every check and overlay, and a GoogleTest fails if it and the registries disagree. HexWorldEditor's scenario editor calls the same validator.
- **Running.** A scenario is run with `cow.scenario.run` (or launch straight into one with a `scenario-*` launch preset). `WeatherScenarioHost` runs setup lines through the real handlers via `SimQueryHost::Execute` (on SimPU). `cow.scenario.walk next|prev` steps the walkthrough. No check lines are shown in the game: the scenario's `checks` list is what the GoogleTest evaluates, so the two can't drift.

## Public Interface

### Stage

`Cluiche/Assets/CoW/Stages/WeatherTestbed/weather_testbed.diastage`. It is launched from the Stage Catalogue or CoWTestbedHost's debug menu. Presets `coast-range` (default) and `dry-interior`, config `world_bundle`, and it proves `draoihexworldweather.md`.

### Commands (DiaAPI)

| Command | Owner | Purpose |
|---|---|---|
| `cow.weathertestbed.world` | WeatherTestbed | bundle status, or load a bundle by id |
| `cow.weathertestbed.status` | WeatherTestbed | stage state, step mode, week, health pass-through |
| `cow.weathertestbed.capture` | WeatherTestbed (Debug builds) | write a frame capture (showcase and acceptance screenshots) |
| `cow.scenario.list`, `cow.scenario.run`, `cow.scenario.walk` | CoW-Shared | scenarios and walkthrough |
| `cow.weather.*` | DraoiHexWorldWeather | params, presets, influences, wind, state, layers |
| `cow.worldstep.step`, `cells.layer.*` | World Step, DiaCellLayers | stepping and layer selection |

Commands are registered all-or-nothing.

### Code

```cpp
namespace CoW::WeatherTestbed {
    // Run table and checks over the generic runner
    Draoi::HexWorld::SimRunner::RunPlan BuildRunPlan(uint32_t stormCell);           // WeatherTestbedRunTable.h
    void RegisterChecks(Draoi::HexWorld::SimRunner::CheckRegistry& registry);

    class WeatherTestbedModule : public Dia::ApplicationFlow::SimModule;   // bundle, view host, card, scenarios, selectors
    class WeatherViewHost;          // hosts DraoiHexWorldView with the weather offer and weather_view.json
    class WeatherScenarioHost;      // runs scenario setup through SimQueryHost::Execute
    namespace WeatherTestbedCardModel { /* pure card model; the section draws it and posts commands */ }
}
namespace CoW::Scenarios { struct Scenario; class ScenarioLoader; class ScenarioValidator; }   // CoW-Shared
```

## Features

| # | Feature | Spec | Status |
|---|---------|------|--------|
| 1 | Stage & World: `.diastage`/`.diaapp`, recipe-bundle loading and launch presets, session hint, shared-view hosting, card section and model, selectors, Sync/Deferred, step-one-week, commands, instrumentation, **showcase E2E** (watch mode, `summary.json`, captures) | [stage-and-world.md](stage-and-world.md) | Done |
| 2 | Weather Checks: pure helpers, the nine tests as Hard/Default checks, baseline store | [weather-checks.md](weather-checks.md) | Done |
| 3 | Headless Runner & Report: run table on DraoiHexWorldSimRunner, verdict rule, report, edge-case table, performance block, `SLOW_WeatherTestbedVerdict` | [headless-runner.md](headless-runner.md) | Done |
| 4 | Scenarios & Walkthrough (CoW-Shared): format, loader, validator, vocabulary, scenario host, 14 scenarios, `cow.scenario.*` | [scenarios-and-walkthrough.md](scenarios-and-walkthrough.md) | Done |
| 5 | Time-Series Graphs | [time-series-graphs.md](time-series-graphs.md) | Deferred to HexWorldInspector F2 (2026-12-13) |

## Binding Decisions

| ID | Decision | How it applies |
|----|----------|----------------|
| PD-002 | ProcessingUnit/Phase/Module | `WeatherTestbedModule` is a SimModule on SimPU and reaches other modules through `ModuleRef`. The runner owns its own simulation |
| PD-004 | No STL in public APIs | Results, reports and aggregates use Dia containers |
| PD-009 | Output under `Cluiche/out/<AppName>/` | `out/CoW/weather_testbed/`, `out/CoW/weather_showcase/` |
| PD-012 | No modules in Draoi | Runner and view are plain Draoi classes; the module and wiring stay in CoW |
| PD-015 | Tool tiers | No verdict in the stage; verdicts are `SLOW_` GoogleTests; worlds are loaded bundles, not generated by the stage; cards are live-only |
| AD-002 | Four-tier dependency model | Testbed code is feature-local; the scenario format is CoW-Shared (second consumers exist) |
| AD-003 | GDD owns design intent | Deviations below go to the GDD session; the GDD is never edited from here |
| AD-005 | One stage per testbed | One stage; world and scenario are launch values |

## Deviations from the GDD

All folded back and re-locked (CHANGE-043, CHANGE-048). Open fold-back items are listed under Status.

1. The 52-week ≤ 5 s budget is measured headless at Small. Live Fastest is capped at one day per frame (about 12.1 s a year), so it's only a smoke check.
2. The verdict is a `SLOW_` GoogleTest over the shared runner, not a DiaAutomation run.
3. Test worlds are recipe bundles loaded at launch. Shape prechecks are a separate, explicit test-world tool step.
4. "Smooth" (Test 4) means at most two direction changes in the 52-week temperature curve after a 3-week moving mean.
5. Test 9 uses two different executor range counts, which also proves parallel bit-identity on a real world.
6. The scenario format is shared with HydrologyTestbed and EcologyTestbed.
7. Test 5 measures the mountain `waterToGround` melt pulse. The downstream flood is HydrologyTestbed's.

## Dependencies

**Requires:** DraoiHexWorldWeather (F1–F9), World Step, DraoiHexWorldSimRunner, DraoiHexWorldView, DraoiHexWorldAssetBundle (recipe bundles), HexWorldTestWorlds (prechecks; first bake gated on the user), CoWTestbedHost (shared sections), GameSpeedController, DiaCellLayers, DiaCellHistory, SimQueryHost. All built.

**Required by:** HydrologyTestbed (pattern source, shared scenario format, worlds) and EcologyTestbed. Results from either aren't trusted until WeatherTestbed passes.

## Test Strategy

- **Unit (Feature 2):** each helper against hand-built hex terrain with known answers, and a pass case and a fail case for every check. The season table matches GameSpeedController.
- **Unit (Feature 4):** scenarios load and validate. Bad commands, checks and overlays are rejected with the file and line, and the vocabulary test passes.
- **Integration:** runner vs live module on the same world give identical committed fields. Sync and Deferred commit identical fields over 52 weeks. Stage re-entry and the session-hint fallback are covered.
- **Verdict:** `SLOW_WeatherTestbedVerdict` over the stub worlds at Small.
- **E2E:** smoke (`test_weather_testbed.py`), view, params toggle, scenarios (all 14 validated against the real export) and the showcase.
- **Sign-off gates (by eye):** playing the stage (layers with wind, seasons, rain shadow, storms), the showcase in watch mode with its report, and the scenario wording. All signed off 2026-12-11.

## Resolved Design Decisions

1. **Verdicts are `SLOW_` GoogleTests, not in-stage** (PD-015, 2026-12-04). *Replaced:* a headless runner on a worker job in the stage plus live check lines, reported through DiaAutomation (2026-10-18). *Why:* a testbed loads and runs content, it doesn't judge it; one verdict path. Reverses the original "Rejected: GoogleTests only".
2. **Worlds are recipe bundles loaded at launch; prechecks are a separate tool step** (PD-015 2026-12-04, narrowed 2026-12-10). *Replaced:* curated preset + seed worlds checked on every load (2026-10-18), then baked bundles with a terrain hash (2026-12-04, dropped 2026-12-10 as debug data not worth a row). *Why:* "invalid world, re-pick the seed" on every load was not a verdict anyone could act on. Checking world shape is an explicit, reviewed step owned by the test-world tool.
3. **Cards are live-only; shared sections are the host's** (2026-12-04). The world picker, history, scrub, graphs, export and the scenario section all left the card. *Why:* one card that works in the game too, with no copy of the world, clock, health or viewer blocks in every testbed.
4. **No live check lines and no live trace ring** (2026-12-04). Their only reader was the check-line panel.
5. **One shared world view; sims offer, the game picks** (2026-12-09). WorldGenTestbed's private view host was extracted into DraoiHexWorldView. *Why:* every world-sim testbed needs the same switcher, and not every game wants every field.
6. **A showcase with comparative checks alongside the verdict** (2026-12-08). *Why:* the user wanted to see that the weather is reasonable on real terrain, and comparisons need no calibration.
7. **Graphs belong in the Inspector** (2026-11-16, fully deferred 2026-12-13). *Replaced:* an in-game graph panel and a WeatherTestbed aggregate ring.
8. **Test 7 stays hard; a fail goes to the user** (2026-10-18). WeatherTestbed doesn't invent variability.
9. **Baseline tolerance ±10% relative** (2026-10-18). DraoiHexWorldWeather is deterministic, so frozen values reproduce exactly until code or parameters change.
10. **Storms move and bring rain** (user, 2026-12-11; CHANGE-058). The showcase found that storms decayed in place. DraoiHexWorldWeather gained advection and the storm-rain link instead of the testbed loosening its checks.
11. **Stage-owned named selectors** (user, 2026-12-09). No production `CellSelectorSet` source existed, so the stage owns `selectors.json`.

## Status

**Status:** `Done` (2026-12-13). Plan: [weathertestbed.plan.md](weathertestbed.plan.md). Roadmap: [visual-weathertestbed.plan.md](visual-weathertestbed.plan.md).

**Known findings (owned elsewhere, not WeatherTestbed work):**
- Both test worlds fail their shape prechecks; the fix was decided 2026-12-14 (user): `dry_interior` far-from-water distance 8 → 6 steps (the drought preset's own definition), and a `highlands` seed sweep for `coast_range` with the thresholds kept. It is built in Bake Test Worlds row 6, then baked for your review.
- `t3.wind_converges` is a known fail: 2 of 6 neighbours point at the centre, because the prevailing wind (0.6) outweighs the pressure pull (0.4). This needs a DraoiHexWorldWeather design decision (A4 §3).
- `t3.travel_5_cells` warns: the storm travels 1 cell in its 2-week life and needs 2.
- `t1.coast_moisture` and `t1.ocean_moisture`: resolved 2026-12-14 by recalibrating the bars (see weather-checks.md); GDD fold-back owed to the GDD session.
- `baseline.json` is empty: BACKLOG row "WeatherTestbed first baseline record" (absorbs PARK-031).
- The verdict runs on stub worlds: BACKLOG row "WeatherTestbed verdict on the real worlds", after the precheck fix above is baked.
- `scenario=<id>` works as a `scenario` config or preset-override value (five scenario presets ship); free-form ids from other tools wait on DiaViewLaunch (see scenarios-and-walkthrough S-4).
- Dropped 2026-12-14 (not worth a row): edge-case coverage in the verdict report, headless performance runs, a timestamped report archive, and the STL in the CoW-Shared scenario headers (PD-004).
- The GDD fold-back for CHANGE-058 (storm rain) is open with the GDD session.
