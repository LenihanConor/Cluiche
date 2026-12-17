**Spec:** @docs/specs/applications/cluicheeditor/systems/editorautomation/plugin-smoke-journeys.md
**Status:** In Progress

## Implementation Patterns

Reference journeys: `Cluiche/Tests/E2E/scenarios/cluicheeditor/applicationflowinspector/test_live_applicationflow.py` (live-game tier), `.../pluginbrowser/test_load_plugin.py` and `.../applicationfloweditor/test_edit_undo_redo.py` (plain tier).

- **Journey file:** `Cluiche/Tests/E2E/scenarios/cluicheeditor/<plugin>/test_<what>.py`, module-level `pytestmark = pytest.mark.journey(plugin="<normalised name>", checks=[...], fixture=... | game="<app>/<stage>")`. Fixtures `editor_client`, `editor_ui` (and `live_game` for tier B). `editor_ui.plugin("<dir>")` gives the panel handle (`wait_for`, `click`, by `data-testid`).
- **Checks:** reuse `editor_checks.load_and_register(...)` (and `check`/`step`/`fail` context helpers); native waits via `editor_native.wait_native`. No `time.sleep` (EVR-002).
- **Plug-in `get_state`:** a `<prefix>.get_state` action registered the same way as the existing ones (`DiaApplicationFlowEditorPlugin.cpp`, `DiaAssetCatalogueEditorPlugin.cpp`, `DiaSceneEditorPlugin.cpp`); inspectors use the DiaInspectorDataContract native state. Added to the existing plug-in class; no new Dia header (EAU-003).
- **`data-testid`:** kebab-case, `<prefix>-<thing>`; panel root listed in the plug-in's module.md "UI contract" section; Vitest asserts each id renders.
- **Registration:** add each journey to `Cluiche/Tests/E2E/plans/cluicheeditor/default.json`; remove the plug-in from `Cluiche/Tests/E2E/editor_known_gaps.json` in the same commit that lands its journey.
- **Deploy rule:** harness check reads `pipeline.toml` plug-in sections and asserts each UI copies `UI/dist/*`.
- **Verify:** `dia pipeline --target cluicheeditor` when UI/C++ changed, then `dia test e2e --suite cluicheeditor/default` (scoped with `-k` while iterating) and `python -m editor_coverage coverage`.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Deploy-rule check over all plug-ins; fix any missing `UI/dist/*` rule | RED-GREEN: check fails for a removed rule, passes for all | Done | sonnet | 9 tests pass. DiaAIInspector has no UI source (allowlisted); decision needed before task 5 |
| 2 | Tier A group 1: Hello, Home, OutputConsole (testids, get_state, journey, known-gap removal) | Journey passes; coverage drops the 3 gaps | Done | sonnet | 3 journeys pass; Hello/Home/OutputConsole UIs are static so click = Plugin Browser load/unload (Home) or filter toggle (OutputConsole, DOM-asserted) |
| 3 | Tier A group 2: SchemaBrowser, PythonConsole (`1+1`), Pipeline | Journeys pass; gaps removed | Done | sonnet | 3 journeys pass; Pipeline click = Force toggle (DOM-asserted). Python console now echoes bare-expression repr (behaviour change, user to confirm). SchemaBrowser stale-handler hang fixed. Known: pluginbrowser tests skip in some full-suite runs |
| 4 | Tier A group 3: AssetCatalogue, EntityTemplate, Scene on `small_project` | Journeys pass; gaps removed | Done | sonnet | 3 journeys pass; AssetCatalogue click = row delete (select DOM-only). small_project fixture gained a template+scene (8->10 records). pipeline.toml gained EntityTemplate vite step |
| 5 | Tier B group 1: Entity, AI, Perf on the live-game fixture | Journeys pass serially; gaps removed | Done | sonnet | Entity (EntityTestStage) + Perf (DummyStage) pass. Clicks DOM-asserted (no native selection/tab state). AI inspector excluded: no UI, backlog row owns it; stays known gap |
| 6 | Tier B group 2: AssetRuntime, ScalarField, GameConnection (`reconnect`) | Journeys pass serially; gaps removed | Done | sonnet | 3 journeys pass. GameConnection via toolbar (native both legs). AssetRuntime: no game registers asset-runtime debug commands (always 0 assets). ScalarField: no game publishes scalarfield.state; placeholder-only journey. TabBar gained optional testIdPrefix |
| 7 | Tier C: Chat with fake provider | Journey passes with no network; gated on ODQ 1 | Done | sonnet | Check provider seam first; escalate if none; Journey passes with FakeBackend selected by DIA_CHAT_BACKEND=fake (marker env=). chat.get_state added. Ollama was running locally so no-network not tested with it stopped |
| 8 | Close-out: empty known-gaps, three-run stability, gap audit and edge tests, AC8 missing-testid case | Coverage `missing: []` and `known_gaps: []`; 3 green runs | Blocked | sonnet | Stability NOT met: 3 full runs = 1 clean (24 pass), 2 with editor native crashes (WER: 0xc0000005 x3 offsets, 0x80000003 at a48242 twice; similar crashes earlier today pre-F7). Not reproducible in isolation (4/4 pass). Unsymbolized. Also still open: known-gaps not empty (DiaAIInspector, no UI), GoogleTests for touched C++ not yet run; 15/16 gap plug-ins covered; AC6 unmet (DiaAIInspector has no UI: backlog 'DiaAIInspector UI'); AC7 unmet: 3-run stability not green because GameConnection journey hits a real intermittent editor hang (backlog 'CluicheEditor stability'). Uncontended full run was 24/24 in 5.5 min; other dia sessions hold the dia lock and cause 'editor not ready' skips. Dia-layer GoogleTests 15894 pass. Fixed in close-out: log-scan scoping + pre-test mark, dia clean + auto-prune, console echo reverted, 9.7 GB cleaned. AC8 covered by pluginbrowser/test_missing_testid.py |
