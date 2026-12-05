# Feature Spec: HydrologyTestbed Stage & World

**Parent:** @docs/specs/applications/cow/systems/hydrologytestbed/hydrologytestbed.md (Feature 1)
**Status:** Approved (2026-11-24)
**Design source:** `DesignDocs/COW/Output Docs/GDD/10_PrototypeStrategy/S2.6_RiversFloods.md` §2, AD-01, AD-02, AD-09
**Depends on:** DraoiHexWorldHydrology Features 1–3 and 5 (`HydrologyModule`, the debug domain with its layers, overlay and `cow.hydro.*`, `ScriptedWaterInput` and `cow.hydro.preset` from Feature 6); World Generation Features 1 and 8, with amendment 8 (basin data) for real worlds; World Step Features 1–3 (order, Sync/Deferred switch); WeatherTestbed Feature 1's `weather_testbed_worlds.json` (curated worlds) and WeatherTestbed Feature 4's scenario host (Feature 4 of this system plugs in); this system's Feature 2 (prechecks, series, checks). Built: DiaCellLayers, DiaCellHistory, GameSpeedController, CoWTestbedHost, F-2. **Soft:** CoW-Shared `HistoryDriverModule` (FullWorldTestbed Feature 1; step-back is gated on it), DraoiHexWorldAssetBundle's session hint. **Coupled mode** additionally needs DraoiHexWorldWeather Features 1–3 and 8 (see Coupled tasks).
**Consumed by:** Features 2–5 (they attach to this stage), FullWorldTestbed's launch-outs.

**Amended 2026-12-04 (tool tiers, PD-015):** The stage loads a baked bundle by id; the curated preset + seed + size table, per-load prechecks, size picker and verdict-eligible flag are dropped; the card mockup must be redone before approval is relied on. Live-only cards (amended 2026-12-04, PD-015 live-only cards): the world picker, mode switch, scenario section and history move out of the card (see the amendment's item 5). Audit (amended 2026-12-04, audit): HydrologyTestbed hosts the DraoiHexWorldHydrology card plus the shared sections; its own world, time, health, layer picker and cell inspector blocks are removed in favour of `world`, `clock`, `health`, `viewer`. The DraoiHexWorldHydrology card keeps water input presets, forced wet/dry year, parameters, readouts (water by store, balance error as a plain number, DraoiHexWorldEcologySuccession counters) and flow/basin/flood overlays; the climate-cycle pin (`cow.hydrologytestbed.cycle`) is DEFERRED (slow re-spin; editor runs); history hint row cut. Shared sections (`world`, `clock`, `health`, `viewer`) are registered once by the CoWTestbedHost host and cards declare `uses`; see CoWTestbedHost multi-panel-layout-v2.html. **Done 2026-12-04 (audit): redone as v5 (live-only card; shared sections in the CoWTestbedHost host v2), awaiting user sign-off.**
**Mockup (PD-015):** [mockups/hydrologytestbed-card.html](mockups/hydrologytestbed-card.html) v3 replaces the precheck, verdict-eligible and check-line states described below. re-cut to live-only (pending). Awaiting user sign-off.  

## Summary

The HydrologyTestbed stage: a `.diastage` and `.diaapp` that run DraoiHexWorldHydrology on a shared baked world bundle (`coast_range`, `dry_interior`) with no ecology, succession or save module, the **Scripted** and **Coupled** modes, a bundle picker, time controls with a year-step, the four presets, forced wet and dry years, the climate-cycle scrubber, the DraoiHexWorldHydrology tools hosted (layers, inspector, step-back), the readouts as plain numbers (amended 2026-12-04, PD-015: no size picker, prechecks or live check lines), and the CoWTestbedHost menu entry. It contains no headless runner, no scenarios and no export: those are Features 3 to 5.

## Goals

1. Launch from CoWTestbedHost's debug menu into a stage that loads `weather_testbed_coast_range` at Small in Scripted mode and shows DraoiHexWorldHydrology's water within seconds, with no ecology, succession or save module.
2. Each curated world carries the **prechecks** the tests need and says "invalid world" with the failing id and margin when World Generation has changed enough that a test no longer applies. (amended 2026-12-04, PD-015): prechecks run once at bake time (shared bake, HexWorldTestWorlds), not on load.
3. Scripted and Coupled are panel state; switching reloads the world and clears history (GDD AD-02). (amended 2026-12-04, PD-015 live-only cards): mode is not panel state. Scripted and Coupled chosen at launch as a preset value (both modes run the same modules and differ only in World Step order, so PD-010 allows a preset; the Inspector or a scenario setup line can switch it with `cow.hydrologytestbed.mode`, which reloads the world). Goal 3 now reads: mode and bundle are launch preset values; `cow.hydrologytestbed.mode` can still switch it (reloads the world).
4. One-week and **one-year** step controls make a flood or a drought observable.
5. Every action on the HydrologyTestbed card is a registered command; the card posts the same commands.
6. The stage honours DraoiHexWorldAssetBundle's session hint so FullWorldTestbed's "Open in HydrologyTestbed" continues with the same world (needs FullWorldTestbed Feature 4 to list HydrologyTestbed; confirmed here).

## Non-Goals

- The headless runner, report and baseline recording (Feature 3), scenarios (Feature 4), history export (Feature 5), the checks themselves (Feature 2; this feature **calls** them for the live lines).
- Generating worlds (World Generation), tuning DraoiHexWorldHydrology parameters, saving, water rendering (StrategicMapTestbed).
- Presenting DraoiHexWorldEcologySuccession conversions (Lake, Wetland, DRY_RIVERBED): counters only.

## Design

### Files and scaffolding

Created with `/new-cow-stage`:

```
Cluiche/Assets/CoW/Stages/HydrologyTestbed/
    hydrology_testbed_rivers_floods.diastage
    misc/ApplicationFlow/hydrology_testbed_rivers_floods.diaapp
    hydrology_testbed_worlds.json                     envelope "cow.hydrology_testbed_worlds", version 1
Cluiche/CoW/Modules/HydrologyTestbedModule.h/.cpp     (HydrologyTestbed prefix, feature-local, AD-002)
Cluiche/CoW/Modules/HydrologyTestbed/ScaledWaterInput.h/.cpp      (pure; forced years, see below)
```

Registered in CoWTestbedHost's debug menu. `dia validate manifest` accepts the stage.

### Module list (manifest order)

```
MessageBusHostModule, SimQueryHostModule, GameSpeedControllerModule, RandomStreamModule,
WorldGenerationModule     (config: world from hydrology_testbed_worlds.json default; preset + seed + size)
CellLayersModule, CellHistoryModule, HistoryDriverModule (soft)
DeferredStepModule
WorldStepModule           (order from the mode: Scripted ["hydro"]; Coupled ["weather","hydro"]; deferred false)
WeatherModule             (Coupled only; blocked on DraoiHexWorldWeather)
HydrologyModule           (config: parameters file, spinup_weeks, history block; fixed driver in Scripted mode)
HydrologyTestbedModule
```

No `EcologyModule`, `SuccessionModule` or `SaveLoadModule`. DraoiHexWorldHydrology without DraoiHexWorldEcologySuccession reports no DraoiHexWorldEcologySuccession counters consumer; that is expected and not a Degraded cause. A mode switch **tears down and rebuilds** the order (and adds or drops `WeatherModule`), then reloads the world; this is a module-set change, so the stage supports it by declaring both orders in the manifest and enabling one (confirmed in the first plan task against World Step Feature 2: if it cannot, the mode switch becomes "restart the stage with the other config", flagged).

### Worlds and prechecks

`hydrology_testbed_worlds.json`:

```json
{ "format": "cow.hydrology_testbed_worlds", "version": 1,
  "default": "weather_testbed_coast_range",
  "worlds": [
    { "id": "weather_testbed_coast_range",  "source": "weather_testbed_worlds.json",
      "tests": { "1":["long_river"], "2":[], "3":["dry_and_lake_basin"], "4":["cold_high_cells"],
                 "7":["river_crossing"], "8":["long_river"] } },
    { "id": "weather_testbed_dry_interior", "source": "weather_testbed_worlds.json",
      "tests": { "2":[], "3":["dry_and_lake_basin"], "6":["corridors_and_sites"] } } ] }
```

The world ids are **WeatherTestbed's** (no new worlds, user decision 2026-11-17); preset, seed and size come from `weather_testbed_worlds.json`, so there is one place to re-pick a seed. Prechecks are Feature 2's pure predicates (`HydrologyTestbedPrechecks`), run on `WorldGenerationComplete` over the `HydrologyTerrain` built by DraoiHexWorldHydrology's `BuildHydrologyTerrain` and cached with the world revision. A failed precheck makes only the **tests that need it** `InvalidWorld`; the stage still runs and shows the failing id, measured value and margin. A world with no basin table (version 1 import) fails `dry_and_lake_basin` and says "lakes-only world: Test 3 needs a world with a basin table". (amended 2026-12-04, PD-015): superseded. Worlds are WeatherTestbed's shared baked bundles `coast_range` and `dry_interior`; there is no `hydrology_testbed_worlds.json` and no preset/seed/size. Feature 2's predicates are called at bake time, not on `WorldGenerationComplete`.

Verdict-eligible = `size == Small && curated`. Another size or a non-curated pick is "exploration: no verdict" and runs no prechecks. (amended 2026-12-04, PD-015): REMOVED. No verdict-eligible flag and no "exploration: no verdict" label; the stage never gives a verdict.

### `HydrologyTestbedModule`

```cpp
class HydrologyTestbedModule : public Dia::ApplicationFlow::SimModule {
public:
    bool LoadWorld(Dia::Core::StringCRC world);          // curated id; sets World Generation inputs, waits for IsReady // (amended 2026-12-04, PD-015): a bundle id; loads the baked terrain
    bool SetMode(HydrologyTestbedMode mode);                          // reloads the world, clears history and the series
    HydrologyTestbedMode GetMode() const;
    const HydrologyTestbedWorldStatus& GetWorldStatus() const;        // id, preset, seed, size, revision, prechecks, verdict-eligible // (amended 2026-12-04, PD-015): bundle id, terrain hash, revision; no prechecks or verdict-eligible
    const DynamicArrayC<CheckResult>& GetLiveChecks() const;   // Feature 2's checks over the live series
    // Features 3-5 attach their pieces here (runner, scenarios, export).
};
```

- **World load** = set World Generation's preset, seed and size through World Generation's commands and wait for `IsReady(revision)` on both World Generation and `HydrologyModule` (SD-S1-010). The module never touches `GetCurrentWorld()` beyond reading terrain for the prechecks. (amended 2026-12-04, PD-015): superseded. World load = load the bundle by id and wait for `IsReady(revision)` on `HydrologyModule`; no World Generation generation and no prechecks.
- **Series recording.** After each applied week (`HydrologyUpdated`), the module calls Feature 2's `SummariseWeek` into a live `HydrologyTestbedSeries` (unbounded to 5,200 weeks, about 3 MB at Small) and re-evaluates the checks whose requirements are now met. The series clears on world load, mode switch, preset load and parameter changes that restart the water. (amended 2026-12-04, PD-015): the series stays for the card's readouts and history; "re-evaluates the checks" is dropped (the GoogleTest evaluates them).
- **Launch-out hint.** At `DoStart`, if DraoiHexWorldAssetBundle's reader exists (soft) and a hint is present, load that bundle's terrain instead of the default; absent or unreadable logs a Warning and uses the default. Until DraoiHexWorldAssetBundle exists this is a seam with a fake reader.

### Modes

- **Scripted** (default): `HydrologyModule` runs on `ScriptedWaterInput` through `SetFixedInput`; no DraoiHexWorldWeather, no RNG. A preset is loaded with `cow.hydro.preset name=<n>` (the scripted phases play) and the stage is **paused at week 0** after it applies, so the setup is readable.
- **Coupled:** `WeatherModule` is in the order; `cow.hydro.preset name=<n> mode=coupled` applies the fills only and DraoiHexWorldWeather supplies the weather. The card shows "weather: DraoiHexWorldWeather live". **Blocked on DraoiHexWorldWeather Features 1–3 and 8.**

### Time controls

- GameSpeedController's Normal/Fast/Fastest and pause, nothing new.
- **Step one week** = `cow.worldstep.step` (World Step Feature 2), then pause.
- **Step one year** = `cow.hydrologytestbed.year_step`: runs 52 applied weeks at Fastest and pauses, stopping early on cancel, a world reload or an Error. Progress shows in the card. Behaviours here (lakes, glaciers, reachability) are multi-year, so this is the control that makes HydrologyTestbed usable.

### Forced wet and dry years (understanding tools, never verdicts, CH-HydrologyTestbed-04)

`cow.hydrologytestbed.forced_year wet|dry` runs 52 weeks:
- **Scripted:** `ScaledWaterInput` wraps the current `ScriptedWaterInput` and scales its **rain** by 1.75 (wet, the middle of the preset's 1.5–2×) or 0.2 (dry); snow and glacier input are untouched. Feature-local and pure.
- **Coupled:** posts DraoiHexWorldWeather's map-wide WETTER or DRIER influence; DraoiHexWorldWeather's per-field weekly caps apply, and the card says "bounded by DraoiHexWorldWeather caps".

### Climate-cycle scrubber (Coupled only)

`cow.hydrologytestbed.cycle` pins DraoiHexWorldWeather's `ice_age_40y` or `oscillation_4y` to a phase `u` in [0, 1) (or `run` to let it run), then re-runs from spin-up. Disabled in Scripted with the reason "Scripted mode has no DraoiHexWorldWeather". **Blocked on DraoiHexWorldWeather Feature 8.**

### Tools hosted

| Tool | Wiring |
|---|---|
| Layer picker and legend | DiaCellLayers' picker over the 8 `hydro.*` layers plus DraoiHexWorldHydrology's `hydro.river_state`, `hydro.basins`, `hydro.flow_dir`; flow arrows on top (DraoiHexWorldHydrology's overlay) |
| Click-to-inspect | CellField click selects a cell; DraoiHexWorldHydrology's detail rows (every `HydroCell` field, basin, counters, this week's per-pass deltas) |
| Presets | The four DraoiHexWorldHydrology presets via `cow.hydro.preset` |
| Step-back | `cells.history.view` and `cells.snapshot.restore`; disabled with "history driver not built" until `HistoryDriverModule` exists, and "no history yet" before the first sample. Needs only that a flood can be scrubbed from peak back to onset (Feature 5 proves it) |
| Mode and size | `cow.hydrologytestbed.mode`, `cow.worldgen.set_size` (via `cow.hydrologytestbed.world`) (amended 2026-12-04, PD-015 live-only cards): not card tools; mode is a launch preset value and size is the bundle's |

### The HydrologyTestbed panel card

An `IDebugDomain` card (`DIA_DEBUG`), accent from `DebugGroupAccents`, description ≤ 80 characters, showing: world id, preset, seed, size, revision and verdict-eligible or "exploration"; each precheck with value and margin (red when failed); mode and world step mode; week, year, season, speed; preset buttons and the Step week / Step year controls; Forced wet / dry; the cycle scrubber; **readouts**: water totals by store, the **balance-error gauge**, `cow.hydro.step_ms` for the size and the largest river-tree size, the five DraoiHexWorldEcologySuccession-facing counters with "would trigger" lines (104 / 52 / 26 / 260 weeks), and the live check lines (Feature 2) labelled **understanding, not verdict**; history status; the last session-hint source. It **posts commands only** and gets SimPU values through a published stats struct, not a cross-thread read. (amended 2026-12-04, PD-015): drop verdict-eligible/exploration, per-precheck value and margin and live check lines; show bundle id and terrain hash instead.

**HTML mockup first (project rule):** `mockups/hydrologytestbed-card.html` extends WeatherTestbed's `weathertestbed-card.html` with every control above, a failing-precheck state, an exploration-world state, a history-unavailable state, a Coupled-blocked state (DraoiHexWorldWeather absent), and a flood mid-run. It is **plan Task 1**, signed off by the user before any card code (recorded in this spec once given, never re-asked). (amended 2026-12-04, PD-015): `mockups/hydrologytestbed-card.html` (and the weathertestbed card it extends) show failing-precheck and exploration states and must be redone to match before this spec's approval is relied on; the HTML is not edited here.

### Commands (6 names, registered all-or-nothing)

Sim-hosted through `SimQueryHostModule` with mandatory help, category `hydrologytestbed`:

| Name | Kind | Arguments |
|---|---|---|
| `cow.hydrologytestbed.world` | command | `{"action":"load","world":"<id>"}`, `{"action":"size","size":"Small\|Standard\|Large"}` (thin alias for `cow.worldgen.set_size`) |
| `cow.hydrologytestbed.mode` | command | `{"mode":"scripted\|coupled"}`; Coupled refused with a reason when DraoiHexWorldWeather is absent |
| `cow.hydrologytestbed.year_step` | command | `{"action":"start\|cancel"}` |
| `cow.hydrologytestbed.forced_year` | command | `{"kind":"wet\|dry"}` |
| `cow.hydrologytestbed.cycle` | command | `{"cycle":"ice_age_40y\|oscillation_4y","u":0.0..1.0}` or `{"action":"run"}`; Coupled only |
| `cow.hydrologytestbed.status` | query | world, prechecks with values, verdict-eligible, mode, week/year/season, history availability, hint source, live checks | (amended 2026-12-04, PD-015): drop prechecks, verdict-eligible and live checks from the payload; add bundle id and terrain hash.

Features 3 and 4 add `cow.hydrologytestbed.run`, `cow.hydrologytestbed.report`, `cow.hydrologytestbed.baseline`, `cow.hydrologytestbed.livesmoke` and reuse `cow.scenario.*`. The budget is the per-PU sim-hosted cap, **192 in code** (`SimQueryHost::kMaxHandlers`). Registration follows Feature 3's `HydrologyTestbedCommandRegistrar` so a forced failure of any name leaves none behind.

### Instrumentation

Logs on channel `HydrologyTestbed`: Info on stage start, world load request and completion with revision and duration, precheck results, mode switch, year-step start and end, forced year, hint used; Warning on a failed precheck, an unreadable hint, a refused mode switch or cycle, Coupled refused; Error on a failed command registration. `DIA_TRACE_ZONE` around world load, prechecks and the per-week series summary. `DIA_PROFILE_SCOPE` around `SummariseWeek` and live evaluation (per-week work). Health (`IHealthReporter`): Degraded on a failed precheck; Failing never from this module. Metrics: `hydrologytestbed.world_ready_ms`, `hydrologytestbed.check_eval_ms` (per-week live evaluation) with `MetricInfo`.

## Public API

New: the files above; `HydrologyTestbedWorldStatus`, `HydrologyTestbedMode`; `hydrology_testbed_worlds.json`; `mockups/hydrologytestbed-card.html`; tests under `Tests/GoogleTests/CoW/HydrologyTestbed/`. Edited: CoWTestbedHost's menu data, `CoW.vcxproj(.filters)` via `dia docs vcxproj-add`. No Dia or Draoi files are added or edited.

## Acceptance Criteria

### Stage and manifest
1. `dia validate manifest` accepts the stage; the manifest lists the modules in the order above and contains no `EcologyModule`, `SuccessionModule` or `SaveLoadModule`.
2. The stage appears in CoWTestbedHost's debug menu and enters without error; exiting and re-entering gives a clean second visit (no leaked registrations, jobs or names).
3. In Scripted mode, health after start has no Failing cause, and the card states the input source ("scripted preset driver").

### Worlds and prechecks
4. The default world loads and DraoiHexWorldHydrology is `IsReady` for its revision with no manual step; the weekly series starts at week 0.
5. A failed precheck marks only the tests that need it `InvalidWorld`, shows the id, value and margin, sets Degraded and still runs. (amended 2026-12-04, PD-015): REMOVED (bake-time).
6. A version-1 (lakes-only) world fails `dry_and_lake_basin` with the stated message and does not stop the stage.
7. `cow.hydrologytestbed.world load` of each curated id regenerates, re-initialises DraoiHexWorldHydrology, re-runs the prechecks and updates the card; an unknown id returns an error listing valid ids and changes nothing. (amended 2026-12-04, PD-015): reads "of each bundle id loads the baked terrain, re-initialises DraoiHexWorldHydrology and updates the card"; no regeneration or prechecks.
8. Changing size to Standard or Large marks the world "exploration: no verdict" and re-runs prechecks; changing back to Small restores verdict-eligible. A non-curated pick runs no prechecks and is "exploration". (amended 2026-12-04, PD-015): REMOVED (no size picker, no verdict-eligible flag).

### Modes and time
9. The stage starts Scripted and paused at week 0 after a preset applies; `cow.hydrologytestbed.mode` to Coupled is refused with a reason while DraoiHexWorldWeather is absent and changes nothing.
10. `cow.worldstep.step` advances exactly one week and pauses; refused with a reason before the world is ready.
11. `cow.hydrologytestbed.year_step` runs exactly 52 applied weeks and pauses; `cancel` stops it within one week; a world reload cancels it.
12. Switching mode reloads the world, clears the series and history, and the order reads `["hydro"]` or `["weather","hydro"]` as stated.
13. `ScaledWaterInput` scales only rain: with scale 1.0 it equals the wrapped driver bit for bit; with 0.2 rain is 0.2× and snow, glacier input and every other field are unchanged. A forced year lasts 52 weeks.
14. (Coupled, blocked on DraoiHexWorldWeather) forced years post the DraoiHexWorldWeather influence and the card states "bounded by DraoiHexWorldWeather caps"; `cow.hydrologytestbed.cycle` pins to `u` and re-runs from spin-up, and is refused in Scripted with the reason.

### Tools
15. A click selects a cell and shows DraoiHexWorldHydrology's detail rows; clicking off the map clears it.
16. The layer picker lists the eight `hydro.*` layers and DraoiHexWorldHydrology's three debug layers with their hotkeys; no hotkey clash is logged.
17. With `HistoryDriverModule` present, step-back scrubs the retained weeks and restores; without it the control is disabled with the reason.

### Live checks and readouts
18. The live check lines show `Pass`/`Fail`/`Pending`/`CoupledOnly` per Feature 2's states, are labelled "understanding, not verdict", and a check whose weeks have not run shows `Pending` with the reason. (amended 2026-12-04, PD-015): REMOVED. The card shows no check lines.
19. The balance gauge, store totals, step_ms for the size, largest river-tree size and the five counters (with "would trigger" lines) come from the published stats struct and equal `cow.hydro.state` for the same week.

### Launch-out
20. A valid session hint loads that bundle's world; an absent hint uses the default; an unreadable one logs a Warning and uses the default (fake reader until DraoiHexWorldAssetBundle exists).

### Commands and card
21. All names register with non-empty help; a forced failure of any leaves **no** names behind.
22. Every card control corresponds to a command (a test walks the control list against the registered commands); the card holds no direct calls into the module.
23. The card's description is ≤ 80 characters; its values come from a stats struct (no cross-thread reads).

### Smoke
24. A DiaAutomation smoke scenario enters the stage, waits for ready, loads `melt_pulse`, steps 4 weeks, year-steps once, switches to a size and back, and exits with no Error logs. (amended 2026-12-04, PD-015): keep as a plain stage smoke (no verdict readout); "switches to a size and back" is dropped.
25. Scripted weekly step CPU at Small is reported against DraoiHexWorldHydrology's budget (reported, not gated in Debug).

## Files Touched

As Public API. Also on approval: the system spec's Features table (this row's spec link). No Dia or Draoi files.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| AD-002 | Four-tier dependency model | Stage, module, forced-year driver are feature-local (HydrologyTestbed prefix); only the scenario host and `CheckRegistry` are shared |
| AD-005 | One stage per testbed | One stage; modes and presets are panel state |
| AD-001 | Ask permission before Dia edits | None; all used Dia APIs are built |
| SD-S1-010 | World source hand-off | The module sets World Generation's inputs and waits on `IsReady`; never generates itself |
| SD-S1-006 | Small map only for verdicts | Verdict-eligible flag, exploration label | (amended 2026-12-04, PD-015): no verdict-eligible flag; the Small-only rule lives in the GoogleTest and the bundle size.
| PU boundaries are streams | No cross-PU mutex reads | The card reads a published stats struct |
| Editor-actions rule | Every tool action is a command | Criterion 22 |
| HTML mockup rule | Mockup before any UI | Plan Task 1, user sign-off |

## Test Plan

Pure parts first (`ScaledWaterInput`, world table loader, status model), then the module against fakes (fake World Generation world source, fake hydrology module, fake session-hint reader, fake World Step), then one DiaAutomation smoke on the real stage. TDD order: world table loader, `ScaledWaterInput`, module world loading, mode switch, year-step, live checks wiring, tools wiring, commands. Scoped `--filter` while iterating, one full `--shards >= 2` run at the end. No mutation checks. Gap audit and edge pass is the last plan task. **Observation scan** at verify. The stage is verified for water content by Feature 3's report (cell data over pixels), not screenshots; one screenshot per feature remains a taste check.

## Open Design Questions

1. **Can World Step switch its order at runtime?** The mode switch changes the order and adds or drops `WeatherModule`. World Step Feature 2 may only support a launch-time order. If so, the switch becomes a stage restart with the other config (one extra step for the user), or a CoW-Shared World Step amendment. Decide when the first plan task has checked.
2. **`ScaledWaterInput` scales rain only.** A "dry year" with full snowmelt still feeds rivers, which may make `forced dry` look mild. If the first use shows that, scale snow melt too, or let the user pick; the verdict never depends on it (CH-HydrologyTestbed-04).
3. **Year-step cost.** 52 weeks at Fastest depends on GameSpeedController's cap (WeatherTestbed saw about 12 s per 52 weeks). If that is too slow for a 20-year ice age by hand, a "skip" that runs the sim headlessly on the worker and swaps the result in would be a separate feature, not assumed here.

## Status

**Status:** `Approved` (2026-11-24). No plan. **Plan Task 1 is the HTML mockup.**

## Tool-tier amendment (2026-12-04, PD-015)

Each item supersedes contradicting text above (system spec amendment has the reasoning).

1. `LoadWorld(StringCRC)` now takes a baked bundle id. `cow.hydrologytestbed.world load <bundleId>` and the picker list the shared bundles under `Cluiche/Assets/CoW/Global/Worlds/`.
2. Goals 1 and 2, `hydrology_testbed_worlds.json`, Feature 2 precheck wiring, the size picker and the exploration label are dropped. Prechecks run once at bake time.
3. Kept: Scripted/Coupled switch, time controls, year-step, forced wet/dry years, presets, readouts, history, step-back. Debug-menu actions are shared commands; `OnCommand` only for view-local toggles.
4. **The card mockup must be redone** (no precheck, exploration or check-line states) before approval; the HTML is not edited here.
5. (amended 2026-12-04, PD-015 live-only cards) The card is DraoiHexWorldHydrology's `HydrologyDebugDomain` and shows the running game only. The world picker, size control, Scripted/Coupled switch and step-back/history rows leave it; the card shows bundle id, size and hash read-only. `cow.hydrologytestbed.world` and `cow.hydrologytestbed.mode` stay as commands for the Inspector, scenario setup and launch handling but are not card controls. Scripted and Coupled chosen at launch as a preset value (both modes run the same modules and differ only in World Step order, so PD-010 allows a preset; the Inspector or a scenario setup line can switch it with `cow.hydrologytestbed.mode`, which reloads the world). Item 3's "Scripted/Coupled switch", "history, step-back" are superseded. Mode only changes the World Step order (same modules), so it is a launch preset value, not a separate `.diaapp`.

### Open Design Questions (amendment)

A. Size control and performance readouts. Moved to Questions for HexWorldTestWorlds in @docs/research/tool_tiers_hexworld_worldsim/summary.md (amended 2026-12-04, PD-015). (item 2)
