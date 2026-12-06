# System Spec: EditorAutomation

## Parent Application
@docs/specs/applications/cluicheeditor/cluicheeditor.md

**Research:** @docs/research/cluiche_editor_factory/summary.md (stack layers 1 and 2, enablers E1, E2, E4, E6; sources S1–S5, S20–S27)
**Consumers:** CluicheEditorFactory (FactoryRuntime, FactoryCatalogue, the readiness suite). Any editor E2E test or external tool that needs to drive the editor, read its state or prove a plug-in works.

## Purpose

EditorAutomation makes CluicheEditor drivable, observable and testable from outside the process, and makes new plug-ins start on-pattern. It has two halves:

- **Editor side (C++ and scaffold):** a command and state channel, an automation launch mode, a refreshed plug-in scaffold and a higher plug-in cap. Today no external process can invoke editor actions or read editor state, DevTools is only on in Debug at a fixed port, the plug-in scaffold produces off-pattern code, and the editor caps loaded plug-ins at 16.
- **Test side (pytest in `Cluiche/Tests/E2E`):** a journey runner that launches the editor, drives its real UI, asserts native state and captures evidence.

These are editor capabilities, useful beyond the factory, so they belong to CluicheEditor. (Consolidated 2026-12-05: the journey runner, format and evidence moved here from the former EditorVerification system.)

## Responsibilities

### Editor side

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

### Test side

- **Journey runner** in `Cluiche/Tests/E2E`:
  - launch with `dia launch cluicheeditor --automation` on a per-run DevTools port, user-data folder and gateway port;
  - wait for the readiness line;
  - drive the UI with **Playwright for Python** `connectOverCDP` (pinned version, vendored CEF `Browser.*` patch, iframe-aware helpers);
  - assert native state through `DiaClient` over the editor's DiaDebugServer gateway;
  - tear down the process tree.
- **Journey format**: machine-readable journeys with these parts:
  - scenario/fixture;
  - steps by stable `data-testid`;
  - expected UI state, as ARIA snapshot (partial and regex matching);
  - expected native state, as gateway queries;
  - optional same-machine screenshot baseline.
- **Standard scenario library**: reusable checks selected by risk:
  - load and registration;
  - selection;
  - filtering;
  - empty data;
  - invalid or deleted selection;
  - large datasets;
  - edit, undo and redo, and persistence where supported;
  - no-mutation for read-only plug-ins;
  - reconnect where a connection exists.

  Synthetic and recorded fixtures reduce reliance on a running game.
- **Evidence bundle**: a JSON report per check. It records:
  - candidate revision, configuration, fixture and environment;
  - status: passed / failed / flaky / inconclusive / missing / stale;
  - screenshots, logs and the editor session folder.

  A retry never erases the original failure.

## Non-Responsibilities

- Who writes journeys and when. That the factory writes them from a plan's acceptance criteria before construction, and keeps them outside construct write roots, is factory governance (FactoryRuntime FPO-003, FactoryCatalogue FCA-002).
- The test-integrity gate (FactoryRuntime) and the advisory AI evaluator (FactoryCatalogue).
- Deciding which checks a plan needs (the FactoryCatalogue planner selects from this system's scenario library).
- Performance budgets as fixed numbers. Budgets come from measured workloads and baselines, per plug-in, and Debug timing is ballpark only (memory: quick-and-dirty perf).
- The DiaEditorAPI MCP server on :7777 (EAPI-007). It is still possible later as another adapter over the same registry, and is not required here.
- Live-game debugging, which stays in the Inspector tier (PD-015).
- Changes to DiaDebugServer's game-side behaviour.

## Features

Deferred by the user (2026-12-05). Expected breakdown (consolidated 2026-12-05 from four editor-side features plus the former EditorVerification features 1–3):

| # | Feature | Group | Summary | Spec | Status |
|---|---------|-------|---------|------|--------|
| 1 | Editor command gateway | Editor side | DiaDebugServer module in the editor, port/flags, thread dispatch, query actions, `DiaClient` proof | — | Not specced |
| 2 | Automation launch and DevTools switch | Editor side | CLI flags, readiness line, `dia launch --automation` for the editor | — | Not specced |
| 3 | Plug-in scaffold, capacity and path fixes | Editor side | Scaffold matches current plug-in practice and wiring; raise `kMaxPlugins`; `.memory.json` path | — | Not specced |
| 4 | Editor journey runner | Test side | Launch, ports, Playwright and patch, iframe helpers, `DiaClient` assertions, teardown | — | Not specced |
| 5 | Journey format, scenario library and evidence | Test side | Schema, ARIA and screenshot gates, standard scenarios, fixtures, JSON evidence report, statuses, revision binding | — | Not specced |

## Decisions

| ID | Decision | Status | Binding |
|----|----------|--------|---------|
| EAU-001 | The external editor channel reuses DiaDebugServer's gateway over cross-registered editor actions; no new server | Accepted | Yes |
| EAU-002 | Automation endpoints (gateway, DevTools) are localhost-only and off unless `--automation` is passed | Accepted | Yes |
| EAU-003 | No new Dia headers are expected. If spike (b) shows DiaDebugServer or DiaEditor needs a new public header, it is escalated for sign-off before the work continues | Accepted | Yes |
| EVR-001 | Playwright for Python is the UI driver (pinned, with a vendored patch). Raw CDP is the documented fallback. This is a conscious exception to the e2e_testing minimal-dependency rule | Accepted | Yes |
| EVR-002 | Hard gates are deterministic: ARIA snapshots, DOM and native-state assertions, same-machine pixel diffs. AI evaluation is advisory only (see FactoryCatalogue) | Accepted | Yes |
| EVR-003 | Each plug-in ships at least one journey that exercises its UI path and asserts native state. Calling a backend action directly does not count as an interaction test | Accepted | Yes |

EVR-* IDs were carried over from the former EditorVerification spec so existing citations still resolve.

## Inherited Binding Decisions

| ID | Decision | How it constrains EditorAutomation |
|----|----------|------------------------------------|
| PD-002 | PU/Phase/Module | The gateway runs as a module in the editor's application flow |
| PD-006 / PD-008 | vcxproj is the source of truth | Scaffold wiring goes through `dia docs vcxproj-add`; no output-path overrides |
| PD-009 | Output location | Evidence under `Cluiche/out/CluicheEditorFactory/` when run by the factory |
| PD-015 | Tool tiers | Editor channel only; no live-game authoring. Journeys target the Editor; live-game boundary tests belong to Inspector work |
| AED-007 | Editor tier model (CluicheEditor) | The gateway exposes editor actions, not game-content writes from the Inspector |
| FAC-007 | Automated real-editor quality | The minimum journey rule (EVR-003) |
| CLAUDE.md escalation rule | New Dia/Draoi headers need sign-off | EAU-003 |

## Open Design Questions

1. **Gateway threading** (spike b). Does a DiaDebugServer command reach `EditorActionQueue` and return its result in the same request? If actions only run on the editor's next frame, the gateway needs a deferred-reply path like the sim-hosted queries.
2. **Port scheme.** Fixed defaults plus overrides, or always-ephemeral ports reported on the readiness line? Ephemeral avoids collisions in E2E; fixed defaults are easier for humans.
3. **Release builds.** Should the automation flags exist in Release (needed for the factory's Release checks), or stay Debug-only plus a dedicated automation config?
4. **Patch maintenance.** The CEF patch has to be redone on every Playwright upgrade. Pin Playwright and upgrade deliberately, or carry a small CI check that fails when the patch no longer applies?
5. **Selector coverage.** There are only 26 `data-testid` today. Should the scaffold refresh plus a lint rule require test IDs on interactive elements in new plug-ins, and should older plug-ins be retrofitted only when touched?
6. **Screenshot baselines.** Same-machine pixel diffs suit one PC but break on driver, scaling or Windows updates. Should baseline refresh be an explicit approved action, separate from the plug-in run?

## Status

`Approved` (2026-12-05, user). Created for CluicheEditorFactory; amended 2026-12-05 (user) to absorb the journey runner, format, scenario library and evidence from the former EditorVerification system.
