# Feature Spec: FullWorldTestbed Stage and Run Mode

**Amended 2026-12-04 (tool tiers, PD-015):** the mode machine shrinks to Run only; Author moves to HexWorldEditor and Regression becomes `SLOW_` GoogleTests, so the Author and Regression states, the Regression confirmation rule and `cow.fullworldtestbed.mode` switching are dropped (to be applied when this feature is planned). Live-only cards (amended 2026-12-04, PD-015 live-only cards): the DraoiHexWorldAssetBundle card is status only; the initial bundle is chosen at launch (session hint, `world_bundle`, game default). See the system spec's Open Design Question 3 on the Timeline card. Audit (amended 2026-12-04, audit): no FullWorldTestbed card; the shared Layers, Selection and DraoiHexWorldAssetBundle cards read as the `viewer` and `world` sections, time as `clock`; the stage hosts the DraoiHexWorldEcology/DraoiHexWorldWeather/DraoiHexWorldHydrology cards. See CoWTestbedHost multi-panel-layout-v2.html.

**Built slice (2026-12-05):** the CoW-Shared `HistoryDriverModule` (AC 8 to 11) is built ahead of the rest of this feature because the WeatherTestbed needs it: see [history-driver.plan.md](history-driver.plan.md). Two spec details changed in the build: the world-step callback is `IStepChainListener::OnStepChainApplied` with `stepKey` as the step day, and a sample maps to the **coarsest configured recorder band that is no coarser than the sample** (a `Week`-only recorder records every boundary week as `Week`). `CellHistoryModule` moved from CluicheTest to `CluicheGameBaseline`. The stage, mode machine, FullWorldTestbed card and session label are not built; this feature stays Approved.
**Mockup (PD-015):** the FullWorldTestbed mockup `fullworldtestbed.html` was deleted 2026-12-04 (audit); the stage has no card of its own.  

**Parent:** @docs/specs/applications/cow/systems/fullworldtestbed/fullworldtestbed.md
**Mockup:** no card (audit 2026-12-04); see CoWTestbedHost multi-panel-layout-v2.html (@docs/specs/applications/cow/systems/cowtestbedhost/mockups/multi-panel-layout-v2.html)
**Builds on:** @docs/specs/applications/cow/systems/draoihexworldassetbundle/world-assets-module-and-bundle-load.md, @docs/specs/applications/dia/systems/diacelllayers/registry-and-viewer.md, @docs/specs/applications/dia/systems/diacellhistory/recorder-and-tiers.md, @docs/specs/applications/cow/systems/gamespeedcontroller/gamespeedcontroller.md

**Gameplay Domains:** debug

## Summary

The FullWorldTestbed stage and its default mode. It delivers:

- the **`FullWorldTestbed` stage**: `.diastage`, its `.diaapp` module composition on SimPU, and the Boot transition (AD-004);
- the initial **bundle load** through DraoiHexWorldAssetBundle (session hint, stage config, game default);
- the **shared cards** hosted together: DraoiHexWorldAssetBundle, Layers, Selection and Timeline;
- **`FullWorldTestbedModule`**: the mode switch (Author, Run, Regression), the FullWorldTestbed panel card, and a session label for HexWorldInspector;
- the CoW-Shared **`HistoryDriverModule`** that turns game-clock ticks into DiaCellHistory samples, shared by every testbed that records history.

Run mode is the default: load a bundle and watch every layer run, select areas, scrub and restore. The Author step rail and the Regression runner are Features 2 and 3; this feature gives them the mode machine and the card they plug into.

## Problem

Each layer has its own testbed, but nothing runs them together on one world, and nothing is the place to see whether the whole world behaves. The stage is mostly wiring (FullWorldTestbed adds no simulation), but the wiring has real decisions: which modules, in what order, who samples history and when, how a bundle is chosen at start, and what HexWorldInspector should show when it connects.

## Goals

1. **One stage, every layer.** Terrain, weather, ecology (and succession when built) live on one world, with the shared cards.
2. **The right world at start.** A fresh session hint, else the stage's bundle, else the game's `default_world`, else an empty world with a clear prompt.
3. **Correct history.** Samples are taken once per game week at a safe point, labelled by calendar, with the world id the editors need.
4. **Modes without hidden state.** Switching modes is explicit, refuses to lose unsaved work, and is visible to HexWorldInspector.
5. **No new simulation.** Everything simulated comes from existing modules.

## Non-Goals

- The Author step rail and preview clock (Feature 2).
- The regression checks, runner and report (Feature 3).
- Launch-outs to WeatherTestbed and EcologyTestbed (Feature 4).
- Real art, dragons, or player-facing modes.
- Adopting the history driver in WeatherTestbed and EcologyTestbed (they adopt it as they are built).

## Architecture

### Placement

Feature-local for the stage (AD-002): code in `Cluiche/CoW/Modules/` (FullWorldTestbed prefix), assets in `Cluiche/Assets/CoW/Stages/FullWorldTestbed/` (`full_world_testbed.diastage`, `misc/ApplicationFlow/full_world_testbed.diaapp`), following the F-2 stage's layout. The stage is created with the `/new-cow-stage` skill from the testbed roster. **`HistoryDriverModule` is CoW-Shared** (`Cluiche/CoW/Shared/History/`), because WeatherTestbed and EcologyTestbed need the same driver.

### Module composition (SimPU)

In `.diaapp` order (earlier modules update first within a frame):

```
SaveLoadModule              E1
HistoryDriverModule         CoW-Shared (before GameSpeedController, like E1: samples at the frame boundary)
GameSpeedControllerModule, RandomStreamModule
HexWorldAssetBundleModule           DraoiHexWorldAssetBundle (participants: below)
WorldGenerationModule       World Generation  (terrain participant)
WeatherModule               DraoiHexWorldWeather   (weather participant)
HydrologyModule             DraoiHexWorldHydrology   (hydrology participant; when built; amended 2026-11-17, DraoiHexWorldHydrology)
EcologyModule               DraoiHexWorldEcology   (ecology and start-state participants)
SuccessionModule            DraoiHexWorldEcologySuccession   (when built)
ValueSchemaModule           DiaValueSchema
CellLayersModule            DiaCellLayers (viewer domain)
CellHistoryModule           DiaCellHistory (recorder and its domain)
FullWorldTestbedModule           mode machine, FullWorldTestbed card, session label
```

Main and render PUs are the baseline CoW set. A module that does not exist yet (DraoiHexWorldEcologySuccession) is simply absent; Features that need it switch on when it is built.

### `.diastage` config

```json
{ "world_bundle": "@default",
  "history": { "track": ["ecology.producers_total", "ecology.group.herbivore", "weather.precipitation"] },
  "fullworldtestbed": { "mode": "Run" } }
```

`"@default"` is DraoiHexWorldAssetBundle's token for `cow.diagame` `default_world`. (The system spec excerpt wrote `"default"`; amended.) The `regression` block belongs to Feature 3.

### Initial bundle

`HexWorldAssetBundleModule`'s initial-bundle picker (DraoiHexWorldAssetBundle Feature 2) runs at start: a session hint no more than 60 seconds old, else the stage's `world_bundle`, else nothing. If `default_world` is not set, or the bundle fails to load, the stage starts with an empty world, the FullWorldTestbed card shows "No world loaded: load a bundle, or use Author mode", and the DraoiHexWorldAssetBundle card shows the reason (DraoiHexWorldAssetBundle's `failed` or `partial` status). After a successful load the clock is **paused** (A2 EC-03), and the Play controls are the GameSpeedController card's.

### Shared cards

FullWorldTestbed adds no card of its own for these; it includes the modules that register them:

| Card | Registered by | From |
|---|---|---|
| DraoiHexWorldAssetBundle | `HexWorldAssetBundleModule`'s debug domain | DraoiHexWorldAssetBundle Feature 5 |
| Layers (picker, legend, hover) and Selection (tools, query, inspector) | `CellLayerViewerDomain` | DiaCellLayers Features 1 to 4 |
| Timeline (scrub, events, snapshots, delta) | `CellHistoryModule`'s domain | DiaCellHistory Features 2 to 4 |
| Game speed | `GameSpeedDebugDomain` | A2 |
| Layer-specific debug (World Generation sliders, DraoiHexWorldWeather and DraoiHexWorldEcology domains) | their own modules | their systems |

The **FullWorldTestbed card** (below) is the stage's own card. Snapshot buttons in the Timeline card are disabled with a reason until the CoW snapshot adapter over E1 exists.

### `FullWorldTestbedModule` and the mode machine

States `Author`, `Run`, `Regression`; the start mode is `fullworldtestbed.mode` (default `Run`).

| Command | Effect |
|---|---|
| `cow.fullworldtestbed.mode <Author\|Run\|Regression>` | Switch mode (rules below) |
| `cow.fullworldtestbed.status` | JSON: stage, mode, bundle id or `custom` or `none`, world id, clock state, history sample count, last mode-change time |

- **Switching.** Run and Author switch freely. Switching **to Regression** pauses the clock and requires confirmation when the DraoiHexWorldAssetBundle status reports unsaved changes in any part (DraoiHexWorldAssetBundle), because a regression run replaces the world with the fixed regression bundle. The refusal text names the unsaved parts. Switching out of Regression is free.
- **What a mode changes.** The FullWorldTestbed card's content (Run: status and launch-outs; Author: the step rail, Feature 2; Regression: the runner controls, Feature 3) and nothing else: the shared cards and every module behave identically in all modes.
- Mode changes are logged and exposed in `cow.fullworldtestbed.status`.

### FullWorldTestbed panel card

Following the F-2 pattern: a pure **`FullWorldTestbedPanelModel`** (state in, view out, no UI or module dependencies), a panel-only **`FullWorldTestbedDebugDomain`**, and the `full_world_testbed` custom card in CoW's `debug-panel.html`. The card shows the mode switch, the status line (bundle, world id, clock, sample count), the mode-specific area (empty placeholders for Author and Regression until Features 2 and 3), and the launch-out buttons slot (Feature 4). Every button runs a `cow.fullworldtestbed.*` or `cow.world.*` command; the card never calls module code.

### `HistoryDriverModule` (CoW-Shared)

Wires DiaCellHistory to the game clock; it holds no history logic.

- **Trigger mode is auto-detected (amended 2026-11-16).** At init the driver resolves `WorldStepModule` through `ModuleRef` (soft) and, if present, calls `RegisterListener(*this)` (World Step Feature 3, 2026-11-16). Present: **world-step mode**; absent: **clock mode**. The two are mutually exclusive, so a stage never samples twice; in world-step mode the driver ignores `SimulationTick` entirely. No config key; the `.diaapp` module list decides.
- **Clock mode: samples once per game week.** It handles `SimulationTick` and, for any tick whose band is Week or coarser, records a pending request (tick day and band). Like E1, it executes at the **start of the next simulation frame**, before GameSpeedController publishes the next day, so every system has fully handled the tick; ordering it before `GameSpeedControllerModule` in the `.diaapp` provides this. It then calls `history.Sample({ tick, label, band })`.
- **World-step mode: samples on `OnWorldStepApplied({ applyKey, stepDay, stageCount })`** (amended 2026-11-16). The coordinator calls it synchronously from `Apply`, after every stage has committed. The driver samples immediately and labels by **`stepDay`**, the day the step represents (not the apply key, which is k days later and is never itself a Year/Decade/Century boundary, and not the current tick); `stepDay`'s own band (Year, Decade, Century on boundaries) maps to the coarser label, and `history.band` filters out finer-than-configured bands as in clock mode.
- **Init-order safety.** The driver only *resolves* the coordinator and exposes the callback; the coordinator only *calls* it. Neither holds the other during init, so no module-order cycle.
- **Label.** The calendar from the day count: year `day / 364 + 1`, week of year `(day % 364) / 7 + 1`, label `"Y12 W30"`. The band index is the tick's `TimeBand` (Day, Week, Season, Year, Decade, Century), matching DiaCellHistory's band names.
- **No missed samples.** Because GameSpeedController publishes at most one tick per frame, the driver sees every week; a reset or a bundle load clears its pending request (in either mode; an in-flight world step's signal after the load is discarded by the coordinator, matching its absent-stage rule) and tells the recorder to start a new run (the recorder's reset, DiaCellHistory Feature 3).
- **World id.** It installs the recorder's world-id provider: `baked:<id>@<first 8 hash digits>` for a baked terrain, `preset:<preset>:<seed>:<size>` for an unedited preset, `edited:<n>` otherwise, from the terrain participant's `Capture()`. HexWorldInspector uses it to gate navigation.
- **Config.** `history.band` (default `Week`) and the tracked-layer list come from the module config and the stage; the recorder's budgets keep DiaCellHistory's defaults.
- The sampling rate is a testbed setting, not a game one: games that need other cadences can configure `band`.

### Session label for HexWorldInspector

`HexWorldAssetBundleModule` exposes a read-only DiaDebugServer query `cow.session.get` returning `{ stage, mode, bundle, world }` (the stage module and `FullWorldTestbedModule` fill in stage and mode through a small `SetSessionInfo` call). HexWorldInspector shows it in its connection pill as `connected · FullWorldTestbed · Run` when present, and plain `connected` otherwise (HexWorldInspector Feature 1 amended). Nothing else about HexWorldInspector changes.

### Logging and observation

- **Channel:** `FullWorldTestbed`.
- **Info:** stage start (initial bundle chosen and why), mode changes, bundle loads and failures, history samples (every 52nd, Debug otherwise).
- **Warning:** no world at start, a mode switch refused.
- **Metrics:** samples taken, mode changes, time in each mode.
- **Health:** Degraded while the DraoiHexWorldAssetBundle status is `partial` or `failed`.

## Acceptance Criteria

1. FullWorldTestbed is listed in `cow_main.diaapp`'s Boot transitions and starts from the Boot menu; the stage's `.diaapp` composes the modules above in that order with absent modules tolerated.
2. At start the initial bundle is chosen as: fresh session hint, else the `.diastage` `world_bundle` (`"@default"` resolves to `default_world`), else none; with none, or on failure, the stage starts with an empty world and a visible reason.
3. After a successful bundle load the clock is paused.
4. The DraoiHexWorldAssetBundle, Layers, Selection, Timeline and Game speed cards are present and work in every mode; snapshot buttons are disabled with a reason when no snapshot store exists.
5. `cow.fullworldtestbed.mode` switches Author, Run and Regression; switching to Regression pauses the clock and asks for confirmation when any DraoiHexWorldAssetBundle part has unsaved changes, naming them; other switches are free.
6. `cow.fullworldtestbed.status` returns stage, mode, bundle, world id, clock state and sample count.
7. The FullWorldTestbed card is generated by `FullWorldTestbedPanelModel` (pure) through `FullWorldTestbedDebugDomain` and the `full_world_testbed` custom card, and every control runs a `cow.*` command.
8. `HistoryDriverModule` records exactly one sample per world step, none missed or duplicated across 20 simulated years at any speed. **Amended 2026-11-13 (World Step Approved):** the trigger depends on whether the stage runs world steps.
   - **With a `WorldStepModule`:** the driver samples when it is signalled by `WorldStepModule::Apply` — `OnWorldStepApplied({ applyKey, stepDay, stageCount })`, called synchronously after every stage has committed — and labels by the **step day** (amended 2026-11-16), not the apply key and not the current tick. The original "at the start of the next simulation frame, after all systems handled the tick" wording assumed **synchronous** same-tick handling; under deferred stepping the world step applies k days later, so a tick trigger would sample at tick N while reading week N−k state and label it N — silently mislabelled history.
   - **Without one** (World Generation's own testbed, HexWorldInspector fixtures): the original game-clock trigger is unchanged — a sample for every Week-or-coarser tick, once, at the start of the next simulation frame.
   - Every other AC stands: the driver still owns label arithmetic (AC 9), band mapping, reset on bundle load (AC 10) and the world id from terrain `Capture()`. Only the trigger moves.
9. Sample labels are `Y<year> W<week>` from the day count (day 0 is `Y1 W1`, day 364 is `Y2 W1`) and the band index matches the tick's band.
10. A bundle load or world reset clears the driver's pending request and starts a new history run.
11. The recorder's world id follows the terrain source (`baked:…`, `preset:…`, `edited:…`) and changes when it does.
12. `cow.session.get` returns stage, mode, bundle and world; HexWorldInspector shows `connected · FullWorldTestbed · Run` when it is available and `connected` when not.
13. The stage adds no simulation code: all behaviour is in existing modules, the driver and the FullWorldTestbed module.
14. The visual result matches the stage and Run-mode regions of the mockup.

## Test Strategy

- **GoogleTests (TDD) with fakes:**
  - `HistoryDriverModule`: tick handling for every band, deferral to the next frame, ordering before the tick publisher, no missed or duplicate samples over a 20-year scripted run at several speeds, label arithmetic including year and week boundaries, reset on bundle load, world id from terrain `Capture()` for each source. Trigger-mode cases: auto-detect picks world-step mode with a `WorldStepModule` and clock mode without; in world-step mode exactly one sample per applied step while `SimulationTick`s keep arriving (ticks ignored); the sample label uses the step day, not the apply key or the current tick (including a retried week, whose apply key is later); coarser-band labels on year/decade/century boundaries; `history.band` filtering; a signal arriving after a bundle load is discarded, and the pending request is cleared in both modes.
  - `FullWorldTestbedModule`: mode machine, the Regression confirmation rule, status JSON.
  - `FullWorldTestbedPanelModel`: view for each mode and state, intent to command mapping.
  - `cow.session.get` content; initial bundle selection with the DraoiHexWorldAssetBundle fakes.
- **Contract golden:** the `full_world_testbed` card state, in the existing panel contract style.
- **Vitest (page tests):** the card from the golden and fixtures.
- **E2E (DiaAutomation):** launch the stage from the Boot menu with a fixture default world; assert the bundle loaded and the clock paused; step one week and assert one history sample labelled `Y1 W2`; switch modes; a stub HexWorldInspector reads the session label.
- **Visual gate:** the stage and Run regions of the mockup.
- Regression, Author and launch-out behaviour are tested in Features 3, 2 and 4.

## Binding Decisions

| Source | Decision | How this feature complies |
|---|---|---|
| AD-002 | Four-tier placement | Stage code feature-local; the history driver, used by several testbeds, is CoW-Shared |
| AD-004 | Boot transitions | Listed in `cow_main.diaapp` |
| AD-005 | One stage per testbed; modes in the panel | Author, Run and Regression are modes of the one stage |
| System spec | FullWorldTestbed adds no new simulation code | Only wiring, the driver and the mode card |
| GameSpeedController / E1 pattern | Safe work happens at the frame boundary, ordered before the clock | The driver samples at the start of the next frame |
| CoWTestbedHost panel pattern | Panel model + panel-only domain + custom card | `FullWorldTestbedPanelModel`, `FullWorldTestbedDebugDomain`, `full_world_testbed` card |
| CH-FullWorldTestbed-01 | Modes are developer-only | The card is `DIA_DEBUG` only; shipping-build gating is a separate later item |
| No singletons | Module references | The driver and FullWorldTestbed module reach others by reference |
| Editor actions via DiaAPI | Every action is a command | `cow.fullworldtestbed.*` and `cow.world.*` |

No conflicts.

## Dependencies

| Dependency | Use | Status |
|---|---|---|
| DraoiHexWorldAssetBundle Features 1 to 5 | Bundle load, DraoiHexWorldAssetBundle card, session hint | Approved, not built |
| World Generation Features 1 and 8, DraoiHexWorldWeather Features 1 to 3, DraoiHexWorldEcology Features 1 to 7 | Layers and participants | Specced, not built |
| DraoiHexWorldHydrology (Draft, features TBD) (amended 2026-11-17, DraoiHexWorldHydrology) | Water layers (`hydro.*`) and participant; World Step order `["weather", "hydro", "ecology"]` | Specced (Draft), not built |
| DiaCellLayers Features 1 to 4 | Layers and Selection cards | Approved, not built |
| DiaCellHistory Features 1 to 4 | Recorder, Timeline, snapshots | Approved, not built |
| DiaValueSchema | Described values | Approved, not built |
| E1, GameSpeedController, RNG streams | Save/load, clock, determinism | Done |
| CoW `ISnapshotStore` adapter over E1 | Snapshot buttons | Backlog task, not built |
| HexWorldInspector Feature 1 | Shows the session label | Approved; amended |
| DraoiHexWorldEcologySuccession | Adds its layers and checks when built | Specced, not built |

## Resolved Decisions

1. **The history driver is CoW-Shared and specced here** (2026-10-20). Every testbed that records history needs the same calendar label, band mapping and world id; WeatherTestbed and EcologyTestbed adopt it as they are built (their specs carry a note).
2. **Sampling happens at the next frame boundary** (2026-10-20), ordered before the clock like E1's saves, so a sample never sees a half-handled tick.
3. **Mode switches only confirm for Regression** (2026-10-20), the one mode that replaces the world; Author and Run share the loaded world.
4. **The session label is a small generic query** (2026-10-20), so HexWorldInspector can say which testbed and mode it is connected to without knowing FullWorldTestbed.
5. **An empty world is a valid start** (2026-10-20): a fresh checkout has no `default_world`, and Author mode is how it gets one. (amended 2026-12-04, PD-015): Author mode moved to HexWorldEditor, so the editor sets `default_world`; the stage still starts empty without one.

## Open Design Questions

_None remaining._

## Status

`Approved` (2026-10-20). **Amended 2026-11-17 (DraoiHexWorldHydrology):** `HydrologyModule` joins the module list (when built) and the World Step `order` becomes `["weather", "hydro", "ecology"]`; the history recorder picks up `hydro.*` layers and events through the registry with no stage change. Plan not yet created. Can start once World Generation Features 1 and 8, DraoiHexWorldWeather Features 1 to 3, DraoiHexWorldEcology Features 1 to 7, DraoiHexWorldAssetBundle Features 1 and 2 and DiaCellLayers Feature 1 exist.
