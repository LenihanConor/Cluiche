# Feature Spec: WeatherTestbed Scenarios & Walkthrough (CoW-Shared)

**Parent:** @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.md (Feature 4; see its "Scenarios and walkthrough (CoW-Shared)" section, which this spec details)
**Status:** Done (2026-12-11), with open findings below.
**Consolidated 2026-12-14.** Every amendment up to this date (gap pass 2026-11-16, DraoiHexWorldHydrology 2026-11-17, world-sim review 2026-11-18, tool tiers PD-015 2026-12-04 including live-only cards and the audit, scenario-world decision 2026-12-11, shared-view fit check 2026-12-09) is folded into the body. Superseded designs are listed under Resolved Design Decisions with the reason. Earlier text is in git history.
**Contract it implements:** `Validate`'s rule table in @docs/specs/applications/cow/systems/hexworldeditor/scenario-editor.md (HexWorldEditor Feature 5).
**Depends on:** WeatherTestbed Feature 1 (stage, bundle load), Feature 2 (the registered checks), Feature 3 (the run table the scenarios agree with); DraoiHexWorldWeather commands and presets; DraoiHexWorldView and DiaCellLayers (layers and overlays); `SimQueryHost` (including the additive `Execute`).
**Consumed by:** EcologyTestbed Feature 3 and HydrologyTestbed (reuse the CoW-Shared half), HexWorldEditor Feature 5 (wants the same validator).

## Summary

The guided-scenario system, built first for WeatherTestbed and shared with the other testbeds. A scenario is a file: a world bundle id, a list of setup command lines, a short watch text, the checks it stands for and an optional walkthrough. The shared part is the format, command-line grammar, loader and library, validator, vocabulary, scenario runner, the three `cow.scenario.*` commands and the headless setup mapping. The WeatherTestbed part is the host that wires them to the stage, the fourteen scenario files and their vocabulary.

Scenarios are for **understanding**. They show nothing about pass or fail. The verdict is the `SLOW_` GoogleTest over the shared runner (Feature 3), and a scenario's `checks` list is the data it evaluates, so the two cannot drift.

## Goals

1. A scenario does nothing the console cannot: its setup lines run through the same sim-hosted dispatch the debug server uses.
2. One validator decides what is valid, with the same rules whether the stage loader or the HexWorldEditor calls it.
3. Loading a folder of scenarios never fails as a whole because one file is bad.
4. EcologyTestbed and HydrologyTestbed reuse the shared half with no WeatherTestbed knowledge.
5. The same setup lines can be read headlessly, so the GoogleTest and the scenario cannot disagree.

## Non-Goals

- Authoring scenarios (HexWorldEditor Feature 5).
- The verdict, report and baseline (Feature 3), the checks (Feature 2), the layers and overlays (DraoiHexWorldView).
- Check lines or any pass/fail display in the game (see Resolved Design Decisions).
- A scripting language: setup is a flat list of command lines.

## Design

### Reusable contract (CoW-Shared)

Code is in `Cluiche/CoW/Shared/Scenarios/`, plain classes over interfaces, no modules.

**File format.** Envelope `{"format":"cow.scenario","version":1}`, extension `.scenario.json`.

```json
{ "format": "cow.scenario", "version": 1,
  "id": "weather_testbed_t2_rain_shadow", "world": "coast_range",
  "setup":   [ "cow.weather.load_preset name=rain_shadow" ],
  "watch":   "The range blocks the prevailing wind. Rain falls on the windward slope and the leeward side stays dry.",
  "checks":  [ "weather_testbed.t2.shadow_present", "weather_testbed.t2.windward_gt_leeward", "weather_testbed.t2.shadow_repeatable" ],
  "walkthrough": [
      { "overlays": ["wind"],            "text": "Find the prevailing wind and the range across it." },
      { "overlays": ["precipitation"],   "text": "Compare the two sides of the range.", "check": "weather_testbed.t2.windward_gt_leeward" } ] }
```

`id` must equal the file name without `.scenario.json`. `world` is a world bundle id. `mode` (EcologyTestbed) and `walkthrough` are optional. Unknown keys are invalid (the repo-wide strict rule). A walkthrough step's `check` must be one of the scenario's own `checks`; it is kept for that validator rule and is not shown anywhere.

**Command lines.** A setup entry is a command name, then arguments as `key=value` or positional values, values with spaces in double quotes. `ParseCommandLine(const char*, CommandLine&, ParseError&)` tokenises it (a malformed line gives the byte offset) and `RenderCommandLine` renders it back; the two are inverses for every canonical line. Positional values bind to the command's declared argument order from the catalogue. The tokenised line becomes the JSON-object argument the sim-hosted command takes. DraoiHexWorldWeather's consolidated commands take a named `action`: `cow.weather.force action=storm cell=412 intensity=1.0 weeks=3`.

**Validator.** `Validate(const Json::Value& scenario, const ValidateContext&)` is pure, never throws and gives the same findings in the same order. The context carries the file stem, the ids already accepted from the same folder, and optional `ICommandCatalogue`, `IScenarioVocabulary` and `IWorldIds`. It implements the HexWorldEditor rule table: envelope and `id`; `id` equals file name and is unique in the folder; `mode`; `world`; setup command unknown, argument name, missing required, type, range, enum value, too many positional, command missing from this stage's export; check not in vocabulary; duplicate check; no checks; walkthrough overlay not in vocabulary; walkthrough `check` not among the scenario's own `checks`; empty `watch`. Each finding has a rule id, severity and JSON path. A missing catalogue, vocabulary or world list skips the rules that need it with one Warning each. This feature adds no rule beyond the table; a new one goes to HexWorldEditor first.

Known limits. (1) The command catalogue cannot express "required when `action` is X", so a missing `cell` for `action=storm` is caught by the command handler at run time, not by the validator; closing that needs a `requiredWhen` field in the DiaValueSchema catalogue (a Dia change, not proposed here). (2) A finding's `line` is the 1-based setup entry index for setup rules and 0 elsewhere; there is no JSON line map, so other findings carry the JSON path only.

**Catalogue.** `ICommandCatalogue` gives, per command, each argument's name, type, range, enum values and whether it is required. `SimHostCatalogue` builds it from the REAL command export: the help each registered sim-hosted name carries, read through `SimQueryHost::GetHelp`. Build one per validation pass.

**Vocabulary.** `vocabulary.json` (`cow.scenario_vocabulary` v1) lists the checks, the overlays and layers a walkthrough may use (each with a `kind` and a `target` on the shared view) and the `modes` array. A GoogleTest fails when it and the registered checks or the shared view's layers disagree, in either direction.

**Check registry.** Scenarios use `Draoi::HexWorld::SimRunner::CheckRegistry` (`Add`, `Find`, `At`, `Count`), the same registry the headless runner uses. The stage fills it (WeatherTestbed: `WeatherTestbedWeatherChecks::RegisterAll`), and the loader rejects a scenario naming a check the registry does not hold. A null registry skips that rule. Another testbed registers its own checks into the same type.

**Loader and library.** `LoadScenarioFolder` loads every `*.scenario.json`, validates each, and returns the valid ones plus findings. A file that fails (bad JSON or any Error) is rejected with its findings and the others still load; Warnings load with the finding kept. `ScenarioLibrary` holds the loaded set, loads at stage start and on `cow.scenario.list {"reload":true}`, logs counts and rejections on channel `SCN`, and is Degraded when any file was rejected.

**Runner.** `ScenarioRunner` is a state machine on SimPU: `Idle -> LoadingWorld -> SettingUp -> Ready -> Running`, plus the terminal `SetupFailed`. It reaches the stage only through interfaces: `IWorldSource`, `IScenarioCommandSink`, `IClockControl` and `IViewControl`.

1. `Start` stops any running scenario, **pauses** the clock (so the watch text can be read; the user resumes), and requests the world unless it is already the current ready world, which keeps its spin-up.
2. When the world is ready it runs each setup line **in order** through the sink. The first line that fails stops the scenario in `SetupFailed` with the line number, command and error; the lines before it have taken effect. A `<chosen>` placeholder in a line is replaced by a resolver the stage supplies; with no resolver the line fails.
3. It shows `watch`, enters `Ready`, and on the first tick with the clock running enters `Running`.
4. Running another scenario, a world change or stage exit stops the current one and restores the shared view's defaults if a step had changed it.

`LiveCommandSink` runs a line through `SimQueryHost::Execute(name, args, result)`, which returns `SimReplyStatus` (`Ok`, `UnknownName`, `HandlerFailed`). It is an additive Dia change approved by the user under AD-001 (2026-12-11). A reply with `success:false` is a refusal carrying its `error`; an unknown name, a throwing handler and a missing executor are refusals too; a reply with no `success` member (a query) is accepted.

**Headless setup.** `MapSetupLine` maps one setup line to the typed `SimRunner` setup step a plan run carries (apply preset, set parameter, storm forcing). A line with no typed step is reported unsupported, naming the command. The SLOW_ GoogleTest and the agreement test read scenarios through it.

**Walkthrough.** A scenario's `walkthrough` is an ordered step list. Showing a step switches the named layer on (`ShowLayer`) or the named overlay on or off (`SetOverlay`) on the shared view, per the vocabulary's `kind`, and shows the text. `cow.scenario.walk {"action":"next"|"prev"}` moves through the steps, clamped at the ends (no wrap); it is refused with a reason when no scenario is running or it has no walkthrough. Leaving the scenario restores the stage's default layer and overlays (`RestoreDefaults`), not an earlier state, because no overlay-query command exists.

**Commands (3 names, all-or-nothing, shared by every testbed).** Sim-hosted with mandatory help, category `scenario`, registered as one list through `SimCommandSet`; a forced failure leaves no names behind. Each stage owns its own instance.

- `cow.scenario.list` (query): `{"reload":false}`; ids with world, mode, check count, and the findings for any rejected file.
- `cow.scenario.run` (command): `{"id":"<id>"}` or `{"action":"stop"}`.
- `cow.scenario.walk` (command): `{"action":"next"|"prev"}`.

Invalid arguments return an error naming the field and change nothing.

**Instrumentation.** Channel `SCN`: Info on load counts, run start and state changes; Warning on a missing vocabulary or catalogue; Error on a setup failure and a rejected registration. `DIA_TRACE_ZONE` around library load and host start. Health: the host is an `IHealthReporter` and is Degraded when a file was rejected or the vocabulary failed to load.

### WeatherTestbed content

**`WeatherScenarioHost`** (`Cluiche/CoW/Testbeds/WeatherTestbed/`, owner `WeatherTestbedModule`) is the stage's host. It loads the vocabulary and the scenario folder, waits until `cow.weather.params` is registered (up to 600 Sim frames) so it validates against the real export, registers the three names, ticks the runner each Sim frame, and reports health. The stage supplies the seams: world load, game-speed pause, the shared view, `SimQueryHost::Execute`, the world bundle ids, and the `<chosen>` resolver (the storm cell chosen by the runner's rule, Feature 3). Data: `Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios/` (`*.scenario.json`, `vocabulary.json`).

**The fourteen scenarios.** Checks are Feature 2's ids with the `weather_testbed.` prefix. Worlds are `coast_range` unless noted. Setup lines use the DraoiHexWorldWeather consolidated commands. Each scenario has a one-to-three-sentence `watch` and a one-to-three-step walkthrough (wording signed off by the user 2026-12-11).

| Scenario id | Source | Setup | Checks |
|---|---|---|---|
| `weather_testbed_t1_coastal_rain` | Test 1 | none | `t1.*` (5) |
| `weather_testbed_t2_rain_shadow` | Test 2 | `cow.weather.load_preset name=rain_shadow` | `t2.shadow_present`, `t2.windward_gt_leeward`, `t2.shadow_repeatable` |
| `weather_testbed_t3_storm_movement` | Test 3 | `cow.weather.influence action=add kind=storm strength=1 weeks=1 centre=<chosen> radius=3` | `t3.*` (5) |
| `weather_testbed_t4_seasons` | Test 4 | none | `t4.*` (5) |
| `weather_testbed_t5_spring_flood` | Test 5 | none (natural 65 weeks) | `t5.*` (4) |
| `weather_testbed_t6_droughts` (`dry_interior`) | Test 6 | `cow.weather.load_preset name=drought` | `t6.*` (3) |
| `weather_testbed_t7_variability` (`dry_interior`) | Test 7 | none | `t7.*` (2) |
| `weather_testbed_t8_boundary` | Test 8 | `cow.weather.params action=set key=boundary.edge_inflow value=0` | `t8.*` (3) |
| `weather_testbed_t9_determinism` | Test 9 | none | `t9.determinism` |
| `weather_testbed_p_coastal_storm`, `_p_rain_shadow`, `_p_winter_snow`, `_p_spring_melt`, `_p_drought` (`dry_interior`) | the five presets | `cow.weather.load_preset name=<preset>` | the checks of the matching test (5, 3, 2, 2, 3) |

Notes on the rows. The storm in t3 is the real storm path, the same as run R4: the scenario and R4 agree on the storm cell and the one-week hold, not on intensity (the scenario drops a live storm at intensity 1; R4 holds pressure at 0.2). The t5 lowland measure is `waterToGround`; the downstream flood belongs to HydrologyTestbed, and the id keeps its GDD number. Checks that compare two runs (`t2.shadow_repeatable`, `t8.*`, `t9.determinism`) are evaluated only by the GoogleTest; the t8 and t9 watch texts say so. `p_drought`, `t6` and `t7` run on `dry_interior` because a drought needs land that can dry out. Only the t2 walkthrough names a `check` (on its second step).

**Agreement with the plan runs.** A test asserts each scenario's setup lines map (through `MapSetupLine`) to the same typed steps as the matching plan run: T2 to R5a, T6 to R6, T8 to R3 identical; T3 to R4 on the cell and the hold only; every other scenario maps.

## Resolved Design Decisions

Each entry: what replaced what, when, and why.

1. **Live check-line panel (`CheckLineModel`) replaced by nothing in the game (2026-12-04, PD-015).** The first design put a panel card on the testbed showing each check as Pass, Fail, MagnitudeMiss, Pending, InvalidWorld or HeadlessOnly. Tool tiers moved verdicts out of the stage: a pass/fail in the game duplicated the GoogleTest and could drift from it, and cards became live-only. Now the scenario's `checks` list is the data the `SLOW_` GoogleTest evaluates. `CheckLineModel` was never built.
2. **Pinned check per walkthrough step removed (2026-12-04).** It pinned a check line at the top of the panel. With no panel there is nothing to pin. The step's optional `check` field stays only so the validator can enforce that it names one of the scenario's own checks.
3. **`Pending` and `HeadlessOnly` display removed (2026-12-04).** These states reported why a check could not be shown live (not enough weeks, or it needs two runs). With no live evaluation the states have no meaning. Two-run checks are simply evaluated by the GoogleTest, and the watch text for those scenarios says so.
4. **65-week live trace ring (`LiveTraceRing`) not built (decided 2026-11-16, superseded 2026-12-04).** A full-precision ring of the nine weather fields would have made live checks bit-equal to the headless run. Dropping live checks removed the reason for it and its memory cost (about 7 MB at Small, 16 MB at Large). The GoogleTest records its own `RecordedTrace`.
5. **Guided scenario section on the card removed (2026-12-04, PD-015 live-only cards).** The section had its own mockup (`weathertestbed-card.html` v3). The card is now DraoiHexWorldWeather's live pokes and readouts only. A scenario is run with `cow.scenario.run`, and the walkthrough is stepped with `cow.scenario.walk`. Authoring moved to the editor.
6. **Card-specific overlay toggles replaced by the shared DraoiHexWorldView (2026-12-04 audit, 2026-12-09 shared-view fit check).** Walkthrough steps used to call WeatherTestbed's own layer and overlay commands. They now drive the shared view through `IViewControl`, so a step uses the same layers and overlays any stage hosting the view has, and the vocabulary's targets are checked against `weather_view.json`. Leaving a scenario restores the stage defaults.
7. **`headlessOnly` renamed `needsComparison` (gap pass 2026-11-16).** Feature 2's `CheckRequirements.needsComparison` marks checks that need two runs. It only drove the removed live display (see 3); the flag stays in Feature 2 for the GoogleTest.
8. **Own `CheckRegistry` class in CoW-Shared replaced by the Draoi one (2026-12-06 re-plan).** The original design had a CoW-Shared registry with `Register`/`Find`/`ListIds`. The headless runner needed a registry in `DraoiHexWorldSimRunner`, so scenarios and the runner share that one (`Add`/`Find`/`At`). No second registry was built.
9. **Local command dispatch: the fallback was not used (2026-12-11).** The runner's guarantee needs the same dispatch the debug server uses. `SimQueryHost` had no in-process execute, so the user approved an additive `Execute` (AD-001). Calling the module methods directly would have broken the guarantee.
10. **Overlay restore to "an earlier state" replaced by stage defaults (gap pass 2026-11-16).** No overlay-query command exists, so the runner restores the default layer and overlays.
11. **Scenario worlds: `coast_range` for all replaced by per-scenario choice (2026-12-11).** A drought needs land that can dry out, so `p_drought`, `t6` and `t7` run on `dry_interior`. Worlds are baked bundle ids (PD-015), not generated at run time.
12. **t3 setup: scripted force replaced by the real storm path (2026-12-11).** The same influence command the card and run R4 use, so there is one storm path.
13. **`ground_water` overlay replaced by `water_to_ground` (2026-11-17).** DraoiHexWorldWeather has no ground water after the DraoiHexWorldHydrology split.
14. **Command shapes from the world-sim review (2026-11-18)** (`cow.weather.params action=set|reload`, `CellSelectorSet` conditions for any cell selector, a generated `WeatherUpdated` message) change no scenario format; no scenario needs them yet.

## Public API

`CoW::Scenarios`: `Scenario`/`ParseScenario`; `CommandLine`, `ParseCommandLine`, `RenderCommandLine`; `ICommandCatalogue`, `SimHostCatalogue`; `Validate`, `ValidateContext`, `IScenarioVocabulary`, `IWorldIds`; `ScenarioVocabulary`; `LoadScenarioFolder`, `IFolderSource`, `ScenarioLibrary`; `ScenarioRunner` with `IWorldSource`, `IScenarioCommandSink`, `IClockControl`, `IViewControl`, `IWalkTargets`; `LiveCommandSink`; `MapSetupLine`; `ScenarioCommandList`. `CoW::WeatherScenarioHost` (WeatherTestbed). New messages: none.

## Acceptance Criteria

Status of each is its real state on 2026-12-14.

### Command lines and validator
1. `ParseCommandLine` handles named, positional and quoted arguments, `RenderCommandLine` round-trips every canonical line, and a malformed line returns a `ParseError` with the offset. Met (`TestCommandLine`).
2. `Validate` produces every rule in the HexWorldEditor table with the right severity and JSON path, one test per rule, plus missing-catalogue and missing-vocabulary degradation (one Warning each). Met (`TestScenarioValidator`, 22 tests). Not met: findings carry a line number only for setup entries; there is no JSON line map (finding S-1 below).
3. The validator never throws, accepts a valid scenario with no findings, and gives the same findings in the same order. Met.
4. A missing `cell` for `action=storm` is not a validator finding and is caught by the command handler at run time with a clear error. Met.

### Loader and registry
5. A folder with one bad file loads the others, reports the bad one, and sets Degraded; Warnings load with their findings. Met (`TestScenarioLoader`).
6. The loader rejects a scenario naming an unregistered check. Met. (A duplicate check id is rejected by `CheckRegistry::Add`, tested with the runner.)
7. The fourteen shipped scenarios load with no Errors against the real command export, and the vocabulary sync passes both ways. Met (`TestScenarioVocabulary`, real export 14 loaded and 0 rejected, stage E2E).

### Runner and walkthrough
8. `cow.scenario.run` pauses the clock, loads the world (reusing the current ready world when it matches), runs the setup lines in order, shows the watch text, and enters `Running` on the first resumed tick. Met (`TestScenarioRunner`).
9. A setup line that errors stops the scenario in `SetupFailed` naming the line, command and error; the lines before it have taken effect. Met (`TestScenarioRunner`, `TestLiveCommandSink`).
10. Running another scenario, changing world or leaving the stage stops the current one and restores the default layer and overlays. Met.
11. `cow.scenario.walk next/prev` moves through steps and clamps at both ends, each step shows exactly its layer or overlays and its text, and it is refused with a reason when idle or when the scenario has no walkthrough. Met.
12. A walkthrough step's `check` that is not in the scenario's `checks` is a validator Error. Met.

### Commands
13. The three names register with non-empty help; a forced failure leaves no names behind. Met (`TestScenarioCommands`). Not met: no test registers a second testbed's instance beside WeatherTestbed's; EcologyTestbed has not been built (finding S-3).
14. Invalid arguments (unknown id, action, `walk` with no scenario) return an error naming the field and change nothing. Met.

### Agreement and stage
15. Each scenario with a matching plan run maps to the same typed steps as that run. Met (`TestScenarioSetupMapping`), with T3 agreeing on the cell and the hold only.
16. Stage E2E: the stage loads 14 scenarios with 0 rejected, lists them, runs one through the real handlers, steps the walkthrough and stops it. Met (`Cluiche/Tests/E2E/scenarios/cow/weathertestbed/test_weather_scenarios.py`; host unit tests in `TestWeatherScenarioHost`).

Removed with the live check lines (see Resolved Design Decisions 1 to 4): the ring tests, "live equals headless", `Pending`/`HeadlessOnly` states, the per-week evaluation budget and the live smoke scenario.

## Files Touched

Shared: `Cluiche/CoW/Shared/Scenarios/` (Scenario, CommandLine, Catalogue, SimHostCatalogue, ScenarioValidator, ScenarioVocabulary, ScenarioLoader, ScenarioRunner, LiveCommandSink, HeadlessSetup, ScenarioCommandList). Stage: `Cluiche/CoW/Testbeds/WeatherTestbed/WeatherScenarioHost.*` and its wiring in `WeatherTestbedModule`. Data: the fourteen scenario files and `vocabulary.json`. Tests: `Cluiche/CoW/Tests/Scenarios/` (Catalogue, CommandLine, LiveCommandSink, ScenarioCommands, ScenarioLoader, ScenarioRunner, ScenarioSetupMapping, ScenarioValidator, ScenarioVocabulary, WeatherScenarioHost) and the E2E above. Dia: additive `SimQueryHost::Execute` and `SimReplyStatus` (AD-001, user-approved 2026-12-11).

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| AD-002 | Four-tier dependency model | Format, loader, validator, runner and commands are CoW-Shared (a second consumer exists by design); the fourteen scenarios, vocabulary and host are WeatherTestbed-local |
| AD-001 | Ask permission before Dia edits | `SimQueryHost::Execute` was approved by the user before it was built |
| PD-004 | No STL in public APIs | Accepted deviation: the shared scenario code uses `std::string` and `std::vector` (finding S-2) |
| PD-015 | Tool tiers | No verdict or check display in the game; the verdict is the `SLOW_` GoogleTest; worlds are loaded bundles |
| Editor-actions rule | Every tool action is a command | Setup runs through the sim-hosted command path; the walkthrough and run are the three commands |
| HexWorldEditor VS-004 | One rule set, the shared validator | The validator is the single implementation; no rule is added here |
| PU boundaries are streams | No cross-PU mutex reads | Scenario state is read and changed on SimPU only |

## Test Plan

Pure parts first (command-line grammar, validator rule table, loader, vocabulary), then the runner against fakes for the world, sink, clock and view, then the host over a real `SimQueryHost` and the real weather commands, then one stage E2E. The `SLOW_` verdict test lives in Feature 3.

## Status

**Done (2026-12-11).** Plan: [scenarios-and-walkthrough.plan.md](scenarios-and-walkthrough.plan.md). The wording review of the scenario files was signed off 2026-12-11. All 14 scenarios validate against the real command export with 0 rejected.

Open findings, each with an owner:

- **S-1: validator line numbers and location.** Findings have no JSON line number beyond the setup entry index, and the validator lives in `Cluiche/CoW/Shared/Scenarios/`, not the planned `CoWWorldAssetsCore` project. HexWorldEditor does not call it yet. Owner: HexWorldEditor Feature 5 (adds a line map and moves the file when it needs it).
- **S-2: STL in shared public headers (PD-004).** Accepted and dropped 2026-12-14 (not worth a row).
- **S-3: second consumer.** EcologyTestbed Feature 3 and HydrologyTestbed have not used the shared half yet, so the "no WeatherTestbed knowledge" goal is untested by a real second host. Owner: whichever of those features is built first.
- **S-4: launch-time scenario choice (resolved 2026-12-14).** A scenario is chosen at launch with a `scenario` string in the module config or a launch preset override (`WeatherTestbedModule`). `WeatherScenarioHost::SetLaunchScenario` runs it once, after the library has loaded and the stage's own world load has settled. An unknown or rejected id starts nothing and leaves the host Degraded (`launch_scenario_not_found`). The stage ships five presets (`scenario-coastal-storm`, `-drought`, `-rain-shadow`, `-spring-melt`, `-winter-snow`). Launch parameters are named presets only (`--stage S --preset P`), so an arbitrary id from the editor or Inspector still needs a free-form launch parameter in DiaViewLaunch: open item for that spec.
- **S-5: no check-time metric.** There is no metric or profile scope for scenario load or validation time. Low; stays here as a suggestion.

## Open Design Questions

1. **Pause on `cow.scenario.run`.** Pausing so the watch text can be read helps a walkthrough but slows a "run it and look" use, and EcologyTestbed may want its scenarios to start running. A per-scenario `autostart` flag would need a HexWorldEditor rule. Default is pause; revisit with EcologyTestbed Feature 3.
2. **Conditional required arguments.** A `requiredWhen` field in the DiaValueSchema command catalogue would let the validator flag a missing `cell` for `action=storm`. It is a Dia-side change and is not assumed here.
