---
schema: dia.module.v1
module_id: dia.assetruntimeinspector
name: DiaAssetRuntimeInspector
owner_team: TBD
layer: tools/inspector
status: active
maturity: dev

path: Dia/DiaAssetRuntimeInspector
language: cpp
parent_module_id: dia

summary: >
  Live inspector plugin that connects to a running game instance via WebSocket
  and displays the current state of DiaAssetRuntime.

intent: >
  Provides a CluicheEditor plugin implementing IEditorPlugin that observes runtime asset
  state over a live WebSocket connection. Shows which assets are loaded, staged, unloading,
  or registered; which Stages are active; ref counts for global assets; and state transition
  history. Read-only — does not mutate runtime state.

responsibilities:
  - Live asset state display (per-asset state updated via WebSocket subscription)
  - Stage/Asset tree view (Stages and their member assets with current state)
  - Global asset ref count display (which Stages hold references)
  - State transition log (scrollable history of state changes)
  - Asset search/filter (by state, Stage, or asset ID substring)
  - Session context persistence (.context.json per SED-021)

non_responsibilities:
  - Any mutation of runtime state — read-only observer
  - Asset content loading or path resolution — that is DiaAssetRuntime
  - Manifest authoring — that is DiaAssetCatalogueEditor
  - WebSocket connection management — uses DiaEditor's GameConnectionManager
  - Debug server or command registration — DiaAssetRuntime Feature 6

dependent_modules:
  - dia.editor
  - dia.core

public_api:
  headers:
    - DiaAssetRuntimeInspector/DiaAssetRuntimeInspectorPlugin.h
  namespaces:
    - Dia::AssetRuntime::Inspector
  entry_points:
    - DiaAssetRuntimeInspectorPlugin

dependencies:
  required:
    - dia.editor
    - dia.core
    - dia.observation
  forbidden:
    - dia.assetruntime
    - dia.assetcatalogue
    - dia.application
---

## UI contract (EditorAutomation F7)

Stable `data-testid`s used by `scenarios/cluicheeditor/assetruntimeinspector/test_live_assetruntime.py`: `ar-root`, `ar-tab-table`, `ar-tab-tree`, `ar-tab-inspector`, `ar-tab-log` (tab buttons, `aria-selected`), `disconnect-overlay` (rendered only while not connected), `tab-<id>` (tab content), `asset-state-table`, `asset-count`, `row-<assetId>` (asset table rows; none appear against a real game because no game registers the asset-runtime debug commands). Native state: `asset_runtime_inspector.get_state` returns `{connected, topics{}}`; this plug-in talks to the game by commands, not state topics, so `topics` stays empty. Vitest in `UI/src/App.test.tsx` enforces the ids render.
