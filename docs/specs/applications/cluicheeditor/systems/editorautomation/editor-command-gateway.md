# Feature Spec: Editor Command Gateway

**Parent:** @docs/specs/applications/cluicheeditor/systems/editorautomation/editorautomation.md
**Status:** Approved (2026-12-13, user)

## Summary

Put a DiaDebugServer inside CluicheEditor so an outside process can call any editor action and get its result in the same request. It speaks the same wire protocol as the games, so the existing Python `DiaClient` works unchanged. Editor actions run on the editor's main thread, the frame after they arrive, outside DiaAPI's registry lock. The feature also wires DiaAutomation's heartbeat and disconnect safety into the editor and fixes four defects in the existing DiaAPI cross-registration.

## Problem

Every editor action is already registered as a DiaAPI command (`EditorActionRegistry::RegisterAction`), but nothing outside the process can reach it. CluicheEditor links no DiaDebugServer; only the editor's embedded Python (`dia_editor`) can call actions. Reading the code (2026-12-13) also turned up these defects in the existing path:

1. **Loading a plug-in from a DiaAPI callback asserts.** `ExecuteCommandJson` holds the registry lock for the whole callback, and registering a command inside a callback asserts in Debug and fails in Release (`CommandRegistry.h`, Threading notes). `plugin_browser.load` loads a plug-in whose `OnLoad` registers actions, so going through DebugServer's DiaAPI fallback breaks it.
2. **Unloading leaves stale DiaAPI commands.** `EditorActionRegistry::DeregisterActionsForOwner` removes manifest and handler entries but never calls `Dia::API::UnregisterCommandJson`. The stale command keeps the dead plug-in's captured `this`, and reloading fails with "already registered".
3. **Three actions are silently refused.** `DiaApplicationFlowEditorPlugin` registers `manifest.getState`, `history.getState` and `manifest.applyCommand`. `ValidateCommandName` allows only `[a-z0-9._-]`, so DiaAPI rejects all three.
4. **Cross-registration drops metadata.** Only name, description, owner and callback are copied; category and params are lost, so `list_commands` shows no parameters for editor actions. Command Effect Tags fixes this. `ExecuteAction` misses report `{"success":false,"reason":...}`, while DiaAPI uses `"error"`.

## Design

### EditorGatewayModule (CluicheEditor, application code)

- A new `MainModule` in `Cluiche/CluicheEditor/ApplicationFlow/Modules/`. It is placed in `editor.diaapp` on EditorPU after `EditorActionModule` and `PluginLoaderModule`.
- It owns a `Dia::DebugServer::DebugServer` (a plain library class) and ticks it in `DoUpdate`. It is the editor's counterpart to the games' `DebugServerHostModule` and does not depend on `CluicheGameBaseline`.
- It is active only when `--automation` is on the command line (EAU-002). Without it the module does nothing and opens no socket.
- Port: module config key `port`, default **9003**. It is overridden by `--gateway-port=<n>` (EAU-005). The bind stays `127.0.0.1` (DiaWebSocket already does this).
- Game info: name `CluicheEditor`, build from the editor's version string. `diagame_path` is the open project's `.diagame`, if one is open.

### Deferred dispatch (EAU-004)

- The module implements `Dia::DebugServer::ISimRequestSink`. It announces each editor action through `DebugServer::ReplaceSimHosted`, so DebugServer handles that name on its deferred path (SimPendingTable plus `CompleteSimReply`) instead of the DiaAPI fallback.
- `PostRequest` copies the request into a small pending queue.
- In `DoUpdate`, after `Tick`, the module drains the queue. For each request it:
  1. calls `EditorActionRegistry::ExecuteAction` on the main thread, outside any DiaAPI lock;
  2. converts the result to the `{success, data/error}` envelope;
  3. calls `CompleteSimReply`.

  The reply goes out in the same frame, so DebugServer's 2 s sweep cannot fire on a slow handler.
- **Announced kind:** actions tagged `observe` are announced as `SimKind::Query`, everything else as `Command`. The tag comes from Command Effect Tags, which also forces `kCallerThread` actions to observe. Help comes from the action's `CommandMeta` (description, params, effect).
- **Tracking plug-in changes:** the announced table follows plug-in load and unload. Within one frame of a change it is replaced from the current manifest, so new actions become callable and unloaded ones answer "unknown name".
- **Names stay on DiaAPI:** non-editor DiaAPI commands (`dia.app.quit`, `dia.app.report`, `dia.automation.*`) still go through DebugServer's DiaAPI fallback. They do not load plug-ins.

### CI safety (EAU-006)

- A small `EditorAutomationModule` (CluicheEditor) creates `Dia::Automation::AutomationService` under `--automation`. It:
  - calls `RegisterCommands()`;
  - enables the heartbeat monitor, with a timeout from module config (default 30 s);
  - registers a DebugServer disconnect observer that calls `OnDisconnect()`.

  A lost or stalled test client therefore shuts the editor down. Navigation hold is **not** enabled, because the editor has one stage.
- `CluicheEditor.vcxproj` gains `DiaDebugServer`, `DiaDebugProtocol` (and its protobuf dependency) and `DiaAutomation` references.

### Fixes to the existing cross-registration (DiaEditor; existing files only)

These land in `Dia/DiaEditor/EditorActions/` (renamed by Command Effect Tags, which is built first).

- `DeregisterActionsForOwner` also calls `Dia::API::UnregisterCommandJson` for each removed action.
- `RegisterAction` logs a warning when `RegisterCommandJson` returns false, instead of ignoring the result.
- `ExecuteAction` misses return `"error"` alongside `"reason"`, so DiaAPI and the gateway report the same envelope.
- **Rename the three camelCase actions:** `manifest.getState` becomes `manifest.get_state`, `history.getState` becomes `history.get_state`, and `manifest.applyCommand` becomes `manifest.apply_command`.
  - **Why it is needed:** DiaAPI rejects uppercase names, so today these three never reach DiaAPI. They are missing from `list_commands`, from `CheckCommandRisk` and from the shared `CommandMeta` listing, and the editor and DiaAPI disagree about which actions exist. The repo convention is snake_case.
  - **Everything that moves with the rename:**
    - the plug-in's registrations in `DiaApplicationFlowEditorPlugin.cpp`;
    - the risk check and effect tag Command Effect Tags attached to `manifest.applyCommand`;
    - the UI's `bridgeRequest('manifest.applyCommand', ...)` calls (`GraphView.tsx`, `ModuleInspector.tsx` and any others) and the matching WebUIBridge handler names;
    - DiaChat references, Python stubs and tests (including the Command Effect Tags tests that name the action).
  - **Proof:** a repo grep for the three old names finds nothing outside archive and history docs.

Not here: copying category and params into DiaAPI. Command Effect Tags owns it through the shared `CommandMeta` and `CommandMetaToJson`.

### Dependency on Command Effect Tags

@docs/specs/applications/dia/systems/diaapi/command-effect-tags.md (Approved 2026-12-13, DiaAPI) is a **prerequisite**: it is built and Done before this feature starts. This feature relies on four things from it:

- `CommandMeta` gives `list_commands` its params and effect (AC6);
- the effect tag picks Query versus Command;
- the `EditorActions/` folder rename settles the file paths;
- the `manifest.applyCommand` risk check exists, so this feature's rename moves it.

### State reads

State is read through existing `*.get_state` / `get_*` actions (project, game_connection, app_editor, plugin_browser, asset_catalogue, scene_editor, entity_template_editor). This feature adds no new query actions. Plug-ins add their own as their journeys need them (EVR-003).

## Acceptance Criteria

| # | Criterion |
|---|-----------|
| AC1 | Without `--automation` the editor opens no gateway socket (verified by a connect attempt failing) |
| AC2 | With `--automation --gateway-port=<n>`, the unchanged `DiaClient(port=n)` connects, completes the handshake and receives `GAME_INFO` with name `CluicheEditor` |
| AC3 | `project.get_state` and `plugin_browser.get_available` sent through `DiaClient.send_command` return the same data as the in-process `dia_editor` call |
| AC4 | `plugin_browser.load` over the gateway loads a plug-in without an assert, and the new plug-in's actions are callable over the gateway within one frame |
| AC5 | After `plugin_browser.unload`, the unloaded plug-in's actions answer "unknown name" over the gateway, `Dia::API::GetCommand` no longer finds them, and loading the plug-in again re-registers them without "already registered" |
| AC6 | `list_commands` over the gateway lists every editor action with its category, params and effect (from Command Effect Tags) |
| AC7 | `manifest.get_state`, `history.get_state` and `manifest.apply_command` are registered in DiaAPI; the flow editor UI still works through them; `CheckCommandRisk("manifest.apply_command", RemovePU while live)` reports risky; a grep for the camelCase names finds nothing outside archive and history docs |
| AC8 | An unknown or failing action returns `success:false` with a message, not a hang |
| AC9 | `dia.app.quit` over the gateway shuts the editor down cleanly |
| AC10 | With the heartbeat timeout set to 2 s and no commands sent, the editor shuts down; disconnecting the client also shuts it down |
| AC11 | GoogleTest covers the deferred dispatch with a fake DebugServer client: request, then same-frame reply, then announce-table replacement on register and deregister |

## Binding Decisions

| Decision | How this feature complies |
|----------|---------------------------|
| EAU-001 reuse DiaDebugServer's gateway | A DebugServer instance hosts the editor; no new server or protocol |
| EAU-002 localhost-only, off without `--automation` | Module inert without the flag; DiaWebSocket binds `127.0.0.1` |
| EAU-003 no new Dia headers without sign-off | Both new modules live in CluicheEditor; DiaEditor changes are fixes in existing files. ODQ 1 needs sign-off if a Dia method is added |
| EAU-004 deferred dispatch | Editor actions use the deferred path |
| PD-002 PU/Phase/Module | Both new modules sit in `editor.diaapp` on EditorPU |
| PD-015 / AED-007 tool tiers | The gateway exposes editor actions only; no Inspector behaviour is added |
| DiaAutomation SD-AUT-001/004 | AutomationService stays a service wired by an application module; connection loss is primary, heartbeat is backup |

## Open Design Questions

1. **16 KB reply cap.** The deferred path carries replies in `SimReplyEvent::json[16384]`. Large reads (for example `asset_catalogue.get_state` on a big catalogue) can exceed it and come back as "reply too large". Recommendation: add one additive method, `DebugServer::CompleteDeferredReply(requestId, const Json::Value&)`. It reuses the pending table but takes a JSON value, because the editor calls it on the same thread and no event crosses a stream. Game behaviour is unchanged. It is a new public method on a Dia class, so it **needs sign-off** (EAU-003) before Task 1 if the cap is hit. The alternative is that large-read actions page their results.
2. **Heartbeat during long UI-only stretches.** Only `dia.automation.*` commands reset the heartbeat (SD-AUT-007). A journey that drives the UI through Playwright for over 30 s without a gateway call would trip it. Recommendation: the journey runner sends a keep-alive (`dia.automation.list_checkpoints`) every 10 s (Feature 4), and the timeout stays configurable.
3. **Action cap.** `EditorActionManifest::kMaxActions` is 128, and the deferred table holds 192 names. Raise `kMaxActions` with the plug-in cap in Feature 3 if the count gets close.
