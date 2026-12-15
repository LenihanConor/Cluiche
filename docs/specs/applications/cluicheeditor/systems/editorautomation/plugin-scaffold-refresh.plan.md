**Spec:** @docs/specs/applications/cluicheeditor/systems/editorautomation/plugin-scaffold-refresh.md
**Status:** In Progress

Note: spec AC6 was corrected to 32/33 (2026-12-15, user) to match `kMaxPlugins` = 32. The editor loader's own private cap (16) is lifted to the registry's `kMaxPlugins`.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Capacity: `EditorPluginRegistry::RegisterPlugin` refuses (log error, no assert) when full; `PluginLoaderModule` cap = `EditorPluginRegistry::kMaxPlugins`, full table logs error instead of assert; `plugin_browser.load` returns `success:false` when the plug-in is not loaded after `LoadPlugin`; raise `EditorActionManifest::kMaxActions` to 256 if registered actions are near 128 | RED-GREEN: GoogleTest fills to capacity, next is refused without assert and loader stays usable (AC6) | Done | sonnet | 34 tests pass; cluicheeditor builds; RED not captured; ~50 actions so kMaxActions stays 128 |
| 2 | Paths: `.memory.json` and `dia_editor.pyi` resolve against the editor out folder (`Cluiche/out/CluicheEditor/`, same root DiaObservation session manager uses); `editor-layout.json` resolves against the exe folder | RED-GREEN: GoogleTest for the path resolver independent of cwd (AC7) | Done | sonnet | RED 3/4 then GREEN 4/4; *Editor* 93 pass; pipeline ok |
| 3 | Scaffold templates: move to `dia_cli/templates/plugin/`; emit `EditorPluginBase` plug-in with `<lower>.get_state` observe action, Vite/TS/Vitest UI (BlackboardInspector shape) with `data-testid` and one Vitest test, module doc, vcxproj/filters; `--force`; `--dry-run` | pytest on generated file set (AC5, AC8) | Done | sonnet | 17 pytest pass; generated C++/UI compile unverified until task 5 |
| 4 | Scaffold wiring: `CluicheEditor.vcxproj` (ProjectReference, AdditionalDependencies, ClCompile) via `dia docs vcxproj-add` where applicable, `Cluiche.sln` + `dia check sln-sync`, `pipeline.toml` ui_builds + dist deploy rules, journey stub + `plans/cluicheeditor/default.json` entry | pytest against temp repo copy (AC8) | Done | sonnet | 162 scaffold pytest pass (temp-copy wiring tests) |
| 5 | Prove: scaffold `ScaffoldProbe`, `dia pipeline --target cluicheeditor`, load + `scaffoldprobe.get_state`, `npm test`, journey under `dia test e2e --suite cluicheeditor/default`, precommit/deps/sln-sync clean; remove probe, do not commit it (AC1-AC4, AC9) | Real build + e2e | In Progress | sonnet |  |
| 6 | Close-out: full googletest run, Observation scan, spec/plan Done | `dia pipeline --target googletest` | Not Started | sonnet | |
