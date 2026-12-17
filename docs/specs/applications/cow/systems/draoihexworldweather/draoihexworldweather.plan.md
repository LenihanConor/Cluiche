# Plan: DraoiHexWorldWeather (system)

> **Rebuilt 2026-11-18 (world-sim review):** feature plans re-planned against the amended specs; build order below is foundation-first. Rows 1–9 are unchanged trackers (row 6d stays Done).

**Spec:** @docs/specs/applications/cow/systems/draoihexworldweather/draoihexworldweather.md
**Status:** In Progress

System-level tracker. Each row is a feature spec with its own plan; the detailed tasks live there. A feature is Done only when its own plan's final task is Done. The three weather systems share one cross-system order: see `worldstep.plan.md` and `weathertestbed.plan.md`.

## Build order and parallelism

**Foundation first (world-sim review, 2026-11-18):**

```
Parameter Files (Dia) ─► Biome Registry (World Generation) ─► Grid Search Helpers (Dia) ─► World-Sim Kit (World Step) ─► Blackboard Scopes (Dia)
                                                                                 (also needs World Step step-chain,
                                                                                  module-and-cadence, save-and-history)
then DraoiHexWorldWeather:  F1 ─► F2 ─► F6 ─► F3 ─► F4 ─► F5,   with F7, F8, F9 after F2 and F3
```

Plans: @docs/specs/applications/dia/systems/diaattribute/parameter-files.plan.md, @docs/specs/applications/cow/systems/worldgeneration/biome-registry.plan.md, @docs/specs/applications/dia/systems/diapathfinding/grid-search-helpers.plan.md, @docs/specs/applications/cow/systems/worldstep/worldsim-kit.plan.md, @docs/specs/applications/dia/systems/diablackboard/blackboard-scopes.plan.md.

**What can start early on fakes:**
- **F1:** its types and sidecar can start once Parameter Files and Biome Registry are Done.
- **F2 (ca-pipeline):** pure logic on hand-built terrain once F1's types, sidecar and `Initialise` exist. It doesn't need the kit, the grid search or the blackboard.
- **F6:** its loader and `MakeCoastRange` need only F1 plus the kit's `CellSelectorSet`. Its forcing and regression tasks need F2 built. Its tests decide DraoiHexWorldWeather's default baseline numbers.
- **F7, F8, F9:** their pure tasks need only F1.
- **F3, F5:** their pure tasks run on the kit's `FakeWorldStage`. F3 also needs World Step F1–F2 and DiaDeferredStep F1–F4 (built).
- **F4:** its field-codec tasks run on a fixture sidecar. It also needs World Step F3.
- **World Generation code:** no DraoiHexWorldWeather task blocks on it beyond the foundation plans. Everything runs on hand-built hex terrain until F3.

## Sign-offs (AD-001)

None new for DraoiHexWorldWeather. Cross-system items that touch Dia and are owned elsewhere:

| Change | Where | Status |
|---|---|---|
| `IDeferredStep::ValidatePending` | DiaDeferredStep (World Step F3 task) | Given 2026-11-16; code edit not yet made |
| Additive `SimQueryHost::Execute(name, args)` | DiaDebugServer (WeatherTestbed F4 spike) | **Given 2026-11-16** (only if the WeatherTestbed F4 spike finds no local dispatch) |

## Cross-feature rules

- **Verification cadence** (feedback_verification_cadence): a narrow `dia run googletest --filter="<suite under work>" --shards 2` per task (always `--shards 2`); the feature-wide filter (`*Weather*`) runs only in that feature's scoped-verification task. Sanitizer: on request only (user, 2026-11-17). Perf tasks report Debug ballpark numbers only; a bad ballpark queues a perf pass, it does not gate (feedback_quick_dirty_perf). `SLOW_` suites (any run of 10 or more simulated years, or an all-presets x all-seeds loop) are skipped by default and run once in the feature's scoped-verification task with `--filter="SLOW_*"` and once in the weather-stack close-out. DraoiHexWorldWeather currently has none (longest run is 52 weeks). The full suite, the single Release build and the cross-feature determinism and save/load checks run once, in `worldstep.plan.md`, Weather-stack close-out (2026-11-17, speed-ups).
- **TDD** (`.claude/skills/tdd.md`) for all new public API. RED proven with quoted output. Mechanical tasks (vcxproj, plan updates) are exempt.
- **No mutation checks** (feedback_no_mutation_checks). **Gap audit** closes every feature plan (feedback_exhaustive_test_pass).
- **Layer goldens** (cell data over pixels): DraoiHexWorldWeather's golden file is owned by F6; F2 adds to it, F3 to F5 must not change a hash without regenerating deliberately (`DIA_UPDATE_GOLDEN=1`).
- **Commit after each task** with the plan row updated in the same commit (`dia docs plan`).
- **Model column**: haiku and sonnet only. No task is assigned opus; ask first if one needs it (feedback_confirm_opus).
- **Engine boundary**: all DraoiHexWorldWeather code is CoW under `Cluiche/CoW`. A Dia edit found mid-task is flagged and asked about, not placed in the game (CLAUDE.md escalation rule).

## Tasks

Row number = feature number. Recommended build order: **1, 2, 6, 3, 4, 5** (see the diagram above).

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | **Feature 1 — Weather data & parameters.** @weather-data.plan.md | Its final task | Done | — | Pure logic. Root of DraoiHexWorldWeather. Done 2026-11-24 in package `DraoiHexWorldWeather` (11 tasks, 66 Weather tests). F2 needs a re-plan against the Draoi amendment before it starts |
| 2 | **Feature 2 — CA pipeline.** @ca-pipeline.plan.md | Its final task | Done | — | Holds the design risk (10 GDD steps, determinism, region forcings). Start here after F1; Done 2026-11-24 (ca-pipeline plan closed; Draoi package DraoiHexWorldWeather) |
| 3 | **Feature 3 — WeatherModule & deferred step.** @weather-module.plan.md | Its final task | Done | — | Deletes `JobSystemPlaceholderConsumerModule`. Needs World Step F1-F2 and DiaDeferredStep F1-F4; Done 2026-11-24 buildable scope (aab693439..). Deferred: AC 33-35, 37-39 + Task 16 (F7-9, DraoiHexWorldHydrology); production manifest waits for WeatherTestbed; preset/state-replace apply = F6/F4 |
| 4 | **Feature 4 — Weather save / load.** @weather-save.plan.md | Its final task | Done | — | Its first task is the E1 + World Generation load event-order integration test; Built 2026-11-24, buildable scope; ACs 22-23 Skipped until F7/F8; spec stays Approved |
| 4a | **Shared-base audit (added 2026-11-24, speed-up pass; run before the first task of Features 5 to 9 that touches the stage).** Read-only review of `Cluiche/CoW/World/WorldStep/WorldStepStageBase.h` and its callers, `WorldSimSaveCodec`, `HexWorldSaveCodec` and `WorldStepModule`, hunting the bug classes weather-save found late: `Root()` versus `CurrentNode()` in save and load; per-system state captured at `Capture` but not carried through the pending record or restore (the `pendingBiome` class); queue-entry apply order in `ApplyEntry` at `Capture` (preset, `StateReplace`, `CycleChange`, influences, commands); `Latch`/`Age`/discard in the commit hook and `PublishCommit`; world-change, preset and state-import clearing. Walk each of Features 5 to 9 against the contract (rows named in each plan's Task 0 note). Output: findings list; each real bug gets a failing test in the base's own test file and a fix, in one fix row, before the feature rows start | Findings in notes; any failing-then-fixed base test run with `dia run googletest --filter="WorldStep*:Weather*" --shards 2` | Done | sonnet | One audit for all five plans instead of discovering base bugs per feature. Reads shared code only; edits shared code only through the fix row and only with a test. Ask before escalating past sonnet; Audit 2026-11-25 (sonnet, checked): classes 1 (Root/CurrentNode), 2 (capture-to-pending carry), 3 (apply order, FIFO), 4 (latch/age/discard) clean. Class 5 REAL: WorldStepStageBase::OnWorldGenerationComplete, OnWorldGenerationFailed and Restore never clear mQueue (only DoStop does), so a queued Forcing/RegionForcing/BiomeChange from the old world applies to the next world; on a same-size world the cell indices are in range and it applies silently to the wrong cells. Side-store wrap and side.Reset claims rejected (queue cap 128 < 256 slots holds regardless). F5 gap: kStateReplace apply branch unbuilt (owned by F5 per weather-save decision 6, no F5 row). F7-F9 fit the base hooks. Fix row pending queue-clear semantics decision; Fix row 4b Done |
| 4b | **Shared-base fix: clear the mutation queue on world change, world failure and restore** (from 4a; user decision 2026-11-25: clear all; worldsim-kit.md amended). RED then GREEN in `WorldStepStageBase` | `TestWorldStepStageBase.cpp`: an entry queued before a new-revision `OnWorldGenerationComplete`, before `OnWorldGenerationFailed`, and before `Restore` is not applied at the next `Capture`, `QueueCount()` is 0, one Info logged; a re-announce of the restored revision does not clear an entry queued after the restore. `dia run googletest --filter="WorldStep*:Weather*" --shards 2` | Done | sonnet | Shared code; fix only, no refactor; 5 tests added (NewRevision, GenerationFailed, RestoreReady, RestoreNotReady, ReAnnouncePreserves), all pass with --filter='*ClearsTheMutationQueue*:*ReAnnounceOfTheSameRevision*' |
| 5 | **Feature 5 — Weather debug.** @weather-debug.plan.md | Its final task | Done | — | 8 sim-hosted names (7 + `cow.weather.influence`), 8 scalar layers + 2 wind layers, wind overlay, events, 14-entry profile (amended 2026-11-17, row 6d). Pure parts can start after F2; Feature 5 Done 2026-11-25 (weather-debug.plan.md, 13 rows). 7 sim-hosted names registered, the eighth cow.weather.influence lands with Feature 7. Hand-offs to the WeatherTestbed host stage and the Release compile check are listed in weather-debug.plan.md row 26 notes. |
| 6 | **Feature 6 — Presets & regression.** @presets-and-regression.plan.md | Its final task | Done | — | Its regression tests decide whether defaults hold; may change the default baseline table and `cloud_decay` (tuning log); Done 2026-11-24 (presets-and-regression plan closed; row 10a deferred to F7/F8) |
| 6a | **Feature 7 — Weather influence API** (added 2026-11-17). @weather-influence.plan.md | Its final task | Done | — | No dragon content (backlog review row). Storm seeds the carried `pressureAnomaly`. DraoiHexWorldHydrology gets the ground-water part through `CopyGroundWaterInfluence`. Needs F2; Done 2026-11-25 (weather-influence.plan.md header). |
| 6b | **Feature 8 — Climate cycles** (added 2026-11-17). @climate-cycles.plan.md | Its final task | Done | — | ~4-year and ~4-decade cycles; **spin-up stays 52 frozen-phase weeks** (does not lengthen it). Needs F2, F3; 2026-11-29: built except plan rows 18 (.diaapp climate block, needs WeatherTestbed stage) and 25 (close-out); follow-ups 24b to 24d added.; Closed 2026-12-04 (climate-cycles spec and plan Done, commit 581299fe6): rows 17 18 24a-d 25 done; AC 32/33 via presets 10a, AC 36 via weather-save 16a, AC 38 spin-up via weather-module plan row 18. Climate-at-spin-up freezeDay is always 0 (stage has no calendar start at announce). |
| 6c | **Feature 9 — Smoothing** (added 2026-11-17). @weather-smoothing.plan.md | Its final task | Done | — | Visual only, never feeds the CA; preview of F7 influences. Needs F3; Close-out 2026-12-04; Closed 2026-12-04 (smoothing spec and plan Done, commit 2fa8ff5ef): rows 0 2 6 7a 7b 7c 12 13 16 17 18 19. Update takes dayFraction per frame (user decision 2026-12-04). SetCatalogue is called by the module (row 13). |
| 6d | **Sibling amendments owed (added 2026-11-17).** Apply the "Amendments owed elsewhere" lists from `weather-influence.md`, `climate-cycles.md`, `weather-smoothing.md` and DraoiHexWorldHydrology `hydrology-module.md`. They change DraoiHexWorldWeather Features 1–6: `pressureAnomaly` field and constants; pass 0 and the hooks; `IWaterInputSource` and `IHydrologySpinUpHost`; working buffers allocated once per promotion; climate offsets in passes 1, 3 and §6.1; three-buffer `Commit`; `step_day` in the pending record; a `{"valid":false}` blob for a discarded step; `climate` and `influences` save blocks; the eighth layer and the command actions. Also replace "spin-up extended by cycles" with frozen-phase 52 weeks | Specs consistent; `dia check spec-sync` | Done | sonnet | Done 2026-11-17 together with the CHANGE-047 alignment: all amendment lists applied, GDD-aligned constants and counts (14 profile entries, 8 names, 10 layers, 10 saved arrays); `dia check spec-sync` not run (docs-only task) |
| 6e | **Production manifest wiring (moved from the backlog row 2026-11-29).** Add `WorldStepModule` and `DeferredStepModule` to `Cluiche/Assets/CoW/cow_main.diaapp` with `requires_tick_after` (`DeferredStepModule` after `WorldStepModule`, consumers after `DeferredStepModule`) | `dia validate manifest`; CoW boots with the weather stage registered | Done | haiku | Done 2026-12-04. DeferredStepModule was already in cow_main.diaapp (stages all); only WorldStepModule (order weather, synchronous) and WeatherModule were added, in the WeatherTestbed stage manifest (row 6f), plus the Boot transition and stage entry in cow_main.diaapp. dia validate manifest passes; CoW boots, weather stage registers and the world step applies |
| 6f | **WeatherTestbed stage (DraoiHexWorldWeather-owned real wire-up, 2026-12-04, user decision).** Stage `WeatherTestbed` (`Cluiche/Assets/CoW/Stages/WeatherTestbed/`: `.diastage` plus stage `.diaapp` with WorldStepModule and WeatherModule, climate block `start: warm`, sharing the S1 WorldGenerationModule and CellLayersModule), Boot transition, catalogue entries and the E2E scenario `Tests/E2E/scenarios/cow/weathertestbed` (plan `cow/weathertestbed`). WeatherTestbed Feature 1 extends this stage rather than creating its own | `dia validate manifest`; E2E `dia test e2e --suite=cow/weathertestbed --no-build` | Done | sonnet | Done 2026-12-04. No new C++. World generates, 52-week spin-up completes, real tick at Fastest advances week 52 to 2 (4 applies in 28 days). Health: cow.weather Degraded (fallback_baseline, expected: no DraoiHexWorldEcology), WorldStepModule OK. Pre-existing: GameSpeed config falls back (fallback_preset_config) |
| 7 | **System close-out.** System checks moved to worldstep.plan.md Weather-stack close-out (2026-11-17): this row is Done when that row is Done for this system's items. Cross-feature checks (executed in that combined close-out): the deferred-vs-synchronous determinism oracle and a save mid-step round trip over the real module (with World Step F3 built); `dia check deps`; `dia docs registry`; observation scan across all five pillars reported in the notes. Full suite, Release build and sanitizer are not run by this row (sanitizer: on request only, 2026-11-17) | All of the above, in the combined close-out | Done | haiku | Report only (pass/fail, failing names, errors). Then `dia docs spec-done` per feature and for the system once every child is Approved/Done; Closed 2026-12-16: oracle (HydrologyCoupledSpinUpEquality.*) and mid-step save bit-identical (WeatherPendingSaveDfs005, HydrologyCoordinatorSave) tests passed in the full run (24550/0 fail); deps OK; registry regenerated; observation scans Done in feature plans |
| 8 | **GDD fold-back list.** Collect the deviations introduced by the feature specs (Feature 1 D-1 to D-3, Feature 6 D-6.1 to D-6.4 including the tuning log, Feature 2's 21st constant `cloud_decay` (20th after the drain moved to DraoiHexWorldHydrology, 2026-11-17), week derived from the step day) into one note for the GDD session. **Do not edit the GDD** (feedback_gdd_edits_via_gdd_session) | — | Done | haiku | Docs only. Send the text to the CoW/GDD session; Collecting 2026-11-24. F6 adds: D-6.1 to D-6.3; D-6.4 snow.melt_threshold 0.35 to 0.15, snow.melt_rate 0.3 to 3.0, constraint snow_threshold <= melt_threshold removed (snow and melt overlap 0.15-0.3; sweep: at melt threshold 0.30 no rate gets low snow under 0.30, so the threshold had to move); D-6.5 spring-melt test redefined (low snow gone by Spring week 10, alpine retained to week 13, gone by week 20); rain_shadow preset wind is 0 degrees (east) since angleDegrees is on-screen counter-clockwise. DESIGN SUGGESTION for the GDD owner: temperature has no elevation lapse rate (solar target = biome baseline x latitude only), so mountain cold depends on the Alpine biome, not altitude; an elevation term in the solar target would be truer to geography and would likely let the melt threshold sit nearer the snow threshold. Open: winter-snow scenario 0.615 vs 0.70 (leeward rain shadow, per-cell bar 0.1).; 2026-11-24 F2 lapse amendment BUILT: solar.lapse_rate 0.15 additive (temperature target lost at elevation 1.0, range 0-0.4); target=clamp(baseline*(1-latCool*lat)-lapse*elevation,0,1) in pass 1 and week-0 seeding. Retune D-6.7: Alpine baselines 0.36/0.58/0.38/0.22, melt_rate 4.5 (threshold 0.15), rain_shadow preset moisture 0.7 speed 0.5. Results: spring melt 0.079/0.81/0.054, winter snow 0.958, rain shadow 2.62, coastal 5.19. Fold-back sent to cow-48; 2026-11-29 add: A4_TuningParameters.md line 194, climate cycle keyframes are {u,value} records and shape is a string (fix d7771633d). Send to the GDD session.; All fold-backs applied: earlier items via cow-48, keyframe file shape as GDD CHANGE-057 (cow-c8, 2026-12-04). Nothing owed. |

## Open items carried from the specs

| Source | Item | When to decide |
|---|---|---|
| F6 ODQ 1 | Do the GDD ratios hold on a 40 × 24 hand-built terrain? Enlarge the fixture before touching tuning levers | First F6 regression run |
| F6 ODQ 3 | Direction expression for `coastal_storm` and `drought` presets (`towardLand` / `awayFromWater`) | F6 plan |
| F3 ODQ 1 | A re-announced identical world re-spins and may discard a week; needs World Generation's content hash | When DraoiHexWorldAssetBundle exposes `GetWorldContentHash` |
| F3 ODQ 2 | Spin-up wall time at the Slowest preset on a 2-worker cap is unmeasured | First WeatherTestbed run |
| F4 ODQ 1 | E1 load vs World Generation `WorldGenerationComplete` order: possible silent overwrite after load | F4 first task |
| F5 ODQ 3 | How the panel card gets SimPU values without the `debug.domain_state` cross-PU debt | F5 first task |

## Open-items review (2026-11-16)

All accepted by the user on 2026-11-16. These supersede the matching "Open items" lines in the feature plans.

| # | Decision |
|---|---|
| 3 | The coastal 1.5x ratio regression runs on the **66x42** fixture (the golden size), not 40x24. 40x24 stays for the fast tests |
| 5 | `WeatherStateRecord` is a plain struct created by **F3 Task 7**; F4's codec fills it (F3 precedes F4 in build order) |
| 10 | A re-announced identical world re-spins and may lose one in-flight week; accepted until DraoiHexWorldAssetBundle exposes a content hash |
| 11 | `weather_parameters.json` lives at `Assets/CoW/Global/Weather/` |
| 12 | No `startWeekOffset` in the F6 regression tests (only the WeatherTestbed headless runner uses it) |
| 13 | `ca-pipeline` test terrains are hand-built at World Generation's dimensions: Small 66x42, Large 104x64 |
| 18 | Test file names follow Feature 1's layout; save-field range names are checked in `weather-save` Task 4 |
| C | Settled by running: E1 load vs `WorldGenerationComplete` order (F4 Task 1), debug-panel stream and hotkey table (F5 spikes), spin-up wall time (first WeatherTestbed run) |

