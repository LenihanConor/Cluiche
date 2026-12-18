---
schema: dia.module.v1
module_id: dia.entityinspector
name: DiaEntityInspector
layer: tools/inspector
path: Dia/DiaEntityInspector
dependencies:
  required:
    - dia.core.crc
    - dia.core.json.external.json
    - dia.editor
    - dia.entity
    - dia.observation
  optional: []
  forbidden: []
public_api:
  namespace: Dia::EntityInspector
  headers:
    - DiaEntityInspector/DiaEntityInspectorPlugin.h
    - DiaEntityInspector/EntityInspectSerializer.h
  entry_points:
    - DiaEntityInspectorPlugin — IEditorPlugin subclass registered via REGISTER_EDITOR_PLUGIN
    - SerializeEntityInspect — free function; game side calls this to produce entity.inspect payload
    - SerializeEntityList — free function; returns lightweight summary of all live entities
responsibilities:
  - Implement DiaEntityInspectorPlugin (IEditorPlugin) for CluicheEditor
  - Implement EntityInspectSerializer: serialize Domain entity state into entity.inspect JSON
  - Drive Fields tab (EntityInspectorController), Queries tab (QueryBrowserController),
    Mailbox tab (MailboxMonitorController), Watch tab (EntityWatchListController)
  - Handle disconnect-overlay via GameConnectionManager.IsConnected() poll in OnUpdate
non_responsibilities:
  - Rendering — UI is web-served via CEF; this module provides data only
  - Viewport entity picking — handled by DiaVisualDebugger
  - Blueprint authoring — handled by DiaEntityTemplateEditor
  - Tier (c) structural edit (add/remove component, create/destroy entity) — deferred
decisions:
  - entity.inspect push is hybrid: immediate on selection change, slow poll every 30 frames (SED-ENT-001)
  - Watch list stable reference = entity debug name, not handle (SED-ENT-002)
  - EntityInspectSerializer is a free function, not a Domain method (SED-ENT-003)
  - Tier (c) controls rendered but disabled in v1 (SED-ENT-004)
  - entity.write_field routed via DiaAPI (SED-ENT-005)
  - entity.find_by_name returns handle for watch list rebind (SED-ENT-006)
  - Mailbox ring buffer N=64, no streaming (SED-ENT-007)
  - kProtocolVersion bumped to 2 when this system ships (SED-ENT-009)
---

## UI contract (EditorAutomation F7)

Stable `data-testid`s used by `scenarios/cluicheeditor/entityinspector/test_live_entity.py`: `ei-root`, `entity-list`, `entity-row-<entityIndex>` (carries `data-selected="true|false"`). Native state: `entity_inspector.get_state` is the base-class `LiveConnectionPluginBase` reply `{connected, topics{<topic>:{count, ageMs, payload}}}`; the journey asserts `entity.inspect` was received. Selection is UI-only state (no native selection). Vitest in `UI/src/App.test.tsx` enforces the ids render.
