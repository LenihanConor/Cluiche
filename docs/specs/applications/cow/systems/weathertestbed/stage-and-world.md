# Feature Spec: WeatherTestbed Stage & World

**Parent:** @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.md (Feature 1)
**Status:** Done (2026-12-11)
**Depends on:** DraoiHexWorldWeather (module, `WeatherDebugDomain`, `cow.weather.*`, layers); World Step (`SetDeferred`, `cow.worldstep.step` `action`); DraoiHexWorldAssetBundle (`HexWorldAssetBundleModule`, session hint); DraoiHexWorldView (shared view); CoWTestbedHost (debug menu, shared sections); DiaCellLayers, DiaCellHistory, GameSpeedController, SimQueryHost, DiaAutomation. All built.
**Consumed by:** WeatherTestbed Features 2-4 (checks, runner, scenarios attach to this stage), HexWorldInspector (history and scrub moved there).
**Mockup:** [mockups/weathertestbed-card.html](mockups/weathertestbed-card.html) v5, signed off 2026-12-05 (live-only card; shared sections are the host's).

**Consolidated 2026-12-14.** Folded in: gap pass (2026-11-16), world-sim review (2026-11-18), the 2026-11-17 hydrology history-layer rename, tool tiers PD-015 including live-only cards and audit (2026-12-04), the 2026-12-08 showcase amendment, and the 2026-12-09 shared view amendment. Superseded designs are under Resolved Design Decisions. Earlier text is in git history.

## Summary

The WeatherTestbed stage: a `.diastage` and `.diaapp` that run DraoiHexWorldWeather **alone** on a world bundle chosen at launch, a `WeatherTestbedModule` that owns the stage state, the shared HexWorld view hosting the weather layers, DraoiHexWorldWeather's debug card plus a small WeatherTestbed card section (Sync/Deferred switch, step-one-week, boundary switch), time controls, named selectors, a few commands, and the watchable showcase E2E. It never judges anything (PD-015). The checks, runner and scenarios are Features 2-4 and plug into this module. The system-level rationale is in @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.md.

## Goals

1. Launch from the Stage Catalogue or CoWTestbedHost's debug menu into a stage that loads `coast_range` (or `dry_interior`) and shows weather on the shared view within seconds, with no ecology, succession or save module.
2. Choose the world at launch: `.diastage` preset, `world_bundle` config, or DraoiHexWorldAssetBundle's session hint ("Open in testbed with this bundle").
3. Run the world step **synchronously** by default and switch to the **deferred** path live, with identical committed state per applied week.
4. A single "step one week" control makes one week observable.
5. Every card action is a registered command; the card posts the same commands.
6. A showcase E2E runs four beats with comparative checks, an HTML report and in-game captures.

## Non-Goals

- Checks, baseline, report (Features 2 and 3), scenarios and walkthrough (Feature 4), time-series graphs (Feature 5, deferred to HexWorldInspector F2).
- Generating worlds, prechecks at load time, a world or size picker, a verdict flag. World shape checks belong to bake time (HexWorldTestWorlds).
- History, timeline, step-back and Export history. They belong to HexWorldInspector.
- Tuning or saving DraoiHexWorldWeather's parameters (sliders are ephemeral; the Editor saves).
- Saving. No `SaveLoadModule`.
- DraoiHexWorldWeather's debug domain, layers, overlays and `cow.weather.*`. This stage hosts them.
- Player-facing weather visuals (StrategicMapTestbed).

## Design

### Files

```
Cluiche/Assets/CoW/Stages/WeatherTestbed/
    weather_testbed.diastage              presets coast-range (default), dry-interior; config world_bundle
    misc/ApplicationFlow/weather_testbed.diaapp
    selectors.json                        named selectors: water, near_water, far_water, high, upland
Cluiche/Assets/CoW/Global/Worlds/         coast_range.cowworld, dry_interior.cowworld (shared bundles)
Cluiche/Assets/CoW/Global/Weather/weather_view.json    which weather fields the view shows
Cluiche/CoW/Testbeds/WeatherTestbed/      WeatherTestbedModule, WeatherViewHost, WeatherTestbedCardModel (namespace),
                                          WeatherTestbedCardSection, WeatherTestbedCommandList, WeatherTestbedSelectors,
                                          HexWorldBundleLoaderAdapter, IWeatherTestbedBundleLoader, WeatherTestbedBundleStatus,
                                          WeatherStormMarkerOverlay, WorldStepModuleAdapter (+ Features 2-4 files)
Cluiche/CoW/Tests/Weather/                TestWeatherTestbed* (Bundle, BundleAdapter, Card, CardModel, CardSection, Commands,
                                          DebugWiring, Edges, Instrumentation, ModeEquivalence, Reentry, Selectors, StepMode,
                                          StepWeek, ViewHotkeys), TestWeatherStormMarkers
Cluiche/Tests/E2E/scenarios/cow/weathertestbed/   test_weather_testbed.py (smoke), test_weather_view.py,
                                          test_weather_params_toggle.py, test_weather_showcase.py, showcase_report.py
```

The stage is registered in CoWTestbedHost's debug menu and the Stage Catalogue; `dia validate manifest` accepts it.

### Module list (SimPU, manifest order in `weather_testbed.diaapp`)

`CellHistoryModule` -> `WorldStepModule` (order `["weather"]`, `apply_after_steps` 7, `deferred` false) -> `WeatherModule` (spin-up 52 weeks, `json.weather_pack_wild`, climate cycles, `history` block) -> `WeatherTestbedModule`. The stage's other modules come from the shared stage set: `HexWorldAssetBundleModule`, `WorldGenerationModule`, `DeferredStepModule`, `SimQueryHostModule`, `MessageBusHostModule`, `CellLayersModule`, `DomainStateRelayModule`, `VisualDebuggerModule`, `Camera2DModule`, `InputStreamModule`. `WeatherTestbedModule` depends on `WeatherModule`, `HexWorldAssetBundleModule`, `CellHistoryModule`, `DomainStateRelayModule`, `VisualDebuggerModule`, `InputStreamModule`, `Camera2DModule` and `CellLayersModule`. There is no `EcologyModule`, `SuccessionModule` or `SaveLoadModule`, so DraoiHexWorldWeather uses its table baseline and reports **Degraded**; the card says "table baseline (no ecology), expected".

`WeatherModule` and `CellHistoryModule` both take the `history` block `{"bands":["Week"],"track":["weather.precipitation","weather.temperature","weather.water_to_ground"],"cellBudgetMB":16}` (read by `CellHistoryModule`, capped at 255 characters). It feeds the Inspector's history; this stage has no history UI.

### World bundles

The worlds are the shared bundles `coast_range` (highlands, seed 7, Small) and `dry_interior` (continental, seed 11, Small) under `Cluiche/Assets/CoW/Global/Worlds/`, loaded by `HexWorldAssetBundleModule`. They are recipe bundles (preset + seed + size), not baked terrain; the terrain hash shown is the one the bundle's state records, empty when it has none. No prechecks run at load, nothing in the stage gives a verdict, and there is no size picker: size is the bundle's.

**World load** = `LoadBundle(id)` on `WeatherTestbedModule`: state `Idle -> Requested -> Ready/Failed`, ready once the bundle's participants and `WeatherModule::IsReady(revision)` are both ready. A load while one is in flight is refused; a failed load keeps the previous bundle and logs a Warning. An unknown id errors with the valid list.

**Initial bundle** at `DoStart`, in priority order: a valid session hint (`out/CoW/session/next_bundle.json`), the stage `world_bundle` config (preset-supplied), then the default `coast_range`. An absent hint falls through; an unreadable or unknown one logs a Warning and falls through. `HexWorldBundleLoaderAdapter` (over `IHexWorldAssetBundleApi` through `ModuleRef`) implements `IWeatherTestbedBundleLoader`; tests use `FakeBundleLoader` in `Testing/`.

### `WeatherTestbedModule`

A SimModule on SimPU that owns the stage state: bundle status (`WeatherTestbedBundleStatus`: id, size, terrain hash, revision), step mode, the weather view host (`WeatherViewHost`), the scenario host (Feature 4), selectors, the storm marker overlay, and the commands. `GetStepMode()` returns `WeatherTestbedStepMode` (`kSync` or `kDeferred`).

### Step mode and time controls

- **Default is Sync**: weather runs inline in the due tick. GameSpeedController supplies speed and pause.
- **Step one week**: in Sync, `cow.worldstep.step` kicks one week and the stage pauses; refused with a reason before the world is ready. In Deferred the control is "advance 7 days" (the apply lands at +k).
- **Live switch** through `cow.worldstep.step {"action":"set_mode","mode":"sync"|"deferred"}` -> `WorldStepModule::SetDeferred(bool)`, allowed only when no step is in flight and no week is pending, otherwise refused with a reason shown verbatim. The switch does not change committed state. The mode-equivalence test (`TestWeatherTestbedModeEquivalence`) runs 52 weeks in each mode and asserts equal committed fields per applied week.

### Shared view (DraoiHexWorldView)

`WeatherViewHost` hosts the shared view. `weather_view.json` picks the fields, labels, ranges, ramps and hotkeys (Snow pack = K, from the weather sidecar). Default layer `weather.precipitation`, with wind arrows (`WeatherWindOverlay`), storm markers (`WeatherStormMarkerOverlay`) and terrain under the layer at 0.35. Click-to-inspect shows the weather fields plus biome and elevation; the layer list, hotkeys and selection rows are the view's job, not the card's.

### Card

The card is DraoiHexWorldWeather's `WeatherDebugDomain` (it works in any stage running DraoiHexWorldWeather): layers, overlays, click-a-cell, live parameter sliders with reset (`cow.weather.params`), live pokes, readouts. CoWTestbedHost draws the shared `world`, `clock`, `health` and `viewer` sections once; the card declares `uses`. `WeatherTestbedCardSection` adds the WeatherTestbed controls: the Sync/Deferred switch, step-one-week, and the boundary switch (`cow.weather.params {"action":"set","key":"boundary.edge_inflow","value":0|1}`, effective next committed week). Bundle id, size, terrain hash and revision show read-only in the `world` section detail, with the baseline note.

`WeatherTestbedCardModel` (pure) holds the published `WeatherTestbedCardStats` and the control-to-command list (`Controls()`). The card posts commands only and reads values from the published stats struct, never across threads. Description <= 80 characters. The weather module's health passes through unmasked (a `Failing` cause is shown with its text).

### Named selectors

`selectors.json` is stage-owned; `WeatherTestbedSelectors` resolves it when the bundle is Ready and supplies the `CellSelectorSet` to `cow.weather.wind set_region` and the presets' target cells. An unknown selector errors naming `selector`.

### Commands (registered all-or-nothing)

Sim-hosted through `SimQueryHostModule`, with help, via `SimCommandSet`; Features 3 and 4 add their names to the same list and roll back together.

- `cow.weathertestbed.world` `{"action":"load","bundle":"<id>"}`: the only action is `load`. Unknown action or id errors with the valid names. Not a card control; the world is a launch value.
- `cow.weathertestbed.status`: bundle id, size, terrain hash, revision, bundle state and error, step mode, day/week/season, `worldReadyMs`, `stepBudgetMs` (4.2), `lastStepMs`, `withinBudget`, `perfLabel` (`NotMeasured (Debug)` or `Measured`), view status, scenarios.
- `cow.weathertestbed.capture` (Debug builds): write a frame capture for the showcase.

The per-PU sim-hosted name cap is 192 (`SimQueryHost::kMaxHandlers`).

### Showcase E2E

`cow/weathertestbed/test_weather_showcase.py` (own plan `plans/cow/weathertestbed_showcase.json`, not in the default suite) runs on `coast_range` after spin-up and steps with `cow.worldstep.step`, no wall-clock waits. Four beats: **Seasons** (one year, 4-week frames), **Rain shadow** (`rain_shadow` preset, 13 weeks), **Storm** (one storm influence at an ocean cell near the centre, `ChooseStormCell` rule, 6 weeks), **Drought** (`drought` preset, 13 weeks against the baseline run). The beats, fields and comparative checks are listed in the system spec. Rules:

- Every check compares two numbers from the same run; no tuned absolute thresholds. Every field stays finite and in range in every frame. A failing check names itself and prints both values.
- The drought gate is scoped to the preset's `far_water` target cells (moisture and precipitation below the baseline's); land-wide means are recorded in the check detail as a finding, not a gate.
- The storm beat checks the anomaly's decay, that the low centre drifts from the seed, and that week-1 neighbourhood rain exceeds the pre-storm week (storms advect and bring rain since CHANGE-058).
- Outputs: `out/CoW/weather_showcase/index.html` (one self-contained file: inline-SVG hex maps with wind arrows, time series, check results beside their pictures, in-game captures beside the matching data map; no external references; rewritten each run) and `summary.json` (per-beat values and check results, written even when a check fails). Captures: 15 key frames (seasons 0/12/24/36/52, rain shadow 0/7/13, storm 0/1/3/6, drought 0/8/13) from the shared view on each beat's first layer through `cow.weathertestbed.capture`; a capture that is not a PNG, is under 10 KB or is flat fails the scenario (`showcase_report.check_capture_png`).
- **Watch mode** (`SHOWCASE_WATCH=1`): shows the window and switches to each beat's layer through `cells.layer.base_by_id`, holding each step briefly. Default runs stay headless and fast.

### Instrumentation

Log channel `WeatherTestbed`: Info on start, bundle load request and ready (with revision and duration), mode switch, hint used, step-one-week, per-week step ms against the 4.2 ms budget; Warning on a failed or refused load, an unreadable hint, a refused mode switch, a view or debug hand-off that gave up; Error on a rejected command registration. `DIA_TRACE_ZONE` around bundle load; `DIA_PROFILE_SCOPE` in `WeatherTestbedSelectors::Resolve`. Health passes `WeatherModule`'s health through (Degraded for the table baseline only; no Failing cause). Metric `weather_testbed.world_ready_ms`.

## Public API

`WeatherTestbedModule`, `WeatherTestbedStepMode`, `WeatherTestbedBundleStatus`, `IWeatherTestbedBundleLoader` / `HexWorldBundleLoaderAdapter`, `WeatherTestbedCardModel` (namespace: `WeatherTestbedCardStats`, `Controls()`, `ModeSwitchCommands`, `StepOneWeekCommands`), `WeatherTestbedCardSection`, `WeatherTestbedCommandList`, `WeatherTestbedSelectors`, `WeatherViewHost`, `WeatherStormMarkerOverlay`; the commands above; the stage assets in Files. World Step gained `SetDeferred` and the `cow.worldstep.step` `action` argument (CoW-Shared). No Dia files were added or edited.

## Acceptance Criteria

### Stage and manifest
1. `dia validate manifest` accepts the stage; the manifest has no `EcologyModule`, `SuccessionModule` or `SaveLoadModule`. Met.
2. The stage is in the debug menu and Stage Catalogue with presets `coast-range` and `dry-interior`; it enters without error, and exit and re-entry leaves no leaked registrations, jobs or names (`TestWeatherTestbedReentry`). Met.
3. Health after start is Degraded for the table baseline only; no Failing cause, and the card states the baseline source. Met.

### Bundles
4. The default bundle loads and DraoiHexWorldWeather is `IsReady(revision)` with no manual step. Met.
5. `cow.weathertestbed.world load` of each bundle id loads it, re-spins DraoiHexWorldWeather and updates the status; an unknown id errors with the valid ids and changes nothing. Met.
6. A load while one is in flight is refused; a failed load keeps the previous bundle. Met (`TestWeatherTestbedEdges`).
7. A valid session hint beats the stage `world_bundle`, which beats the default; an absent hint uses the next source; an unreadable or invalid hint logs a Warning and falls through. Met with the real reader.
8. **Not met, dropped:** the baked bundles' recorded terrain hash matches the file and bake-time prechecks pass. The bundles are recipe bundles (plan row 35, scope decision G3, 2026-12-10); HexWorldTestWorlds owns any bake.

### Step mode and time
9. The stage starts in Sync; the week advances once per game week. Met.
10. `cow.worldstep.step` in Sync advances one week and pauses; refused with a reason before the world is ready. Met.
11. Switching to Deferred succeeds when idle and is refused with a reason while a step is in flight or a week is pending; switching back works; neither changes committed state. Met.
12. Mode equivalence: 52 weeks in Sync and in Deferred give identical committed fields per applied week. Met (real `WorldStepModule` and `WeatherModule` on a hand-built terrain).
13. In Deferred the step control reads "advance 7 days". Met.

### View and tools
14. The stage hosts the shared view with `weather.precipitation`, wind arrows, storm markers and terrain at 0.35 as defaults; click-to-inspect shows weather rows plus biome and elevation; off-map click clears. Met for view, wind and layer config; the E2E check that the view status reports the storm overlay enabled was not run.
15. The boundary switch changes `boundary.edge_inflow` and takes effect on the next committed week. Met.
16. The view lists the weather layers from `weather_view.json` with hotkeys, and no hotkey clash is logged. Met (`TestWeatherTestbedViewHotkeys`).
17. `cow.weather.wind set_region` resolves a named selector in the stage; an unknown selector errors naming `selector`. Met.

### Commands and card
18. `cow.weathertestbed.*` names register with non-empty help; a forced failure of the second leaves none behind. Met.
19. Every WeatherTestbed card control maps to a registered command, and the card holds no direct module calls; its description is <= 80 characters and its values come from the published stats struct. Met.

### Smoke and performance
20. The smoke E2E (`test_weather_testbed.py`) enters the stage with the default bundle, waits for ready, steps 4 weeks, switches to Deferred and back, and exits with no Error logs. Met.
21. Weekly-tick CPU at Small is reported against the 4.2 ms budget to the log and `cow.weathertestbed.status`, labelled `NotMeasured (Debug)` in Debug. Met as reported, not gated.

### Showcase
22. The showcase runs the four beats on `coast_range` by command stepping only and every comparative check passes; a failing check names itself and prints both values. Met (22/22 on 2026-12-11).
23. The report is one HTML file with no external references, showing every beat's maps, series and check results, rewritten each run. Met (`test_showcase_report.py`).
24. Each beat's key frames include an in-game capture beside the matching data map; a capture that fails to write or validate fails the scenario. Met (user sign-off of the report, 2026-12-11).

## Files Touched

As Files above, plus CoWTestbedHost menu and Stage Catalogue data, `CoW.vcxproj(.filters)`, `CoWTests.vcxproj(.filters)`, `assets.catalogue.json`. World Step Feature 2 (`SetDeferred`, `action`). No Dia files.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| AD-002 | Four-tier dependency model | Stage and module are feature-local (WeatherTestbed prefix) |
| AD-005 | One stage per testbed | One stage, `WeatherTestbed`; the world is a launch value |
| AD-001 | Ask before Dia edits | None needed |
| PD-015 | Tool tiers | No verdict, no generation, bundles chosen at launch, live-only card |
| PU boundaries are streams | No cross-PU mutex reads | The card reads a published stats struct |
| Editor-actions rule | Every tool action is a command | Criterion 19 |
| HTML mockup rule | Mockup before any UI | v5 signed off 2026-12-05 |

## Test Plan

Pure parts first (card model, status), then the module against fakes (`FakeBundleLoader`, fake session hint, fake world step), then the real-module tests (mode equivalence, re-entry) and the E2Es (smoke, view, params toggle, showcase). The verdict for weather content is Feature 3's `SLOW_WeatherTestbedVerdict`; verification here is by cell data, not screenshots. `TestWeatherTestbed*` ran 190/190 (95 per shard) on 2026-12-11; the E2E view, scenarios and showcase run on the recipe bundles. Sign-off by eye (W4, F3, scenario wording) was done 2026-12-11.

## Resolved Design Decisions

1. **The stage loads a world bundle by id; it does not generate** (PD-015, 2026-12-04). *Replaced:* `weather_testbed_worlds.json` (preset + seed + size), a world scout, and World Generation commands to build the world on load. *Why:* World Generation changes silently invalidated the picks; shared bundles are one source of worlds.
2. **No prechecks, verdict flag or size picker in the stage** (2026-12-04). *Replaced:* five per-load prechecks with "invalid world" and "exploration: no verdict". *Why:* the stage judges nothing; shape checks are a bake-time concern (HexWorldTestWorlds).
3. **The bundles stayed recipe bundles** (2026-12-10). *Replaced:* baked terrain with a recorded hash. *Why:* the bake was dropped from this scope (plan row 35); the ids are stable, so a later bake needs no change here.
4. **Live-only card** (2026-12-04). *Replaced:* a WeatherTestbed card with world picker, scenario section, history, step-back and Export history, and its own world, time, health, layer-picker and inspector blocks. *Why:* one card (`WeatherDebugDomain`) that works in the game too; shared sections drawn once by CoWTestbedHost; history and scrub belong to the Inspector.
5. **The shared view replaces card-level layer tools** (2026-12-09). *Replaced:* the layer picker, timeline and click-to-inspect hosted on the card. *Why:* every world-sim testbed needs the same view; `weather_view.json` picks the fields.
6. **Watchable showcase with comparative checks** (2026-12-08). Added alongside the verdict so the user can see the weather is reasonable; comparisons need no calibration.
7. **Live Sync/Deferred switch kept** (2026-11-16). The alternative was a launch-time choice needing a second stage entry; the switch costs only `SetDeferred`'s idle-only rule.
8. **Step-back, timeline and the 13-week retention check moved to HexWorldInspector** (2026-12-04). `HistoryDriverModule` is no longer a prerequisite here.
9. **Boundary switch uses `cow.weather.params {"action":"set",...}`** and health reads "no Failing cause" (world-sim review, 2026-11-18).

## Status

**Status:** `Done` (2026-12-11, H1 close-out). Plan: [stage-and-world.plan.md](stage-and-world.plan.md); roadmap: [visual-weathertestbed.plan.md](visual-weathertestbed.plan.md).

**Open findings:**
- AC 8 (baked bundle hash and bake-time prechecks): not met by design; owner HexWorldTestWorlds. The `coast_range` and `dry_interior` bundles are recipe bundles.
- The E2E view-status check that the storm overlay is enabled (plan row 41) was not run; owner WeatherTestbed, low.
- `t3.travel_5_cells` warns; tracked as a BACKLOG row (DraoiHexWorldWeather owner). `t1.coast_moisture` and `t1.ocean_moisture` were resolved 2026-12-14 by recalibrating the bars. Baselines need a re-check after Living Weather (PARK-031).
- The GDD fold-back for CHANGE-058 (storm rain) is with the GDD session.
- Step-back, history and graphs: HexWorldInspector (F2).
