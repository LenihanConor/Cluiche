# Plan: HydrologyTestbed (system)

**Spec:** @docs/specs/applications/cow/systems/hydrologytestbed/hydrologytestbed.md
**Status:** Not Started

System-level tracker. Each row is a feature spec with its own plan; the detailed tasks live there. HydrologyTestbed repeats WeatherTestbed's shape (see `docs/specs/applications/cow/systems/weathertestbed/weathertestbed.plan.md`, Done). Nothing is committed by the planning session; the user commits.

## Build order and parallelism

```
F1 Part A  extract HexWorldTestbedHost  (WeatherTestbed gate)   <- starts NOW, needs no Hydrology
F2 checks + 5 Draoi prechecks (pure)                            <- starts NOW (Hydro F1/F2 built)
        |
        v
F3 Draoi HydrologyAdapter + run table + stub worlds             <- adapter rows start NOW (parallel to F2)
        |   stub-world SLOW verdict needs Hydro F5 + F6
        |
F1 Part B  stage, card section, E2E, showcase                   <- fakes now; live rows need Hydro F3 module + F5 + F6
        |
        v
F4 scenarios + mode guard + walkthrough                         <- data/pure rows after F1 Part A; E2E after F1 B + F3 table
        |
        v
F3 real-world verdict rows                                      <- Bake row 6 (+ WG amendment 8 for Test 3)
        |
        v
close-out (one full suite, Release, SLOW_)

F5 History & Graphs: Deferred (HexWorldInspector F2). No plan.
```

- **Recommended order:** F1 Part A and F2 in parallel; F3 Draoi adapter rows alongside F2; F3 CoW rows after F2; F1 Part B and F4 as DraoiHexWorldHydrology F3, F5 and F6 land; F3 SLOW proof rows once F5 and F6 exist; real-world rows last.
- **First full verdict:** F2 + F3 on stub worlds (rows 2 and 3 here), as in WeatherTestbed. It needs Hydrology F5 (direct sink) and F6 (presets, `ScriptedWaterInput`, `ReachCycleScript`, goldens), not the stage.
- **Critical path** is DraoiHexWorldHydrology F5 and F6, which are being built in another session. Everything that does not need them is ordered first.

## Dependency state (read from the tree, 2026-12-14)

| Needed | State | Gates |
|---|---|---|
| Hydrology F1 (data, parameters, `HydrologyTerrain`, basin table) | Built; plan rows 22-23 (scoped verification, close-out) outstanding | F2, F3 |
| Hydrology F2 (water pipeline, `HydrologySimulation`, `WaterTotals`, `Passability`, `Testing/HydrologyTestGrids.h`) | Built (rows 0-29 Done except generated-world rows 24-25, Blocked, and close-out 30-31) | F2 checks, F3 adapter |
| Hydrology F3 sim half: `HydrologyRunner`, `HydrologySimulation` Capture/Run/Commit, `HydrologySnapshot`, `HydrologyTerrainBuilder` | Built (module plan rows 0-7 Done) | F3 adapter |
| Hydrology F3 module half: `HydrologyModule`, `HydrologyStage`, input resolver, sinks, real-world ingest | **Not built** (module plan rows 8-29 Not Started) | F1 Part B live rows, F3 live-vs-runner |
| Hydrology F5: typed `HydrologyCommand`, `DirectSink`, `QueuedSink`, `cow.hydro.*`, offer, overlays, card | **Not built** (debug plan Not Started) | F3 setup rows, F1 rows 16, 19, 20, 26, F4 rows 6-10 |
| Hydrology F6: presets, `ScriptedWaterInput`, `ReachCycleScript`, goldens | **Not built** (presets plan Not Started) | F3 rows 5, 6, 13, 14, 16, 17, 20, 21; F1 rows 19, 21, 27; F4 rows 6, 10 |
| DraoiHexWorldWeather, World Step, DraoiHexWorldView, SimRunner, Bake prechecks (weather ones), CoW-Shared scenarios, WeatherTestbed | Built | all |
| Bake Test Worlds row 6 (first bake approved) | **Not Started (user gate)** | F3 rows 23-24 only |
| World Generation amendment 8 (basin table, bed elevation) | Not built (consumer-amendments row 14) | Test 3 and `dry_and_lake_basin` on real worlds only |

## Tasks

Row number = feature number.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | **Feature 1: Stage & World.** @stage-and-world.plan.md | Its final task | Not Started | sonnet | 34 rows. **Part A (rows 0-12) extracts `HexWorldTestbedHost` first and must keep the WeatherTestbed regression gate (AC 2) green:** same unit counts, E2E results and showcase check results as the baseline captured in row 0. Part A needs no Hydrology. Part B live rows: **[Hydro F3 module] [Hydro F5] [Hydro F6]**. Row 29 is the user sign-off (play both modes, watch the showcase) |
| 2 | **Feature 2: Hydrology Checks.** @hydrology-checks.plan.md | Its final task | Not Started | sonnet | 22 rows. Pure code: week summary, helpers, ten tests as checks, five Draoi prechecks and `PickLongestRiver`. Starts now. No Hydro F3/F5/F6 or Bake dependency. `t10.goldens_match` is built against a scripted list here; the real golden is wired in F3 row 16 (**[Hydro F6]**) |
| 3 | **Feature 3: Headless Runner & Report.** @headless-runner.plan.md | Its final task | Not Started | sonnet | 29 rows. Draoi `HydrologyAdapter` and new `ExecutorKind` values (rows 1-8, start now), CoW run table and stub worlds, two `SLOW_` tests. Setup and preset rows: **[Hydro F5] [Hydro F6]**; live-vs-runner: **[Hydro F3 module]**. Rows 23-24 (real-world verdict) are **[Bake row 6]** (Test 3 also **[WG amendment 8]**). Row 22 is the user gate on the first-run findings |
| 4 | **Feature 4: Scenarios & Walkthrough.** @scenarios-and-walkthrough.plan.md | Its final task | Not Started | sonnet | 16 rows. Adds the mode guard (additive host change after F1 Part A), 14 scenarios, vocabulary and tests. Data and pure rows start after F1 Part A; rows 6-8, 10 are **[Hydro F5] [Hydro F6]** and F1 Part B. Row 11 is the user wording review |
| 5 | **Feature 5: History & Graphs.** [history-and-graphs.md](history-and-graphs.md) | None | Deferred | — | Deferred to HexWorldInspector F2 (2026-12-14). No plan |
| 6 | **System close-out, the one full verification.** Run once, here and not per task: `dia run googletest` (full, all four layers); a Release build run of the cow and draoi layers; the SLOW_ tests once together (`SLOW_HydrologyTestbedVerdict`, `SLOW_HydrologyTestbedCoupled`, and `SLOW_WeatherTestbedVerdict` as the extraction regression); `dia check deps`, `dia check arch`, `dia check sln-sync`, `dia check spec-sync`, `dia validate manifest`, `dia docs precommit`, `dia docs vcxproj-repair`; the E2E: smoke, view, scenarios for hydrologytestbed, plus the weathertestbed suite and showcase one last time. Then per feature `dia docs spec-done <spec>` (F1-F4), `dia docs registry`, and the observation scan result across all five pillars reported in Notes. No sanitizer (on request only) | All of the above pass | Not Started | haiku | Run and report only; do not run until rows 1-4 are Done. Record the first-run baseline decisions (which Default magnitudes were recorded). If F3 rows 23-24 are still Blocked on Bake row 6 or WG amendment 8, close the system with those rows named as exceptions and the real-world verdict as a follow-up row, not a Loose Ends entry |
| 7 | **GDD fold-back list.** The six deviations in the system spec (graphs not in-game; two SLOW tests; mode is a launch choice; forced years are presets; Tests 5 and 6 run 25 years not 100; stale `TestbedRoster.md` row) plus the first-run findings from F3 row 22. **Do not edit the GDD** (feedback_gdd_edits_via_gdd_session) | Text handed to the GDD session | Not Started | haiku | Docs only; send the text to the GDD session |

## Verification cadence and cross-feature rules

- Scoped `dia run googletest --layer cow|draoi --filter=... --shards 2` while iterating; a feature's final rows run the wider feature filter once. **Full suite, Release run and SLOW_ run happen once, in row 6.** The only SLOW_ runs earlier are F3's two proof rows (20, 21), which are the feature's deliverable, run once each.
- TDD for all new public API, RED proven. No mutation checks. Gap audit closes every feature plan. Observation scan after each feature (High findings only, separate `chore` commit).
- Model column: haiku for runs, scaffolding and plan/doc updates; sonnet for implementation. **No opus row**: no task needs architecture judgment that the specs have not already settled. If the host extraction (F1 Part A) turns up a design problem, stop and ask before upgrading (feedback_confirm_opus).
- Engine boundary: the host and everything HydrologyTestbed-specific are CoW. The Draoi pieces (`Adapters/Hydrology/`, the five prechecks and `PickLongestRiver`, the new `ExecutorKind` values) stay inside the features that own them, as confirmed by the user on 2026-12-14. No Dia change is planned; if one appears, flag it.
- Output under `out/CoW/hydrology_testbed/` and `out/CoW/hydrology_showcase/` (PD-009).
- Link rule: every feature plan updates its own rows with `dia docs plan`; the spec Status links back to its plan.

## Sign-offs and user gates

| Gate | Where | Status |
|---|---|---|
| Draoi additions (adapter, prechecks, new executors) | Spec 2026-12-14 | Given |
| Play the stage in both modes; watch the showcase and review `index.html` | F1 row 29 | Pending |
| First-run findings, accepted known failures, recorded Default magnitudes | F3 row 22 | Pending |
| Bake first-bake approval, precheck extension to recipes | F3 row 23 (Bake row 6) | Pending, owned by Bake Test Worlds |
| Wording of the 14 scenarios | F4 row 11 | Pending |
| Launch-scenario shape | F4 row 9 | Pending |

## Spec gaps and open items found while planning (specs unchanged)

| # | Gap | Where it bites | Proposed handling |
|---|---|---|---|
| G1 | The shipped recipes for `coast_range` and `dry_interior` declare only weather prechecks. Adding the five hydrology prechecks to them may fail on the current seed and force a re-seed, which changes the world hash and moves WeatherTestbed's baseline. The spec says only that prechecks run at bake | F3 row 23 | **Resolved 2026-12-14:** accept a re-seed if needed (baseline still empty); review the seed at the Bake row 6 gate |
| G2 | F4 says to reuse WeatherTestbed's `scenario=<id>` launch value and `scenario-*` presets; F1's preset table lists three presets and no scenario launch key | F4 row 9 | **Resolved 2026-12-14:** yes; launch scenario moves into the host, `scenario-<id>` presets added |
| G3 | The mode guard needs a host seam (mode provider) that F1's host table does not list | F4 row 1 | Additive host change after F1 Part A |
| G4 | F3 requires new `ExecutorKind` values for ranges 1, 2, 7, 16 and serial but names none (today `Capped`, `ReverseOrder7`) | F3 row 8 | **Resolved 2026-12-14:** `Fixed1`, `Fixed2`, `Fixed7`, `Fixed16`, `Serial` |
| G5 | Spec text says `isCrossing`; the real `HydrologyTerrain` member is `isProtected` (renamed by Hydro F2 task 0b). `kMaxBasins` is not in the tree yet | F2 rows 1, 5, 8 | Use the real names; record the constant chosen |
| G6 | F3 names only `StubWorldsSmall` SLOW tests; there is no test name or world source for the real-world verdict once Bake row 6 lands | F3 row 24 | Proposed `BakedWorldsSmall` variants; confirm |
| G7 | F2's spec starts on Hydro F2 only, but `t10.goldens_match` needs Hydro F6's golden file | F2 row 15, F3 row 16 | Scripted golden list in F2; real file wired in F3 |
| G8 | Build order says F1 follows Hydro F3 and F5, but F1's Depends-on also lists F6 (presets), needed for the default preset and the showcase beats | F1 rows 19, 21, 27 | Planned as F6-dependent |
| G9 | F1 says the report generator moves to "a shared E2E helper" without a path | F1 row 10 | Proposed `Cluiche/Tests/E2E/scenarios/cow/shared/`; confirm import mechanism |

No gap blocks planning.
