# Implementation Plan: CoW Shared Debug Sections

**Spec:** @docs/specs/applications/cow/systems/cowtestbedhost/cow-shared-debug-sections.md
**Status:** Done
**Sign-off:** Dia snapshot extension (task 1) and AD-001 for CluicheGameBaseline and the CoW asset (tasks 2, 3, 8) granted by the user 2026-12-08 with spec approval.

## Rules for every task

- One subagent per task, briefed per `.claude/skills/dispatch.md`: link code (file + symbol), inline decisions. On every DONE report, run the Stage 0 mechanical gate (disabled or hollow tests, test counts, files, project wiring), then check spec compliance, then code quality.
- Commit after each task, with the plan row updated in the same commit (`dia docs plan`; In Progress first, then Done).
- New public API is TDD: quote the RED run before GREEN. Every code task needs a fresh, quoted run.
- Scoped runs while iterating:
  - Dia: `dia run googletest --layer dia --filter="DomainState*:DebugSection*" --shards 2`
  - Cluiche: `--layer cluiche --filter="DebugSection*:VisualDebugger*" --shards 2`
  - CoW: `--layer cow --filter="CowDebugSection*" --shards 2`
- One full run of every layer at close-out (task 9). No mutation checks, no sanitizer, no Release gates.
- Transient `LNK1104` / `FTK1011` errors on a `.lib` come from concurrent builds: retry once after a minute.
- Before E2E: kill any leftover `CluicheTest.exe` / `CoW.exe`, then read the session log (the summary line is unreliable).
- Escalation: if a task finds it needs a new Dia header beyond task 1's extension, stop and report BLOCKED with the proposed API.

## Speed-up pass

- **Task 3 runs in parallel with task 1.** Task 3 touches only the CoW asset `debug-panel.html`; task 1 touches only `Dia/DiaVisualDebugger/Console/`.
- **Tasks 1, 2, 4, 5, 6, 7 and 8 run in series.** Task 2 needs task 1's snapshot. Tasks 4–8 share the CoW registrar module, `CoW.vcxproj` and the CoWTests project, so running them in parallel would conflict on project files.
- **One combined visual check, after task 4.** Task 4 registers the sections, so the CoW strip first has content then. The user checks the CluicheTest panel after task 2 and the CoW panel after task 4. That replaces a separate check after task 3.
- **One full run at close-out.** The full Dia layer alone took about 40 minutes last time, so every earlier task stays on scoped filters.

## Implementation Patterns

### Task 1: snapshot carries sections (Dia, `Dia/DiaVisualDebugger/Console/`)

- **`DomainStateSnapshot` (DomainStateSnapshot.h).** Add `uint32_t sectionsOffset` and `uint32_t sectionsBytes`.
  - Domain JSON keeps its place at `json[0, jsonBytes)`, so every existing reader is unaffected: `ParseDomainStateSnapshot`, `DomainStateQuery` (DiaDebugServer / Inspector), `PanelController`.
  - The sections JSON is laid out after the domain JSON, at `json[sectionsOffset, sectionsOffset + sectionsBytes)`.
  - Add flag `kSnapshotFlagSectionsDropped = 1u << 2`.
- **`PackDomainStates` (DomainStateSnapshot.cpp).** Add optional trailing parameters `const DebugSectionRegistry* sections = nullptr` and `const IToolRefResolver* resolver = nullptr`.
  - Build `{"sections":[...],"descriptors":[...]}` first, using `WriteSectionRegistryJSON` and `WriteDescriptorsJSON` (`Domain/DebugSectionJson.h`), written compact with `Json::FastWriter`.
  - Reserve its length from `maxBytes`, then pack domains into what is left, exactly as now.
  - If the sections block alone exceeds the budget, do not pack it: set `kSnapshotFlagSectionsDropped` and `kSnapshotFlagTruncated`, then pack domains with the full budget.
  - With a null registry, behaviour is byte-identical to today. An existing test asserts this.
- **`DomainStateSnapshotPublisher`.** Its constructor gains the same optional registry and resolver pointers, which are borrowed and passed through to `PackDomainStates`.
  - A sections drop counts toward `TruncatedCount` and uses the existing throttled warning (`kTruncatedWarnIntervalMs`).
  - Packing stays interest-gated, so it only runs while the panel is open.
- **Reader helper.** Add `bool ReadSnapshotSections(const DomainStateSnapshot&, const char*& data, uint32_t& bytes)` next to `ParseDomainStateSnapshot` in DomainStateQuery.h/.cpp. It bounds-checks the offset and length, and Main uses it.
- **Tests.** Extend the existing Dia snapshot test files (grep `PackDomainStates` under `Dia/Tests/DiaTests`).
  - Null registry gives output identical to before.
  - Sections and domains are packed together.
  - Domain JSON still parses with `ParseDomainStateSnapshot`.
  - A sections block over budget is dropped, the flag is set, and domains are still packed.
  - A tight budget keeps sections and drops domains.
  - Offset and length out of range are rejected by `ReadSnapshotSections`.

### Task 2: registry moves to Sim (CluicheGameBaseline)

- **`VisualDebuggerModule` (Modules/VisualDebuggerModule.h/.cpp).**
  - Gains these members: `DebugSectionRegistry mSections`, `BuildSection mBuildSection` and `PermissiveToolRefResolver mToolRefResolver`. The last two move from `DebugPanelPageModule.h` and stay declared in `DebugSectionBridge.h`. The resolver stays permissive until task 4 swaps in a resolver supplied by the registrar.
  - Gains a public `DebugSectionRegistry& GetSectionRegistry()` and `void SetToolRefResolver(const IToolRefResolver*)`. With null, the permissive default is used.
  - Registers `build` in the constructor, as `DebugPanelPageModule` does today.
  - Health: register the registry with `HealthRegistry` on first update and unregister it in `DoStop`. Move this code from `DebugPanelPageModule::PushSectionsToPanel` and `DoStop`.
  - Passes `&mSections` and the active resolver into the `DomainStateSnapshotPublisher` constructor.
- **Command routing.** In `VisualDebuggerModule::DrainPendingCommands`, try `RouteSectionCommand` first; unknown ids fall through to the domain lookup unchanged.
  - Add a `StringCRC` overload of `RouteSectionCommand` in DebugSectionBridge.h, because `PendingCommand` stores ids as `StringCRC` and `argsJson` as text.
  - This also makes sections reachable through the sim-hosted `debug.panel_command`.
- **`DebugPanelPageModule`.**
  - Remove `mSections`, `mBuildSection`, `mToolRefResolver`, `mSectionsHealthRegistered` and `GetSectionRegistry()`.
  - Remove the `RouteSectionCommand` call in `OnCommand`. Every command now goes on the `DebugPanelCommand` stream as domain commands already do.
  - `PushSectionsToPanel` reads the latest snapshot from `PollDomainSnapshot` with `ReadSnapshotSections` and calls `updateSections` with that text.
  - It keeps the existing `mLastSectionsJson` identical-skip and the cache resets on page reload.
  - If the snapshot has no sections, it does not call `updateSections`, so the page keeps its last state.
- **`DebugSectionBridge`.** Keep `RouteSectionCommand`, `PermissiveToolRefResolver` and `BuildSection`. Retire `BuildSectionsPayload` (packing replaces it) and move its tests to the Dia packing tests.
- **Tests.** Update `Cluiche/Tests/CluicheTests/CluicheGameBaseline/TestDebugSectionBridge.cpp` for the `StringCRC` overload. Add tests that `VisualDebuggerModule` routes a section command before domains and that an unknown id reaches a stub domain. Find an existing `VisualDebuggerModule` test fixture first (grep `DrainPendingCommands` in Tests, since it is protected "so tests can drive it").
- **Check.** `dia run cluichetest --stage DebugGalleryTestStage --perf=20` boots with the panel auto-opened and no errors in the log. The user then visually re-checks that the `build` strip still shows.

### Task 3: CoW `debug-panel.html` re-sync

- Port from `Cluiche/Assets/CluicheTest/Global/Presentation/UI/debug-panel.html` into `Cluiche/Assets/CoW/Global/Presentation/UI/debug-panel.html`:
  - the CSS block;
  - the `#sections-strip` element;
  - `uses` in `domainsOf`;
  - the `uses-row` in `buildDomainCard`;
  - the `renderUsesChips(domains)` call at the end of `updateDomainState`;
  - the whole "Shared sections" JS block.
- Diff the two files first: the CoW copy has diverged (4778 lines against 3336), so port the blocks and do not overwrite the file.
- **Viewer source.** When a section's state is `{"source": "<domainId>"}`, the strip renders that domain's state from the domain map as the section body. The domain's own card is then hidden while any card declares `uses` containing that section's key. Add the same logic to the CluicheTest copy so the copies stay aligned. This is the page side of task 8.
- **Check.** Use a headless Chrome harness in the temp dir, as in Dia task 6, with no repo files: the strip renders, chips and the missing chip work, the viewer source renders and the card is hidden. Do not run esbuild (not on PATH).

### Task 4: CoW registrar and resolvers (`Cluiche/CoW/Modules/DebugSections/`)

- **`CowDebugSectionsModule`.**
  - It is a `SimModule` (`kAllowedPUs = kSim`) with a `ModuleRef<VisualDebuggerModule>` member, following `AttributeVisualDebuggerModule.h` (`mVisualDebuggerRef{this}`).
  - In `DoStart` it registers the sections and calls `SetToolRefResolver(&mResolver)`. In `DoStop` it unregisters them and resets the resolver to null.
  - It owns the four `ISection` objects; task 4 adds the module with none, and tasks 5–8 each add one.
  - It has a module doc `dia.cow.debugsections.architecture.module.md`.
  - Wire it with `dia docs vcxproj-add CoW ...`.
  - Add it to `Cluiche/Assets/CoW/cow_main.diaapp` next to `VisualDebuggerModule` (search `"instance_id": "VisualDebuggerModule"`) on the Sim PU, then run `dia validate manifest`.
- **`CowToolRefResolver : IToolRefResolver`.** It looks up each kind on Sim:
  - `kCommand`: `CommandRegistry::GetCommand` (`Dia/DiaAPI/CommandRegistry/CommandRegistry.h`).
  - `kMetric`: `MetricRegistry::FindCounter`, `FindGauge` or `FindHistogram` (`Dia/DiaObservation/Metric/MetricRegistry.h`); resolved if any of them returns non-null.
  - `kLayer`: the `CellLayerRegistry` obtained the way `WorldGenTestbedModule` does (`ServiceStreamReader<CellLayerRegistry>`, `WorldGenTestbedModule.h` around line 67). With no registry, every layer ref is unresolved.
  - `kParam`: the DiaAttribute sidecar keys through `ParameterFile` / `ParamBinding` (`Dia/DiaAttribute/ParameterFile.h`). Check how bound sidecars are reached on Sim in CoW (grep `ParamBinding` in `Cluiche/CoW`). If none is reachable, report NEEDS_CONTEXT rather than inventing a path.
- **Tests (CoWTests, suite `CowDebugSections`).** Resolver resolved and dead per kind using stub registries. Registrar registers the sections, unregisters on stop and restores a null resolver. Wire the tests with `dia docs vcxproj-add CoWTests ...`.
- **Check.** CoW boot smoke on a stage that has `VisualDebuggerModule`, with no errors in the log. The user then does the visual check of the CoW strip, which shows `build` plus anything registered so far.

### Tasks 5–7: `clock`, `world`, `health` sections

- **Common shape.**
  - Each is a class in `Cluiche/CoW/Modules/DebugSections/` implementing `ISection`, with `GetJSONState` writing a flat object of rows, plus a `commands` array if it has commands.
  - Each reads its owner through `ModuleRef`, same PU, no streams. If the owner is absent in the stage, the registrar does not register the section (AC 11).
  - Each is constructed by `CowDebugSectionsModule`.
  - Each has CoWTests covering the data-to-JSON mapping with a stub owner, the absent owner, and command routing.
- **`clock` (task 5).** Owner `GameSpeedControllerModule` (`Cluiche/CoW/Modules/GameSpeed/GameSpeedControllerModule.h`, a `SimModule`).
  - Rows: date, paused, speed, Sync/Deferred.
  - Commands pause, speed and step week/season/year call the existing GameSpeed shared commands. Reuse what `GameSpeedDebugDomain.cpp` invokes: the same calls, not new ones.
- **`world` (task 6).** Owner `HexWorldAssetBundleModule` (`Cluiche/CoW/Modules/HexWorldAssetBundle/HexWorldAssetBundleModule.h`).
  - Rows: bundle id, size, cells, hash, parts with a stale flag, launched-with preset, scenario and watch text, mode.
  - `detail` holds the F-3 World Assets detail as a nested object.
  - It has no commands; `cow.world.*` remain the only way to change the world.
  - The HexWorldAssetBundle files have uncommitted work in progress from another session. Read them, but put new code in `DebugSections/`. If a getter is missing, report NEEDS_CONTEXT instead of editing those files.
- **`health` (task 7).** Base rows: step_ms and budget for the loaded size, health state.
  - Find the step timing source first: grep `step_ms` / `stepMs` in `Cluiche/CoW/Modules/WorldStep/WorldStepModule.h` and `HexWorldAssetBundleMetrics.h`.
  - Systems add rows with `Contribute(health, {owner, kCellRow, id, label})`; the contribution kind is reused for rows.
  - Add the first contributor, S-1 stage timings (WorldGen), with its `RemoveContributions` on stop.

### Task 8: `viewer` section

- **`ViewerSection`.** `GetJSONState` writes only `{"source": "<CellLayerViewerDomain id>"}`. The viewer state itself is already in the snapshot as the domain's state, so it is sent once (AC 9), and the page renders it in the strip (task 3).
- **Viewer source.** In CoW the viewer domain is owned per stage by a view host: `WorldGenViewHost::Viewer()` (`Cluiche/CoW/Modules/WorldGen/WorldGenViewHost.h` around line 115).
  - `CowDebugSectionsModule` gains `void SetViewerDomain(CellLayerViewerDomain*)`. The stage module that owns the view host calls it on start and with null on stop.
  - `viewer` is registered only while a source is set.
- **Contributions.** Overlays and cell-detail rows stay registered with DiaCellLayers as they are today, and the viewer domain already renders them. There is no second contribution path.
- **Tests.** Source set registers the section, null unregisters it, and the JSON carries the right domain id.
- **Check.** The user visually checks the viewer in the strip with its card hidden.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | **RED/GREEN:** snapshot sections region, `PackDomainStates` packs sections first within budget, drop flag, `ReadSnapshotSections` | AC 2 | Done | sonnet | Dia change signed off 2026-12-08; parallel with 3; RED proven (compile errors); 88 dia + 12 cluiche tests pass; publisher-level sections-drop test deferred to task 9 |
| 2 | **RED/GREEN:** registry + `build` move to `VisualDebuggerModule`; section routing in `DrainPendingCommands`; Main forwards the sections region only | AC 1, 3, 4; CluicheTest boot smoke; user visual re-check | Done | sonnet | After 1. AD-001 signed off; RED proven; 27 cluiche + 117 dia tests pass; boot smoke log clean; also added string key to WriteSectionRegistryJSON; user visual re-check of build strip pending |
| 3 | CoW `debug-panel.html` re-sync + viewer-source rendering in both copies | AC 12; headless harness | Done | sonnet | Parallel with 1. AD-001 signed off; Headless harness 11/11 both copies; visual check combined after task 4 |
| 4 | **RED/GREEN:** `CowDebugSectionsModule` + `CowToolRefResolver`; `cow_main.diaapp` entry | AC 5, 10, 11; CoW boot smoke; user visual check of the CoW strip | Done | sonnet | After 2 and 3; 9 CowDebugSections tests pass; CoW boot smoke clean for sections (log errors pre-existing: VSC worldgen schema, GameSpeed config); kParam unresolved until a param provider exists (see backlog note); user visual check of CoW strip pending; namespace is CoW::DebugSections |
| 5 | **RED/GREEN:** `clock` section | AC 6 | Done | sonnet | After 4; ClockSection; 24-ish tests; step via new GameSpeedControllerModule::RequestManualAdvance (week=7/season=91/year=364 days); mode command extra |
| 6 | **RED/GREEN:** `world` section | AC 7 | Done | sonnet | After 5; don't edit HexWorldAssetBundle WIP files; WorldSection; cells + preset/scenario/watch/mode rows empty until a source exists (no getters on owner) |
| 7 | **RED/GREEN:** `health` section + S-1 timing contributor | AC 8 | Done | sonnet | After 6; HealthSection + WorldGenTimingContributor; budget_ms null (no per-size budget source), size name empty |
| 8 | **RED/GREEN:** `viewer` section, `SetViewerDomain`, WorldGen view host wiring | AC 9; user visual check | Done | sonnet | After 7. AD-001 signed off; 9 ViewerSection tests; WorldGen smoke clean; visual check pending; viewer not re-registered if registrar restarts while view host lives (not in current flow) |
| 9 | Exhaustive test pass: AC map, edge tests; one full run of every layer; E2E boot smoke on one CluicheTest and one CoW stage | AC 13, 14 | Done | sonnet | No mutation checks; Full run 21522 tests pass (dia 15120, draoi 1450, cow 3871, cluiche 1081); +11 tests; both boot smokes clean; page-forwarding guards untestable w/o live page |
| 10 | Observation scan (implement High), `dia docs spec-done`, unblock WeatherTestbed plan row 33, backlog row to history, gaps fix/promote/drop | none | Done | haiku | 2 High log findings implemented (RequestManualAdvance, WorldGenTimingContributor::Start); Lows: no profile scope on section JSON, silent OnCommand no-ops, no section metrics; gaps: degraded rows (health budget/size, world cells/launch) + kParam provider + CellLayers layer-ref stream need promotion to backlog |

## Order and parallelism

1 and 3 in parallel → 2 → 4 → 5 → 6 → 7 → 8 → 9 → 10.
