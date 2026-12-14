# Plan: WeatherTestbed (system)

**Spec:** @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.md
**Status:** Done

System-level tracker. Each row is a feature spec with its own plan; the detailed tasks live there. The three weather systems share one cross-system order: see `draoihexworldweather.plan.md` and `worldstep.plan.md`.

**Visual roadmap (2026-12-09):** the order from "works end to end" to "watch the weather move in the viewport" (shared `DraoiHexWorldView`, lanes and parallelism) is in @visual-weathertestbed.plan.md. It sequences rows from these feature plans; they stay the trackers.

## Build order and parallelism

```
State 2026-12-06: F2 rows 0-1 Done, 2-3 in progress; F1 task 2 Done, F1 being re-planned; F3 being audited; F4, F5 re-planned (this date).

F2 weather checks (pure) ──────────┬──► F3 headless runner / SLOW_ GoogleTest ──► (verdict over baked bundles; needs DraoiHexWorldSimRunner, to be specced)
                                   │
F1 stage + baked-bundle load ──────┤      (needs DraoiHexWorldAssetBundle, CoWTestbedHost shared sections; unbuilt)
                                   │
F4 pure parts (command line, validator, loader, registry, runner vs fakes, headless sink)  <- startable NOW, parallel to F2
F5 live aggregates, budget, export-command tests, TraceHistoryWriter vs ScriptedTrace     <- startable NOW (HistoryDriverModule exists)
F4 live wiring / content validation, F5 runner export + RecordedTrace  <- after F1 re-plan, F3 and AssetBundle/SimRunner
```

- **Order now possible (2026-12-06):** finish F2 (2-3 running, then 4-25); in parallel F4 rows 0, 1, 3-10 and F5 rows 0-6, 10, 11; then F4 rows 14-17, 19, 21, 22 and F5 15, 17. Blocked until their owners exist: F4 18/23/25, F5 7/12-14/16.
- **F2 can start early** (pure code over scripted traces) once DraoiHexWorldWeather F1 exists; its distance, storm and drought parts wait for DraoiHexWorldWeather F5/F6's pure helpers.
- **F1 starts with the HTML mockup** (plan Task 1, user sign-off; file `weathertestbed/mockups/weathertestbed-card.html`, amendment 3) and needs DraoiHexWorldWeather F1 to F6 and World Step F1 to F3 built. (Amended 2026-12-04: no scout, curated worlds table or prechecks; the stage loads baked bundles, bake-time prechecks live in DraoiHexWorldSimRunner.)
- **F3 follows F1 and F2** and DraoiHexWorldWeather F2/F3/F5/F6. (Amended 2026-12-04: verdicts are `SLOW_` GoogleTests over the shared DraoiHexWorldSimRunner; no `cow.weathertestbed.*` commands.) Its last task is the proof: the first real run on the baked bundles. A Hard fail there is a finding about the definition **or** DraoiHexWorldWeather, not a bug to fix silently.
- **F4 and F5 follow F1.** F4 starts with a mockup extension and a spike on local command dispatch. F5 starts with a spike on a standalone `CellHistoryRecorder`.
- **First full verdict: F2 + F3 on the curated worlds**, which needs no rendering.

## Soft prerequisites outside this system

| Needed | Gates | Owner |
|---|---|---|
| `HistoryDriverModule` (CoW-Shared) | F5 recording (built: `Cluiche/CoW/World/History/`); step-back and timeline moved to HexWorldInspector | Done |
| DraoiHexWorldAssetBundle (bundle load; project absent in repo 2026-12-06) | F1 world load, F4 `IWorldIds` and content validation | DraoiHexWorldAssetBundle |
| DraoiHexWorldSimRunner (shared bake/verdict runner, to be specced) | F3, F5 headless export, F4 agreement test | Unspecced |
| CoWTestbedHost shared sections `world`, `clock`, `health`, `viewer` (absent) | F1 card | CoWTestbedHost |
| World Generation region layer flagged `history.group: true` | F5 region curves | World Generation schema one-liner (ask first) |
| HexWorldInspector (Features 2, 8, 9: graphs, step-back, history, Export history) | Seeing the curves on screen; the WeatherTestbed history features that left the card | Specced, not built |

## Sign-offs (AD-001)

| Change | Where | Status |
|---|---|---|
| Additive `SimQueryHost::Execute(name, args)` if no local dispatch exists | DiaDebugServer | **Given 2026-11-16** (only if the F4 spike finds no local dispatch; the spike still runs first; `SimQueryHost.h` still only has `Has`, 2026-12-06) |
| `IDeferredStep::ValidatePending` | DiaDeferredStep (World Step F3) | Given 2026-11-16 |
| None for F1, F2, F3, F5 | — | All used Dia APIs are built |

## Cross-feature rules

- **Verification cadence** (feedback_verification_cadence): scoped `dia run googletest --filter=... --shards 2` per task, narrow filter on the suite under work; feature-wide filters only in a feature's verification task. Sanitizer: on request only (user, 2026-11-17). Long tests are tagged `SLOW_` and run once in the feature's scoped verification task and once in the Weather-stack close-out (`SLOW_WeatherTestbedVerdict` is the reference). Perf is Debug ballpark only; a bad ballpark queues a perf pass. No per-feature Release builds. The full suite, the live-vs-runner agreement test and cross-system checks run once, in the Weather-stack close-out (worldstep.plan.md row 6) (2026-11-17, speed-ups). The DiaAutomation smokes stay in this system close-out.
- **TDD** for all new public API, RED proven. **No mutation checks.** **Gap audit** closes every feature plan. **Commit after each task**, plan row updated in the same commit.
- **Cell data over pixels** (feedback_cell_data_over_pixels): the verdict is the checks and the report. One screenshot per feature stays a taste check for the user, not a gate.
- **UI rule**: mockup first, user sign-off, then card code (F1 Task 1, F4 Task 1). One mockup file, `weathertestbed/mockups/weathertestbed-card.html`; F4 extends the file F1 creates.
- **Superseding amendments (2026-11-16):** each spec's `Gap-pass amendments` section supersedes contradicting text; the system spec's four are: Feature 3's command names (`cow.weathertestbed.run` with `action`, `cow.weathertestbed.baseline`) replace the dotted forms, `CheckResult.measured`/`threshold` are `double` with `state` and `reopenSection`, mockups live in `weathertestbed/mockups/`, and `CheckInputs`/`WorldInfo`/`needsComparison` are Feature 2's.
- **Command registration**: `WeatherTestbedModule` owns one `WeatherTestbedCommandRegistrar` for all six `cow.weathertestbed.*` names (F1 task 17 creates it with two names; F3 task 16 adds four; rolled back together). F4's three `cow.scenario.*` names are registered by `ScenarioModule` and roll back separately.
- **Performance is report-only** in WeatherTestbed (deviation D-3.1); no task gates on a timing.
- **Model column**: haiku and sonnet only; ask first if opus seems needed (feedback_confirm_opus).
- **Engine boundary**: CoW only, `WeatherTestbed` prefix for feature-local code; shared scenarios code is CoW-Shared. Any Dia edit is flagged and asked about.

## Tasks

Row number = feature number. Recommended build order: **2, 1, 3, 4, 5** (see the diagram above).

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | **Feature 1 — Stage & world.** @stage-and-world.plan.md | Its final task | Done | — | Task 1 is the mockup (user sign-off). World scout (seeds 1..200, 60 s, top 5 by smallest margin; user pick fills `weather_testbed_worlds.json`) is a user gate. Creates `WeatherTestbedCommandRegistrar`. History parts, including 13-week retention, wait for `HistoryDriverModule` **Re-plan 2026-12-06:** F1 task 2 Done (shell module, worlds envelope, manifest); being re-planned for baked bundles (no scout, worlds table or prechecks; live-only card). |
| 2 | **Feature 2 — Weather checks.** @weather-checks.plan.md | Its final task | Done | — | Pure logic; start early. `Evaluate(CheckInputs)` with `WorldInfo` and `needsComparison`; registry-driven test forces a pass and a fail trace per check **Status 2026-12-06:** rows 0-1 Done, 2-3 in progress; `Testing/ScriptedTrace.h`, `EvaluateWithGuards`, `AllChecks()` built.; Feature 2 Done 2026-12-06: 31 checks, shared harness, registry sweeps, baseline via SimRunner F2 |
| 3 | **Feature 3 — Headless runner & report.** @headless-runner.plan.md | Its final task | Done | — | Final task is the first real verdict run. Includes `SLOW_WeatherTestbedVerdict` (Pass needs no recorded baseline; `baseline.unrecorded[]` is informational). Adds four names to `WeatherTestbedCommandRegistrar`; P2 runs no checks **Re-plan 2026-12-06:** under audit; verdict is now a `SLOW_` GoogleTest over DraoiHexWorldSimRunner (unspecced), `cow.weathertestbed.*` commands removed. **Done: plan archived (feffc4c65).** |
| 4 | **Feature 4 — Scenarios & walkthrough.** @scenarios-and-walkthrough.plan.md | Its final task | Done | — | CoW-Shared (EcologyTestbed reuses it). Mockup first; local-dispatch spike gated on user sign-off if a Dia edit is needed. 14 scenarios are a content task with your review **Re-plan 2026-12-06:** panel, ring, `CheckLineModel` and mockup rows Skipped; 18, 23, 25 Blocked; pure parts startable now. |
| 5 | **Feature 5 — Time-series graphs.** @time-series-graphs.plan.md | Its final task | Skipped | — | No in-game graphs. Recorder-standalone spike first; drops the headless export if it needs a Dia change **Re-plan 2026-12-06:** card button rows 8-9 Skipped; 7, 12-14, 16 Blocked; live aggregate tests startable now. **Deferred 2026-12-13 to HexWorldInspector F2 (user).** |
| 6 | **System close-out (WeatherTestbed only).** Defers the full suite, `SLOW_WeatherTestbedVerdict`, Release build and cross-system checks to the Weather-stack close-out (worldstep.plan.md row 6). Run here: the DiaAutomation smokes for the stage, a scenario and the verdict run; `dia docs registry`; observation scan across all five pillars reported in notes. No sanitizer (on request only, user, 2026-11-17). (2026-11-17, speed-ups) | All of the above | Done | haiku | Run and report only. Then `dia docs spec-done` per feature and for the system. Record the first-run baseline decisions (which Default magnitudes were frozen, any `MagnitudeMisses` sent to the user) **Re-plan 2026-12-06:** the scenario and verdict-run smokes no longer exist (check lines and `cow.weathertestbed.run` removed); the stage smoke only.; Closed 2026-12-13: CoW weather googletests 1247/1247 pass; E2E cow/weathertestbed 5 passed, smoke_steps_in_both_modes failed once on its 90 s idle-window retry and passed on rerun (timing-sensitive, not diagnosed); param toggle tests failed in the full run, passed alone. F5 deferred to HexWorldInspector F2. |
| 7 | **GDD fold-back list.** Deviations introduced by these feature specs: performance report-only (D-3.1), DraoiHexWorldWeather CPU budgets in place of 16 ms (D-3.2), Test 5 on the natural 65 weeks (D-3.3), Test 7 thresholds (0.5%, r ≥ 0.9), Test 3 timed after release, Test 8's upwind-edge definition, the 34 named checks, synchronous-default with a live deferred switch, no in-game graphs. **Do not edit the GDD** (feedback_gdd_edits_via_gdd_session) | — | Done | haiku | Docs only. Send the text to the CoW/GDD session; Handed to the GDD session per standing rule; not edited here. |

## Re-plan 2026-12-06

Audit of F2 (not-started rows), F4 and F5 against the 2026-12-04 tool-tier amendments (PD-015, live-only cards) and amendment 8 to weather-checks. F1 and F3 plans are re-planned elsewhere.
- **Superseded system-plan text:** curated worlds / scout / prechecks / size picker (now baked bundles under `Cluiche/Assets/CoW/Global/Worlds/`, absent so far); `cow.weathertestbed.run/report/baseline` commands and the `WeatherTestbedCommandRegistrar` six-name rule (all removed; F3 command registration cross-feature rule is void); `cow.weathertestbed.status` fields (decision 16); live check-line panel and ring; Export history button; "DiaAutomation smokes for a scenario and the verdict run".
- **Open-items updates:** F1 ODQ 2 resolved (three size bundles, verdicts at Small); F4 ODQ 1 still open (spike); F5 ODQ 1 now points at HexWorldInspector Features 2/8/9; decision 1 done (`HistoryDriverModule` built).
- **Real paths:** checks `Cluiche/CoW/Testbeds/WeatherTestbed/`; module `Cluiche/CoW/Testbeds/WeatherTestbed/`; tests `Cluiche/CoW/Tests/` (new CoW `.cpp` also needs a `CoWTests.vcxproj` ClCompile); detectors `Cluiche/CoW/World/Weather/Debug/`.

## Open items carried from the specs

| Source | Item | When to decide |
|---|---|---|
| F1 ODQ 1 | Build `HistoryDriverModule` before WeatherTestbed rather than with FullWorldTestbed? | Scheduling |
| F1 ODQ 2 | Verdicts at all three sizes would need six curated worlds | Only if wanted |
| F2 ODQ 1 | Hard-check definitions are first guesses (upwind-edge band, ±60° / 4-of-6, 0.01, 0.05); the crest definition is fixed by F2 amendment 3 (2026-11-16) | F3's first real run |
| F2 ODQ 2 | Test 5 needs a 65-week run, separate from the 52-week performance run | F3 plan (already separate) |
| F3 ODQ 1 | If Test 7 fails by design, `SLOW_WeatherTestbedVerdict` fails every run; a known-failures list hides regressions of that check | After the first real run |
| F3 ODQ 2 | Does World Generation's blocking generator agree with the stepped one on the same seed? | F3 criterion 12 |
| F4 ODQ 1 | Local command dispatch on `SimQueryHost`; also whether DiaCellLayers has an overlay-query (else overlay restore = stage defaults, F4 amendment 3) | F4 spike (needs your sign-off if a Dia edit) |
| F4 ODQ 3 | `requiredWhen` in the command catalogue for consolidated commands | Raise with HexWorldEditor if wanted |
| F5 ODQ 1 | Nobody can see the curves on screen until HexWorldInspector F7 exists | Scheduling |

Items previously open that the 2026-11-16 gap-pass amendments resolved: the mockup path (F1 amendment 1), scout budget (F1 amendment 2), two-trace checks and `WorldInfo` (F2 amendments 1-2), first-run `Pass` (F2 amendment 5, F3 amendment 1), cross-feature command registration (F3 amendment 2), command names (F3 amendment 6). Each is recorded as 'Resolved by amendment N (2026-11-16)' in the owning feature plan.

## Open-items review (2026-11-16)

All accepted by the user on 2026-11-16. These supersede the matching "Open items" lines in the feature plans.

| # | Decision |
|---|---|
| 1 | **Build `HistoryDriverModule` early** (FullWorldTestbed F1, scheduled between World Step F3 and WeatherTestbed F1) so the history-gated tasks in F1, F4 and F5 are not left on fakes |
| 2 | `SLOW_WeatherTestbedVerdict` ships **strict**, with no known-failures list. If Test 7 fails by design, the first real run decides between adding a forcing, accepting periodic weather, or dropping the test (a GDD decision) |
| 4 | HexWorldInspector Feature 7 (the Inspector graph panel, proposed) is to be specced **after WeatherTestbed F3**, since F3 produces the data. Not blocking: verdicts are numeric |
| 6 | Verdicts at Small only; one Large performance run |
| 7 | `cow.scenario.run` pauses the clock by default; revisit with EcologyTestbed F3 |
| 8 | `requiredWhen` in the command catalogue is deferred; raise with HexWorldEditor only if authors hit run-time missing-argument errors |
| 14 | A check with all-NaN data: Hard checks `Fail` with "non-finite data", Default checks `MagnitudeMiss`; `Pending` and `InvalidWorld` carry an empty `reopenSection` |
| 16 | `cow.weathertestbed.status` fields: world, prechecks with values, step mode, day/week/season, history availability, hint source, last performance values |
| 18 | The DiaAutomation scenario location and format follow F-2's pattern, found in `scenarios-and-walkthrough` Task 0 |
| C | Settled by running: hard-check definitions (WeatherTestbed F3 proof run), World Generation blocking vs stepped generator agreement (F3 AC 12) |
