---
schema: dia.module.v1
module_id: dia.pythonconsole
name: DiaPythonConsoleEditor
parent_module_id: dia.root
layer: tools/editor
path: Dia/DiaPythonConsoleEditor
type: editor_plugin
dependencies:
  required:
    - dia.editor
    - dia.python
    - dia.core
    - dia.observation
---
DiaPythonConsoleEditor — dockable Python REPL plugin for CluicheEditor.
Exposes python_console.execute and python_console.run_file editor actions.

## UI contract (EditorAutomation F7)

Stable `data-testid`s used by `scenarios/cluicheeditor/pythonconsole/test_run_expression.py`: `pc-root`, `pc-input`, `pc-run`, `pc-run-file`, `pc-clear`, `pc-output`, `pc-line-<kind>`. Native state: `python_console.get_state` returns `{loaded, python_initialized, execute_count, last_exit_code}`. Vitest in `UI/src/App.test.tsx` enforces the ids render. A bare expression run from the console echoes its `repr`, as a REPL does.
