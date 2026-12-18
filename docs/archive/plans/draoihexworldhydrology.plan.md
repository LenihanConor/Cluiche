# Plan: DraoiHexWorldHydrology (system)

**Spec:** @docs/specs/applications/cow/systems/draoihexworldhydrology/draoihexworldhydrology.md
**Status:** Done

Re-planned 2026-12-08 for the Draoi layer (F1, F2). Readiness pass 2026-12-13: F2 refreshed against the built F1 code; F3 to F6 rewritten against the built Weather adapter; decisions recorded in the system spec's "Readiness amendment (2026-12-13)".

This is the system-level tracker, rebuilt 2026-11-18 against the world-sim review amendment and the Spec-6 resolutions. Each row is a feature spec with its own plan, and the detailed tasks live there. A feature is Done only when its own plan's final task is Done. Plans are named below, never cited by task number: foundation and DraoiHexWorldWeather plans are being rebuilt in parallel.

DraoiHexWorldHydrology sits in the weekly world step between DraoiHexWorldWeather and DraoiHexWorldEcology, so the order inside one step is DraoiHexWorldWeather -> DraoiHexWorldHydrology -> DraoiHexWorldEcology, with DraoiHexWorldEcologySuccession inline. The cross-system order lives in the World Step plans and `draoihexworldweather.plan.md`.

DraoiHexWorldHydrology no longer builds its own parameter, biome, save, command, selector or stage-skeleton machinery. It **uses** the foundation pieces below and adds only its own data (sidecar, presets, fields) and its own hooks.

## Build order and parallelism

Foundation first. These are separate specs with their own plans; DraoiHexWorldHydrology rows wait on them by name:

```
Parameter Files (DiaAttribute)
   -> Biome Registry (World Generation)            [also needs Parameter Files for the terrain profile maps]
   -> Grid Search Helpers (DiaPathfinding)   [independent of the two above; World Generation migration only]
   -> World-Sim Kit (World Step F4)   [needs Parameter Files, Biome Registry, Grid Search Helpers]
   -> DraoiHexWorldWeather F1-F3 (+ the World Step plans for the stage chain)
   -> DraoiHexWorldHydrology:

F1 data & parameters ---> F2 water pipeline ---+--> F6 presets & regression (pure parts; R-Reach on the fixed driver)
                                               |
                                               +--> F3 module & World Step stage --+--> F4 save / load
                                                      (needs the kit, World Step,    +--> F5 debug & history
                                                       DraoiHexWorldWeather F1-F3, DiaDeferredStep)
```

What can start before the foundations are Done, on fakes or hand-built data:

- **F2 (water pipeline)** is pure logic on hand-built grids and a hand-filled `HydrologyParameters` struct. Everything except the parameter-snapshot task, the generated-world checks and the golden can start once F1's types, test grids, `BasinCurve`, derivation, `Initialise` and topology tasks are Done. Its tree grouping needs the Grid Search Helpers plan Done; its soil multiplier test needs the Biome Registry plan Done.
- **F1's** types, plain parameter struct, test grids, `BasinCurve` and derivation need only the `BiomeIndex` type from the Biome Registry plan. The sidecar, strict load, packs and binding tasks need the Parameter Files and Biome Registry plans Done.
- **F6's** loader, scripted driver and per-scenario checks need the World-Sim Kit's `CellSelectorSet` (needs the World-Sim Kit plan Done); its R-Reach on the fixed driver needs F2 only.
- **F3's** pure parts (sink aggregation, influence translation, snapshot, spin-up ticket) can be built against the kit's `FakeWorldStage` once the World-Sim Kit plan has the stage base Done. The real stage needs the World Step plans (stage chain), DraoiHexWorldWeather F3 and DiaDeferredStep F1 to F4 Done.
- **F5's** pure parts (command model, event detection on snapshots, health evaluation) can start after F2; its commands go through `SimCommandSet` and `cow.hydro.params`, which need the World-Sim Kit plan Done.
- **F4** needs F3, the kit's save codec and DiaDeferredStep F3 Done.
- **DraoiHexWorldWeather coupling.** DraoiHexWorldWeather F1 to F3 are amended for the hand-off (`waterToGround`, `glacierInput`, firn, DraoiHexWorldHydrology inputs latched at `Capture`). DraoiHexWorldHydrology F3 and DraoiHexWorldWeather F3 meet at `SetHydrologyProvider(provider, host)` and `SetWaterSource`, wired through the stage base's `OnStartExtra` / `OnStopExtra`. Build them in either order behind fakes, then integrate.

## Sign-offs (AD-001)

None needed in DraoiHexWorldHydrology: it adds no Dia code. The pure sim is Draoi (`Draoi/HexWorld/DraoiHexWorldHydrology/`) and the adapter is CoW (`Cluiche/CoW/World/Hydrology/`). The Draoi additions made from F3/F4 adapter work are pre-approved (system spec readiness amendment, decision 10). Engine pieces are consumed, not changed: DiaDeferredStep, DiaCellLayers, DiaCellHistory, DiaAttribute `ParameterFile`/`ParamBinding`, DiaValueSchema, DiaCondition (through the kit), DiaPathfinding grid searches, `HexTopology`, `CellLayerGolden.h` and `SimQueryHost`. The Dia changes those foundations need were signed off in their own specs (2026-11-18).

A Dia need found mid-task is flagged and asked about, not placed in the game.

## Cross-feature rules

- **Use, don't rebuild.** DraoiHexWorldHydrology tasks use `ParameterFile`/`ParamBinding`, the `BiomeRegistry`, the grid search helpers, `WorldStepStageBase`, the save codec, `SimCommandSet`, `ParamCommandHelper`, `WorldCellFields` and `CellSelectorSet`. A task that would write an DraoiHexWorldHydrology-private version of one of these is wrong: stop and flag it.
- **Naming** comes from `WorldSimNames.h`: stage id `hydro`, participant id `cow.hydro`, layer ids `hydro.<field>`, schema keys `cow.hydro.layers/<field>`, formats `draoi.hydro_params`, `draoi.hydro_state`, `draoi.hydro_preset` (F3's first CoW task fixes `WorldSimNames.h`, which still builds `cow.*`). `HydrologyUpdated` is hand-written in `HydrologyMessages.h`, as Weather's are.
- **Verification cadence:** each task runs a narrow `dia run googletest --filter="<suite under work>" --shards 2` (for example `*HydrologyPipeline*`, always `--shards 2`); the feature-wide `*Hydrology*` filter runs only in that feature's scoped-verification task. `SLOW_` suites (100-year runs, R-Reach, any run of 10 or more simulated years) are skipped by default and run once in the feature's scoped-verification task with `--filter="SLOW_*"` and once in the weather-stack close-out. The **full** suite, the single Release build and the cross-feature checks run once, in the World Step weather-stack close-out. Row 7 executes its cross-feature checks there:
  - deferred vs synchronous over three stages;
  - save mid-step;
  - R-Reach coupled with DraoiHexWorldWeather.
- Sanitizer on request only. **No mutation checks.** Debug perf is a ballpark note, never a gate. World-sim results are verified from cell data and stats, not screenshots.
- **TDD** for all new public API (`.claude/skills/tdd.md`). RED is proven with quoted output. Mechanical tasks are exempt.
- **Gap audit** closes every feature plan, followed by the Observation Opportunity Scan, scoped verification and close-out.
- **Layer goldens:** `hydrology_layers.golden.json`. F2 owns the `pipeline/` keys and F6 the `scenario/` keys. Keys use the renamed layer ids (`hydro.soil_moisture` and so on). Regenerate only deliberately (`DIA_UPDATE_GOLDEN=1`). The number of goldens is recounted at build.
- **Water balance** is checked in every pipeline-touching task (Feature 2's tolerance). A balance regression is a stop-and-debug, not a tolerance bump.
- **Commit after each task**, with the plan row updated in the same commit (`dia docs plan`).
- **Model column:** haiku and sonnet only. Ask before any opus dispatch (feedback_confirm_opus).
- **Perf is report-only, Debug ballpark** (`cow.hydro.step_ms`). A bad ballpark queues a perf pass, it does not gate.

## Tasks

Row number = feature number. Row 0 is the foundation check. Recommended build order after the foundations: **1, 2, 6, 3, 4, 5**.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | **Foundation readiness check, read only. Superseded 2026-12-08: all foundations are built (Parameter Files, BiomeRegistry, grid search helpers, World-Sim Kit, World Step F1-F3, Weather F1-F9); each feature plan confirms real header signatures in its own first task.** Original text: Confirm the Parameter Files, Biome Registry, Grid Search Helpers, World-Sim Kit and DraoiHexWorldWeather F1 to F3 plans are Done or in the state each feature below needs; list per feature which foundation it is waiting on. Note that blackboard-scopes.md is not used by any DraoiHexWorldHydrology spec | Findings recorded in notes | Done | haiku | TDD-exempt. Write "needs <plan> Done" on each waiting feature row; never start an DraoiHexWorldHydrology task that would reimplement a missing foundation piece |
| 1 | **Feature 1: Data & Parameters.** @hydrology-data.plan.md | Its final task | Done | — | Tasks 0-21 Done. Task 22 (scoped verification) has the CoW-layer shipped-sidecar run outstanding; task 23 is close-out. Neither gates F2; Done 2026-12-15, archived plan |
| 2 | **Feature 2: Water Pipeline.** @water-pipeline.plan.md | Its final task | Done | — | Holds the design risk (cascade, basins, balance). Ready: F1 tasks 1-21 satisfy its Needs. Task 0b renames `isCrossing` to `isProtected` first; Done 2026-12-15, archived plan |
| 3 | **Feature 3: Module & World Step Stage.** @hydrology-module.plan.md | Its final task | Done | — | Derives `WorldStepStageBase` (hooks only). Sim-side tasks need F2 `Step`; adapter tasks start on fakes. First CoW task fixes `WorldSimNames.h` format ids (touches Weather). Real-world ingest tasks need World Generation amendment 8 (consumer-amendments row 14, Pending); the rest runs on hand-built and lakes-only worlds. Coupled spin-up is row 11; Done 2026-12-14 except Task 25 (real-world ingest) Blocked on WorldGen amendment 8; promoted to backlog. See hydrology-module.plan.md |
| 4 | **Feature 4: Save / Load.** @hydrology-save.plan.md | Its final task | Done | — | Kit codec: `SavedField` list, biome palette, `cow.hydro`. Needs F3, the World-Sim Kit and DiaDeferredStep F3; Done 2026-12-15. AC 18/19 (mixed Weather/Hydrology) moved to row 11. Open: AC 35 pending-biome re-supply needs Succession; HydrologyModule needs ValueSchemaService consumes channel in any real manifest that hosts it (none does yet). |
| 5 | **Feature 5: Debug & History.** @hydrology-debug.plan.md | Its final task | Done | — | 8 layers (`hydro.<field>` ids), six sim-hosted command names (`state`, `basins`, `find`, `params`, `preset`, `balance`; recount at build), history defaults, health. Pure parts can start after F2; 2026-12-15: tasks 0-29, 32-34 Done and committed (703 hydrology tests green); open: task 30 live eyeball (Blocked on HydrologyTestbed host), 31 Release compile (World Step close-out), 35 close-out. Unfed wiring is on HydrologyTestbed stage-and-world row 16; Closed 2026-12-16; live eyeball + Release check moved to HydrologyTestbed stage-and-world row 16a |
| 6 | **Feature 6: Presets & Regression.** @hydrology-presets-and-regression.plan.md | Its final task | Done | — | `draoi.hydro_preset` files, `CellSelectorSet` selectors, `hydro.basin_kind`. Fixed-driver parts start after F2 and the World-Sim Kit. The coupled `SLOW_` R-Reach waits for DraoiHexWorldWeather F3 + DraoiHexWorldHydrology F3; Done 2026-12-16 (3f60e8875): R-Wet/R-Ice/R-Ford fully asserted; fold-back items sent to GDD session |
| 7 | **System close-out.** System checks live in the World Step weather-stack close-out: this row is Done when that row is Done for this system's items. Cross-feature checks (executed in that combined close-out): the 104-week deferred-vs-synchronous oracle over `["weather","hydro"]` and `["weather","hydro","ecology"]` (once DraoiHexWorldEcology is in); a save taken mid-step and reloaded is bit-identical; the coupled `SLOW_` R-Reach; `dia check deps`, `dia docs precommit`, `dia check spec-sync`. Full suite, Release build and sanitizer are not run by this row | All feature plans Done; pass/fail and failing names only | Done | haiku | Report a failing cross-feature check, don't fix it in this row; Close-out 2026-12-16: Debug full suite, SLOW_ suites, Release all layers, deps/precommit/spec-sync green; Tracer TLS-ring crash and Release test guards fixed on the way |
| 8 | **HydrologyTestbed handoff.** When the GDD locks HydrologyTestbed (its interview was requested 2026-11-17), write the Cluiche HydrologyTestbed spec (`/spec-system`) and add it to `BACKLOG.md` | Spec drafted and approved | Done | sonnet | Not an DraoiHexWorldHydrology deliverable. It is here so it isn't lost; Written: hydrologytestbed/ system + 5 feature specs, all Approved 2026-11-24; on BACKLOG (rows 11b and HydrologyTestbed). No plan yet |
| 10 | **Asset-bundle `hydro` pack participant and HexWorldEditor `draoi.hydro_params` form route** (amendment item 13). Tracking row, no new spec (readiness decision 13) | Done when F3's pack-participant rows are Done and the hydro form route row exists in the HexWorldEditor plan | Done | haiku | Participant specced in `draoihexworldassetbundle/consumer-adoption.md` and `hydrology-module.md`; built in F3 (unblocked: the AssetBundle is built). Editor route specced in `hexworldeditor/table-and-form-editors.md`; that editor has no plan yet, so add the hydro route row when it is written; Pack participant half built in F3 Task 24 (HydrologyPackParticipant, cow_main entry). Open: HexWorldEditor draoi.hydro_params form route; 2026-12-16: pack participant built (F3 task 24); editor route moved to hexworldeditor table-and-form-editors.md amendment item 6 |
| 11 | **Coupled DraoiHexWorldWeather + DraoiHexWorldHydrology spin-up** (readiness decision 6). CoW adapter: drive both sims through the frozen-phase spin-up together, editing Weather's existing `InitialiseSim` spin-up loop | Coupled spin-up converges and is deterministic; Weather's own spin-up tests unchanged; `dia run googletest --layer cow --filter="*Weather*:*Hydrology*" --shards 2` | Done | sonnet | After F3. Closes DraoiHexWorldWeather F3 ACs 33-35 and 37. Write its tasks into hydrology-module.plan.md's follow-up section or a small plan when F3 lands; ask before escalating; Also owns Hydrology Save AC 18 and 19 (moved from hydrology-save.plan.md task 15): hydrology absent from a save loads fresh; with a restored Weather it takes the seed-only path, health OK with one Info; hydrology present and Weather absent restores and BeginSpinUp returns null for that revision; a restore while a coupled ticket is outstanding ignores the later CompleteSpinUp for the old ticket. Add as final tasks of the row-11 plan.; Done 2026-12-16 via coupled-spinup.md (plan rows 0-11) |
| 9 | **Close-out:** `dia docs spec-done docs/specs/applications/cow/systems/draoihexworldhydrology/draoihexworldhydrology.md --archive-plan` | Spec Done | Done | haiku | **Do not run until rows 1 to 7, 10 and 11 are Done** |

## Open items

Readiness pass 2026-12-13: every earlier item is resolved or assigned (system spec "Readiness amendment (2026-12-13)"). What remains:

1. **World Generation amendment 8 is Pending** (`worldgeneration/consumer-amendments.plan.md` row 14). It sits outside this plan. F3 and F4 do not wait for it; F3's real-world ingest tasks, F6's real-world R-Reach and the HydrologyTestbed do. Schedule it before those tasks.
2. **The DraoiHexWorldEcology water-sink provider** (vegetation ET) is DraoiHexWorldEcology's to build, against F3's `IWaterSinkProvider` adapter. It is not tracked here.
3. **GDD open item:** the DRY_RIVERBED marker duration (20 to 100 years) is likely too long. A HydrologyTestbed tuning note, not a blocker.
4. **Counts to recount at build:** scalar parameters (sidecar `kind: parameter` entries), 3 biome maps, 8 layers, 6 command names, goldens.

Resolved 2026-12-13 (kept for history): parameter lifecycle (decision 1); amendment items 8, 9, 13 (FileWatcher → F3, `WorldCellFields` contribution built in F1 Task 14, pack participant → F3 and row 10); stale system-spec body text (superseded-text table in the readiness amendment); terrain ingest `terrainType`/`soilDepthMult` (built in F1 Task 2; hydrology-data.md amended); Alpine/Tundra roles (decision 9); map-column binding (`ParamBinding::BindMap`); package placement (Draoi package scaffolded; adapter `Cluiche/CoW/World/Hydrology/`).
