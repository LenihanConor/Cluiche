# System Spec: EditorAutomation

## Parent Application
@docs/specs/applications/cluicheeditor/cluicheeditor.md

**Research:** @docs/research/cluiche_editor_factory/summary.md (stack layer 1, enablers E1, E2, E4, E6)
**Consumers:** CluicheEditorFactory (EditorVerification, FactoryQualification). Any editor E2E test or external tool that needs to drive the editor and read its state.

## Purpose

EditorAutomation makes CluicheEditor drivable and observable from outside the process, and makes new plug-ins start on-pattern. Today no external process can invoke editor actions or read editor state, DevTools is only on in Debug at a fixed port, the plug-in scaffold produces off-pattern code, and the editor caps loaded plug-ins at 16. These are editor capabilities, useful beyond the factory, so they belong to CluicheEditor.

## Responsibilities

- **E1: external command and state channel**:
  - link **DiaDebugServer** into CluicheEditor and expose the editor's actions through its existing DiaAPI command gateway; `EditorActionRegistry` already cross-registers editor actions as DiaAPI commands;
  - the server is a module in the editor's application flow (PD-002);
  - its port is configurable and separate from the game's 9002;
  - it binds to `127.0.0.1` only and runs only under `--automation`;
  - commands reach `EditorActionQueue` on the correct thread and reply synchronously;
  - state reads go through query actions, which plug-ins add where needed;
  - the existing Python `DiaClient` works unchanged.
- **E2: DevTools for automation**:
  - a command-line switch (e.g. `--remote-debugging-port=<n>` and `--cef-cache=<dir>`) wired to the existing `CEFUISystem::SetRemoteDebuggingPort()`, available in every configuration, not only `_DEBUG`;
  - a stdout readiness line reporting the DevTools and gateway ports once CEF and the server are up;
  - `dia launch cluicheeditor --automation` passes these flags; this adds the editor to `AUTOMATION_TARGETS`.
- **E4: plug-in scaffold refresh** (`dia scaffold plugin`):
  - generate `EditorPluginBase`-derived code, a Vite/TS UI with Vitest and `data-testid` conventions, a journey stub, module.md, sln and editor link wiring (`CluicheEditor.vcxproj` AdditionalDependencies), and the `pipeline.toml` deploy rule;
  - keep the output buildable as generated.
- **E6: plug-in capacity**: raise `PluginLoaderModule::kMaxPlugins` (16) to a value with headroom and add a test at the limit. Manifest-driven or dynamic loading is out of scope.
- **Fix found in passing**: the hard-coded relative `.memory.json` path in `PluginLoaderModule.cpp` must resolve relative to the project or app root, so launches from automation with a different working directory behave the same.

## Non-Responsibilities

- Journey running, assertions, evidence (CluicheEditorFactory EditorVerification).
- The DiaEditorAPI MCP server on :7777 (EAPI-007). It is still possible later as another adapter over the same registry, and is not required here.
- Live-game debugging, which stays in the Inspector tier (PD-015).
- Changes to DiaDebugServer's game-side behaviour.

## Features

Deferred by the user (2026-12-05). Expected breakdown:

| # | Feature | Summary | Spec | Status |
|---|---------|---------|------|--------|
| 1 | Editor command gateway | DiaDebugServer module in the editor, port/flags, thread dispatch, query actions, `DiaClient` proof | — | Not specced |
| 2 | Automation launch and DevTools switch | CLI flags, readiness line, `dia launch --automation` for the editor | — | Not specced |
| 3 | Plug-in scaffold refresh | Scaffold matches current plug-in practice and wiring | — | Not specced |
| 4 | Plug-in capacity and path fixes | Raise `kMaxPlugins`, `.memory.json` path | — | Not specced |

## Decisions

| ID | Decision | Status | Binding |
|----|----------|--------|---------|
| EAU-001 | The external editor channel reuses DiaDebugServer's gateway over cross-registered editor actions; no new server | Accepted | Yes |
| EAU-002 | Automation endpoints (gateway, DevTools) are localhost-only and off unless `--automation` is passed | Accepted | Yes |
| EAU-003 | No new Dia headers are expected. If spike (b) shows DiaDebugServer or DiaEditor needs a new public header, it is escalated for sign-off before the work continues | Accepted | Yes |

## Inherited Binding Decisions

| ID | Decision | How it constrains EditorAutomation |
|----|----------|------------------------------------|
| PD-002 | PU/Phase/Module | The gateway runs as a module in the editor's application flow |
| PD-006 / PD-008 | vcxproj is the source of truth | Scaffold wiring goes through `dia docs vcxproj-add`; no output-path overrides |
| PD-015 | Tool tiers | Editor channel only; no live-game authoring |
| AED-007 | Editor tier model (CluicheEditor) | The gateway exposes editor actions, not game-content writes from the Inspector |
| CLAUDE.md escalation rule | New Dia/Draoi headers need sign-off | EAU-003 |

## Open Design Questions

1. **Gateway threading** (spike b). Does a DiaDebugServer command reach `EditorActionQueue` and return its result in the same request? If actions only run on the editor's next frame, the gateway needs a deferred-reply path like the sim-hosted queries.
2. **Port scheme.** Fixed defaults plus overrides, or always-ephemeral ports reported on the readiness line? Ephemeral avoids collisions in E2E; fixed defaults are easier for humans.
3. **Release builds.** Should the automation flags exist in Release (needed for the factory's Release checks), or stay Debug-only plus a dedicated automation config?

## Status

`Approved` (2026-12-05, user). Created for CluicheEditorFactory.
