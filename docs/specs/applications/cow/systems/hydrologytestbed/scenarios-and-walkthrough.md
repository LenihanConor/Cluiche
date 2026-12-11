# Feature Spec: HydrologyTestbed Scenarios & Walkthrough

**Parent:** @docs/specs/applications/cow/systems/hydrologytestbed/hydrologytestbed.md (Feature 4)
**Status:** Approved (2026-11-24)
**Contract it consumes:** @docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (WeatherTestbed Feature 4: `cow.scenario` format, `ScenarioValidator`, `CheckRegistry`, `CheckLineModel`, `ScenarioModule`, the three `cow.scenario.*` commands). **HydrologyTestbed builds none of the shared parts.**
**Depends on:** WeatherTestbed Feature 4 built; HydrologyTestbed Features 1 (stage, module, live series), 2 (checks, `RegisterAll`) and 3 (the run table the scenarios are tested against); DraoiHexWorldHydrology Feature 5 (`cow.hydro.*` commands, layers and overlay) and Feature 6 (presets). Coupled scenarios need DraoiHexWorldWeather Features 1–3 and 8.
**Consumed by:** nobody downstream; EcologyTestbed has its own scenarios on the same shared format.

**Amended 2026-12-04 (tool tiers, PD-015):** The live check-line panel is removed from the card; scenarios and the walkthrough keep setup, watch text and overlay switching, and their checks are evaluated by `SLOW_HydrologyTestbedVerdict`. Live-only cards (amended 2026-12-04, PD-015 live-only cards): the guided scenario section leaves the card. The editor (HexWorldEditor) authors scenario files; a scenario is chosen at launch with `scenario=<id>`, and the Inspector can trigger a scenario's setup commands on a running game. A scenario that needs Coupled mode sets it with its `cow.hydrologytestbed.mode` setup line, as before. The format, validator and checks stay. Audit (amended 2026-12-04, audit): card text here that draws world, clock, health, layer picker or cell inspector reads as the shared sections (`world`, `clock`, `health`, `viewer`); the DraoiHexWorldHydrology card keeps only live pokes and readouts; the climate-cycle pin is deferred. See CoWTestbedHost multi-panel-layout-v2.html.
**Mockup (PD-015):** the guided scenario section lives in [mockups/hydrologytestbed-card.html](mockups/hydrologytestbed-card.html) v3, re-cut to live-only (pending): the section moves out of the card.  

## Summary

HydrologyTestbed's guided scenarios: **one scenario per test (ten) plus the four DraoiHexWorldHydrology presets as guided setups**, the `hydrologytestbed.*` check and overlay registration over the CoW-Shared format, a `vocabulary.json` with its GoogleTest, and the walkthrough text. Scenarios are for **understanding**; Feature 3's plan remains the verdict. (amended 2026-12-04, PD-015): "live check-line" use is removed; scenarios are setup + watch text + overlays, and their `checks` are the set the GoogleTest evaluates. `world` fields name a baked bundle id.

## Goals

1. A scenario does nothing the panel cannot: its setup is a list of command lines through the shared command path.
2. Every shipped scenario loads with no validator Errors, and the vocabulary matches the registered checks and overlays exactly.
3. A scenario's setup lines mean the same as the plan run it mirrors (a test proves it).
4. A check that cannot be evaluated live says why: `Pending` (weeks not yet run), `CoupledOnly` (Scripted mode), or "needs a comparison run".
5. The scenario's `watch` and walkthrough text is **content with a human reviewer**: you review the wording (it is its own plan task).

## Non-Goals

- The format, loader, validator, registry, runner, check-line panel and the three `cow.scenario.*` commands (WeatherTestbed Feature 4). HydrologyTestbed adds **no validator rule**; if one is needed it goes to HexWorldEditor first.
- The checks (Feature 2), the overlays (DraoiHexWorldHydrology Feature 5), the verdict (Feature 3).
- Authoring tools (HexWorldEditor Feature 5).

## Design

### Placement

Feature-local data and registration (AD-002): `Assets/CoW/Stages/HydrologyTestbed/scenarios/` (`*.scenario.json`, `vocabulary.json`), and `HydrologyTestbedScenarioRegistration.h/.cpp` in `Cluiche/CoW/Modules/HydrologyTestbed/` which registers the `hydrologytestbed.*` checks with the shared `CheckRegistry` (Feature 2's `RegisterAll`) and supplies HydrologyTestbed's overlay vocabulary, `IWorldIds` (`hydrology_testbed_worlds.json` ids, World Generation presets, `.wld.json` files) and the command catalogue. `HydrologyTestbedModule` declares its own `ScenarioModule` instance (stage-scoped, as WeatherTestbed and EcologyTestbed do).

### Live checks over the series

The shared runner evaluates a scenario's checks after each applied week. WeatherTestbed fed `IWeatherTrace` from a 65-week field ring; **HydrologyTestbed's checks read Feature 2's per-week series** (`HydrologyTestbedSeries`, built by the module's `SummariseWeek` after every week and never dropped within a run), so the live lines and Feature 3's headless lines read the same numbers. Requirements decide the state: unmet weeks → `Pending` with `needs weeks 0..572, have 60`; a Coupled check in Scripted mode → `CoupledOnly`; a check needing a comparison run (`t10.ranges_identical`, `t10.goldens_match`) → shown as "headless only: run `cow.hydrologytestbed.run`" (the shared `needsComparison` flag). The scenario `Ready → Running` flow, pause-on-run, `SetupFailed`, and overlay restore follow WeatherTestbed Feature 4 unchanged (overlay restore uses the stage defaults: base layer `hydro.river_flow`, flow arrows on). (amended 2026-12-04, PD-015): the live evaluation is removed (no check lines); `HydrologyTestbedSeries` stays for the card's readouts and history. The checks are evaluated by the GoogleTest over the same series shape.

### Scenario format

As WeatherTestbed: envelope `{"format":"cow.scenario","version":1}`, `id` equals the file name, `world`, `setup` (command lines), `watch`, `checks`, optional `walkthrough`. HydrologyTestbed sets `mode` (optional shared key reserved for EcologyTestbed) to nothing; the **mode is chosen by the setup lines** (`cow.hydrologytestbed.mode mode=coupled`).

```json
{ "format": "cow.scenario", "version": 1,
  "id": "hydrology_testbed_t1_floods_travel", "world": "weather_testbed_coast_range",
  "setup":   [ "cow.hydrologytestbed.mode mode=scripted", "cow.hydro.preset name=melt_pulse" ],
  "watch":   "A heavy mountain snowpack melts over a few weeks. The flood leaves the head early and reaches the mouth later, smaller and wider.",
  "checks":  [ "hydrologytestbed.t1.flood_not_early", "hydrologytestbed.t1.attenuation", "hydrologytestbed.t1.flood_appears_and_clears", "hydrologytestbed.t1.sea_balance" ],
  "walkthrough": [
      { "overlays": ["hydro.river_flow"], "text": "Find the head of the longest river and its mouth.", "check": "hydrologytestbed.t1.flood_not_early" },
      { "overlays": ["hydro.flooded"],    "text": "Step weeks and watch the flood move down the river.", "check": "hydrologytestbed.t1.flood_appears_and_clears" } ] }
```

### The scenarios

All use `weather_testbed_coast_range` unless noted; default magnitudes are shown as the **informational** lines they already are (not repeated here).

| Scenario id | Test | Setup | Checks (prefix `hydrologytestbed.`) |
|---|---|---|---|
| `hydrology_testbed_t1_floods_travel` | 1 | `cow.hydro.preset name=melt_pulse` | `t1.flood_not_early`, `t1.attenuation`, `t1.flood_appears_and_clears`, `t1.sea_balance`, `t1.lag_weeks` |
| `hydrology_testbed_t2_rivers_shrink` | 2 | Scripted: a normal year then `cow.hydrologytestbed.forced_year kind=dry` (rain 0.2×) then a rain year | `t2.dry_year_falls`, `t2.recovers_with_rain`, `t2.flow_survives`, `t2.surviving_fraction` |
| `hydrology_testbed_t2_dry_decade` (`weather_testbed_dry_interior`) | 2 | `cow.hydro.preset name=wet_then_dry` | `t2.low_flow_counter_climbs` |
| `hydrology_testbed_t2_frozen_weeks` | 2 | the cold-winter setup (the plan's H6) | `t2.frozen_weeks_neutral` |
| `hydrology_testbed_t3_lakes_breathe` | 3 | `cow.hydro.preset name=wet_then_dry` | `t3.*` (5 hard, 2 default) |
| `hydrology_testbed_t4_ice_age` | 4 | `cow.hydro.preset name=ice_age` | `t4.*` (7 hard, 3 default) |
| `hydrology_testbed_t5_water_balances` | 5 | `cow.hydro.preset name=<each>` (four variants as walkthrough steps) | `t5.weekly_balance`, `t5.cumulative_balance` |
| `hydrology_testbed_t6_nothing_cut_off` (`weather_testbed_dry_interior`) | 6 | the `ReachCycleScript` setup (headless is the verdict; live runs the same script) | `t6.no_protected_deep`, `t6.validator_unchanged`, `t6.lakes_only_safe` |
| `hydrology_testbed_t7_flash_flood` | 7 | `cow.hydro.preset name=flash_flood_fords` | `t7.*` (4) |
| `hydrology_testbed_t8_weather_drives_water` | 8 (Coupled) | `cow.hydrologytestbed.mode mode=coupled`, `cow.hydrologytestbed.cycle cycle=oscillation_4y action=run`, `cow.weather.load_preset name=spring_melt` | `t8.*` (3, `CoupledOnly` in Scripted) |
| `hydrology_testbed_t9_a3_counters` | 9 | `cow.hydro.preset name=wet_then_dry` (the counters' sources) | `t9.*` (5) |
| `hydrology_testbed_t10_determinism` | 10 | `cow.hydro.preset name=melt_pulse` | `t10.ranges_identical`, `t10.goldens_match` (headless only live) |
| `hydrology_testbed_p_melt_pulse`, `hydrology_testbed_p_wet_then_dry`, `hydrology_testbed_p_ice_age`, `hydrology_testbed_p_flash_flood_fords` | the four presets | `cow.hydro.preset name=<preset>` | the matching test's checks |

Fourteen files. `hydrology_testbed_t8_weather_drives_water` and the Coupled steps load and validate now but their checks show `CoupledOnly` until DraoiHexWorldWeather exists (the file is valid either way). `<chosen>` values (the crossing, the long river) are resolved by Feature 2's `HydrologyTestbedWorldInfo` at run time and shown in the panel.

Each has a `watch` text (one to three sentences) and a walkthrough of two to four steps (overlays from the vocabulary, text, optional pinned check). `vocabulary.json` (`cow.scenario_vocabulary` v1) lists the checks, the overlays and layers a walkthrough may use (the eight `hydro.*` layers, `hydro.river_state`, `hydro.basins`, `hydro.flow_dir`, flow arrows) and `modes` empty. A GoogleTest fails when a registered check or overlay is missing from the vocabulary, or the vocabulary names one that is not registered.

**Agreement with the plan.** For each scenario with a matching plan run in Feature 3's table (T1 → H1, T2 → H2/H3/H4/H6, T3 → H4, T4 → H5, T7 → H7, T9 → H4/H5, T10 → D runs, the presets), a test asserts the scenario's setup lines parse to the same typed `HydrologyCommand`s the plan applies.

### Instrumentation

Uses the shared `SCN` channel and `scn.check_eval_ms`; HydrologyTestbed adds an Info log of scenario counts at stage start and a Warning when a scenario's world fails a precheck for one of its checks (the line shows `InvalidWorld`).

## Public API

New: `HydrologyTestbedScenarioRegistration.h/.cpp`; the 14 scenario files and `vocabulary.json`; HydrologyTestbed's `IWorldIds` and command-catalogue providers. No new command names (the shared three, `cow.scenario.list|run|walk`). Edited: `HydrologyTestbedModule` (hosts the `ScenarioModule`), vcxproj.

## Acceptance Criteria

### Loading and vocabulary
1. The fourteen shipped scenarios all load with **no Errors** through the shared loader and validator, against HydrologyTestbed's command catalogue and vocabulary.
2. The vocabulary sync test passes: every registered `hydrologytestbed.*` check and every overlay appears in `vocabulary.json`, and every vocabulary entry is registered.
3. Every walkthrough step's `check` is among its scenario's own `checks`, and every overlay id exists in the vocabulary.
4. A scenario naming an unregistered check, an unknown preset or an unknown world is rejected by the validator with the file and line, and the others still load.

### Live checks
5. Over the same weeks, every single-run check evaluated through a scenario gives the same state and the same `measured` (bit-identical) as Feature 3's headless series (live equals headless).
6. A check whose weeks have not run is `Pending` with the reason; in Scripted mode a Coupled check is `CoupledOnly` and never `Pending`; a comparison-run check shows "headless only".
7. Per-week live evaluation of all scenario checks over a 5,200-week series stays within the reported budget (measured, reported; `scn.check_eval_ms` exists).

### Agreement
8. For each scenario with a matching plan run, its setup lines parse to the same typed commands as the plan's (criterion above names the table).
9. A forced-dry scenario's `cow.hydrologytestbed.forced_year` setup produces the same rain schedule as plan run H2 (the `ScaledWaterInput` scale and week count are equal).

### Runner and walkthrough (on the real stage)
10. `cow.scenario.run id=hydrology_testbed_t7_flash_flood` pauses, loads the world (reusing the current one when it matches), applies `flash_flood_fords`, shows the watch text, and enters `Running` on the first resumed tick.
11. A setup line that errors stops the scenario in `SetupFailed` naming the line and error; lines before it have taken effect.
12. `cow.scenario.walk next/prev` moves through steps and clamps; each step turns on exactly its overlays, shows its text and pins its check.
13. Leaving a scenario restores the stage default overlays.

### Smoke
14. A DiaAutomation scenario enters the stage, runs `hydrology_testbed_t7_flash_flood`, steps through the 22 weeks, and reads the live lines: `t7.flood_occurs`, `t7.crossing_never_deep`, `t7.crossing_reached` and `t7.floods_clear` are `Pass` or `Fail` (never `Pending`) at week 22. (amended 2026-12-04, PD-015): REMOVED (no live lines to read).

## Files Touched

New: the placement files; tests `Tests/GoogleTests/CoW/HydrologyTestbed/{TestS26Scenarios,TestS26Vocabulary,TestS26ScenarioAgreement}.cpp`. Edited: `CoW.vcxproj(.filters)`, `GoogleTests.vcxproj(.filters)`, `HydrologyTestbedModule`. **Spec edits on approval:** the system spec's Scenarios section (14 scenarios; series-based live checks). No Dia or Draoi files.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| AD-002 | Four-tier dependency model | Format, validator, registry and panel reused from CoW-Shared; scenarios and vocabulary feature-local |
| AD-001 | Ask permission before Dia edits | None. If WeatherTestbed Feature 4's `SimQueryHost::Execute` question is resolved with a Dia change, HydrologyTestbed inherits that decision |
| HexWorldEditor VS-004 | One rule set, the shared validator | No rule is added here |
| Editor-actions rule | Every tool action is a command | Setup runs through the command path |
| GDD AD-02 | Two modes, one stage | Mode is set by a setup line (`cow.hydrologytestbed.mode`) |

## Test Plan

Pure parts first: load and validate all fourteen files, vocabulary sync, setup-agreement tests (no engine). Then the live-equals-headless test through the real hydrology module on hand-built terrain, then one DiaAutomation smoke. TDD order: scenario loading, vocabulary sync, agreement, live equality, smoke. Scoped `--filter` while iterating, one full `--shards >= 2` run at the end. No mutation checks. Gap audit and edge pass is the last plan task. **Observation scan** at verify. One screenshot per walkthrough as a taste check.

## Open Design Questions

1. **Scenarios whose verdict is headless** (`hydrology_testbed_t6_nothing_cut_off`, `hydrology_testbed_t10_determinism`) show mostly "headless only" lines live, because R-Reach is 5,200 weeks and determinism needs comparison runs. They exist for the setup, the watch text and the agreement test. If that is too hollow, drop them and keep only the headless entries; say so. (amended 2026-12-04, PD-015): moot, nothing is shown live as "headless only".
2. **Coupled scenarios ship before DraoiHexWorldWeather can run them.** They validate and show `CoupledOnly`. If you would rather not ship files you cannot use, delay `hydrology_testbed_t8_weather_drives_water` until DraoiHexWorldWeather is built.
3. **Fourteen scenarios is a content task.** The wording is what a person reads, so authoring is its own plan task with your review (WeatherTestbed Feature 4's note).

## Status

**Status:** `Approved` (2026-11-24). No plan. Blocked on WeatherTestbed Feature 4 being built.

## Tool-tier amendment (2026-12-04, PD-015)

Each item supersedes contradicting text above. Same change as WeatherTestbed's `scenarios-and-walkthrough.md` amendment.

1. **Kept:** the 14 scenario files, `vocabulary.json`, the `hydrologytestbed.*` overlay registration, setup commands and watch text, walkthrough overlay/text steps, the `cow.scenario.*` commands.
2. **Dropped from the card:** live check lines, pinned checks, `Pending`/`HeadlessOnly`/`CoupledOnly` display. Watch text that says "read the check line" or names `cow.hydrologytestbed.run` needs rewriting to point at the overlays and the GoogleTest.
3. The scenario/test agreement tests stay: the GoogleTest evaluates the same scenario setup, so test and scenario cannot drift.

### Open Design Questions (amendment)

A. List the scenarios whose watch text names a check line or `cow.hydrologytestbed.run`; rewrite them when the scenario files are next touched.
