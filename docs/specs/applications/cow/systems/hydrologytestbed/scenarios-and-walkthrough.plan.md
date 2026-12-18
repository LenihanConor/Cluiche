# Plan: HydrologyTestbed Scenarios & Walkthrough (HydrologyTestbed Feature 4)

**Spec:** @docs/specs/applications/cow/systems/hydrologytestbed/scenarios-and-walkthrough.md
**Status:** Not Started
**System plan:** @docs/specs/applications/cow/systems/hydrologytestbed/hydrologytestbed.plan.md (row 4)

Fourteen scenario files, `vocabulary.json`, a sync test, a setup-agreement test and a mode guard. The shared format, loader, validator, vocabulary rule and `cow.scenario.list|run|walk` are built (CoW-Shared, `Cluiche/CoW/Shared/Scenarios/`); this feature builds none of them. The shared `mode` key already exists (`Scenario.h`, `ScenarioValidator.cpp` rule `mode_unknown`, `ScenarioVocabulary` modes). What does **not** exist is a comparison of the key with the running stage: that is the guard. Nothing is committed by this session; the user commits.

**Starts after Feature 1 Part A** (the host's scenario host). Data and pure tests start early; the real-stage rows wait for Feature 1 Part B, Feature 3's run table and the Hydrology tags below.

## Dependency tags used in Notes

- **[F1 B]** Feature 1 Part B rows (stage, `.diaapp`, card section).
- **[F3 table]** Feature 3 rows 12-14 (run table).
- **[Hydro F5]** `cow.hydro.*` registered commands, `hydro.*` layers and overlays (`hydrology-debug.plan.md` rows 19-25).
- **[Hydro F6]** the four preset names and files (`melt_pulse`, `wet_then_dry`, `ice_age`, `flash_flood_fords`).
- None of the rows needs Bake row 6: scenarios run on the current `coast_range` and `dry_interior` bundles (the scenarios' `checks` are evaluated by the SLOW tests, which are Feature 3's concern).

## Implementation Patterns

- Data under `Cluiche/Assets/CoW/Stages/HydrologyTestbed/scenarios/`: 14 `*.scenario.json` files and `vocabulary.json` (`cow.scenario_vocabulary` v1). Follow `Cluiche/Assets/CoW/Stages/WeatherTestbed/scenarios/` file by file (naming `hydrology_testbed_t1_floods_travel` etc.; `id` equals the file name).
- The 14 scenarios, all `coast_range` / `scripted` unless noted: T1 `floods_travel`; T2 `rivers_shrink`; T3 `lakes_breathe` (`dry_interior`); T4 `ice_age`; T5 `water_balances`; T6 `nothing_cut_off` (`dry_interior`); T7 `flash_flood`; T8 `weather_drives_water` (`coupled`); T9 `succession_counters`; T10 `determinism`; and `p_melt_pulse`, `p_wet_then_dry`, `p_ice_age`, `p_flash_flood_fords`. File names are `hydrology_testbed_<suffix>.scenario.json`. The setup column in the spec is authoritative.
- A scenario's `watch` is 1-3 sentences, its walkthrough 1-3 steps, and a step's `check` must be one of the scenario's own `checks`. `checks` hold `hydrologytestbed.<id>` names from Feature 2's `RegisterChecks` for the matching mode.
- Code: **none of its own** except the mode guard (row 1) and, if confirmed, the launch scenario (row 8). Content is loaded by the host's scenario host (Feature 1 row 4) and validated against the real command export.
- `.scenario.json`, `vocabulary.json` assets: `dia docs vcxproj-add` where WeatherTestbed's scenarios are listed; `dia validate manifest` on the stage. Tests: `Cluiche/CoW/Tests/Scenarios/TestHydrologyScenarios*.cpp` (suite `HydrologyScenarios*`), CoW `CoWTests.vcxproj` ClCompile.
- Scoped runs: `dia run googletest --layer cow --filter="HydrologyScenarios*" --shards 2`. E2E: `dia pipeline --target cow`, then `dia test e2e --suite=cow/hydrologytestbed --no-build`.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | **Read-only inventory.** Read `WeatherScenarioHost` (now the host's scenario host after Feature 1 row 4), `TestScenarioLoader/Validator/Vocabulary/SetupMapping`, the Weather scenarios and vocabulary, `ScenarioValidator` rules (mode, unknown check, unknown preset, unknown world, step `check` membership). Record where the world-id and preset checks come from for Hydrology and how WeatherTestbed supplies its command export to the validator | Findings in Notes | Not Started | sonnet | Resolves "against the stage's real command export" (AC 1) |
| 1 | **RED then GREEN: the mode guard.** Add a mode-provider seam to the host's scenario host (the testbed supplies its mode string) and compare it with the scenario's `mode` before running setup. A mismatch is refused with `needs mode coupled: relaunch with preset coast-range-coupled`, a Warning is logged, nothing changes. A scenario with no `mode` key runs in either mode | AC 5 (Scripted stage refuses `hydrology_testbed_t8_weather_drives_water`, Coupled stage runs it, a Scripted scenario in the Coupled stage is refused the same way; refusal changes nothing) | Not Started | sonnet | Additive change to the host from Feature 1 Part A; the seam is not in Feature 1's host table (system plan gap G3). Fake host test now; the module's Warning log wires through `HydrologyTestbedModule` (Feature 1 row 23). Weather scenarios have no `mode` key, so WeatherTestbed's scenario tests must stay green: run the weather scenario filter |
| 2 | **Author `vocabulary.json` and the first batch of scenarios (T1-T5).** Setup, `watch`, `checks`, walkthrough per the spec table. T5 walkthrough steps through `cow.hydro.balance` | AC 3 for these files (via row 6 test); JSON parses | Not Started | sonnet | Content draft only; wording reviewed in row 11. Layers and overlays from the vocabulary: eight `hydro.*` layers, `hydro.inundation`, `hydro.basin_fullness`, `hydro.flow_arrows`; weather layers allowed in a Coupled walkthrough; modes `scripted`, `coupled` |
| 3 | **Second batch (T6-T10).** T6 uses `flash_flood_fords` on `dry_interior` (live view of the reach rule; the verdict runs the full reach cycle); T8 is `coupled` with `cow.weather.load_preset name=spring_melt`; T10's watch text names `SLOW_HydrologyTestbedVerdict`; T5, T6, T10 watch text says the verdict is the SLOW test | AC 3 for these files | Not Started | sonnet | Same rules |
| 4 | **Third batch: four preset scenarios** (`p_melt_pulse`, `p_wet_then_dry`, `p_ice_age`, `p_flash_flood_fords`), each setup `cow.hydro.preset name=<preset>` and the matching test's checks | AC 3 for these files | Not Started | sonnet | |
| 5 | **RED then GREEN: load and validate all fourteen files** through the shared loader and validator against a **fake** command catalogue first (zero rejections, plus the negative cases: unregistered check, unknown preset, unknown world, unknown mode each rejected with file and setup entry while the others load) | AC 4, AC 1 (fake catalogue half) | Not Started | sonnet | RED = files absent or vocabulary missing. Negative cases use temp copies of a valid file |
| 6 | **RED then GREEN: validate against the stage's real command export.** Use the real registered commands (`cow.hydro.*`, `cow.weather.load_preset`, `cow.gamespeed.step`, the host's commands) and the real check ids from `RegisterChecks` | AC 1 (real export: zero rejections) | Not Started | sonnet | **[Hydro F5]** (`cow.hydro.preset`, `.balance`, `.params` registered) **[Hydro F6]** (preset names). If the real export is not available yet, row stays Blocked; row 5 holds the fake half |
| 7 | **RED then GREEN: vocabulary sync test.** Every registered check of both modes, layer, overlay and mode is in `vocabulary.json`, and every vocabulary entry is registered; every walkthrough step's `check` is in its scenario's `checks`; every overlay or layer id is in the vocabulary | AC 2, AC 3 | Not Started | sonnet | Check ids need Feature 2 row 16. Layer and overlay ids **[Hydro F5]** (sidecar rows 19-21b); use the sidecar file as the source |
| 8 | **RED then GREEN: setup agreement with the run table.** For each scenario with a matching run, the setup lines parse to the same typed `HydrologyCommand`s (or weather commands) as that run: T1 to H1, T2 and T3 and T9 to H4, T4 to H5, T7 to H7, T8 to C1, each preset scenario to its preset run. T5, T6, T10 are excluded (their runs are cycles or comparisons) | AC 6 | Not Started | sonnet | **[F3 table]** rows 12-14 **[Hydro F5]** (`ParseHydrologyCommand`). Compare after parse, not as strings |
| 9 | **Launch scenario presets.** Add one `scenario-<id>` preset per scenario to the `.diastage`, using the host's launch scenario (moved from `WeatherScenarioHost::SetLaunchScenario` in Feature 1 Part A); test as WeatherTestbed did (commit 62f1dd551) | AC 7 (launch variant: the scenario runs at bundle Ready) | Not Started | sonnet | Decided 2026-12-14 (system plan gap G2) |
| 10 | **E2E: `test_hydrology_scenarios.py`** on the real stage: `cow.scenario.run id=hydrology_testbed_t7_flash_flood` pauses, reuses or loads the world, applies `flash_flood_fords`, shows the watch text and runs when resumed; a setup line that errors stops the scenario and names the line and error; `cow.scenario.walk next|prev` moves and clamps, each step switches the shared view to exactly its layers and overlays, and leaving restores the stage default (`hydro.river_flow`, flow arrows on); every Scripted scenario's setup runs in the Scripted stage and T8 in the Coupled stage with no Error logs; mode-mismatch refusals checked live | AC 7, AC 8, AC 9, AC 10, AC 5 (live) | Not Started | sonnet | **[F1 B]** rows 17-20, 25 **[Hydro F5] [Hydro F6]**. Plan entry in `plans/cow/hydrologytestbed.json` (Feature 1 row 25). Kill leftover `CluicheTest.exe`/`CoW.exe` first |
| 11 | **GATE: wording review.** You review the `watch` text and the walkthrough text of all fourteen scenarios. Record the approval here and do not ask again | AC 11 (user sign-off in conversation) | Not Started | sonnet | **GATE: user review.** Needs rows 2-4 only; it can be done early and in one sitting with the stage sign-off (Feature 1 row 29) |
| 12 | **Exhaustive test pass: gap audit.** Map AC 1-11 to tests; edge pass: scenario with no `mode` key, a scenario whose `world` differs from the loaded bundle, an empty `checks` list, a walkthrough with zero steps, `walk prev` at step 0, duplicate scenario ids, vocabulary file missing (loader warns, validator skips the rules). No mutation checks | Gap list in Notes; every AC mapped | Not Started | sonnet | Say per gap: fix now, promote, or drop |
| 13 | **Observation Opportunity Scan** over touched files: Info log of scenario count and mode split at stage start; Warning for each refused mode mismatch; any silent failure path in the guard | Scan result in Notes | Not Started | sonnet | High findings only, in `chore(HydrologyTestbed): observation instrumentation` |
| 14 | **Scoped verification.** `dia run googletest --layer cow --filter="HydrologyScenarios*:WeatherScenario*:Scenario*" --shards 2`; `dia validate manifest`; `dia docs precommit` | Pass or fail, failing names only | Not Started | haiku | The weather scenario filter proves the guard did not change WeatherTestbed. No full suite here |
| 15 | **Feature close-out.** `dia docs plan` rows to Done. `dia docs spec-done` waits for the system close-out | Rows 0-14 Done (or 9 Skipped with reason) | Not Started | haiku | |

## AC coverage

| AC | Row(s) |
|---|---|
| 1 | 5 (fake), 6 (real) |
| 2 | 7 |
| 3 | 2, 3, 4, 7 |
| 4 | 5 |
| 5 | 1, 10 |
| 6 | 8 |
| 7 | 9, 10 |
| 8 | 10 |
| 9 | 10 |
| 10 | 10 |
| 11 | 11 |

## Speed-ups applied

- Rows 1-5 (guard, content, fake-catalogue validation) need only Feature 1 Part A, so they run before the stage exists.
- Content is drafted in three batches by the same pattern, then reviewed once (row 11), together with the stage sign-off.
- Pure tests (rows 5-8) share one scoped filter; the E2E is one script covering AC 5, 7-10 and runs once.
- No E2E build per row: one `dia pipeline --target cow` for the E2E scripts of Features 1 and 4.

## Open items

- Spec ODQ 1 (Coupled scenario before Coupled runs exist): `t8` is kept valid; the guard explains how to run it.
