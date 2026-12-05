# Plan: WeatherTestbed (system)

**Spec:** @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.md
**Status:** Not Started

System-level tracker. Each row is a feature spec with its own plan; the detailed tasks live there. The three weather systems share one cross-system order: see `draoihexworldweather.plan.md` and `worldstep.plan.md`.

## Build order and parallelism

```
F2 weather checks ─────────────┐   (pure; needs DraoiHexWorldWeather F1, and DraoiHexWorldWeather F5/F6 helpers for distance, storms, droughts)
                               ├──► F3 headless runner ──► (first real verdict on the curated worlds)
F1 stage & world ──────────────┤   (needs DraoiHexWorldWeather F1-F6, World Step F1-F3, F2)
   (mockup first)              ├──► F4 scenarios & walkthrough
                               └──► F5 time-series graphs
```

- **F2 can start early** (pure code over scripted traces) once DraoiHexWorldWeather F1 exists; its distance, storm and drought parts wait for DraoiHexWorldWeather F5/F6's pure helpers.
- **F1 starts with the HTML mockup** (plan Task 1, user sign-off; file `weathertestbed/mockups/weathertestbed-card.html`, amendment 3) and needs DraoiHexWorldWeather F1 to F6 and World Step F1 to F3 built. The world scout is a user taste gate.
- **F3 follows F1 and F2** and DraoiHexWorldWeather F2/F3/F5/F6. Its last task is the proof: the first real run on the curated worlds. A Hard fail there is a finding about the definition **or** DraoiHexWorldWeather, not a bug to fix silently.
- **F4 and F5 follow F1.** F4 starts with a mockup extension and a spike on local command dispatch. F5 starts with a spike on a standalone `CellHistoryRecorder`.
- **First full verdict: F2 + F3 on the curated worlds**, which needs no rendering.

## Soft prerequisites outside this system

| Needed | Gates | Owner |
|---|---|---|
| `HistoryDriverModule` (CoW-Shared) | F1 step-back and timeline, F4's live use of history, F5 recording and exports | FullWorldTestbed Feature 1 (build it early if WeatherTestbed's history side is wanted soon) |
| DraoiHexWorldAssetBundle session hint reader | F1 launch-out | DraoiHexWorldAssetBundle Feature 2 (seam with a fake until then) |
| World Generation region layer flagged `history.group: true` | F5 region curves | World Generation schema one-liner (ask first) |
| HexWorldInspector Feature 7 (Inspector graphs) | Seeing the curves on screen | Proposed, not specced |

## Sign-offs (AD-001)

| Change | Where | Status |
|---|---|---|
| Additive `SimQueryHost::Execute(name, args)` if no local dispatch exists | DiaDebugServer | **Given 2026-11-16** (only if the F4 spike finds no local dispatch; the spike still runs first) |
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
| 1 | **Feature 1 — Stage & world.** @stage-and-world.plan.md | Its final task | Not Started | — | Task 1 is the mockup (user sign-off). World scout (seeds 1..200, 60 s, top 5 by smallest margin; user pick fills `weather_testbed_worlds.json`) is a user gate. Creates `WeatherTestbedCommandRegistrar`. History parts, including 13-week retention, wait for `HistoryDriverModule` |
| 2 | **Feature 2 — Weather checks.** @weather-checks.plan.md | Its final task | Not Started | — | Pure logic; start early. `Evaluate(CheckInputs)` with `WorldInfo` and `needsComparison`; registry-driven test forces a pass and a fail trace per check |
| 3 | **Feature 3 — Headless runner & report.** @headless-runner.plan.md | Its final task | Not Started | — | Final task is the first real verdict run. Includes `SLOW_WeatherTestbedVerdict` (Pass needs no recorded baseline; `baseline.unrecorded[]` is informational). Adds four names to `WeatherTestbedCommandRegistrar`; P2 runs no checks |
| 4 | **Feature 4 — Scenarios & walkthrough.** @scenarios-and-walkthrough.plan.md | Its final task | Not Started | — | CoW-Shared (EcologyTestbed reuses it). Mockup first; local-dispatch spike gated on user sign-off if a Dia edit is needed. 14 scenarios are a content task with your review |
| 5 | **Feature 5 — Time-series graphs.** @time-series-graphs.plan.md | Its final task | Not Started | — | No in-game graphs. Recorder-standalone spike first; drops the headless export if it needs a Dia change |
| 6 | **System close-out (WeatherTestbed only).** Defers the full suite, `SLOW_WeatherTestbedVerdict`, Release build and cross-system checks to the Weather-stack close-out (worldstep.plan.md row 6). Run here: the DiaAutomation smokes for the stage, a scenario and the verdict run; `dia docs registry`; observation scan across all five pillars reported in notes. No sanitizer (on request only, user, 2026-11-17). (2026-11-17, speed-ups) | All of the above | Not Started | haiku | Run and report only. Then `dia docs spec-done` per feature and for the system. Record the first-run baseline decisions (which Default magnitudes were frozen, any `MagnitudeMisses` sent to the user) |
| 7 | **GDD fold-back list.** Deviations introduced by these feature specs: performance report-only (D-3.1), DraoiHexWorldWeather CPU budgets in place of 16 ms (D-3.2), Test 5 on the natural 65 weeks (D-3.3), Test 7 thresholds (0.5%, r ≥ 0.9), Test 3 timed after release, Test 8's upwind-edge definition, the 34 named checks, synchronous-default with a live deferred switch, no in-game graphs. **Do not edit the GDD** (feedback_gdd_edits_via_gdd_session) | — | Not Started | haiku | Docs only. Send the text to the CoW/GDD session |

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
