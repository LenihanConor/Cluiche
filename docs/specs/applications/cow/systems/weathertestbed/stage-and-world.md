# Feature Spec: WeatherTestbed Stage & World

**Parent:** @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.md (Feature 1)
**Status:** Approved (2026-11-16)
**Depends on:** DraoiHexWorldWeather Features 1–6 built (the module, the debug surface, distance via DiaPathfinding's `HexNeighbours` (no `ComputeWaterDistance` exists; weather-checks amendment 8), `PrevailingDirection` from Feature 5's exports); World Step Features 1–3 and its `SetDeferred` amendment below; World Generation Features 1 and 8 (built); DiaCellLayers, DiaCellHistory, GameSpeedController, CoWTestbedHost (debug menu and debug host), DiaAutomation (all built). **Soft:** CoW-Shared `HistoryDriverModule` (FullWorldTestbed Feature 1; the history, timeline and step-back parts are gated on it) and DraoiHexWorldAssetBundle's session hint (Feature 2 of DraoiHexWorldAssetBundle; the launch-out part is gated on it).
**Consumed by:** WeatherTestbed Features 2–5 (the checks, runner, scenarios and graphs all attach to this stage), FullWorldTestbed's launch-outs.

**Amended 2026-11-18 (world-sim review, user decisions):** see "World-sim review amendment" below.

**Amended 2026-12-04 (tool tiers, PD-015):** The stage loads baked terrain-only bundles (`coast_range`, `dry_interior`) with prechecks run once at bake time; the scout, `weather_testbed_worlds.json` curated table, per-load prechecks and verdict-eligible flag are dropped; the card mockup must be redone before approval is relied on. Live-only cards (amended 2026-12-04, PD-015 live-only cards): the stage is a stage plus launch presets (`world_bundle`, `scenario=<id>`) plus DraoiHexWorldWeather's own weather card; the WeatherTestbed card's world picker, scenario section, history and Export history leave it. Audit (amended 2026-12-04, audit): WeatherTestbed hosts the DraoiHexWorldWeather card plus the shared sections; its own world block, time block, health row, layer picker and cell inspector are removed in favour of `world`, `clock`, `health`, `viewer`, and the DraoiHexWorldWeather card is slimmed (parameters, live pokes, wind overlay; baseline table and history hint row cut). Shared sections (`world`, `clock`, `health`, `viewer`) are registered once by the CoWTestbedHost host and cards declare `uses`; see CoWTestbedHost multi-panel-layout-v2.html. **Done 2026-12-04 (audit): redone as v5 (live-only card; shared sections in the CoWTestbedHost host v2), awaiting user sign-off.**
**Mockup (PD-015):** [mockups/weathertestbed-card.html](mockups/weathertestbed-card.html) v3 replaces the precheck and exploration states described below. re-cut to live-only (pending). Awaiting user sign-off.  

## Summary

The WeatherTestbed stage: a `.diastage` and `.diaapp` that run DraoiHexWorldWeather **alone** on a hand-chosen World Generation world, a minimal `WeatherTestbedModule` and its panel card, the two curated worlds with prechecks, a world and size picker, time controls including a single-week step, the DraoiHexWorldWeather tools wired in (layer picker, timeline, step-back, click-to-inspect, boundary switch), and the CoWTestbedHost menu entry. It contains no checks, no headless runner, no scenarios and no graphs: those are Features 2 to 5, which plug into the module this feature creates.

## Goals

1. Launch from CoWTestbedHost's debug menu into a stage that loads `weather_testbed_coast_range` at Small and shows DraoiHexWorldWeather's weather within seconds, with no ecology, succession or save module.
2. The two curated worlds are named data (preset + seed + size), each with a **precheck** that says "invalid world" when World Generation has changed enough that the world lost the features its tests need. (amended 2026-12-04, PD-015): now two baked bundles; shape prechecks run once at bake time, not on load.
3. The stage runs the world step **synchronously** by default and can be switched to the **deferred** path live (decided 2026-11-16), so WeatherTestbed exercises both, with identical state per applied week.
4. A single "step one week" control makes one week observable at a time.
5. Every action on the WeatherTestbed card is a registered command; the card posts the same commands.
6. The stage honours DraoiHexWorldAssetBundle's session hint so FullWorldTestbed's "Open in WeatherTestbed" continues with the same world.

## Non-Goals

- The nine checks, check lines, baseline and report (Features 2 and 3), scenarios and walkthrough (Feature 4), time-series graphs (Feature 5).
- Generating worlds. World Generation owns generation, size and presets; this feature calls World Generation's commands.
- Tuning DraoiHexWorldWeather's parameters or writing them back.
- Saving. No `SaveLoadModule` in this stage.
- DraoiHexWorldWeather's debug domain, layers, overlay and `cow.weather.*` (DraoiHexWorldWeather Feature 5). This stage hosts them.
- Player-facing weather visuals (StrategicMapTestbed).

## Design

### Files and scaffolding

Created with `/new-cow-stage`:

```
Cluiche/Assets/CoW/Stages/WeatherTestbed/
    weather_testbed.diastage
    misc/ApplicationFlow/weather_testbed.diaapp
    weather_testbed_worlds.json                      envelope "cow.weathertestbed_worlds", version 1 (curated world table)
Cluiche/CoW/Modules/WeatherTestbedModule.h/.cpp        (WeatherTestbed prefix, feature-local, AD-002)
Cluiche/CoW/Testbeds/WeatherTestbed/WeatherTestbedWorldPrechecks.h/.cpp   (pure)
```

Registered in CoWTestbedHost's debug menu. `dia validate manifest` accepts the stage and module list.

### Module list (manifest order)

```
MessageBusHostModule, SimQueryHostModule, GameSpeedControllerModule, RandomStreamModule,
WorldGenerationModule            (config: preset + seed + size from weather_testbed_worlds.json default)
CellLayersModule, CellHistoryModule, HistoryDriverModule (soft; absent until FullWorldTestbed F1)
DeferredStepModule
WorldStepModule                  (config: order ["weather"], apply_after_steps 7, deferred false)
WeatherModule                    (config: parameters file, spinup_weeks 52, history block, wind_overlay)
WeatherTestbedModule
```

`DeferredStepModule` is present even though the stage starts synchronous, because the live switch needs it. No `EcologyModule`, `SuccessionModule` or `SaveLoadModule`. DraoiHexWorldWeather therefore uses its table baseline and reports **Degraded**; that is expected here, the card says "table baseline (no ecology), expected", and a Degraded health never fails a smoke run.

`WeatherModule`'s `history` block (amended 2026-11-17, DraoiHexWorldHydrology): `weather.ground_water` becomes the `waterToGround` layer; the exact layer name comes from the DraoiHexWorldWeather amendment, TBD) (read by `CellHistoryModule`, capped at 255 characters) is `{"bands":["Week"],"track":["weather.precipitation","weather.temperature","weather.water_to_ground"],"cellBudgetMB":16}`. The system spec's `history_weeks: 13` no longer exists (DraoiHexWorldWeather removed it); 13 weeks of step-back is what the 16 MB budget gives at the tracked layers, verified by a test rather than assumed.

### Worlds

`weather_testbed_worlds.json`:

```json
{ "format": "cow.weathertestbed_worlds", "version": 1,
  "default": "weather_testbed_coast_range",
  "worlds": [
    { "id": "weather_testbed_coast_range",  "preset": "<World Generation preset>", "seed": 0, "size": "Small",
      "prechecks": ["ocean_present","coast_band","ridge_crosses_wind","lowlands_downstream"] },
    { "id": "weather_testbed_dry_interior", "preset": "<World Generation preset>", "seed": 0, "size": "Small",
      "prechecks": ["interior_far_from_water"] } ] }
```

The preset names and seeds are filled in by the **world scout** task: a small pure tool (`WeatherTestbedWorldScout`, a test-time utility run through GoogleTests with `--filter=*Scout*` or a `dia` command, not shipped) that generates candidate seeds per World Generation preset, runs the prechecks and prints the passing ones with their margins. The user picks one per world from that list (a taste check) and the choice is recorded in this file. Picks are per **Small**; only Small has a verdict (system spec). Loading a curated world at another size via the size picker marks it **"exploration: no verdict"** on the card. (amended 2026-12-04, PD-015): superseded. No scout, no preset + seed + size table; the worlds are shared bundles under `Cluiche/Assets/CoW/Global/Worlds/` with the terrain hash recorded.

**Prechecks** (`WeatherTestbedWorldPrechecks`, pure, over a `WeatherTerrain`; thresholds are data in `weather_testbed_worlds.json`): (amended 2026-12-04, PD-015): the predicates and their thresholds remain, but they run once at bake time as part of the shared bake (DraoiHexWorldSimRunner, to be specced; see @docs/research/tool_tiers_hexworld_worldsim/summary.md), not here. Per-load "Prechecks run on `WorldGenerationComplete`" is removed.

| Id | Passes when |
|---|---|
| `ocean_present` | at least `minOceanCells` (default 200) ocean cells |
| `coast_band` | at least `minCoastCells` (default 40) land cells within 2 hex steps of water |
| `ridge_crosses_wind` | there exists a windward/leeward cell pair across a ridge with elevation ≥ 0.6, the pair lying along the prevailing wind for their latitude (`PrevailingDirection`), at least 3 steps apart, with a ridge-crest of at least `minRidgeCells` (default 6) |
| `lowlands_downstream` | at least `minLowlandCells` (default 20) cells below elevation 0.4 within 8 steps downwind of the ridge |
| `interior_far_from_water` | at least `minInteriorCells` (default 30) cells at distance ≥ 8 from any water cell |

Distance comes from the weather-checks `ComputeDistance` helper (new standalone code over DiaPathfinding's `HexNeighbours`; weather-checks amendment 8). Each precheck returns pass/fail plus its **measured value and margin**, so a world that barely passes is visible. Prechecks run on `WorldGenerationComplete` and are cached with the world revision.

### `WeatherTestbedModule`

A SimModule that owns the stage-level state and nothing else yet:

```cpp
class WeatherTestbedModule : public Dia::ApplicationFlow::SimModule {
public:
    bool LoadWorld(Dia::Core::StringCRC world);          // curated id; resolves to World Generation preset/seed/size and requests generation // (amended 2026-12-04, PD-015): a bundle id; loads the baked terrain, no generation
    const WorldStatus& GetWorldStatus() const;           // id, preset, seed, size, revision, prechecks, verdict-eligible flag
    WeatherTestbedStepMode GetStepMode() const;                     // Sync | Deferred
    // Features 2-5 attach their pieces here (checks, runner, scenarios, graphs).
};
```

- **World load** = set World Generation's generation inputs (preset, seed, size) through World Generation's commands and wait for `IsReady(revision)` / `WorldGenerationComplete`, per the World Generation hand-off (SD-S1-010). The module never touches `GetCurrentWorld()` beyond reading terrain for the prechecks. (amended 2026-12-04, PD-015): superseded. World load = load the bundle by id and wait for DraoiHexWorldWeather to re-spin; no World Generation generation and no precheck.
- **Size picker** calls `cow.worldgen.set_size <Small|Standard|Large>`; DraoiHexWorldWeather re-spins itself (DraoiHexWorldWeather Feature 3), the prechecks re-run, and the verdict-eligible flag is `size == Small && curated`. (amended 2026-12-04, PD-015): the size picker and "verdict-eligible" flag are dropped; size is the bundle's (Open Design Question 4). (amended 2026-12-04, PD-015 live-only cards): the card shows the size read-only.
- **World picker** lists the curated worlds, other World Generation presets, and `.wld.json` files World Generation can load; a non-curated pick is "exploration: no verdict" and runs no prechecks. `world_bundle` (terrain only) joins when DraoiHexWorldAssetBundle is built. (amended 2026-12-04, PD-015): the picker lists the shared bundles; "exploration: no verdict" labels go (nothing in the stage gives a verdict). (amended 2026-12-04, PD-015 live-only cards): the picker is removed from the card. The bundle is chosen at launch (Stage Catalogue launch preset or `.diastage` `world_bundle`), or from the editor via "Open in testbed with this bundle". The card shows bundle id, size and hash read-only.
- **Launch-out hint.** At `DoStart`, if DraoiHexWorldAssetBundle's session hint reader exists (soft) and a hint is present, load that bundle's terrain instead of the configured default; absent hint or an unreadable one logs a Warning and falls back to the default. Until DraoiHexWorldAssetBundle exists this is a seam with a fake reader in tests.

### Step mode and time controls

- **Default is synchronous** (`deferred: false` on `WorldStepModule`): weather runs inline in the due tick. GameSpeedController supplies the existing speed presets and pause; nothing new is invented.
- **Step one week** = `cow.worldstep.step` (World Step Feature 2) in synchronous mode: one inline step, then the stage pauses. In deferred mode the control is "advance 7 days" (the apply lands at +k), labelled as such.
- **Live mode switch** (decided 2026-11-16): the card toggles Sync ↔ Deferred. This needs a CoW-Shared amendment to World Step Feature 2: `WorldStepModule::SetDeferred(bool)`, allowed **only when no step is in flight and no pending week exists**, otherwise refused with a reason; and `cow.worldstep.step` gains `{"action":"kick"|"set_mode","mode":"sync"|"deferred"}`. Switching to deferred registers the channel on demand; switching to sync unregisters it. State at the switch is unchanged. WeatherTestbed's **mode-equivalence test** runs the same weeks in each mode and asserts equal committed state per applied week (World Step's oracle, now also at stage level).
- Pause and speed changes use GameSpeedController's own commands; the card shows the current speed and day.

### DraoiHexWorldWeather tools wired to the stage

| Tool | Wiring |
|---|---|
| Layer picker and timeline | DiaCellLayers' shared picker and DiaCellHistory timeline hosted on the WeatherTestbed card; hotkeys come from the layer schema (Snow = K) |
| Overlay toggles | DraoiHexWorldWeather's wind overlay switch through the panel (no new command) |
| Step-back | The button calls `cells.history.view` and `cells.snapshot.restore` (DiaCellHistory). Disabled with the reason "history driver not built" until `HistoryDriverModule` exists, and with "no history yet" before the first sample |
| Click-to-inspect | A click on the CellField view selects the cell (DiaCellLayers selection); DraoiHexWorldWeather's detail rows plus biome and elevation appear |
| Boundary switch | `cow.weather.params {"action":"set","key":"boundary.edge_inflow","value":<0|1>}`, effective next week |

### The WeatherTestbed panel card

An `IDebugDomain` card (`DIA_DEBUG`), accent from `DebugGroupAccents`, description ≤ 80 characters, showing: world id, preset, seed, size, revision; verdict-eligible or "exploration"; each precheck with value and margin (red when failed, "invalid world: re-pick the seed"); step mode and the Sync/Deferred switch; day, week, season, speed; the Step-one-week control; DraoiHexWorldWeather's baseline note; history status; the last session hint source. It **posts commands only** and gets SimPU values through a published stats struct, not a cross-thread read. (amended 2026-12-04, PD-015): drop verdict-eligible/exploration, per-precheck value and margin, and "invalid world: re-pick the seed"; show bundle id, terrain hash and revision instead. (amended 2026-12-04, PD-015 live-only cards): the card is DraoiHexWorldWeather's `WeatherDebugDomain` and works in any stage that runs DraoiHexWorldWeather; the WeatherTestbed-specific history status, step-back button and Export history move to the Inspector (HexWorldInspector), and the Layer picker's timeline and step-back rows go with them. Layers, overlays, click-a-cell, live sliders with reset, Sync/Deferred, time controls and readouts stay.

**HTML mockup first (project rule):** `mockups/weathertestbed-card.html` shows the WeatherTestbed card with every control above, the DraoiHexWorldWeather layer picker, timeline and overlay toggles around the CellField view, and one failing-precheck state, one exploration-world state, and one history-unavailable state. It is **plan Task 1**, signed off by the user before any card code. The card's layout is whatever the mockup fixes. (amended 2026-12-04, PD-015): `mockups/weathertestbed-card.html` shows the failing-precheck and exploration-world states and must be redone to match before this spec's approval is relied on; the HTML is not edited here.

### Commands (2 names, registered all-or-nothing)

Sim-hosted through `SimQueryHostModule` with mandatory help, category `weathertestbed`:

- `cow.weathertestbed.world` (command): `{"action":"load","world":"<id>"}` and `{"action":"size","size":"Small|Standard|Large"}` (a thin alias for `cow.worldgen.set_size` so the card has one entry point). Unknown world or size returns an error listing valid names.
- `cow.weathertestbed.status` (query): world, prechecks with values, verdict-eligible flag, step mode, day/week/season, history availability, hint source. (amended 2026-12-04, PD-015): drop prechecks and the verdict-eligible flag; report bundle id and terrain hash.

Features 3 and 4 add their own names (`cow.weathertestbed.run` and friends, `cow.scenario.*`); the budget is the per-PU sim-hosted cap, **192 in code today** (`SimQueryHost::kMaxHandlers`). The 64 quoted in earlier DraoiHexWorldWeather and World Step text is stale (checked 2026-11-16).

### Instrumentation

Logs on channel `WeatherTestbed`: Info on stage start, world load request and completion with revision and duration, precheck results, mode switch, hint used; Warning on a failed precheck, an unreadable hint, a refused mode switch; Error on a failed command registration. `DIA_TRACE_ZONE` around world load and prechecks. Health (`IHealthReporter`): Degraded on a failed precheck (the stage still runs); none otherwise. Metric: `weather_testbed.world_ready_ms` (time from load request to ready) with `MetricInfo`.

## Public API

New: the files above; `WeatherTestbedWorldStatus`, `WeatherTestbedStepMode`; `weather_testbed_worlds.json`; `mockups/weathertestbed-card.html`; tests under `Tests/GoogleTests/CoW/WeatherTestbed/`. Edited: CoWTestbedHost's menu data, `CoW.vcxproj(.filters)` and the CoW project filters via `dia docs vcxproj-add`. **World Step Feature 2** gains `SetDeferred` and the `cow.worldstep.step` `action` argument (CoW-Shared, no Dia change).

## Acceptance Criteria

### Stage and manifest
1. `dia validate manifest` accepts the stage; the manifest lists the modules in the order above and contains no `EcologyModule`, `SuccessionModule` or `SaveLoadModule`.
2. The stage appears in CoWTestbedHost's debug menu and enters without error; exiting and re-entering gives a clean second visit (no leaked registrations, jobs or names).
3. Health after start is Degraded for the table baseline only; no Unhealthy cause is present, and the card states the baseline source.

### Worlds and prechecks
4. The default world loads and DraoiHexWorldWeather is `IsReady` for its revision with no manual step.
5. Each precheck passes on a hand-built terrain that has the feature and fails (naming itself) on one that lacks it; each returns its measured value and margin. (amended 2026-12-04, PD-015): now a bake-time test in HexWorldTestWorlds.
6. `ridge_crosses_wind` fails when the ridge exists but lies parallel to the prevailing wind (the cross-wind condition is the point).
7. A world whose precheck fails shows "invalid world" with the failing id, sets Degraded, and still runs. (amended 2026-12-04, PD-015): removed (no per-load prechecks).
8. The world scout finds at least one passing seed per curated world for **each** of the two worlds, and the chosen preset/seed pass all their prechecks on a fresh generation (a regression test against World Generation changes). (amended 2026-12-04, PD-015): removed (no scout); replaced by: the baked bundles' recorded terrain hash matches the file, and the bake-time prechecks pass on them (HexWorldTestWorlds).
9. `cow.weathertestbed.world load` of each curated id regenerates, re-spins DraoiHexWorldWeather, re-runs prechecks and updates the card; an unknown id returns an error listing the valid ids and changes nothing. (amended 2026-12-04, PD-015): reads "of each bundle id loads the baked terrain, re-spins DraoiHexWorldWeather and updates the card"; no regeneration or prechecks.
10. Changing size to Standard or Large marks the world "exploration: no verdict", re-runs prechecks, and changing back to Small restores the verdict-eligible flag. (amended 2026-12-04, PD-015): removed (no verdict-eligible flag).
11. A non-curated world pick runs no prechecks and is marked "exploration". (amended 2026-12-04, PD-015): removed.

### Step mode and time
12. The stage starts in Sync; weather applies in the due tick and `GetSnapshot().GetWeek()` advances once per game week.
13. `cow.worldstep.step` in Sync advances exactly one week and pauses; refused with a reason before the world is ready.
14. Switching to Deferred succeeds when idle and is refused with a reason while a step is in flight or a week is pending; switching back works; neither switch changes committed state.
15. **Mode equivalence:** the same 52 weeks run in Sync and in Deferred give identical committed fields after the same number of applied weeks (stage-level oracle).
16. In Deferred mode the step control reads "advance 7 days" and the apply lands at +k.

### Tools
17. A click on the view selects a cell and shows DraoiHexWorldWeather's detail rows plus biome and elevation; selecting off the map clears it.
18. The boundary switch changes `boundary.edge_inflow` and takes effect on the next committed week, not before.
19. With `HistoryDriverModule` present, step-back scrubs the retained weeks and restores; with it absent the control is disabled with the reason. The 16 MB history budget retains at least 13 weeks of the three tracked layers at Small.
20. The layer picker lists DraoiHexWorldWeather's seven layers with their hotkeys; no hotkey clash is logged.

### Launch-out
21. A present, valid session hint loads that bundle's world instead of the default; an absent hint uses the default; an unreadable or invalid hint logs a Warning and uses the default (a fake reader until DraoiHexWorldAssetBundle exists).

### Commands and card
22. Both names register with non-empty help; a forced failure of the second leaves **no** names behind.
23. Every card control corresponds to a command (a test walks the control list against the registered commands); the card holds no direct calls into the module.
24. The card's description is ≤ 80 characters; its values come from a stats struct (no cross-thread reads).

### Smoke
25. A DiaAutomation smoke scenario enters the stage, waits for ready, steps 4 weeks, switches to Deferred and back, and exits with no Error logs. (A Degraded health is expected.)
26. Sync-mode weekly tick CPU at Small is reported against DraoiHexWorldWeather's 4.2 ms Small budget (reported, not gated in Debug).

## Files Touched

As Public API. Also edited on approval: the WeatherTestbed system spec (stale items: DraoiHexWorldWeather `history_weeks: 13`, `cow.weather.step_back`, the 16-name list, the "weekly tick ≤ 16 ms" line, the DraoiHexWorldWeather hosting description: replaced by pointers to DraoiHexWorldWeather's 7 names, the tracked-layers config, DraoiHexWorldWeather's CPU budgets and the step-mode decision), World Step Feature 2 (`SetDeferred`, `cow.worldstep.step` `action`). No Dia files are added or edited.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| AD-002 | Four-tier dependency model | Stage, module and prechecks are feature-local (WeatherTestbed prefix); nothing here is shared except through Feature 4 later |
| AD-005 | One stage per testbed | One stage, `WeatherTestbed` |
| AD-001 | Ask permission before Dia edits | None; all used Dia APIs are built |
| SD-S1-010 | World source hand-off | The module sets World Generation's preset/seed/size and waits on `IsReady`/`WorldGenerationComplete`; never generates itself |
| PU boundaries are streams | No cross-PU mutex reads | The card reads a published stats struct |
| Editor-actions rule | Every tool action is a command | Criterion 23 |
| HTML mockup rule | Mockup before any UI | Plan Task 1, user sign-off |

## Test Plan

Pure parts first (prechecks, world table loader, status model), then the module against fakes (fake World Generation world source, fake session-hint reader, fake `WorldStepModule` for the mode switch), then one DiaAutomation smoke on the real stage. The scout runs as a test-time utility and its output is reviewed by the user. TDD order: world table loader, prechecks, module world loading, mode switch, tools wiring, commands. Scoped `--filter` while iterating, one full `--shards >= 2` run at the end. No mutation checks. Gap audit and edge pass is the last plan task. **Observation scan** at verify. The stage is verified for weather content by Feature 3's report (cell data over pixels), not by screenshots; one screenshot per feature remains a taste check.

## Open Design Questions

1. **`HistoryDriverModule` is a hard prerequisite for step-back, the timeline and Feature 5's graphs but belongs to FullWorldTestbed Feature 1.** This feature is built so everything else works without it, and step-back shows a disabled control. If that is too much of the experience to be missing for long, the driver (a small part of FullWorldTestbed Feature 1, CoW-Shared) should be built **before** WeatherTestbed rather than with FullWorldTestbed. Decide when scheduling.
2. **Is Small-only the right verdict size for the curated worlds?** At Standard and Large the same preset + seed generates different geography, so the two curated picks are not valid there. The system spec accepts this (one Large headless run for performance only). If you want verdicts at all three sizes, the scout must pick six worlds and the report grows; that is a feature, not a tweak. (amended 2026-12-04, PD-015): moot for verdicts (the stage gives none); see the bundle size question in the system spec amendment.
3. **Does the live Sync ↔ Deferred switch earn its complexity?** It adds a CoW-Shared amendment (`SetDeferred`) and its idle-only rule. The alternative, a launch-time choice, would need a second stage entry or a config override. The switch was chosen because the deferred smoke is the main reason to watch weather in WeatherTestbed; revisit if `SetDeferred` proves awkward in World Step.

## Gap-pass amendments (2026-11-16)

Found by the plan-writing pass; each item below **supersedes** any contradicting text above. Numbering is stable.

1. **Mockup path.** `weathertestbed/mockups/weathertestbed-card.html` (a `mockups` folder inside the system's spec folder, as FullWorldTestbed does), not `docs/mockups/`.
2. **World scout.** Seeds 1..200 per World Generation preset (the preset list is World Generation's), a 60 s budget per world, candidates ranked by their smallest precheck margin, the top 5 printed with every precheck value. The `<World Generation preset>` placeholders in `weather_testbed_worlds.json` are filled by the user's pick. (amended 2026-12-04, PD-015): superseded, no scout.
3. **Criterion 19 (13-week retention)** needs `CellHistoryModule` **and** `HistoryDriverModule` (the driver does the sampling); it is gated with the step-back tasks.
4. **Criterion 26 (CPU report)** goes to the log and `cow.weathertestbed.status` (see Feature 3's amendment 4).
5. **Command registration** uses Feature 3's `WeatherTestbedCommandRegistrar` (Feature 3 amendment 2).

## World-sim review amendment (2026-11-18)

User decisions from the world-sim review. Each item **supersedes** any contradicting text in this spec. Sources: [summary](../../../../../research/worldsim_data_driven/summary.md) §0, §0.1; [parameter-files](../../../dia/systems/diaattribute/parameter-files.md); [biome-registry](../worldgeneration/biome-registry.md); [worldsim-kit](../worldstep/worldsim-kit.md); [grid-search-helpers](../../../dia/systems/diapathfinding/grid-search-helpers.md); [blackboard-scopes](../../../dia/systems/diablackboard/blackboard-scopes.md).

1. The boundary switch uses `cow.weather.params {"action":"set",...}`; reply shape `{queued, key, value, effectiveDay, visibleDay}`.
2. Health: "no Unhealthy cause" reads "no Failing cause"; Degraded for the table baseline only is unchanged.
3. DraoiHexWorldWeather layers, commands and schema keys follow DraoiHexWorldWeather items 8 and 9 (`cow.weather.layers/<field>`, one `cow.weather.params`).

## Status

**Status:** `Approved` (2026-11-16). **Amended 2026-11-17 (DraoiHexWorldHydrology):** the tracked history layer `weather.ground_water` becomes `weather.water_to_ground` (name TBD, DraoiHexWorldWeather amendment). Plan: [stage-and-world.plan.md](stage-and-world.plan.md) (written 2026-11-16, not started). **Plan Task 1 is the HTML mockup.**

**Amended 2026-11-18 (world-sim review).** Status stays `Approved`. Amended 2026-11-18 (world-sim review decisions; user-approved designs in the specs referenced below).

## Tool-tier amendment (2026-12-04, PD-015)

Each item supersedes contradicting text above (system spec amendment has the reasoning).

1. The stage loads a baked terrain-only bundle by id and runs DraoiHexWorldWeather on it. It does not generate worlds, run prechecks or judge anything.
2. Goals 1 and 2 read: launch into `coast_range`; the two worlds are shared baked bundles with a recorded terrain hash. Plan tasks for the scout, `weather_testbed_worlds.json` and `WeatherTestbedWorldPrechecks` wiring are dropped; the predicates move to bake time.
3. Card controls kept: layers, timeline, step-back, inspector, DraoiHexWorldWeather param sliders, Sync/Deferred switch, time controls. Debug-menu actions are shared commands; `OnCommand` only for view-local toggles.
4. **The card mockup `mockups/weathertestbed-card.html` must be redone** (no precheck or exploration states) before approval; the HTML is not edited here.
5. (amended 2026-12-04, PD-015 live-only cards) Item 3's "timeline, step-back" are superseded: history and scrub live in the Inspector. The world is a launch preset; `cow.weathertestbed.world` load is not a card control.

### Open Design Questions (amendment)

A. Size control. Moved to Questions for HexWorldTestWorlds in @docs/research/tool_tiers_hexworld_worldsim/summary.md (amended 2026-12-04, PD-015). (item 2)

## Amendment (2026-12-09): shared view and watchable showcase

Each item supersedes contradicting text above. Visual WeatherTestbed roadmap row B3; source: @docs/specs/applications/cow/systems/weathertestbed/visual-weathertestbed.plan.md Direction 1-5, rows B3, W2, W3, F1, F2.

1. **Host DraoiHexWorldView.** Add `Camera2DModule` and `InputStreamModule` to `weather_testbed.diaapp` (following the WorldGen manifest pattern at `world_gen_testbed.diaapp`). `WeatherTestbedModule` dependencies include `Camera2DModule` and `InputStreamModule`. Default layer is `weather.precipitation` with Wind arrows (`WeatherWindOverlay`) and Storm markers on. Terrain under layer (the Relief look blended with the active data layer) is on at 0.35 mix strength, per the weather view config (`Cluiche/Assets/CoW/Global/Weather/weather_view.json`).

2. **Showcase watch mode.** An opt-in watch mode (env var `SHOWCASE_WATCH=1`) makes the window visible and switches to each beat's layer (temperature/snow pack for seasons, precipitation/moisture for rain shadow and drought, pressure anomaly/precipitation for storm) through `cells.layers.view`, holding each step briefly. Default CI runs stay fast and headless (no window, no layer switches, no delays).

3. **Showcase summary and captures.** The run writes `Cluiche/out/CoW/weather_showcase/summary.json` with per-beat measured values and check results (the contract a later report-only tool reads) even when a check fails. Row 38 captures come from the shared view through the stage's capture command (the in-game debug view, not data-driven hex maps). These are gated on rows 14a, 15 and 18 (the shared view and card wired to the stage).

4. **Rows 14 and 18 re-pointed.** Row 14's layer list, hotkeys and click detail are now the shared view's job, configured by `weather_view.json`. Snow pack hotkey = K comes from the weather sidecar (`cow.weather.layers/snow_pack`). Row 18 (card hosting) uses the shared view's selection rows (the active layer's system listed first and open) and the shared `viewer` section registered by CoWTestbedHost.

5. **.diastage description fix.** The description currently reads "engine HUD only...". New text: "A4 weather testbed with live layers, weather card and shared HexWorld Viewer; watch mode available via SHOWCASE_WATCH=1".

**Feature 4 (scenarios-and-walkthrough) fit check.** Feature 4 keeps setup commands, watch text, overlay switching through the shared view, and walkthrough steps. The check lines are evaluated by the GoogleTest (not shown in-game), per PD-015 live-only cards amendment item 2. The shared view's layer switcher, overlays, selection rows and click-to-inspect replace the card-specific tools Feature 4 described. No re-plan rows needed; the feature still fits PD-015 and the shared view.

## Showcase amendment (2026-12-08, user)

The user asked for an E2E that shows weather patterns on a real terrain and that what they do is reasonable, with visuals from both the run's data and the in-game debug view. Each item supersedes contradicting text above.

1. **Showcase E2E.** A standalone scenario (`cow/weathertestbed/test_weather_showcase.py`, its own plan entry, not in the default suite) runs on `coast_range` after spin-up and steps weeks with `cow.worldstep.step` (no wall-clock waits). It has four **beats**, each exporting `cow.weather.state` at the frames it needs:
   - **Seasons:** one year in 4-week frames. Temperature and snow pack.
   - **Rain shadow:** the `rain_shadow` preset (`cow.weather.load_preset`) for 13 weeks. Precipitation and moisture.
   - **Storm:** one `cow.weather.influence` storm impulse at an ocean cell near the map centre (Feature 3's `ChooseStormCell` rule), observed week by week for 6 weeks. Pressure anomaly and precipitation.
   - **Drought:** the `drought` preset for 13 weeks against the `coast_range` baseline. Moisture and precipitation.
2. **Reasonable means comparative.** Every check compares two measured quantities from the same run (A > B, rises then falls); there are **no tuned absolute thresholds**, so the checks hold on any world and need no calibration. Checks: the warmest frame's mean land temperature exceeds the coldest frame's; snow pack on high ground (elevation ≥ 0.6) peaks in the cold half of the year and is lower at the warm frame than at its peak; windward-side precipitation exceeds lee-side over the rain-shadow beat (sides from the prevailing wind across the main ridge); the storm cell's pressure anomaly is largest in the first week after the impulse and lower at week 6 than week 1, and its neighbourhood precipitation in week 1 exceeds the same cells' pre-storm week; mean land moisture and precipitation over the drought beat are below the baseline's over the same weeks. **(amended 2026-12-09, user)** The drought gate is scoped to the preset's own target cells (`far_water`: 6+ hex steps from any water): mean moisture and precipitation there are below the baseline's. The land-wide means are recorded in the check detail as a finding, not a gate: the first run showed the drought drying its target (moisture 0.147 vs 0.251) while the rest of the land got wetter (land-wide 0.285 vs 0.223); whether that is intended is a weather-model question. Every field stays finite and inside its range in every frame.
3. **Known limitation stays visible.** The storm decays in place (no advection; Feature 3 Test 3 known failures). The storm beat checks only what the current model claims; it does not assert movement. When A4 §2 settles storm movement, the beat gains a movement check.
4. **Data report.** The scenario writes one self-contained HTML file (`Cluiche/out/CoW/weather_showcase/index.html`; no external scripts, fonts or network) with, per beat, hex maps of the beat's fields per frame (inline SVG; wind as arrows), small time-series of the compared quantities, and each check's result and measured values beside the picture it is about. Visuals are for human review; the comparative checks are the gate.
5. **In-game captures.** Once rows 14a, 15 and 18 put `WeatherDebugDomain` and the card in the stage, each beat also captures the game frame (the stage's capture command) at its key frames, and the report shows the capture beside the data map of the same week.

### Acceptance Criteria (showcase)

27. The showcase scenario runs the four beats on `coast_range` by command stepping only and every comparative check in item 2 passes; a failing check names itself and prints both measured values.
28. The report is one HTML file with no external references, shows every beat's maps, series and check results, and is rewritten on each run.
29. With the debug view in the stage, each beat's key frames include an in-game capture shown beside the matching data map; a capture that fails to write fails the scenario.
