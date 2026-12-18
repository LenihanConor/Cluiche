# Plan: HydrologyTestbed Stage & World (HydrologyTestbed Feature 1)

**Spec:** @docs/specs/applications/cow/systems/hydrologytestbed/stage-and-world.md
**Status:** Not Started
**System plan:** @docs/specs/applications/cow/systems/hydrologytestbed/hydrologytestbed.plan.md (row 1)

Two parts. **Part A (rows 0-12)** extracts `HexWorldTestbedHost` from WeatherTestbed into `Cluiche/CoW/Testbeds/Shared/`. It needs nothing from DraoiHexWorldHydrology and can start now, in parallel with Feature 2. **Part B (rows 13-33)** builds the HydrologyTestbed stage on the host. Its live rows wait for DraoiHexWorldHydrology Feature 3 (module and stage), Feature 5 (offer, overlays, card, `cow.hydro.*`) and Feature 6 (presets). Nothing is committed by this session; the user commits.

## Dependency tags used in Notes

- **[Hydro F3]** `HydrologyModule` / `HydrologyStage` (`hydrology-module.plan.md` rows 8-22; rows 0-7 are Done, the module and stage are not built yet).
- **[Hydro F5]** `HydrologyFieldOffer`, `hydrology_view.json`, overlays, `HydrologyDebugDomain` card, `cow.hydro.*` (`hydrology-debug.plan.md`, Not Started).
- **[Hydro F6]** preset files and `ApplyHydrologyPreset` (`hydrology-presets-and-regression.plan.md`, Not Started).
- No tag means the row can start now on fakes or on WeatherTestbed alone.

## Implementation Patterns

- Namespaces: host in `CoW::Testbeds` (spec); HydrologyTestbed in `CoW::HydrologyTestbed`. Real paths today: WeatherTestbed code in `Cluiche/CoW/Testbeds/WeatherTestbed/`, its tests in `Cluiche/CoW/Tests/Weather/` and `Cluiche/CoW/Tests/Scenarios/TestWeatherScenarioHost.cpp`. New CoW `.cpp` also needs a `Cluiche/CoW/Tests/CoWTests.vcxproj` ClCompile and a `CoW.vcxproj` entry. Use `dia docs vcxproj-add` for every new or moved file.
- **Composition, not a base class** (spec Resolved Decision 6). Each testbed SimModule owns one `HexWorldTestbedHost` and forwards `DoStart`, `DoStop`, `OnTick` and its ready hooks. The existing seams (`IBundleLoader`, command sink, world step) stay injectable for tests.
- **The extraction is behaviour-preserving.** Move with `git mv`, rename `WeatherTestbed*` to `HexWorldTestbed*` for host pieces, fix includes and tests, and nothing else. No Dia or Draoi file changes. Weather-only code stays: `WeatherStormMarkerOverlay`, the boundary switch, the weather checks, the run table, `WeatherTestbedDebugWiring`.
- **Move table (spec design table, checked against the real files):**

  | Spec piece | Real WeatherTestbed file(s) |
  |---|---|
  | Bundle load, loader seam, adapter, status | `HexWorldBundleLoaderAdapter.h/.cpp`, `IWeatherTestbedBundleLoader.h`, `WeatherTestbedBundleStatus.h`, bundle code in `WeatherTestbedModule.cpp` |
  | Step mode, step week/days, sink, world step | `IWeatherTestbedCommandSink.h`, `IWeatherTestbedWorldStep.h`, `WorldStepModuleAdapter.h`, `WeatherTestbedModule.cpp` |
  | `world` / `status` / `capture` commands | `WeatherTestbedCommandList.h/.cpp` |
  | Selectors | `WeatherTestbedSelectors.h/.cpp` |
  | Scenario host | `WeatherScenarioHost.h/.cpp` |
  | View host | `WeatherViewHost.h/.cpp` |
  | Card section skeleton and model | `WeatherTestbedCardSection.h/.cpp`, `WeatherTestbedCardModel.h/.cpp` |
  | Test helpers | `Testing/FakeBundleLoader.h` |

  Row 1 confirms this table against the files before any move.
- **Show-stoppers to raise, not fix:** if a move needs a Dia or Draoi edit, stop and ask (CLAUDE.md escalation rule).
- Scoped gate command (the WeatherTestbed regression gate, AC 2): `dia run googletest --layer cow --filter="WeatherTestbed*:WeatherScenario*:S25*:SimRunnerWeather*:HexWorldTestbed*" --shards 2`. Row 0 records the exact filter and counts. E2E: `dia pipeline --target cow` once, then `dia test e2e --suite=cow/weathertestbed --no-build` (E2E does not build; kill leftover `CluicheTest.exe` / `CoW.exe` first; summary can be unreliable, read the session log).
- Observation: logs on channel `HydrologyTestbed`; metric `hydrologytestbed.world_ready_ms`; step-ms readout against the budget; trace zones on bundle load and stage start; health pass-through of the hydrology reporter. The host carries the shared part.

## Tasks

### Part A: host extraction

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | **Baseline capture before any move.** Run the WeatherTestbed gate: the scoped cow filter, then `dia pipeline --target cow` and the weathertestbed E2E suite (smoke, view, params, scenarios) and `test_weather_showcase.py`. Record per-suite test counts, the E2E results and the showcase check results in Notes | AC 2 baseline | Not Started | haiku | Run and report only. This is the "before" half of the regression gate. If anything is already red, report it and stop: the gate needs a green start |
| 1 | **Read-only inventory.** Open every file in the move table and `WeatherTestbedModule.cpp`; classify each class and function as host or weather-only; list the includes that must change; list each test file that moves or only changes includes; check that `CoWTestbedHost` shared sections are not touched. Output: a final move table in Notes | Inventory in Notes | Not Started | sonnet | Resolves where `WeatherTestbedModule` stops and the host starts. Report anything that needs a Dia or Draoi edit |
| 2 | **RED: the fake third testbed.** Write `TestHexWorldTestbedHost.cpp` (new `Cluiche/CoW/Tests/HexWorldTestbed/`) against the host API as the spec sketches it: a fake testbed with its own prefix `cow.faketestbed`, a fake offer and view config, fake loader, fake world step. It asserts stage start and stop, `world`/`status`/`capture` registered all-or-nothing, selectors resolved on bundle Ready, step week and step days, session-hint fallback | AC 3 (RED), AC 7 (RED) | Not Started | sonnet | RED = missing `Testbeds/Shared/HexWorldTestbedHost.h`; quote the build error. Add a grep check to the test or the gate row: no `Weather` or `Hydrology` string in `Testbeds/Shared/` |
| 3 | **Move the bundle, step and command pieces** to `Testbeds/Shared/` with renames (loader seam and adapter, bundle status, command sink, world-step interface and adapter, `WeatherTestbedCommandList` to a prefix-parameterised command list). Move their tests (`TestWeatherTestbedBundle*.cpp`, `TestWeatherTestbedCommands.cpp`) along | Existing moved tests green: scoped filter | Not Started | sonnet | Mechanical. Prefix becomes a constructor argument; `cow.weathertestbed.*` names must be unchanged for WeatherTestbed. `dia docs vcxproj-add` and remove old entries |
| 4 | **Move selectors and the scenario host.** `WeatherTestbedSelectors` to `HexWorldTestbedSelectors`, `WeatherScenarioHost` to `HexWorldScenarioHost` (setup through `SimQueryHost::Execute`, walkthrough on the shared view). Move `TestWeatherScenarioHost.cpp` | Moved tests green: scoped filter | Not Started | sonnet | Keep the `SetLaunchScenario` entry point on the host. Weather scenario files and vocabulary are untouched |
| 5 | **Move the view host and the card section skeleton and model.** `WeatherViewHost` to `HexWorldViewHost` (one or more field offers, a view config, overlays); card section and model keep weather's controls as generic stage controls plus extra-row slots. Move `TestWeatherTestbedCard*.cpp` | Moved tests green: scoped filter | Not Started | sonnet | The storm-marker overlay stays in WeatherTestbed and is passed into the view host as an overlay |
| 6 | **`HexWorldTestbedHost` class.** Wire the pieces into one host, supplying: command prefix, field offers and view config, stage config keys, extra card rows, hook for own commands. Include the observation items (world-ready metric, step-ms against budget, trace zones, health pass-through) | AC 3 GREEN, AC 7 GREEN (row 2 tests pass) | Not Started | sonnet | Pieces stay usable on their own. This is the GREEN for row 2. Quote the passing counts |
| 7 | **Move `WeatherTestbedModule` onto the host.** The module owns one host and forwards `DoStart`, `DoStop`, `OnTick` and ready hooks; weather-only code stays. Update `weather_testbed.diaapp` only if a module name changes (it should not) | Scoped gate filter green | Not Started | sonnet | WeatherTestbed behaviour must not change. Compare the module's public command names before and after |
| 8 | **Regression gate, unit side.** Run the scoped gate filter and compare counts and names with row 0 | AC 2 (unit counts equal row 0) | Not Started | haiku | Run and report counts. Any difference is a regression to fix in rows 3-7, not a new baseline |
| 9 | **Regression gate, E2E side.** `dia pipeline --target cow`, then the weathertestbed E2E suite and the showcase; compare with row 0 | AC 2 (E2E and showcase results equal row 0) | Not Started | haiku | Run and report only. Showcase check results must match, not just pass |
| 10 | **Make the showcase report generator generic.** Move WeatherTestbed's `showcase_report.py` to a shared E2E helper (proposed `Cluiche/Tests/E2E/scenarios/cow/shared/`; confirm the import mechanism against `conftest.py` first), generic over beats and layers; update `test_weather_showcase.py` and `test_showcase_report.py` | AC 16 (WeatherTestbed showcase still produces its report): rerun the Weather showcase and `test_showcase_report.py` | Not Started | sonnet | Output of the Weather showcase must be unchanged in content. The helper must also serve row 28 |
| 11 | **vcxproj / sln / deps hygiene for the move.** `dia docs vcxproj-repair`, `dia docs precommit`, `dia check sln-sync`, `dia check deps` | All clean | Not Started | haiku | Report failures only |
| 12 | **Part A checkpoint.** Update this plan; record that the host is stable. Part B may now start | Rows 0-11 Done | Not Started | haiku | The host API is frozen after this row unless Feature 4 row 1 adds the mode-provider seam (see that plan) |

### Part B: the HydrologyTestbed stage

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 13 | **Read-only readiness check** of DraoiHexWorldHydrology: which of `HydrologyModule`, `HydrologyStage`, `HydrologyFieldOffer`, `hydrology_view.json`, the three overlays, `HydrologyDebugDomain`, `cow.hydro.preset`, presets exist in the tree. Record real names (the spec's names are the contract; note any difference) and set this plan's [Hydro] tags per row | Readiness list in Notes | Not Started | sonnet | As of this plan: Hydro F2 built; F3 rows 0-7 Done (`HydrologyRunner`, `HydrologyTerrainBuilder`); module, stage, F5 and F6 not built |
| 14 | **RED: `HydrologyTestbedModule` and mode handling against fakes.** `HydrologyTestbedMode` enum (`Scripted`, `Coupled`), config `mode` and `world_bundle` parsing, World Step order per mode (`["hydro"]` / `["weather","hydro"]`), `status` reports mode, Info log of the mode at start. Fakes for loader, world step, offers | AC 5 (module half, RED then GREEN in the same row), AC 6 (default preset posted at bundle Ready in Scripted mode; paused at first week), AC 7 | Not Started | sonnet | Two-step in one row: write the failing test, quote RED, then implement. Default preset comes from config `default_preset` (default `melt_pulse`). No weather health cause in Scripted. Runs on fakes now; the live run is row 21 |
| 15 | **Card section for HydrologyTestbed.** `HydrologyTestbedCardSection` over the host's section: Sync/Deferred, step one week, **step one year** (`cow.gamespeed.step days=364`, pauses after), read-only mode row, Coupled note "weather: DraoiHexWorldWeather live", soft warning when hydrology + weather step exceeds World Step slack. Reads only the published stats struct | AC 10 (refused before ready; one week = 1 week, one year = 52 weeks and pause, pure model level), AC 12 (every control maps to a registered command) | Not Started | sonnet | RED first on the model (`HydrologyTestbedCardModel`). No new mockup needed (WeatherTestbed v5 layout, signed off 2026-12-05) |
| 16 | **View host wiring (config side).** Pass `HydrologyFieldOffer` with `hydrology_view.json` and the three overlays to the host's view host; add the weather offer with `weather_view.json` in Coupled mode only; no hotkey clash logged | AC 9 (list of fields equals `hydrology_view.json`, plus weather ones in Coupled, default layer `hydro.river_flow`, flow arrows on) | Not Started | sonnet | **[Hydro F5]** needs `HydrologyFieldOffer`, the sidecar and overlays. Test on fake offers first, then real. Hotkeys come from the hydrology sidecar and avoid weather's `m t p r c k` **Hydro F5 close-out (2026-12-15), feeding is unwired:** the host must feed the debug pieces, none is fed in production yet: HydrologyLayerSource::CaptureFrom per commit; BasinFullness overlay SetSim(sim, params); FlowArrows overlay SetSim(sim); Inundation overlay SetOpenWater; a production IHydrologyExplainSource for HydrologyCellDetails plus AddTo(view) as 'Hydrology detail'; HydrologyModule::GetHistoryEvents().SetEventSink(RecorderEventSink) and SetRegionIds; HydrologyModule::SetStatsSink to the card. **Card (Hydro F5 task 29):** create and own HydrologyDebugDomain in the module or host, attach the DomainStateRelayModule, call ConnectHydrologyDebugDomain(module, domain) and SetCommandPoster (to the cow.hydro.* host), and build the testbed card from MakeHydrologyCardDescriptor(); then do the live eyeball against mockups/hydrology-card-v1.html (Hydro F5 task 30). |
| 16a | **Hydrology F5 live-card eyeball (moved from hydrology-debug.plan.md task 30, 2026-12-16).** With row 16's feeding done and the card built from `MakeHydrologyCardDescriptor()`, open the live HydrologyTestbed card and compare it with `mockups/hydrology-card-v1.html`; also run the Hydrology F5 Release compile check (AC 32) in the weather-stack close-out | User says the live card matches the mockup (do not re-ask once approved); AC 32 reported by the weather-stack close-out | Not Started | haiku | Held for the one end-of-stack review (run to the end, then review). Needs row 16 Done. Hydrology F5 was closed without this row; a mismatch here is fixed here, not by reopening F5 |
| 17 | **Stage data files.** `hydrology_testbed.diastage` with presets `coast-range` (default), `dry-interior`, `coast-range-coupled` (config `world_bundle`, `mode`, World Step order, hydrology input); `misc/ApplicationFlow/hydrology_testbed.diaapp` with the module order from the spec; `selectors.json` (clone WeatherTestbed's, add what hydrology scenarios need); empty `baseline.json` (`draoi.simrunner_baseline`); empty `scenarios/` folder | AC 4 (`dia validate manifest` accepts the stage; no ecology, succession or save module) | Not Started | sonnet | Under `Cluiche/Assets/CoW/Stages/HydrologyTestbed/`. **[Hydro F3]** for the real `HydrologyModule` name in the manifest. Add a manifest test beside `Cluiche/CoW/Tests/TestWeatherTestbedManifest.cpp` (`TestHydrologyTestbedManifest.cpp`). `dia docs vcxproj-add` for asset entries and the catalogue entry in `assets.catalogue.json` if WeatherTestbed's stage is listed there |
| 18 | **Register the stage** in the Stage Catalogue and CoWTestbedHost's debug menu, the same way WeatherTestbed is registered; add `HydrologyTestbedModule` to the CoW module list and `CoW.vcxproj` | AC 4 (catalogue lists the stage with its three presets), build passes | Not Started | sonnet | Find WeatherTestbed's registration points first (grep `weather_testbed`) and copy them. **[Hydro F3]** only for the build to link `HydrologyModule` |
| 19 | **Scripted-mode hydrology wiring.** In Scripted mode `HydrologyModule` runs on the fixed input driver, `WeatherModule` present but never stepped; at bundle Ready post `cow.hydro.preset name=<default_preset>` and pause at the first week | AC 6 (live: default preset applies, paused at first week, health has no Failing cause and no weather cause) | Not Started | sonnet | **[Hydro F3] [Hydro F5] [Hydro F6]** needs the module, `cow.hydro.preset` and the preset files. Integration test over the real stage ready sequence, as `TestHydrologyStage.cpp` does for hydrology alone |
| 20 | **Coupled-mode wiring.** `coast-range-coupled` runs `["weather","hydro"]` with hydrology reading DraoiHexWorldWeather; `cow.hydro.preset name=<n> mode=coupled` applies fills only | AC 5 (live for both presets: orders and input source; `status` reports mode) | Not Started | sonnet | **[Hydro F3] [Hydro F5]**. Also needs the Hydrology input resolver (hydrology-module row 10) |
| 21 | **Live Sync = Deferred test.** 52 weeks in Scripted mode, both step modes, compare committed hydrology fields | AC 11 | Not Started | sonnet | **[Hydro F3] [Hydro F6]**. Same comparison helper as `TestHydrologyDeterminism.cpp` if it fits |
| 22 | **Stage lifecycle.** Exit and re-enter gives a clean second visit: no leaked commands, offers or overlays | AC 8 (host-level test on fakes, then on the real stage) | Not Started | sonnet | Host-level test needs nothing from Hydrology; the real-stage half is **[Hydro F3] [Hydro F5]** |
| 23 | **Module-level instrumentation.** Info log of the mode at start; Warning on a scenario refused for a mode mismatch (the refusal itself is Feature 4) | Log assertions in the module test (row 14 file) | Not Started | haiku | Channel `HydrologyTestbed`. Only the Info log is built here; the Warning is wired by Feature 4 |
| 24 | **Build and scoped run, Part B so far.** `dia run googletest --layer cow --filter="HydrologyTestbed*:HexWorldTestbed*" --shards 2`; `dia validate manifest` | Pass / fail only | Not Started | haiku | Run and report counts |
| 25 | **E2E plan and smoke.** Add `Cluiche/Tests/E2E/plans/cow/hydrologytestbed.json` (copy `weathertestbed.json`'s shape) and `scenarios/cow/hydrologytestbed/test_hydrology_testbed.py`: launch `coast-range`, wait for Ready, step 4 weeks and one year, switch Sync to Deferred and back, exit with no Error logs | AC 17 | Not Started | sonnet | **[Hydro F3] [Hydro F5] [Hydro F6]**. `dia pipeline --target cow`, then `dia test e2e --suite=cow/hydrologytestbed --no-build` |
| 26 | **E2E view test.** `test_hydrology_view.py`: the shared view lists exactly the `hydrology_view.json` fields, default layer and flow arrows, no hotkey clash in the log; Coupled preset adds weather fields | AC 9 (live) | Not Started | sonnet | **[Hydro F5]** |
| 27 | **Showcase E2E script.** `test_hydrology_showcase.py`: four beats on `coast_range`, Scripted, `cow.gamespeed.step` only, state from `cow.hydro.state` / `cow.hydro.basins` and layer exports, frames per beat (2-week, yearly, weekly, yearly), comparative checks only (values from the same run, no tuned thresholds), finite and in-range fields every frame, `SHOWCASE_WATCH=1` layer switching through `cells.layer.base_by_id`, captures via `cow.hydrologytestbed.capture`, `summary.json` written even on failure, long beats stepped in year jumps (target: a few seconds of stepping and export, not counting launch) | AC 13 (every comparative check passes, failing check names itself and prints both values), AC 15 (capture failure fails the scenario) | Not Started | sonnet | **[Hydro F3] [Hydro F5] [Hydro F6]** (`melt_pulse`, `wet_then_dry`, `flash_flood_fords`, `ice_age` presets). Runs on the current `coast_range` bundle; the baked bundle swap (Bake row 6) is not required. Standalone: own plan entry, not in the default suite |
| 28 | **Showcase report.** Use the shared generator from row 10 to write `Cluiche/out/CoW/hydrology_showcase/index.html` (self-contained, rewritten each run, per-beat hex maps, flow arrows, small series, check results beside pictures, captures beside the matching data map) and `summary.json` | AC 14 (one HTML file, no external references, rewritten each run, `summary.json` holds every beat's values and check results), AC 15 (capture beside data map) | Not Started | sonnet | Unit-test the generator on canned beat data first (pure Python, `test_hydrology_showcase_report.py`), so only the live script needs Hydrology |
| 29 | **Sign-off gates.** You play the stage in both modes (`coast-range`, `coast-range-coupled`) and run the showcase in watch mode and review `index.html` | User sign-off in conversation | Not Started | sonnet | **GATE: user review.** Held to the end; one review. Record the approval here so it is not asked again |
| 30 | **Exhaustive test pass: gap audit.** Map every AC 1-17 to a named test or an explicit deferral; edge pass: unloadable bundle, session hint to a missing bundle, step before ready, mode `coupled` with a bundle that has no basin table, scenario refused by mode (Feature 4), exit during a deferred step, double exit. No mutation checks | Gap list in Notes; every AC mapped | Not Started | sonnet | For each remaining gap say which of the three: fix now, promote to a backlog row, or drop (CLAUDE.md Gaps and Loose Ends) |
| 31 | **Observation Opportunity Scan** over every touched file across logs, traces, profiling, metrics and health (host pieces and the HydrologyTestbed module); implement High findings only | Scan result in Notes | Not Started | sonnet | High findings go in `chore(HydrologyTestbed): observation instrumentation`. Low findings go in Notes and do not block |
| 32 | **Scoped verification.** `dia run googletest --layer cow --filter="HydrologyTestbed*:HexWorldTestbed*:WeatherTestbed*:WeatherScenario*" --shards 2`; `dia validate manifest`; `dia check deps`; `dia check arch`; `dia docs precommit` | Pass or fail, failing names only | Not Started | haiku | No full suite, no Release, no SLOW_, no sanitizer: those run once at the system close-out |
| 33 | **Feature close-out.** `dia docs plan` rows to Done. Do **not** run `dia docs spec-done` here; the system close-out row runs it after the one full verification | Rows 0-32 Done | Not Started | haiku | |

## AC coverage

| AC | Row(s) |
|---|---|
| 1 | 6, 7 (host holds the pieces; module keeps weather-only code) |
| 2 | 0, 8, 9 |
| 3 | 2, 6 |
| 4 | 17, 18 |
| 5 | 14, 20 |
| 6 | 14, 19 |
| 7 | 2, 14 |
| 8 | 22 |
| 9 | 16, 26 |
| 10 | 15 |
| 11 | 21 |
| 12 | 15 |
| 13 | 27 |
| 14 | 28 |
| 15 | 27, 28 |
| 16 | 10 |
| 17 | 25 |

## Speed-ups applied

- Part A needs nothing from Hydrology, so it runs in parallel with Feature 2 and shortens the critical path.
- Rows 3-5 each run only the scoped gate filter; the full E2E gate runs once (row 9), not after each move.
- Fakes first (rows 14, 15, 22): all of the module logic is tested before Hydrology F3/F5/F6 exist, so only rows 16, 19-21, 25-27 wait.
- The report generator is unit-tested on canned data (row 28), so the real showcase is run once.
- The three E2E scripts share one `dia pipeline --target cow` build.

## Open items

- The host's mode-provider seam (for the Feature 4 mode guard) is not in this spec's host table. Feature 4 row 1 adds it as an additive host change after row 12.
