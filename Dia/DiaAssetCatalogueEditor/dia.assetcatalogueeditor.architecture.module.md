---
schema: dia.module.v1
module_id: dia.assetcatalogueeditor
name: DiaAssetCatalogueEditor
owner_team: TBD
layer: tools/editor
status: active
maturity: dev

path: Dia/DiaAssetCatalogueEditor
language: cpp
parent_module_id: dia

summary: >
  Build-time editor plugin for authoring and maintaining the asset catalogue manifest (assets.catalogue.json).

intent: >
  Provides a CluicheEditor plugin implementing IEditorPlugin that lets users create, edit, delete,
  and relate asset records. All data operations delegate to DiaAssetCatalogue's API; this module
  owns only presentation and user interaction.

responsibilities:
  - Manifest load/save via CatalogueManifestSerializer
  - Asset record CRUD (create, update, delete) with full undo/redo
  - File discovery (filesystem scan, suggest unregistered files)
  - Relationship editing (add/remove edges per record)
  - Validation display (per-record errors from AssetRegistry::Validate)
  - Asset type routing (open action — registered editor or OS default)
  - Catalogue rules UI (dry run preview, apply, manual overrides)
  - Relationship graph view (direct edges via VisJS)
  - Session context persistence (.context.json per SED-021)

non_responsibilities:
  - Any business logic — delegated to DiaAssetCatalogue
  - Asset pipeline execution — owned by DiaAssetPipeline
  - Asset content loading or preview
  - Live game connection

dependent_modules:
  - dia.editor
  - dia.assetcatalogue
  - dia.core

public_api:
  headers:
    - DiaAssetCatalogueEditor/DiaAssetCatalogueEditorPlugin.h
  namespaces:
    - Dia::AssetCatalogue::Editor
  entry_points:
    - DiaAssetCatalogueEditorPlugin

dependencies:
  required:
    - dia.editor
    - dia.assetcatalogue
    - dia.core
    - dia.observation
  forbidden:
    - dia.application
    - dia.assetpipeline
    - dia.assetruntime
---

# DiaAssetCatalogueEditor

**Asset-type editor routes:** `AssetTypeEditorRegistry` maps assetTypeId to editor plugin type, seeded with built-in routes and consulted by `asset_catalogue.open_asset` (no route: OS default app). Other plugins add and remove routes via bridge handlers `asset_catalogue.register_type_editor` and `asset_catalogue.unregister_type_editor`, both taking `{assetType, editorPluginType}` (responses: `registered` / `removed`). Register never overrides an existing route; unregister only removes a route mapped to the same editor, so built-ins and other plugins routes are safe. Game-scoped plugins use the `DiaEditor/Plugin/AssetRoutes.h` helpers from OnLoad/OnUnload.

## UI contract (EditorAutomation F7)

Stable `data-testid`s used by `scenarios/cluicheeditor/assetcatalogue/test_delete_record.py`: `ac-root`, `ac-row-<record id>` (one per listed record; its `class` gains `selected` when selected), `ac-delete`, `ac-delete-confirm`. Native state: the existing `asset_catalogue.get_state` (`path`, `dirty`, `records[]`); no new command. Enforced by `scenarios/cluicheeditor/test_catalogue_scene_testids.py`. The panel is pinned, so the journey does not use `load_and_register`.
