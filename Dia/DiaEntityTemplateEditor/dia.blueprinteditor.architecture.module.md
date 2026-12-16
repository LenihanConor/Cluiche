---
schema: dia.module.v1
module_id: dia.EntityTemplateEditor
name: DiaEntityTemplateEditor
layer: tools/editor
path: Dia/DiaEntityTemplateEditor

dependencies:
  - dia.editor
  - dia.assetcatalogue
  - dia.entity
  - dia.core
  - dia.observation

public_api:
  headers:
    - DiaEntityTemplateEditor/DiaEntityTemplateEditorPlugin.h
    - DiaEntityTemplateEditor/BlueprintFileHandler.h
    - DiaEntityTemplateEditor/BlueprintListController.h
    - DiaEntityTemplateEditor/BlueprintPropertyController.h
  namespaces:
    - Dia::EntityTemplateEditor
  entry_points:
    - DiaEntityTemplateEditorPlugin (registered via REGISTER_EDITOR_PLUGIN)

responsibilities:
  - Blueprint file I/O (.diaentitytemplate / .diacamera / .dialight)
  - Component CRUD (add/remove from blueprint)
  - Field default editing (type-aware via ComponentRegistry)
  - Blueprint list panel (grouped by type from asset catalogue)
  - Cross-scene usage display (reverse refs via RelationshipIndex)

non_responsibilities:
  - Scene placements or instance overrides (DiaSceneEditor)
  - Runtime entity inspection (DiaEntityInspector)
  - Asset registration/discovery (DiaAssetCatalogueEditor)
  - Component type definition (DiaReflect)

spec: docs/specs/systems/dia/DiaEntityTemplateEditor.md
dependent_modules:
  - dia.core.containers.arrays
  - dia.core.crc
  - dia.core.json.external.json
  - dia.editor
  - dia.entity
  - dia.observation
---

## UI contract (EditorAutomation F7)

Stable `data-testid`s used by `scenarios/cluicheeditor/entitytemplateeditor/test_select_template.py`: `et-root`, `et-item-<record id>` (one per listed blueprint; `aria-selected` is `true` on the selected one). Native state: `entity_template_editor.get_state` returns `{loaded, project_valid, loaded_path}` where `loaded_path` is the catalogue-relative path of the blueprint most recently loaded into the panel (read-only). Vitest in `UI/src/App.test.tsx` and `UI/src/components/BlueprintList.test.tsx` enforces the ids render.
