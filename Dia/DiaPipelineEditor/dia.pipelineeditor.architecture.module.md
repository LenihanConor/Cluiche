---
schema: dia.module.v1
module_id: dia.pipelineeditor
name: DiaPipelineEditor
layer: tools/editor
path: Dia/DiaPipelineEditor
status: active
maturity: dev
parent_module_id: dia.root

summary: >
  CluicheEditor plugin for the asset pipeline — browse, trigger, and inspect
  asset build and deploy operations from within the editor.

responsibilities:
  - Pipeline status panel (build / deploy progress)
  - Trigger asset build and deploy via DiaAPI commands
  - Display pipeline logs and error summaries

non_responsibilities:
  - Asset pipeline execution (DiaCLI / dia pipeline)
  - Asset catalogue management (DiaAssetCatalogueEditor)

dependencies:
  required:
    - dia.editor
    - dia.api
    - dia.core
    - dia.json
    - dia.observation
  forbidden: []
---

## UI contract (EditorAutomation F7)

Stable `data-testid`s used by the editor journey `scenarios/cluicheeditor/pipeline/test_toggle_force.py`: `pl-root`, `pl-no-project`, `pl-config`, `pl-force` (`aria-checked`), `pl-build`. Native state: `pipeline.get_state` returns `{loaded, project_loaded, build_running}`. Vitest in `UI/src/components/PipelineToolbar.test.tsx` and `PipelinePanel.test.tsx` enforces the ids render.
