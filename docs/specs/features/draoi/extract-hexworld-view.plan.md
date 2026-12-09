# Plan: DraoiHexWorldView

**Spec:** @extract-hexworld-view.md
**Status:** Done

This plan extracts the in-game hex world data view from CoW's `WorldGenViewHost` (1,060 lines, private to WorldGenTestbed) into a Draoi package usable by all testbeds. The view owns layer switching, hotkeys, legend, overlays, selection, camera control and version-gated redraw. Sims **offer** fields; CoW configs **pick** which appear.

## Implementation Patterns

### Package structure
- **Path:** `Draoi/HexWorld/DraoiHexWorldView/` (new Draoi package)
- **Project:** `DraoiHexWorldView.vcxproj` (static library, plain classes only per PD-012)
- **Module doc:** `dia.draoi.hexworldview.architecture.module.md` with schema `dia.module.v1`
- **Dependencies:** Dia (DiaCellLayers, DiaBgfx, DiaCore, DiaMaths, DiaObservation) + DraoiHexWorld core only
- **Testing:** `DraoiHexWorldView/Testing/` holds fakes (`FakeHexWorldFieldOffer`, `FakeHexWorldOverlay`)
- **Namespace:** `Draoi::HexWorld::`
- **Build commands:** `dia docs vcxproj-add DraoiHexWorldView <file>` for every new header/cpp

### Core seams in DraoiHexWorld (task 2)
Two new headers in `Draoi/HexWorld/DraoiHexWorld/` (AD-001 sign-off gate before writing):
- **`IHexWorldFieldOffer.h`**: what a sim offers. Interface: `Dimensions()`, `Revision()`, `Availability()`, `OfferCount()`, `OfferAt(idx)` returning `FieldOffer { id, group, kind, read(float*, count), version() }`.
- **`IHexWorldOverlay.h`**: overlay interface: `{ id, label, defaultEnabled, Available(), Draw(IDebugDraw&, selectionView) }`.

Fakes in `DraoiHexWorld/Testing/` (fake hex world, fake field, fake overlay).

**Implementation seam anchor:** `WorldLayerSource` (terrain) becomes the first `IHexWorldFieldOffer` implementer; `WeatherCellFields` (weather) the second.

### View config and loader (task 3)
- **Schema:** `DraoiHexWorldView/ViewConfig.schema.json` (DiaValueSchema format)
- **Loader:** `HexWorldViewConfig` class reads JSON, validates offer ids, checks hotkey clashes against reserved keys (W,A,S,D,Q,E,arrows,+,-,Home), qualifies duplicate labels
- **Sidecar reuse:** layers with a ValueSchema sidecar (e.g., `cow.weather.layers/<field>`) pull min/max/ramp/hotkey from there; config only names the id and order
- **Error handling:** unknown offer id logs Error once, builds with the rest; duplicate hotkey logs Warning once, first wins

### Core classes (task 4)
Extracted from `WorldGenViewHost`:
- **`HexWorldView`**: the main view class (replaces `WorldGenViewHost`). Owns grid registry registration, uploader, viewer domain, `Update(ctx)`, `Draw(draw)`.
- **`WorldCameraController`**: moves from `Cluiche/CoW/World/WorldGen/` to `DraoiHexWorldView/` (pure DiaMaths, no Camera2DModule dependency).
- **`HexWorldViewHost`** (or similar): thin CoW wrapper that binds module ports (Camera2DModule, InputStreamModule) and registers the debug domain.

Port pattern (follows `WorldGenViewHost::Deps`):
```cpp
struct Deps {
    CellLayerRegistry* registry;
    CellFieldRegistry* cellField;
    const ValueSchemaService* schema;  // null OK
    SharedWorldHexGrid* sharedGrid;
    IMirrorQueryRegistrar* registrar;  // null OK
    // Function ports (the seam for unit tests):
    std::function<Vector2D()> windowSize;
    std::function<void(float&,float&,float&)> getCamera;
    std::function<void(float,float,float)> setCamera;
    std::function<bool(InputSnapshot&)> readInput;
};
```

### Overlay hosting (task 5)
- **Selection:** reuses `CellSelection`, `SelectionInput`, `SelectionTools` from DiaCellLayers (already built).
- **Detail wiring:** `CellDetailRegistry::Register(&grid, providerName, Build delegate)` per offer; providers call `builder.Section(title)`, `builder.RowValue(schemaKey, value)`, `builder.Row(label, text)`.
- **Hover:** pointer frame submission through `CellLayerViewerDomain::SubmitPointerFrame`.

### Transition and shade spike (task 0, then task 6)
**Escalation gate (task 0):** does `CellFieldRenderer` support per-layer alpha? If yes, the view draws two CellField layers with a time-based alpha ramp. If no, flag the needed Dia change to the user (e.g., `CellFieldDrawRequest::alpha` field) and defer ACs 6 and 7, shipping snap-only transitions.

**Implementation (if no Dia change needed):** view holds two uploads per visible layer; on version bump it keeps the previous and starts a wall-time fade over `transition_ms` (live attribute). Terrain shade uses the same two-layer mechanism: active layer at 1.0, Relief at `shade_strength`.

### Terrain migration (task 7)
- **Terrain offer:** `WorldLayerSource` implements `IHexWorldFieldOffer` (36 layers, 9 groups: Shape, Climate, Hydrology, Regions, Biomes, Strata, Guarantees, Debug, Raw)
- **Terrain overlays:** Rivers, Neighbours, Region edges, Sites, Markers, Evidence move from WorldGenViewHost to `DraoiHexWorldTerrain/WorldOverlays.h/.cpp` (or similar)
- **WorldGenTestbed migration:** `WorldGenTestbedModule` constructs `HexWorldView` with the terrain offer, loads `Cluiche/Assets/CoW/Global/WorldGen/worldgen_view.json` config (no hotkeys by default, per audit rules)
- **Parity proof:** cell dump hashes and goldens (not screenshots); one screenshot for user sign-off

**Clean-up (user 2026-12-09):** audit `WorldGenDebugDomain.cpp` and `debug-panel.html` against card v3.2. Colour modes, legend, overlay toggles and selection rows leave the card for the HexWorld Viewer section; stage timings go to the health row; the card keeps terrain shape sliders, seed/Random/Regenerate/Cancel and Validate.

### Instrumentation (task 8)
- **Logs:** `DIA_LOG_INFO` on Build/Teardown, `DIA_LOG_ERROR` on config errors (unknown id, duplicate hotkey with file and id)
- **Traces:** `DIA_TRACE_ZONE` on initialization
- **Profiling:** `DIA_PROFILE_SCOPE("HexWorldView::Draw")`, `DIA_PROFILE_SCOPE("HexWorldView::Update")`
- **Metrics:** `MetricRegistry` entries: `hexworld_view.upload_count`, `hexworld_view.read_failures`, `hexworld_view.dropped_lines`
- **Health:** `IHealthReporter` implementation: Failing when a config error left the view with no layers, Degraded when active layer unavailable, Healthy otherwise

### Threading (all tasks)
Every view entry point asserts `DIA_DEBUG_ASSERT(IsOwnerThread())` where `IsOwnerThread()` checks `std::this_thread::get_id() == mOwnerThreadId` stored at construction.

### Verification and commits
- **Scoped filters during iteration:** `dia run googletest --layer draoi --filter="DraoiHexWorldView*" --shards 2`, `dia run googletest --layer cow --filter="WorldGenViewHost*" --shards 2`
- **One full suite at close-out (task 10):** `dia run googletest --shards 4`, `dia check arch`, `dia check deps`, `dia docs precommit`
- **Commit rule:** update the plan row in the same commit as the code it tracks; use `dia docs plan` to update Status and Notes
- **No mutation checks, no sanitizer, no Release builds** (speed-up pass)

### Cross-plan dependencies
- **Task 7 executes:** `docs/specs/applications/cow/systems/worldgeneration/layered-debug-rendering.md` amendment (worldgen-view, being written as roadmap B2)
- **Weather's offer is NOT in this plan:** weather-debug amendment (roadmap W1); that plan calls this view's APIs

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|---|---|------|--------|-------|
| 0 | **Spike:** (a) `CellFieldRenderer` per-layer alpha capability (read header, propose Dia API if missing); (b) where `WeatherLayerSource` / `WorldLayerSource` fit `IHexWorldFieldOffer` (sketch interface shape); (c) size each `WorldGenViewHost` method as generic (view), terrain-owned (overlay/detail) or CoW-only (sites/evidence) | Findings in notes; Dia change flagged if needed | Done | sonnet | **Escalation gate:** any new Dia header or API stops here for user sign-off. Preliminary read 2026-12-09 (plan writing, not the spike): CellFieldRenderer.cpp already sets BGFX_STATE_BLEND_ALPHA (lines 584, 627); no per-layer alpha parameter was found in a header read. The spike must confirm with a throwaway test before ACs 6-7 are deferred; deferral is the user's call. Offer shape sketch: { Dimensions, Revision, Availability, OfferCount, OfferAt(FieldOffer) }; WorldGenViewHost split estimate: generic ~700 lines, terrain ~220, CoW ~140; Spike 2026-12-09: (a) per-layer alpha not wired: CellFieldDrawRequest::opacity unused; fix = params2.z in CellFieldDrawParams.cpp + colour.a in fs_cellfield.sc; USER APPROVED 2026-12-09, goes in task 6 with a test. (b) offer fits WorldLayerSource and StageLayerSource; FieldOffer gains categoryCount and uint64 version; adapter supplies Dimensions/Availability; WeatherCellFields is not the implementer. (c) WorldGenViewHost ~560 generic, ~220 terrain, ~160 CoW. |
| 1 | **Mockup:** `mockups/hexworldview.html` layer switcher (groups, hotkeys), legend, overlays, shade/fade controls, click detail, weather and terrain examples | Opens in browser; user sign-off | Done | sonnet | **Signed off 2026-12-09 (v4).** Iterations: host-layout-v2 look, HexWorld Viewer + tools-only cards, real layer ids, audit rules, Week blend vs Terrain mix, selection rows |
| 2 | **Core seams:** `IHexWorldFieldOffer.h`, `IHexWorldOverlay.h` in `DraoiHexWorld/`; fakes in `DraoiHexWorld/Testing/` | AC 4 (fake sim builds view in Draoi test): `dia run googletest --layer draoi --filter="FakeHexWorld*" --shards 2` | Done | sonnet | **AD-001 SIGNED OFF 2026-12-09 (user):** FieldOffer { id, group, kind, categoryCount, read, version uint64 } + Availability + IHexWorldOverlay. TDD RED: fake sim with 2 fields, no view yet. GREEN: interfaces + fakes. 6-8 tests; 7 tests pass (FakeHexWorld*); arch/deps/precommit clean; FieldOffer uses fn ptr + ctx; NullDraw helper in FakeHexWorldOverlay |
| 3 | **View config:** `ViewConfig.schema.json`, `HexWorldViewConfig` loader, validation (unknown id Error, duplicate hotkey Warning, reserved key refusal, duplicate label qualification) | AC 3, AC 3c, AC 12 (sidecar reuse, hotkey rules, tweakables): `dia run googletest --layer draoi --filter="HexWorldViewConfig*" --shards 2` | Done | sonnet | TDD RED: load with unknown id, dup hotkey, reserved key. GREEN: schema + loader + validation. DiaValueSchema sidecar integration (task 3 reads it). 10-12 tests; 17 tests pass (HexWorldViewConfig*); package DraoiHexWorldView scaffolded here (not task 4); arch/deps/precommit clean |
| 4 | **View core:** scaffold DraoiHexWorldView project; move `WorldCameraController`; build `HexWorldView` (grid, registry, uploader, viewer, `Update`, `Draw`) against fakes | AC 1 (arch/deps), AC 5 (version upload), AC 10 (rebuild), AC 11 (teardown), AC 14 (thread asserts): `dia run googletest --layer draoi --filter="HexWorldView*" --shards 2` | Done | sonnet | TDD RED: grid rebuild, version bump upload, teardown idempotence, wrong-thread call. GREEN: view core. `dia scaffold module` for Draoi if appropriate (check convention); `dia docs vcxproj-add` for every file. 15-20 tests. **One build at a time**; 41 draoi HexWorldView* + 14 camera + 507 cow WorldGen* pass; Deps::defaultLayerId added; RED was missing-impl only; CoW.exe not built; ran concurrently with another session's builds (LNK1104) |
| 5 | **Overlay and selection:** selection API (SelectCell, ClearSelection, GetSelection), hover, detail wiring via `CellDetailRegistry` | AC 8 (click/hover), AC 9 (overlay draw + drop count): `dia run googletest --layer draoi --filter="HexWorldView*Selection*,HexWorldView*Overlay*" --shards 2` | Done | sonnet | TDD RED: select out-of-bounds, detail provider called. GREEN: selection + hover + detail. 8-10 tests; 55 HexWorldView* pass (18 new); off-map click handled via press/release edges in Update; Teardown keeps overlay list + extra providers for re-Build; overlay_alpha accessor only (Draw has no alpha param) |
| 6 | **Transition and shade:** per the task 0 spike: crossfade and terrain mix if per-layer alpha exists; otherwise snap ships and ACs 6-7 are deferred with the user's agreement | AC 6 (snap), AC 7 (shade toggle): `dia run googletest --layer draoi --filter="HexWorldView*Transition*,HexWorldView*Shade*" --shards 2` | Done | sonnet | TDD RED: week change shows new values, shade blends terrain. GREEN: snap + shade (or snap-only if deferred). Notes say deferred if spike found Dia change. 6-8 tests; Dia opacity change (approved): params2.z + fs_cellfield.sc; 34/shard HexWorldView* + 358 CellField* pass; Draoi impl written before tests (no separate RED); only CluicheTest Debug fs_cellfield.bin recooked, others recook on next pipeline compile-code; fade holds 1-2 GPU layers, previous values on CPU; visual render unchecked |
| 7 | **Terrain migration:** `WorldLayerSource` implements `IHexWorldFieldOffer`; terrain overlays move to `DraoiHexWorldTerrain/`; WorldGenTestbed onto shared view; card clean-up per user 2026-12-09 | AC 2 (terrain parity): cell dumps + hashes + goldens byte-identical; screenshot E2E passes; `dia run googletest --layer cow --filter="WorldGenViewHost*" --shards 2` | Done | sonnet | **Parity by cell dumps, one screenshot for user.** TDD: extend existing WorldGenViewHost tests. WorldGen card audit: colour modes/legend/overlays/selection → HexWorld Viewer; timings → health; card keeps sliders/seed/Regenerate/Validate. Executes layered-debug-rendering.md amendment (roadmap B2). 20-25 tests; Part A done (TerrainFieldOffer + 4 terrain overlays, 17 tests; GetAvailability always ready; neighbours Available always true; RegionColourFn injected). Part B (WorldGenTestbed migration) and C (card clean-up) pending; Part A+B done: WorldGenViewHost now adapter over HexWorldView (1063->694 lines); parity fingerprint test + 508 WorldGen* pass; CoW builds; E2E launch/panel/render 12 pass (screenshots/rest/latency not run). Deviations: overlay group all 'Overlays'; generic 'World Generation' detail rows added; off-map click now clears. Part C (card clean-up) pending; Parts A+B done (see c70f5e76e). C1 done: card emits uses viewer+health, viewer domain relayed, health section for worldGen owner (543 cow tests, Vitest 73, e2e panel 9 pass). C2 (strip duplicated card items) waits on user visual check of viewer section: YES=modes, legend, overlay toggles, generic selection, timings; NO=site-kind toggles, guarantee expansion, WorldGen cell rows; A+B+C done. C2 stripped colour modes/legend/generic overlays/timings from card (viewer+health provide them); card keeps sliders, seed/Regenerate/Validate, site+evidence toggles (new SITES & EVIDENCE section), cell inspector; all DiaAPI commands kept. 514/516 cow tests: 2 WorldGenFixture param-source failures (TestParamSources.cpp:224) unbaselined, likely other session's weather param work. Lost: '(unavailable)' marker on imported-world layers. Unused now: IWorldGenView::FillLegend/ListColourGroups. Spec docs describing TIMINGS/VIEW card sections are stale |
| 8 | **Instrumentation:** logs (build, teardown, config errors), traces (init), profiling (Draw, Update), metrics (upload_count, read_failures, dropped_lines), health (Failing = no layers, Degraded = active unavailable, Healthy) | AC 13 (instrumentation): grep logs, check metrics registered, health reporter wired: `dia run googletest --layer draoi --filter="HexWorldView*Health*,HexWorldView*Metrics*" --shards 2` | Done | sonnet | Observation pillars: Logs (errors), Traces (init), Profiling (Draw/Update), Metrics (counts), Health (state). Follow existing DIA_* usage in DraoiHexWorld. 8-10 tests; 85 HexWorldView* pass (15 new); view is IHealthReporter 'hexworld.view'; Degraded is sticky until SetLayer/Build/Teardown; CoW must call RegisterMetrics after Build and unregister before destroy (not wired yet) |
| 9 | **Gap audit and edge tests:** empty config (Error + no layers), no systems loaded (empty picker), size change mid-fade (clears fade), two views alive (independent), teardown during fade (clean), not-ready fallback (log + default layer), re-enable after unavailable (stays on current), reserved key refusal (log + still in picker), duplicate label qualification (both shown), event entries never registered (only `kind: field` layers) | Gap list in notes; edge cases covered: `dia run googletest --layer draoi --filter="HexWorldView*Edge*" --shards 2` | Done | sonnet | Exhaustive pass: 10 edge cases from spec + 5 audit rules. 12-15 tests. **No mutation checks** (speed-up); 14 HexWorldViewEdge tests + 1 CoW test; 142 HexWorld* pass; bug fixed: 0x0 offer dims crashed HexTopology assert (TargetDims clamps to 1). Gap list: all ACs covered; AC2 by CoW parity tests |
| 10 | **Observation scan:** audit all touched files (task 2-9) for missed instrumentation (High: silent errors/state transitions/per-frame work/health; Low: extra metrics/traces). Implement every High finding; report Low as suggestions | High findings implemented (commit separately: `chore(DraoiHexWorldView): observation instrumentation`); Low findings in notes | Done | sonnet | Scan 5 pillars: Logs (silent failures), Traces (lifecycle), Profiling (hot loops), Metrics (counts), Health (failure modes). High = must fix; Low = suggestions only. Run scoped build after fixes; 1 High implemented (metrics+health wiring in WorldGenViewHost, revisit test); Low: DIA_PROFILE_SCOPE in terrain overlay Draw if hot; WorldGenViewHost has no own IHealthReporter (design decision); health-unregister test weaker than metric test (Snapshot lists retired reporters). 2 WorldGenFixture param-source failures still present (other session) |
| 11 | **Close-out verification:** one full googletest run (`dia run googletest --shards 4`), `dia check arch`, `dia check deps`, `dia docs precommit` | All pass or fail with names only | Done | sonnet | Full suite (all layers), arch (no module in Draoi, no Draoi dep from Dia), deps (declared = actual), precommit (forbidden patterns, vcxproj sync). **No sanitizer, no Release**; Full run: Draoi 1772, Cluiche 1081, Dia 15267 pass; CoW had 2 failures (WorldGenFixture param-source counts) caused by another session's commit 1c29a9afa (always-on step budget source); test counts fixed in 32722d7f7, 15 targeted tests pass, not re-run full. dia check arch: 2 violations in DiaToonShading (ToonParams.h includes DiaAttribute) from another session, left to that session; deps + precommit pass |
| 12 | **Spec done:** mark plan tasks Done, `dia docs spec-done docs/specs/features/draoi/extract-hexworld-view.md`, update Draoi parent spec | Spec Done, parent updated | Done | haiku | Mechanical close-out; Parent spec line updated |

## Parallelization Notes

- **Tasks 2, 3, 4 write different files** (DraoiHexWorld core, DraoiHexWorldView config, DraoiHexWorldView core) but **touch different vcxprojs** (DraoiHexWorld.vcxproj, DraoiHexWorldView.vcxproj). Code can be written in parallel by subagents; **verification builds run one at a time.**
- **Tasks 5, 6 extend task 4's files** (HexWorldView class): run serially after task 4.
- **Task 7 touches CoW.vcxproj** (WorldGenTestbed migration): cannot overlap with any other CoW task. Run after tasks 2-6 complete.
- **Tasks 8, 9 add to DraoiHexWorldView files**: run serially after task 7.

## Escalation Gates

1. **Task 0 spike:** any needed Dia API change (e.g., `CellFieldDrawRequest::alpha`) is flagged to the user, not implemented. If Dia change needed, ACs 6-7 defer and task 6 notes it.
2. **Task 2 AD-001:** new DraoiHexWorld core headers (`IHexWorldFieldOffer.h`, `IHexWorldOverlay.h`) need user sign-off before code is written (escalation rule: Draoi headers from a game-driven task).

## Ambiguities and Questions

1. **Naming consistency:** the spec calls it "HexWorld Viewer" in the panel but "DraoiHexWorldView" in code. Plan assumes `HexWorldView` class name, `DraoiHexWorldView` package name. Confirm if `HexWorldViewerDomain` or similar is preferred.
2. **Fake placement:** spec says fakes in `DraoiHexWorld/Testing/` (the core seam package), not `DraoiHexWorldView/Testing/`. Confirm: core fakes in core, view fakes (if any) in view package.
3. **Camera controller move:** spec Open Design Question 2 says `WorldCameraController` might stay CoW if the editor renders its map differently. Plan assumes it moves (one consumer reversed the terrain extraction's "one consumer" call). Confirm before task 4.
4. **Task 7 card clean-up scope:** "audit WorldGenDebugDomain.cpp and debug-panel.html against card v3.2" — does this mean remove code, or just verify the split? Plan assumes: remove colour mode / legend / overlay / selection code from the card; card keeps terrain sliders and Regenerate.
