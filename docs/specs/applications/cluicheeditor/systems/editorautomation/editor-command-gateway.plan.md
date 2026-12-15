**Spec:** @docs/specs/applications/cluicheeditor/systems/editorautomation/editor-command-gateway.md
**Status:** In Progress

Prerequisite: DiaAPI Command Effect Tags is Done (commit 675b240e0).

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Registry fixes in `Dia/DiaEditor/EditorActions/`: `DeregisterActionsForOwner` calls `UnregisterCommandJson`; `RegisterAction` warns on failed `RegisterCommandJson`; `ExecuteAction` misses return `error` + `reason` | RED-GREEN: unload then reload re-registers without "already registered" (AC5); miss envelope has `error` | Done | sonnet | RED 2 failing, GREEN 59 EditorAction* pass |
| 2 | Rename `manifest.getState`, `history.getState`, `manifest.applyCommand` to snake_case across plug-in, risk check, UI (+ vitest), WebUIBridge handlers, DiaChat, stubs, smoke test, ai_context, tests | Existing C++ tests and vitest updated; grep for old names empty outside archive/history docs (AC7) | Done | sonnet | vitest 138/139 (StagesTab app.transitionTo failure is another camelCase name, pre-existing, out of scope); pytest 9 pass; 48 AppFlowEditor gtests pass |
| 3 | `EditorGatewayModule`: DebugServer host, `--automation` gate, port config + `--gateway-port`, `ISimRequestSink`, pending queue, main-thread drain with `CompleteSimReply`, Query/Command announce by effect tag | RED-GREEN: fake client request, same-frame reply (AC11) | Done | opus | 23 EditorGateway* tests pass (RED 19 failing); editor builds. Failure text on wire is generic "handler failed" (CompleteSimReply ignores reply JSON; needs Dia change). Every action is in both DiaAPI and sim-hosted so list_commands warns per action, source "api" (watch in task 7). Build string placeholder "dev". ODQ 1 not hit |
| 4 | Announce-table tracking of plug-in load/unload (replace within one frame) | RED-GREEN: replace on register and deregister (AC11, AC4, AC5) | Done | sonnet | 26 EditorGateway* pass; no formal RED run (tests assert absent-before, present-after); AC4/AC5 real plug-in load covered in task 7 |
| 5 | `EditorAutomationModule`: AutomationService, heartbeat (default 30 s), disconnect observer | Unit test with timeout set low (AC10) | Done | sonnet | RED 2 failing, GREEN 8 EditorAutomation* pass; editor builds. Module shell (ModuleRef, OnConfigure) untested until task 7 |
| 6 | Wire into `editor.diaapp`, `CluicheEditor.vcxproj` references, `dia docs vcxproj-add`, module docs, `dia check deps/arch` | Build passes; deps/arch clean | Pending | haiku | |
| 7 | pytest E2E smoke over `DiaClient`: handshake, `project.get_state`, `plugin_browser.load`, `list_commands`, unknown action, `dia.app.quit`, heartbeat shutdown | AC1-AC4, AC6, AC8-AC10 | Pending | sonnet | Needs `--automation` launch; Feature 2 supplies the flag path, so use direct exe args for now via `dia launch` |
| 8 | Gap audit and edge tests (exhaustive pass) | `/gen-tests` audit | Pending | sonnet | |
