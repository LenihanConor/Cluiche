# Cluiche Backlog

Derived from spec status across `docs/specs/`. When a spec moves to Done, move it to [BACKLOG-HISTORY.md](BACKLOG-HISTORY.md).

**Row rule.** One row per item, about 300 characters: status in a sentence, the next step, a spec link and blockers. Progress, follow-ups and open tasks go in the plan as task rows; design decisions go in the spec. Do not grow a row with dated status logs.

One backlog for every project. The **Project** column says whose work it is: `Dia` (engine, including DiaCLI and editors), `CluicheTest`, `CoW`, or `Baseline` (CluicheGameBaseline). Filter with `/backlog <project>`. An engine capability a game needs is a `Dia` row with "CoW needs" in the notes, not a separate list (cross-boundary detail: [dia-needs.md](specs/applications/cow/dia-needs.md)).

**CoW rows.** CoW design intent lives in the GDD (`C:\GitHub\DesignDocs\COW`): systems in `Output Docs/GDD/08_SystemsDeepDive/`, testbeds in `Output Docs/GDD/10_PrototypeStrategy/TestbedRoster.md`; specs are under [specs/applications/cow/](specs/applications/cow/cow.md). Every CoW row is one of two kinds, each with one clear deliverable:

- **System**: one GDD system (DraoiHexWorldEcology, DraoiHexWorldWeather, ...) built as CoW modules. Deliverable: the system spec, its features, and the module(s) with unit tests.
- **Testbed**: one stage (AD-005) that proves one or more systems. Deliverable: the stage, its modes and presets as panels, and its pass/fail tests.

Sub-tasks (individual features, CLI changes, skills) live in the item's spec and plan, not here.

---

## CoW Build Order

Build in this order (grouped into phases, reordered 2026-11-24: Weather, Hydrology, Ecology; DraoiHexWorldAssetBundle Done 2026-12-08). The **#** column is the only place build numbers appear (naming pass 2026-12-05): item names and dependencies everywhere else use the item's name and link its spec, so renumbering touches only this table. Excludes Done rows. Order is by dependency first, then by how much each item unblocks.

| # | Item | Why here | Can overlap with |
|---|------|----------|------------------|
| **Phase 1: Weather** | | | |
| 2 | World Step (F1 Step Chain first, then F2, F3) | Owns the `world` channel; World-Sim Kit needs its F1 interface | — (F1 is pure logic on fakes) |
| 4 | DraoiHexWorldWeather (F1–F9 built 2026-12-04, incl. the former extensions phase; `WeatherTestbed` stage exists). Open: F3 ACs 33–35 and 37 wait for DraoiHexWorldHydrology; the system close-out rides the Weather-stack close-out (worldstep.plan.md row 6) | Unblocks WeatherTestbed and DraoiHexWorldHydrology | — |
| ~~9~~ | ~~WeatherTestbed~~ | Proves DraoiHexWorldWeather. Mockup v5 signed off 2026-12-05; Feature 1 re-planned (extends the built `WeatherTestbed` stage, adds its debug view). `HistoryDriverModule` built 2026-12-05 ([history-driver.plan.md](specs/applications/cow/systems/fullworldtestbed/history-driver.plan.md); not yet in any manifest). Feature 2 (31 weather checks) Done 2026-12-06. Feature 1 rows 1, 14a, 30-34, 37 Done 2026-12-08 (real bundle adapter, shared-section wiring, weather debug hand-offs, showcase report). Next: Feature 1 row 36 (showcase E2E, WIP), rows 15, 18 (card), 38, 35 (bake test worlds), then Feature 3 Done 2026-12-08 (`SLOW_WeatherTestbedVerdict` runs R1-R7 over stub worlds; `SLOW_` green 2026-12-08: stub latitude band fixed Tests 4-5; Test 3 (storm travel, 6-10 weeks) is a known failure in the test: anomaly decays 0.7/week with no advection, so a storm lives 3 weeks in place (A4 §2 weather decision needed); re-run on baked bundles from row 35) | — |
| **Phase 3: Hydrology** | | | |
| 11 | DraoiHexWorldHydrology | Needs World Step, DraoiHexWorldWeather F3, World Generation amendment 8 for real worlds. Adopts DraoiHexWorldAssetBundle as it is built | — |
| 11b | HydrologyTestbed (row in Spec Work Needed → CoW) | Proves DraoiHexWorldHydrology; needs WeatherTestbed F4. Coupled mode waits for DraoiHexWorldWeather F8 | — |
| **Phase 4: Ecology** | | | |
| 7 | DraoiHexWorldEcology (F1–F11) | F1–F6 need only hand-built terrain; reads DraoiHexWorldHydrology ground water. Adopts DraoiHexWorldAssetBundle as it is built | — |
| 8 | DraoiHexWorldEcologySuccession | Needs DraoiHexWorldEcology F1–F5 | — |
| 10 | EcologyTestbed | Proves DraoiHexWorldEcology (Controlled mode needs no weather/succession) | — |
| **Phase 5: Integration and the rest** | | | |
| 12 | HexWorldInspector (F1–F6, plus the terrain and bundle scope added 2026-12-05) | Editor track; F1 can start on a fixture file at any time | any (editor track) |
| 13 | HexWorldInspector Feature 7 (Snapshots, Phase 2) | Needs HexWorldInspector F1/F3/F6 and the E1 `ISnapshotStore` adapter | — |
| 14 | HexWorldInspector Features 8–12 (Phase 3) | Need real weather and ecology data, so after DraoiHexWorldWeather and DraoiHexWorldEcology | — |
| 15 | HexWorldEditor (one plugin: Data, Map, Run tabs) | Needs DraoiHexWorldAssetBundle (Done) and DraoiHexWorldSimRunner for the Run tab | any (editor track) |
| 16 | FullWorldTestbed | Integrates everything as a stage with no card of its own (audit 2026-12-04); regression is `SLOW_` tests over DraoiHexWorldSimRunner | — |
| 17 | DraoiHexWorldEcologyHerds | 6 feature specs still to write; needs DraoiHexWorldEcology built and EcologyTestbed tuning | — |
| 18 | Strategic Map + StrategicMapTestbed + Dia engine systems (DiaCellFieldBake, DiaToonShading, DiaBgfx3D) + Draoi packages (DraoiHexWorldRelief, DraoiHexWorldRender3D) | Research and prototype done; layer split 2026-11-23 (the 3D map moved from Dia to Draoi; techniques to DiaToonShading). All systems Approved (the new ones 2026-11-23); features all Approved 2026-11-24 except the four StrategicMapTestbed features (Draft, to review). Needs ecology, succession, weather for live data (StrategicMapTestbed stand-ins cover the gap); AD-001 sign-offs all given (2026-11-23/24; CPU tap, `map_props` handler and `resvg` check 2026-12-07) | can start its Dia pieces any time (DiaCellFieldBake, DiaToonShading, DiaBgfx3D features have almost no dependencies) |
| later | S-4 → S-5 → S-6 → S-7, V-2 → V-4, A-1 Audio, G-1 | Designed in the GDD but not locked; see "CoW: Features to Be Designed" | — |

**One detail row per system (2026-11-22).** HexWorldInspector Features 7 and 8–12 are Phases 2 and 3 of the HexWorldInspector row, so each system's notes live in one place; the build order above is unchanged.

**Map-rendering stack sequencing (2026-11-20).** The StrategicMapTestbed map-rendering stack builds in this order, each Dia step needing its AD-001 sign-off first (revised 2026-11-23, layer split): DiaCellFieldBake 1 -> 3; DraoiHexWorldRelief 1; DiaBgfx3D A (render targets) -> E (heightfield) -> B (sprites) -> C (particles) -> D (post stack); DiaToonShading 1 -> 2, 3, 4; DraoiHexWorldRender3D 1 -> 2 -> 4, then 3; Strategic Map 1 -> 2 -> 4, then 3 and 5; StrategicMapTestbed 1 -> 2 -> 3 -> 4. The Dia pieces have almost no dependencies and could start earlier than the map-rendering stack if the user moves them up. Once built, WeatherTestbed, EcologyTestbed and FullWorldTestbed can host the map instead of debug overlays. Research, prototype and the GDD fold-back text: [summary](research/tile_renderin_art_pipeline/summary.md), [gdd-foldback.md](research/tile_renderin_art_pipeline/gdd-foldback.md).

---

## Ready to Build (Approved → implement)

These specs are `Approved` with all features `Approved`. No spec work needed — go straight to implementation.

**AD-001 sign-offs (cleaned 2026-11-16).** Every engine edit the world-sim stack needs has been signed off and used (DiaValueSchema, DiaCellLayers, `--source`, the `CluicheEditor.vcxproj` reference to `CoWEditor`, uPlot, and the 2026-11-16 name-cap raise 64 -> 192). **Nothing is outstanding for the world-sim stack.** **The StrategicMapTestbed map-rendering stack (2026-11-20) owes sign-offs before each Dia piece is built:** see the map-rendering stack rows below. Given 2026-11-23: DiaToonShading (module and shader root) and DiaBgfx3D Feature E. **Signed off 2026-11-24 (user):** DiaCellFieldBake module and `ITilePostPass`, DiaBgfx3D A-D, and the DiaToonShading DiaCLI cook include-path change and `Testing/Shaders` root. **Signed off 2026-12-07 (user):** the `CellFieldRegistry` CPU tap (Strategic Map Feature 4 ODQ 7) and the DiaCLI `map_props` handler and `resvg` check (resvg chosen as the rasteriser). Draoi packages need no AD-001 sign-off. DiaViewLaunch Feature 1 sign-offs (DiaDebugProtocol `Discovery/`, `GetBoundPort`/`auto`, `ObservationSessionService`) given 2026-11-16. CoW-side changes to built code need no sign-off.

**Build roots (updated 2026-11-22).** DraoiHexWorldWeather Feature 1 (data and parameters; its feature spec and plan are done) and DraoiHexWorldEcology Features 1 to 6 on hand-built terrain (World Generation amendment 1 is built, so both are unblocked); HexWorldInspector Feature 1 and HexWorldEditor Feature 1 on fixture files; DiaViewLaunch Features 1 to 3. World Step and DiaDeferredStep are built. **Weather effort: all 14 DraoiHexWorldWeather / World Step / WeatherTestbed feature specs are Approved and have plans (specs `c25d3438`, `a296dc36`; plans `407059b2`, `dd85170c`; decisions `87cf6cab`); DraoiHexWorldWeather F1–F9 are built (2026-12-04); WeatherTestbed and DraoiHexWorldHydrology are not implemented.** AD-001 sign-offs given 2026-11-16: `IDeferredStep::ValidatePending`, lazy `SetKeySource` read and lazy save-participant attach (DiaDeferredStep Feature 4 area), and an additive `SimQueryHost::Execute` if WeatherTestbed Feature 4's spike finds no local dispatch. Plans for the other systems are written per feature when scheduled (`/implement`).

**World-sim foundation (world-sim review, 2026-11-18).** Five specs and plans now sit in front of DraoiHexWorldWeather, DraoiHexWorldHydrology and DraoiHexWorldEcology. Build order: **Parameter Files → Biome Registry → Grid Search Helpers → World-Sim Kit → Blackboard Scopes** (Parameter Files and Biome Registry Done 2026-11-20, Grid Search Helpers and Blackboard Scopes Done), then DraoiHexWorldWeather F1. All weather, hydrology and WeatherTestbed plans were rebuilt against the amended specs (`c0a02556`). Ecology and succession plans are written at `/implement`. AD-001 sign-offs given 2026-11-18:
- DiaAttribute: parameter files, `BindMap`, the default writer.
- DiaValueSchema: bands, `constraints`, map defaults, `valuesFrom`, `keyEnum`.
- CLI: `data.incomplete-map` and constraint rules.
- DiaPathfinding: grid search, `AdjacencyGraph`.
- DiaBlackboard: scopes (Done 2026-11-18).
- DiaCondition: `Validate(IConditionContext&)`, `IConditionContext::Has`.

Research and decisions: [worldsim_data_driven/summary.md](research/worldsim_data_driven/summary.md).

### Systems

| Project | Item | Kind | Deliverable | Spec / plan | Depends On |
|---|---|---|---|---|---|
| ~~Draoi~~ | ~~**Tests: Draoi-owned datasets (DraoiTests independent of CoW)**~~ | System | Neutral biome, strata, guarantee and rules datasets under `Draoi/*/Testing/Data/`; Draoi tests assert on them, so `--layer draoi` needs no CoW data. The existing CoW-config tests stay in `CoWTests` as checks of CoW's shipped data and constants. System spec Approved 2026-12-05 (same injection seam, per-package data, move 37 files back, weather goldens re-baselined). Next: /spec-feature x4 | [draoitestdatasets.md](specs/applications/draoi/systems/draoitestdatasets/draoitestdatasets.md) (option D in [draoi-cow-coupling.md](specs/applications/dia/systems/diatestsuites/draoi-cow-coupling.md)) | None |
| ~~Dia~~ | ~~**DiaCLI hygiene: repair nested `.vcxproj.filters` items**~~ | Task | Run the new `vcxproj_edit` structural check over every committed `.vcxproj.filters` and repair items nested inside other items (about 190: DiaTests 115, CluicheGameBaseline 25, DiaEditor 25, CluicheEditor 6, and 7 smaller projects); add a pre-commit check so none return | none | none |
| ~~Dia~~ | ~~**DiaCLI: fix stale `test_test_scaffold_draoi.py`**~~ | Task | `tests/test_test_scaffold_draoi.py::test_draoi_header_scaffolds_with_draoi_namespace_and_path` expects the pre-split `Cluiche/Tests/GoogleTests/Draoi/TestWidgetThing.cpp` path; update it (or `dia docs test-scaffold`) to the per-layer suite layout from DiaTestSuites. Found 2026-12-05, not caused by DiaBgfx3D work | none | none |
| ~~Cluiche~~ | ~~**RenderTarget3D teardown after bgfx shutdown**~~ | Task | `RenderTarget3DRenderModule::Teardown` destroys handles after `RenderModule` has shut bgfx down; guard on `!mCanvas3D \|\| !IsInitialised()` and drop handles, as `ToonShadingRenderModule::Teardown` does. Found 2026-12-10 | none | Land the uncommitted RenderTarget3D edits first |
| ~~Dia~~ | ~~**DiaCLI: isolate concurrent sessions**~~ | Task | Two sessions collide: one session's E2E harness attached to the other's CluicheTest on the shared DebugServer port, and a parallel build rewrote shared `sharedlibs` `.lib` files mid-link (LNK1104). Per-session port, or a build/run lock in `dia`. Found 2026-12-10 | none | none |
| ~~Dia~~ | ~~**Manifest module config silently truncated at 255 chars**~~ | Task | The `.diaapp` manifest loader stores a module's `config` in `String256` and truncates silently, so a 282-character `WeatherModule` config failed the module's start with no error naming the cause (found 2026-12-11, Living Weather row 8, worked around by removing a redundant key). Make over-length config a loud load error, or lift the limit, with a test | none | none |
| ~~Draoi~~ | ~~**DraoiHexWorldView does not compile in Release**~~ | Task | `dia run googletest --layer cow --filter=... --all` (Release) fails at `Draoi/HexWorld/DraoiHexWorldView/HexWorldView.h:96`: `Dia::CellLayers::CellLayerViewerDomain` is undeclared (the type is DIA_DEBUG-only) and the header uses it unguarded, so every CoW/Draoi Release target that includes it breaks. Guard or forward-declare under the right macro, with a Release compile check. Found 2026-12-11 while running the SLOW Verdict | [extract-hexworld-view.md](specs/features/draoi/extract-hexworld-view.md) | none |
| Cluiche | **Investigate 0xC0000005 at game shutdown** | Task | The game exited with 0xC0000005 in `VisualDebuggerModule` stop during a WeatherTestbed run on 2026-12-11. Reproduce on a clean quit (not a task kill), compare against a baseline, fix or close as an artefact of the kill. Not checked against a baseline | none | none |

### CoW

| Project | Item | Description | Kind | Deliverable | Spec / plan | Depends On |
|---------|------|-------------|------|-------------|-------------|------------|
| CoW | **DraoiHexWorldHydrology** | Hydrology simulation | System | System and 6 features Approved 2026-11-17; F1 rows 0-21 Done 2026-12-08, row 22 open (CoW shipped-sidecar test blocked on asset-bundle link; see hydrology-data.plan.md). Built in Draoi; CoW keeps module wiring. Build roots: F1→F2→F6 on hand-built grids. Check glacier spread in first coupled run (weather lapse rate change). Its testbed HydrologyTestbed: system Approved 2026-11-24. Next: /implement Feature 1 (close-out), then Feature 2 | [draoihexworldhydrology.md](specs/applications/cow/systems/draoihexworldhydrology/draoihexworldhydrology.md) | World Step, DraoiHexWorldWeather F3; World Generation amendment 8 for real worlds |
| CoW | **DraoiHexWorldEcology** | Cell ecology simulation | System | System spec Approved, amended 2026-11-18; 11 features (F1-F9 cell ecology + F10 nutrient cycle + F11 seasonal presence). Built in Draoi; CoW keeps module wiring. F1–F6 can start now on hand-built grids and stub weather. Open: pending-record ownership, stub weather input. Layer 2 lives in DraoiHexWorldEcologyHerds. Next: write plans at /implement | [draoihexworldecology.md](specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md) | GameSpeedController, E1, RandomStream, noise, JobSystemService (Done); the kit; World Generation F1 + F8 for F7; CellField layers for F9 |
| CoW | **DraoiHexWorldEcologySuccession** | Biome succession rules | System | System and 5 features Approved; amended 2026-11-18 (DiaCondition over WorldCellFields, 18 rules total, no DiaRules). Synchronous `ISuccessionResolver` in ecology step 10. Authors `succession_rules.json` that ecology evaluates. Carries 4 ecology amendments. Open: whether resolver is own Draoi package or part of ecology. Next: write plans after DraoiHexWorldEcology F1–F5 built | [draoihexworldecologysuccession.md](specs/applications/cow/systems/draoihexworldecologysuccession/draoihexworldecologysuccession.md) | DraoiHexWorldEcology F1–F5 + amendments |
| CoW | **EcologyTestbed** | Ecology testbed | Testbed | Approved; amended 2026-12-04: stage + launch presets hosting the DraoiHexWorldEcology card (pokes, readouts, parameters); long-run becomes a `SLOW_` test; ledger to HexWorldInspector, saving to HexWorldEditor. Open: Controlled vs Living same modules? Next: plans after DraoiHexWorldEcology F1–F7 | [ecologytestbed.md](specs/applications/cow/systems/ecologytestbed/ecologytestbed.md) | DraoiHexWorldEcology (F1–F7, F9), World Generation F1 + F8; soft: DraoiHexWorldWeather, Succession; DraoiHexWorldSimRunner; HexWorldTestWorlds |
| CoW | **HexWorldInspector** | Hex-world CluicheEditor inspector | System | One plugin with tabs (Trends, Seasons, Breakdown, Map, Compare, Why, Commands); scope widened 2026-12-05 to terrain and the loaded bundle (new item 9 World view). Mockup v3.1 awaiting sign-off and the World additions. Map, Commands and World view need feature specs. Also owns the `cow.world.bundle.describe` follow-ups (CoW-side sidecar defaults provider, `isStale` seam; AssetBundle F2 plan gaps 1-2). Next: /spec-feature World view (interview questions in [hexworld-inspector-world-view.prep.md](specs/applications/cow/systems/hexworldinspector/hexworld-inspector-world-view.prep.md)), then /implement item 1 | [hexworldinspector.md](specs/applications/cow/systems/hexworldinspector/hexworldinspector.md) | Game-Scoped Plugins; DiaCellHistory (Done); HexWorldMapView; Dia Session recording; Dia Command tags (Commands); DraoiHexWorldEcology cause events (Why) |
| CoW | **HexWorldEditor** | Hex-world CluicheEditor editor | System | Restructured 2026-12-05: one plugin with Data (tables, packs, bundles, scenarios), Map (bake, paint, start states) and Run tabs; replaces the 2026-12-04 two-plugin split. Merged Data / Map / Run mockup owed (sign-off gate); tab order and `open_asset` routing are ODQ 6. Next: merged mockup, then plans | [hexworldeditor.md](specs/applications/cow/systems/hexworldeditor/hexworldeditor.md) | Game-Scoped Plugins; DiaValueSchema 1-6; DraoiHexWorldAssetBundle F1-F3; HexWorldMapView; DraoiHexWorldSimRunner; Dia Session recording |
| CoW | **FullWorldTestbed** | Integration testbed | Testbed | Approved; amended 2026-12-04: Run-only stage with no card (hosts DraoiHexWorldEcology/DraoiHexWorldWeather/DraoiHexWorldHydrology cards + shared sections); Author mode moved to HexWorldEditor; Regression → `SLOW_` tests; Timeline → HexWorldInspector; Launch-outs retired. Its `HistoryDriverModule` slice is built (2026-12-05, [history-driver.plan.md](specs/applications/cow/systems/fullworldtestbed/history-driver.plan.md)). Next: re-plan the rest of Feature 1 | [fullworldtestbed.md](specs/applications/cow/systems/fullworldtestbed/fullworldtestbed.md) | World Generation 1,8; DraoiHexWorldWeather 1–3; DraoiHexWorldEcology 1–7; DraoiHexWorldAssetBundle 1–5; DiaCellLayers; DiaCellHistory; CoWTestbedHost shared sections; DraoiHexWorldSimRunner; HexWorldTestWorlds |
| CoW | **Weather and ecology golden tests** (with DraoiHexWorldWeather, DraoiHexWorldEcology) | Cell-data verification | Task | World Generation done 2026-11-13: `CellLayerGolden.h` helper with `HashLayer` and `GoldenStore::Check`. Weather and ecology reuse when built (own golden files). Screenshots stay as taste checks. Next: add weather and ecology golden tests when those systems are built | [worldgenerationpipeline.plan.md](specs/applications/cow/systems/worldgeneration/worldgenerationpipeline.plan.md) task 18 | World Generation Done; DraoiHexWorldWeather, DraoiHexWorldEcology pending |
| CoW | **Look-check HexWorldView crossfade and terrain shade** (with WeatherTestbed W2) | Visual sign-off of an unseen feature | Task | `transition_ms` (Week blend) and `terrain_shade` (Terrain mix) of DraoiHexWorldView are built and unit-tested (opacity reaches the cell-field shader) but never rendered: WorldGen has no weekly data and no shade config. When WeatherTestbed W2 hosts the view with `weather_view.json`, run it, screenshot fade mid-ramp and shade at 0.35, tune ranges, recook the stale `fs_cellfield.bin` outputs | [extract-hexworld-view.md](specs/features/draoi/extract-hexworld-view.md) | WeatherTestbed W2 |
| CoW | **WeatherTestbed coast and ocean moisture bars** (with WeatherTestbed, DraoiHexWorldWeather) | `t1.coast_moisture` + `t1.ocean_moisture` verdict warnings | Task | `SLOW_WeatherTestbedVerdict` warns after Living Weather: coast band moisture 0.283 vs the 0.6 bar, ocean 0.694 vs 0.8, on the stub coast world. Decide whether the sim or the bar is wrong (A4 §4 baselines), then fix it and remove the warning | [stage-and-world.md](specs/applications/cow/systems/weathertestbed/stage-and-world.md) | none |
| CoW | **Strategic Map** | CoW's main 3D map | System | All 5 features Approved 2026-11-24, system Approved. CoW's main map drawn by DraoiHexWorldRender3D over DiaToonShading; CoW owns look and wiring. 5 features: Map Visual Data, Channel Binding, Props/Fauna Set, Module/Camera, Presentation Presets. GDD fold-back ready. Next: write plans then /implement Feature 1 | [strategicmap.md](specs/applications/cow/systems/strategicmap/strategicmap.md) | World Generation Biome Registry, GameSpeedController (done), DraoiHexWorldRender3D; live data from DraoiHexWorldEcology, Succession, DraoiHexWorldWeather, DraoiHexWorldHydrology |

### Map-rendering stack: Dia and Draoi pieces (Approved 2026-11-24; DiaBgfx3D Feature E 2026-11-25)

Every feature below is Approved (DiaBgfx3D Feature E signed off 2026-11-25, with its 2026-11-24 picking amendment) and its AD-001 is signed off (2026-11-23/24; the `CellFieldRegistry` CPU tap, DiaCLI `map_props` handler and `resvg` check 2026-12-07). Build order is in the map-rendering stack sequencing note above. DiaBgfx3D A-G (2026-12-09) and DiaToonShading (2026-12-11) are built and closed (see BACKLOG-HISTORY); the other pieces are not.

| Project | Item | Spec | Status and what is left |
|---------|------|------|-------------------------|
| ~~CoW~~ | ~~**Two CoWTests failures surfaced by the first Release run**~~ | Task | `EdgeTest.NanBaselineIsReplacedByTheMidpointLoggedOncePerBiomeAndDegraded` (TestWeatherEdgeCases.cpp:582) logs the baseline error 26 times, not 13, in Debug and Release. `WeatherScenarioHost.ItRegistersAsAHealthReporterOnStart` crashes (0xc0000005) in a full Release shard run but passes alone, so it likely depends on another test leaving a dangling reporter in `HealthRegistry`. Found 2026-12-13 once CoWTests compiled in Release | none | none |
| Dia | **DiaCellFieldBake** | [diacellfieldbake.md](specs/applications/dia/systems/diacellfieldbake/diacellfieldbake.md) | System Approved 2026-11-20. F1 Fields/Classes Approved 2026-11-23; F3 Parallel/Tiled/Incremental Approved 2026-11-24; F2 moved to Draoi (DraoiHexWorldRelief). AD-001 signed off 2026-11-24. **F1 Done 2026-12-11** (parity signed off; margin now uses weight fractions, amend spec step 7). Next: F3 plan + /implement |
| Draoi | **DraoiHexWorldRender3D** (layer split 2026-11-23) | [draoihexworldrender3d.md](specs/applications/draoi/systems/draoihexworldrender3d/draoihexworldrender3d.md) | System Approved 2026-11-23. All 4 features Approved 2026-11-24. Moved from Dia to Draoi as plain library. Module/streams/commands/camera moved to CoW Strategic Map F4; GDD numbers to Strategic Map F1. Ready for /implement after Dia prerequisites |
| Draoi | **DraoiHexWorldRelief** (layer split 2026-11-23) | [draoihexworldrelief.md](specs/applications/draoi/systems/draoihexworldrelief/draoihexworldrelief.md) | System Approved 2026-11-23. F1 Relief and Rivers Approved 2026-11-24. Was DiaCellFieldBake F2. Relief by terrain class, lake/sea elevation, river distance field. Ready after DiaCellFieldBake F1 and F3 |


---

## In Progress

| Project | Item | Description | Spec | Status and open steps |
|---|---|---|---|---|
| CoW | **DraoiHexWorldWeather** | Weather simulation | [draoihexworldweather.md](specs/applications/cow/systems/draoihexworldweather/draoihexworldweather.md) | F1–F9 built 2026-12-04 (the `.diaapp` climate block now lives in the `WeatherTestbed` stage). Open follow-ups are plan rows: presets 10a, weather-save 16a, climate-cycles 24b to 24d, system 6e. The system close-out rides the weather-stack close-out (worldstep.plan.md row 6). |

---

## Spec Work Needed (Draft or unset — review/approve before building)

### Other Spec Work

| Project | Item | Spec | What's needed |
|---------|------|------|---------------|
| Dia | **Session recording** (raised 2026-12-04) | research [audit.md](research/tool_tiers_hexworld_worldsim/audit.md) (Sessions) | Extend DiaObservation `SessionManager` (folder, logs, metrics, trips exist): game launch info in session.json, cell history export into the session dir, command log, `session.save`. Needs `/spec-feature`; opened as HexWorldInspector's Session source |
| Dia | **Command tags** (raised 2026-12-04) | [command-effect-tags.md](specs/applications/dia/systems/diaapi/command-effect-tags.md) (DiaAPI feature, Approved 2026-12-13) | Effect tag + per-call risk check on all 3 registries via shared DiaAPI `CommandMeta`; fixes DiaChat's dead gate, folds in RiskAssessor, EditorAPI → EditorActions rename. Next: /implement. Command log moved to Session recording. Gates HexWorldInspector Commands |
| CoW | **Map view markers and regions** (raised 2026-11-22, map-rendering stack) | [module-and-camera.md](specs/applications/cow/systems/strategicmap/module-and-camera.md) (ODQ 6) | Site markers and region borders on 3D terrain: how drawn (lifted, billboards, sprites; ink or lines for regions) and whether engine has 3D debug-draw. Needs HTML mockup signed off, then feature spec. Postponed: v1 shows terrain/biomes/rivers only, markers stay Data-view |
| Dia | Audio module | — | Needs a Dia spec first; Dia has no audio module. CoW needs it for its A-1 Audio testbed |
| Dia | **CluicheEditorFactory spike** (Task, 2026-12-05) | [cluicheeditorfactory.md](specs/applications/cluicheeditorfactory/cluicheeditorfactory.md) (Spike) | About 2 days, before any factory feature spec: (a) Playwright over CDP with the CEF patch drives a Debug editor; (b) DiaDebugServer gateway reaches an editor action and reads state back; (c) `claude -p` with `--max-turns`, `--json-schema`, `dontAsk`. Record results in research/cluiche_editor_factory |
| Dia | **EditorAutomation** (CluicheEditor; standalone editor automation + testing; factory prerequisite) | [editorautomation.md](specs/applications/cluicheeditor/systems/editorautomation/editorautomation.md) | System + 5 feature specs Approved 2026-12-13 (reuse-first: no Playwright, deferred gateway dispatch). Ready to build after DiaAPI Command Effect Tags is Done; order F1, F2, F4, F5, F3 |
| Dia | **FactoryRuntime** (CluicheEditorFactory; now includes the former FactoryPolicy and the test-integrity gate) | [factoryruntime.md](specs/applications/cluicheeditorfactory/systems/factoryruntime/factoryruntime.md) | System Approved 2026-12-05, amended the same day. Needs `/spec-feature` ×8 after the spike: execution core (run model + journal, executor + effort limits, recovery, adapters + worker permissions, CLI + trace export) and governance (policy file, approvals + attention requests, test-integrity gate). Depends on EditorAutomation |
| Dia | **FactoryCatalogue** (CluicheEditorFactory) | [factorycatalogue.md](specs/applications/cluicheeditorfactory/systems/factorycatalogue/factorycatalogue.md) | System Approved 2026-12-05, amended the same day (absorbed the advisory AI evaluator). Needs `/spec-feature` ×6: activity definitions over skills, planner, context assembly, curated knowledge, controlled improvement, AI evaluator. Depends on FactoryRuntime |
| Dia | **Fabric** (CluicheEditorFactory) | [fabric.md](specs/applications/cluicheeditorfactory/systems/fabric/fabric.md) | System Approved 2026-12-05. Separate app shaped like `dia_console`. Needs HTML mockup signed off first, then `/spec-feature` ×4: shell + read model, network/list, artifacts/decisions/trace, inbox + controls. Depends on FactoryRuntime event contract |
| Dia | **Factory Readiness** (CluicheEditorFactory; was FactoryQualification) | [cluicheeditorfactory.md](specs/applications/cluicheeditorfactory/cluicheeditorfactory.md) (Readiness section) | Section of the app spec, 2 features (R1 tiers, fault injection and reference plug-ins; R2 readiness report); area scenarios are ACs in the other systems' features. Last in the stack; gates routine plug-in production (FAC-001) |
| Dia | RenderTestPlugin (CluicheEditor) | — | Needs `/spec-system` — visual debugger panel: wipe slider, region grid, expectation authoring, AI triage panel, render targets. DiaRenderTest CLI Pipeline ✅ unblocked. Mockup: [render_test_debugger_mockup.html](research/render_offline_test/render_test_debugger_mockup.html). Research: [render_offline_test/summary.md](research/render_offline_test/summary.md) |

### CoW

Systems first, then the testbeds that prove them.

| Project | Item | Description | Kind | Deliverable | Spec | Depends On |
|---------|------|-------------|------|-------------|------|------------|
| Draoi | **DraoiHexWorldSimRunner** (raised 2026-12-04, split from World Tooling 2026-12-05) | Shared headless world-sim runner | System | All 4 features Done 2026-12-08 (F4 Weather adapter and `SLOW_` hook; the storm-equivalence test is waived until a consumer needs it). Next: WeatherTestbed F3 consumes it. Hydrology and Ecology adapters ride their testbed specs; the real `IBakedWorldSource` (over AssetBundle F1-F2) has no owner yet | [draoihexworldsimrunner.md](specs/applications/draoi/systems/draoihexworldsimrunner/draoihexworldsimrunner.md) | DraoiHexWorldWeather; DraoiHexWorldAssetBundle (Done; the real bundle source) |
| CoW | **HexWorldTestWorlds** (split from World Tooling 2026-12-05) | Baked shared test worlds | Task | Bake `coast_range` and `dry_interior` at three sizes into `Global/Worlds/` as bundles; every testbed and `SLOW_` test loads them. Recipe bundles (preset+seed) of both already load in WeatherTestbed (2026-12-08); baking replaces them in place. Next: the bake itself (WeatherTestbed plan row 35), defined with the DraoiHexWorldSimRunner spec | [summary.md](research/tool_tiers_hexworld_worldsim/summary.md) | World Generation |
| CoW | **HexWorldMapView** (split from World Tooling 2026-12-05) | Shared editor hex-map component | Task | One hex-map view on `CellGridCanvas` for the HexWorldEditor and HexWorldInspector Map tabs; moves to the Dia editor layer if it ends up with no CoW vocabulary. Next: spec with the first Map tab | [summary.md](research/tool_tiers_hexworld_worldsim/summary.md) | CellGridCanvas |
| CoW | **HydrologyTestbed** (after DraoiHexWorldHydrology) | Hydrology testbed | Testbed | Approved 2026-11-24; amended 2026-12-04: stage + launch presets (mode, bundle, scenario) hosting the DraoiHexWorldHydrology card; baked test worlds at three sizes; verdicts `SLOW_HydrologyTestbedVerdict`. Card mockup v5 awaiting sign-off. Next: sign off, write plans, then Feature 2 after hydrology F1 | [hydrologytestbed.md](specs/applications/cow/systems/hydrologytestbed/hydrologytestbed.md) | DraoiHexWorldHydrology F1–3, 5, 6; WeatherTestbed F4; World Generation F1 + F8; DraoiHexWorldSimRunner; HexWorldTestWorlds; Coupled parts need DraoiHexWorldWeather F1–3, F8 |
| CoW | **DraoiHexWorldEcologyHerds** | Persistent herd tokens | System | System spec Approved 2026-11-18; 6 feature specs still to write. Persistent herd tokens for species flagged `tokenised` plus transient front tokens. Coupled to Layer 1 via footprint contract. Map link resolved: Strategic Map scatters from per-cell densities. Next: write 6 feature specs after ecology built and EcologyTestbed tuned | [draoihexworldecologyherds.md](specs/applications/cow/systems/draoihexworldecologyherds/draoihexworldecologyherds.md) | DraoiHexWorldEcology F1–11 built; EcologyTestbed Controlled-mode tuning |
| CoW | **StrategicMapTestbed** | Strategic Map testbed | Testbed | System spec Approved, 4 feature specs Draft 2026-11-20. Strategic Map testbed: Stage/World (3 modes), Stand-in Drivers (weather/water/ecology/wildfire/herds with Live switches), Look-Dev Panel (browser prototype is mockup), Checks/Captures. Next: /spec-review 4 feature specs, then plans | [strategicmaptestbed.md](specs/applications/cow/systems/strategicmaptestbed/strategicmaptestbed.md) | Strategic Map F1, F2, F4; World Generation (done); CoWTestbedHost (done) |
- [StrategicMapTestbed](specs/applications/cow/systems/strategicmaptestbed/strategicmaptestbed.md) (4 features, Draft; the only map-rendering specs left to review).

Feature spec status (2026-11-24, after the review pass): **every feature of DiaCellFieldBake, DiaToonShading, DiaBgfx3D A-D, DraoiHexWorldRelief, DraoiHexWorldRender3D and the Strategic Map is Approved (DiaBgfx3D E Approved 2026-11-25)**, and the AD-001 sign-offs for them were given 2026-11-24 (the `CellFieldRegistry` CPU tap and the DiaCLI `map_props` handler and `resvg` check followed on 2026-12-07). The four StrategicMapTestbed features are still Draft (only a keyword check against the new approvals; they need a full review). Next: `/spec-review` the StrategicMapTestbed features, then `/implement` from the Dia pieces. The earlier 5-layer tile-rendering outline (shaders, particles, continuous zoom, culling at Large 104×64, `WeatherUpdated` weather cache, fog of war in V-2) is kept in BACKLOG-HISTORY.md under "Superseded backlog notes".

---


### Deferred

| # | Item | Notes |
|---|------|-------|

---

## Loose Ends (non-spec items)

Triaged 2026-11-19 ([triage](triage/loose-ends-triage-2026-11-19.md)): every row left here is an open decision or a hand-off. New gaps follow the CLAUDE.md rule (fix now, promote, or drop).

| Project | Item | Notes |
|---------|------|-------|

---

## CoW: Features to Be Designed (GDD)

Testbeds whose design is not yet locked, from `TestbedRoster.md`. When a piece is locked, cross it out (`~~like this~~`); when every piece is, add the testbed's Testbed row to **Spec Work Needed → CoW**, remove it here, and log it in BACKLOG-HISTORY.md under "CoW: Designed in the GDD". Testbeds already locked (F-2, World Generation, WeatherTestbed, EcologyTestbed, StrategicMapTestbed; S-2 retired into EcologyTestbed) are not listed.

| # | Testbed | Absorbs (cross out when designed) | Notes |
|---|---------|-----------------------------------|-------|
| S-4 | Dragon | Dragon Sandbox (isolated mode) · Dragon in the World (live mode) · Pathfinding | Live mode runs in EcologyTestbed's world. Also supplies B2's body-plan `INavigationProfile`s, injected into World Generation's validator. Depends on EcologyTestbed, F-2, DraoiHexWorldEcology |
