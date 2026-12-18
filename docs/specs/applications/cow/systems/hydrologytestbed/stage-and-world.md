# Feature Spec: HydrologyTestbed Stage & World

**Parent:** @docs/specs/applications/cow/systems/hydrologytestbed/hydrologytestbed.md (Feature 1)  
**Status:** Approved (2026-12-14, user; rewritten the same day)  
**Design source:** `S2.6_RiversFloods.md` §2, AD-01, AD-02, AD-09  
**Pattern source:** @docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md  
**Depends on:**
- DraoiHexWorldHydrology Feature 3 (`HydrologyModule`, stage `hydro`), Feature 5 (`HydrologyFieldOffer`, `hydrology_view.json`, the three overlays, the card, `cow.hydro.*`) and Feature 6 (presets).
- World Step, DraoiHexWorldView, DraoiHexWorldAssetBundle, CoWTestbedHost shared sections, the CoW-Shared scenario host, GameSpeedController (`cow.gamespeed.step`) and the WeatherTestbed code the host is extracted from (all built).

**Consumed by:** Features 3 (live-vs-runner test) and 4 (scenarios run in this stage), WeatherTestbed (moves onto the host), and later EcologyTestbed and FullWorldTestbed (the host).

**Rewritten 2026-12-14.** This version replaces the 2026-11-24 design and its 2026-12-04 tool-tier amendment. Superseded designs are under Resolved Design Decisions; earlier text is in git history.

## Summary

This feature has three parts:

1. **Extract `HexWorldTestbedHost`** from WeatherTestbed: the glue every world-sim testbed repeats. Move WeatherTestbed onto it, with its whole suite as the regression gate.
2. **The HydrologyTestbed stage** on the host: a `.diastage` with world and mode presets, a `.diaapp`, the shared view showing hydrology layers, the DraoiHexWorldHydrology card, and a small card section.
3. **The showcase E2E**: four comparative beats with an HTML report, `summary.json`, watch mode and captures.

## Goals

1. Launch from the Stage Catalogue or the debug menu into `coast_range`, Scripted, with water visible on the shared view within seconds. There is no ecology, succession or save module.
2. **Repeat, don't copy.** HydrologyTestbed's own module holds only mode handling and its card section. Everything WeatherTestbed and HydrologyTestbed share lives in the host.
3. **WeatherTestbed is unchanged by the extraction.** Its unit tests, E2Es and showcase pass with the same results.
4. Every stage action is a registered command, and the card posts the same commands.
5. A showcase you can open later shows that the water behaves reasonably on a real world.

## Non-Goals

- Checks, runner, scenarios (Features 2 to 4). History and graphs (deferred to the Inspector).
- A runtime mode switch, a size picker, world generation, prechecks at load, or a verdict.
- The hydrology card's content (DraoiHexWorldHydrology Feature 5 owns the card and its mockup `hydrology-card-v1.html`).

## Design

### `HexWorldTestbedHost` (CoW, `Cluiche/CoW/Testbeds/Shared/`)

The host is extracted from `Cluiche/CoW/Testbeds/WeatherTestbed/`. It's a **composed helper, not a base class**: each testbed's SimModule owns one `HexWorldTestbedHost` and forwards `DoStart`, `DoStop`, `OnTick` and its ready hooks to it.
- **Why composition.** Each testbed declares its own `ModuleRef` dependencies (FullWorldTestbed has no card section; EcologyTestbed steps differently), and the existing seams (bundle loader, command sink, world step) stay injectable for tests.
- **Shape.** A small set of pieces with one host that wires the common set. A testbed can use the host, or use the pieces directly if it needs less.

The host holds:

| Piece | From WeatherTestbed |
|---|---|
| Bundle load by id, `IBundleLoader` seam, real `HexWorldBundleLoaderAdapter`, bundle status (id, size, terrain hash, revision) | `WeatherTestbedModule`, `HexWorldBundleLoaderAdapter`, `IWeatherTestbedBundleLoader`, `WeatherTestbedBundleStatus` |
| Session-hint launch-out, with fallback to the configured bundle | `WeatherTestbedModule` |
| Step mode (Sync/Deferred), step one week, step N days, command sink | `WeatherTestbedModule`, `IWeatherTestbedCommandSink`, `IWeatherTestbedWorldStep`, `WorldStepModuleAdapter` |
| `<prefix>.world`, `<prefix>.status`, `<prefix>.capture` (Debug), registered all-or-nothing | `WeatherTestbedCommandList` |
| Named selectors from a stage `selectors.json`, resolved on bundle Ready | `WeatherTestbedSelectors` |
| Scenario host (setup through `SimQueryHost::Execute`, walkthrough on the shared view, launch scenario from a `scenario` config key, a mode-provider seam for the Feature 4 mode guard) | `WeatherScenarioHost` (incl. `SetLaunchScenario`) |
| View host: DraoiHexWorldView fed by one or more field offers, a view config and overlays | `WeatherViewHost` |
| Card section skeleton (stage controls posting commands) and its model | `WeatherTestbedCardSection`, `WeatherTestbedCardModel` |
| Observation: world-ready metric, step-ms readout against a budget, trace zones, health pass-through | `WeatherTestbedModule` |

Each testbed supplies its command prefix, its field offers and view config, its stage config keys, extra card rows, and a hook for its own commands.

Weather-only pieces stay in WeatherTestbed: the storm-marker overlay, the boundary switch, the weather checks and the run table. No Dia or Draoi file changes.

### Files

```
Cluiche/CoW/Testbeds/Shared/            HexWorldTestbedHost + the pieces above (moved, renamed)
Cluiche/CoW/Testbeds/HydrologyTestbed/  HydrologyTestbedModule, HydrologyTestbedCardSection
Cluiche/Assets/CoW/Stages/HydrologyTestbed/
    hydrology_testbed.diastage
    misc/ApplicationFlow/hydrology_testbed.diaapp
    selectors.json, baseline.json, scenarios/
```

### Stage and presets

`.diaapp` module order: `MessageBusHostModule, SimQueryHostModule, GameSpeedControllerModule, HexWorldAssetBundleModule, WorldGenerationModule, CellLayersModule, CellHistoryModule, DeferredStepModule, WorldStepModule, WeatherModule, HydrologyModule, DomainStateRelayModule, VisualDebuggerModule, Camera2DModule, InputStreamModule, HydrologyTestbedModule`. This follows `weather_testbed.diaapp` plus `HydrologyModule`. There's no `EcologyModule`, `SuccessionModule` or `SaveLoadModule`.

`.diastage` presets:

| Preset | `world_bundle` | `mode` | World Step order | Hydrology input |
|---|---|---|---|---|
| `coast-range` (default) | `coast_range` | `scripted` | `["hydro"]` | fixed (preset-driven) |
| `dry-interior` | `dry_interior` | `scripted` | `["hydro"]` | fixed |
| `coast-range-coupled` | `coast_range` | `coupled` | `["weather","hydro"]` | weather |
| `scenario-<id>` (one per scenario) | the scenario's world | the scenario's `mode` | per mode | per mode |

- **Scripted:** `HydrologyModule` runs on the fixed-input driver. `WeatherModule` is present but never stepped, and no weather health cause is raised for it.
- **Default preset:** at bundle Ready the stage posts `cow.hydro.preset name=<default_preset>` (config, default `melt_pulse`) and pauses at the first week, so the setup is readable.
- **Coupled:** DraoiHexWorldWeather supplies the input, and `cow.hydro.preset name=<n> mode=coupled` applies the fills only.
- **Scenario presets:** each `scenario-<id>` preset sets the `scenario` key, and the host runs that scenario at bundle Ready, the same as WeatherTestbed (2026-12-14).
- **Changing mode means relaunching** with the other preset. `status` reports the mode.

### Live tools

- **Shared view.**
  - The view host gets `HydrologyFieldOffer` with `hydrology_view.json` (eight `hydro.*` fields) and the three hydrology overlays (`hydro.inundation`, `hydro.basin_fullness`, `hydro.flow_arrows`).
  - In Coupled mode it also gets the weather offer with `weather_view.json`.
  - The default layer is `hydro.river_flow` with flow arrows on and the terrain blended underneath, per `hydrology_view.json`.
  - Detail rows (every `HydroCell` field, basin, counters) show in the viewer's selection block.
  - Hotkeys come from the hydrology sidecar and never clash with Weather's (`m t p r c k`).
- **Card.** DraoiHexWorldHydrology's `HydrologyDebugDomain` card is hosted unchanged: presets including the wet and dry years, parameters, readouts. The shared `world`, `clock`, `health` and `viewer` sections are CoWTestbedHost's.
- **Card section** (from the host):
  - Sync/Deferred, step one week, **step one year** (`cow.gamespeed.step days=364`, which pauses after), and a read-only mode row.
  - A Coupled note, "weather: DraoiHexWorldWeather live".
  - A soft warning, not a fail, when the hydrology step plus the weather step exceeds the World Step slack.

### Commands

These come from the host, with the prefix `cow.hydrologytestbed`:
- `world`: `{"action":"load","bundle":"<id>"}`; with no action it returns the bundle status.
- `status`: bundle, mode, step mode, day/week/year/season, `worldReadyMs`, `lastStepMs` against DraoiHexWorldHydrology's budget.
- `capture` (Debug builds).

Registration is all-or-nothing. HydrologyTestbed adds **no commands of its own**. The rest are DraoiHexWorldHydrology's `cow.hydro.*`, GameSpeed's and World Step's.

### Showcase E2E

`Cluiche/Tests/E2E/scenarios/cow/hydrologytestbed/test_hydrology_showcase.py` is standalone, with its own plan entry and not in the default suite. It runs on `coast_range` in Scripted mode, steps with `cow.gamespeed.step` only, and reads state with `cow.hydro.state` / `cow.hydro.basins` and layer exports.

| Beat | Setup | Frames | Comparative checks |
|---|---|---|---|
| Melt pulse | `melt_pulse` | every 2 weeks | the week of the mouth flow peak > the head's; mouth peak < head peak; flooded cells rise above 0 and later return to 0 |
| Wet then dry | `wet_then_dry` | yearly | the lake basin's level in the last wet year > at the end of the dry decade; flowing river cells at the end of the dry decade > 0 and < at the end of the wet years |
| Flash flood | `flash_flood_fords` | weekly | flooded cells at the peak > the week before; the crossing is never `Deep`; flooded cells = 0 in the last week |
| Ice age | `ice_age` | yearly | glacier mass at the end of the cold > at onset; it falls each thaw year; mouth flow in the first warm year > in the last cold year |

Rules (as WeatherTestbed, plus a time target):
- **Seconds, not minutes.** The beats' stepping and exports together take a few seconds, not counting launch. Exports happen only at frames, and long beats step a year at a time.
- Every check compares two numbers from the same run, with no tuned absolute thresholds. A failing check names itself and prints both values.
- Every field stays finite and in range in every frame.
- Outputs are `Cluiche/out/CoW/hydrology_showcase/index.html` (self-contained: per-beat hex maps, flow arrows, small series, check results beside their pictures, captures beside the matching data map) and `summary.json`, which is written even when a check fails.
- Captures come from `cow.hydrologytestbed.capture`, and a capture that fails to write fails the scenario.
- **Watch mode** (`SHOWCASE_WATCH=1`) switches each beat to its layer through `cells.layer.base_by_id` (`hydro.river_flow`, `hydro.surface_water`, `hydro.passability`, `hydro.glacier`) and holds each step.

The report generator is WeatherTestbed's `showcase_report.py`, made generic over beats and layers. It moves to a shared E2E helper, and WeatherTestbed's showcase must still produce its report.

### Instrumentation

Most of it comes from the host:
- Logs on channel `HydrologyTestbed`.
- `hydrologytestbed.world_ready_ms`.
- Step ms against the budget.
- Trace zones on bundle load and stage start.
- A health pass-through of DraoiHexWorldHydrology's reporter.

The module adds an Info log of the mode at start and a Warning when a scenario is refused for a mode mismatch (Feature 4).

## Acceptance Criteria

### Host extraction
1. `HexWorldTestbedHost` holds the pieces in the table, and WeatherTestbed's module keeps only weather-only code.
2. **Regression gate:** after the move, WeatherTestbed's `--layer cow` WeatherTestbed and Scenario tests, its E2E suite (smoke, view, params, scenarios) and its showcase all pass with the same counts and the same check results as before the move.
3. The host has no weather or hydrology names. A test builds a third, fake testbed on it with a fake offer and passes the stage, command and selector tests.

### Stage and presets
4. `dia validate manifest` accepts the stage. The manifest lists the modules above and contains no ecology, succession or save module.
5. Each preset launches: `coast-range` and `dry-interior` run order `["hydro"]` on fixed input, and `coast-range-coupled` runs `["weather","hydro"]` with hydrology reading DraoiHexWorldWeather. `status` reports the mode.
6. At bundle Ready in Scripted mode the default preset applies and the stage pauses at the first week. In Scripted mode health has no Failing cause, and no weather cause.
7. A valid session hint loads that bundle, and an unloadable one falls back to the configured bundle (host tests).
8. Exiting and re-entering gives a clean second visit, with no leaked commands, offers or overlays.

### Live tools
9. The shared view lists exactly the fields in `hydrology_view.json` (plus the weather ones in Coupled), with no hotkey clash logged. The default layer is `hydro.river_flow` with flow arrows on.
10. Step one week advances exactly one week. Step one year advances exactly 52 weeks and pauses. Both are refused with a reason before the world is ready.
11. Sync and Deferred commit identical hydrology fields over 52 weeks in Scripted mode.
12. Every card-section control maps to a registered command, and the section reads only the published stats struct.

### Showcase
13. The showcase runs the four beats on `coast_range` by command stepping only, and every comparative check passes. A failing check names itself and prints both values.
14. The report is one HTML file with no external references, is rewritten on each run, and `summary.json` holds every beat's values and check results.
15. Each beat's key frames include an in-game capture beside the matching data map. A capture that fails to write fails the scenario.
16. WeatherTestbed's showcase still produces its report with the shared generator.

### Smoke
17. An E2E smoke launches `coast-range`, waits for Ready, steps 4 weeks and one year, switches Sync to Deferred and back, and exits with no Error logs.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| AD-002 | Four-tier dependency model | The host is CoW (`Testbeds/Shared/`), extracted now because HydrologyTestbed is the second consumer |
| AD-005 | One stage per testbed | One stage; world and mode are presets |
| PD-012 | Wiring stays in the application | Host, module and card section are CoW |
| PD-015 | Testbeds load and run, never judge | No verdict, check lines or run controls |
| PU boundaries are streams | No cross-PU mutex reads | Card section reads a published stats struct |
| Editor-actions rule | Every action is a command | AC 12 |

## Test Plan

1. **Extraction first**, behaviour-preserving. Move code, run WeatherTestbed's suites before and after, and compare counts and check results.
2. **Then the fake third testbed** on the host.
3. **Then HydrologyTestbed's module** against fakes (bundle loader, world step, offers).
4. **Then the E2E smoke and view on the real stage.**
5. **Then the showcase.**

Iterate with scoped filters, with one full run at the end. The gap audit and the observation scan are the last plan tasks. **Sign-off gates** (held to the end, then one review):
- you play the stage in both modes;
- you watch the showcase in watch mode and review `index.html`.

The host is a code move, so it needs no mockup. The card section's only new control is "Step year" on the WeatherTestbed v5 section layout (signed off 2026-12-05), so no new mockup is needed.

## Open Design Questions

None open. The host shape (composition) and the showcase length (seconds) were settled 2026-12-14; see Resolved Design Decisions 6 and 7.

## Resolved Design Decisions

1. **Extract a shared testbed host** (user, 2026-12-14). *Replaced:* a stand-alone `HydrologyTestbedModule` that would repeat about 1,700 lines of WeatherTestbed glue. *Why:* HydrologyTestbed is the second consumer, and EcologyTestbed and FullWorldTestbed follow.
2. **Mode is a launch preset; relaunch to switch** (2026-12-14). *Replaced:* a panel switch (2026-11-24), then `cow.hydrologytestbed.mode` reloading the world (2026-12-04). *Why:* the modes differ only in order and input, and World Step has no runtime order switch.
3. **No HydrologyTestbed commands of its own** (2026-12-14). *Replaced:* `cow.hydrologytestbed.{mode, year_step, forced_year, cycle}`.
   - Year-step is `cow.gamespeed.step days=364`.
   - Forced years are presets on the hydrology card (DraoiHexWorldHydrology readiness amendment, 2026-12-13).
   - The cycle pin is deferred.
4. **Shared view and the hydrology card** (2026-12-09 / 2026-12-13). *Replaced:* a DiaCellLayers picker, a CellField click inspector and a HydrologyTestbed card with world, time, prechecks, check lines and history. The old `mockups/hydrologytestbed-card.html` is retired.
5. **Bundles, not generation** (PD-015, 2026-12-04; recipe bundles since 2026-12-10). *Replaced:* `hydrology_testbed_worlds.json`, prechecks on world load, the size picker and the verdict-eligible flag.
5a. **A showcase E2E** (2026-12-14, as WeatherTestbed 2026-12-08). It's the human-facing proof, and the GoogleTests stay the verdict.
6. **A composed host, not a base class** (2026-12-14). *Rejected:* a `SimModule` base class, because it forces one lifecycle and one dependency list on every testbed.
7. **The showcase runs in seconds** (user, 2026-12-14). The long beats (`wet_then_dry`, about 570 weeks; `ice_age`, about 1,300 weeks) are stepped in big `cow.gamespeed.step` jumps and exported only at yearly frames. Launching the game adds its own fixed time on top.

## Status

**Status:** `Approved` (2026-12-14, user). Rewritten the same day from the 2026-11-24 design. No code. Plan: stage-and-world.plan.md. Next: implement (see the plan for the build order).
