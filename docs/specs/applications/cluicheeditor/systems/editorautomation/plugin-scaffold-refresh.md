# Feature Spec: Plug-in Scaffold, Capacity and Path Fixes

**Parent:** @docs/specs/applications/cluicheeditor/systems/editorautomation/editorautomation.md
**Status:** Approved (2026-12-13, user)

## Summary

After this feature, `dia scaffold plugin <Name>` produces a plug-in that matches how current plug-ins are built. It is wired into the editor and builds as generated. It also comes with a working journey and a native state query, so it starts out testable. The editor can load more than 16 plug-ins, and its saved-state files resolve the same way whatever the working directory.

## Problem

- **The scaffold produces off-pattern code.** `dia scaffold plugin` (`dia_cli/commands/scaffold/plugin_cmd.py`) writes:
  - a raw `IEditorPlugin` subclass instead of one derived from `EditorPluginBase`;
  - a plain `index.html` with no Vite, TypeScript, Vitest or `data-testid`;
  - no actions, module doc or tests.

  The only wiring it does is a `pipeline.toml` copy rule. It then tells the user to add the project to the `.sln` and the editor by hand.
- **A full plug-in table asserts.** `EditorPluginRegistry::kMaxPlugins` is now 32 (about 21 plug-ins exist), but a full table still hits an assert instead of refusing the load.
- **Paths depend on the working directory.** `PluginLoaderModule.cpp` hard-codes `"../../../../out/CluicheEditor/.memory.json"` (two places) and the `dia_editor.pyi` stub path the same way. Both break when the editor runs from anywhere but its bin folder.

## Design

### Scaffold output

`dia scaffold plugin <Name> [--layout fullscreen|dockable] [--dry-run]` generates the following. Templates move to files under `dia_cli/templates/plugin/` instead of inline f-strings.

| Output | Shape |
|---|---|
| `Dia/Dia<Name>/Dia<Name>Plugin.{h,cpp}` | Derives `EditorPluginBase`, uses `REGISTER_EDITOR_PLUGIN`, and registers one observe action `<lower>.get_state` that returns the plug-in's state. Deregisters its actions on unload |
| `Dia/Dia<Name>/UI/` | Vite + TypeScript + Vitest, copied from the smallest current Vite plug-in (BlackboardInspector shape: `tsc && vite build`). Every interactive element has a `data-testid`. Includes one Vitest test |
| `Dia/Dia<Name>/dia.<lower>.architecture.module.md` | Module doc with YAML frontmatter (AD-001) |
| `.vcxproj` + `.filters` | As today |
| Editor wiring | `CluicheEditor.vcxproj`: ProjectReference, AdditionalDependencies and the plug-in `.cpp` ClCompile entry the editor uses to keep static registrars. The edits go through `dia docs vcxproj-add` where it applies (PD-006) |
| Solution | Add the project to `Cluiche.sln`, then run `dia check sln-sync` |
| `pipeline.toml` | One `ui_builds` entry plus the `dist/*` and `dist/assets/*` deploy rules |
| Journey stub | `Cluiche/Tests/E2E/scenarios/cluicheeditor/<lower>/test_<lower>_load.py`, using Feature 5's `load_and_register` check, plus an entry in `plans/cluicheeditor/default.json` |

The generator is idempotent. Re-running it on an existing name refuses unless `--force` is passed. `--dry-run` lists every file and edit without writing.

### Plug-in capacity

- Keep `kMaxPlugins` at 32: enough for now (2026-12-15, user). Raise it only when the plug-in count gets close.
- A full table logs an error and refuses the load, and `plugin_browser.load` returns `success:false`, instead of asserting.
- If the action count is close to `EditorActionManifest::kMaxActions` (128), raise it to 256 at the same time.

### Path fixes

`.memory.json` and the `dia_editor.pyi` stub path resolve against the editor's out folder: the same root DiaObservation's session manager writes to (`Cluiche/out/CluicheEditor/`). They no longer depend on the working directory. `editor-layout.json` resolves against the exe folder, as the CEF cache already does.

## Acceptance Criteria

| # | Criterion |
|---|-----------|
| AC1 | `dia scaffold plugin ScaffoldProbe`, then `dia pipeline --target cluicheeditor`, builds with no manual edits |
| AC2 | The scaffolded plug-in loads in the editor, and `scaffoldprobe.get_state` answers over the gateway |
| AC3 | Its generated Vitest test passes (`npm test` in its UI folder), and its generated journey passes under `dia test e2e --suite cluicheeditor/default` |
| AC4 | `dia docs precommit`, `dia check deps` and `dia check sln-sync` are clean after scaffolding |
| AC5 | `--dry-run` writes nothing; re-running without `--force` refuses |
| AC6 | GoogleTest loads 32 plug-ins (`kMaxPlugins`) successfully; the 33rd is refused without an assert and the loader stays usable |
| AC7 | Launching the editor from a different working directory reads and writes the same `.memory.json`, and writes the stub to the same path |
| AC8 | DiaCLI pytest checks the generated file set and wiring edits against a temp copy (no full build) |
| AC9 | The probe plug-in is removed after AC1–AC3 are proven; it is not committed |

## Binding Decisions

| Decision | How this feature complies |
|----------|---------------------------|
| PD-006 / PD-008 vcxproj is the source of truth | vcxproj edits go through `dia docs vcxproj-add`; no output-path overrides |
| EVR-003 each plug-in ships a journey with a native-state check | The scaffold emits both the journey and the `get_state` action it checks |
| AD-001 module docs | The scaffold emits the module doc |

## Open Design Questions

1. **`data-testid` rule.** New plug-ins get test IDs from the scaffold. Should a lint check (a shared Vitest helper that fails when a button or input lacks `data-testid`) be required for new plug-ins only, with older plug-ins retrofitted when touched? Recommendation: yes. Today there are 422 test IDs, unevenly spread (PipelineEditor, SchemaBrowser and PythonConsoleEditor have none).
2. **Plug-in location.** The scaffold always writes under `Dia/`. Game-specific plug-ins (CoW editor) and editor-owned ones (`Cluiche/CluicheEditor/Plugins/`) are still placed by hand. A `--root` option can come when the first such plug-in is scaffolded.
