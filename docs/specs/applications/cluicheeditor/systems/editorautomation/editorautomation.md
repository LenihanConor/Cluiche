# System Spec: EditorAutomation

## Parent Application
@docs/specs/applications/cluicheeditor/cluicheeditor.md

**Research:** @docs/research/cluiche_editor_factory/summary.md (stack layers 1 and 2, enablers E1, E2, E4, E6; sources S1–S5, S20–S27)
**Consumers:** Any editor E2E test or external tool that needs to drive the editor, read its state or prove a plug-in works. CluicheEditorFactory (FactoryRuntime, FactoryCatalogue, the readiness suite) is one consumer. The system stands on its own without the factory.

## Purpose

EditorAutomation makes CluicheEditor drivable, observable and testable from outside the process, and makes new plug-ins start on-pattern. It is built from tech the platform already uses:

- the games' DiaDebugServer and `DiaClient`;
- the existing editor actions;
- DiaAutomation's heartbeat and disconnect safety;
- `dia launch`;
- the pytest E2E harness;
- CEF's built-in DevTools protocol over the harness's existing `websockets` library.

It has two halves:

- **Editor side (C++ and scaffold):** a command and state channel, an automation launch mode, a refreshed plug-in scaffold and a higher plug-in cap. Today no external process can invoke editor actions or read editor state, DevTools is only on in Debug at a fixed port, the plug-in scaffold produces off-pattern code, and the editor caps loaded plug-ins at 16.
- **Test side (pytest in `Cluiche/Tests/E2E`):** a journey runner that launches the editor, drives its real UI, checks native state and captures evidence.

These are editor capabilities, useful beyond the factory, so they belong to CluicheEditor. (Consolidated 2026-12-05: the journey runner and evidence moved here from the former EditorVerification system. Amended 2026-12-13: reuse-first rework, see Status.)

## Responsibilities

### Editor side

- **E1: external command and state channel** (Feature 1):
  - host a DiaDebugServer in CluicheEditor and expose the editor's actions through it;
  - run editor actions on the editor's main thread through DebugServer's deferred-reply path, outside DiaAPI's lock (EAU-004);
  - the server is a module in the editor's application flow (PD-002);
  - its port is configurable and separate from the game's 9002;
  - it binds to `127.0.0.1` only and runs only under `--automation`;
  - state reads go through query actions, which plug-ins add where needed;
  - the existing Python `DiaClient` works unchanged;
  - DiaAutomation's heartbeat and disconnect shutdown guard automation runs (EAU-006);
  - fix the cross-registration defects found on 2026-12-13: stale DiaAPI commands after unload, three camelCase action names DiaAPI rejects, and a mismatched error envelope.
- **E2: automation launch and DevTools** (Feature 2):
  - editor flags for gateway port, DevTools port and CEF cache, in every configuration, active only with `--automation`;
  - one `DIA_READY` stdout line reporting the ports;
  - automation runs do not read or write saved editor state;
  - `dia launch cluicheeditor --automation` passes these flags; this adds the editor to `AUTOMATION_TARGETS`.
- **E4: plug-in scaffold refresh** (Feature 3, `dia scaffold plugin`):
  - generate `EditorPluginBase`-derived code with a `get_state` action, a Vite/TS UI with Vitest and `data-testid` conventions, a journey stub, module.md, sln and editor link wiring, and the `pipeline.toml` build and deploy rules;
  - keep the output buildable as generated.
- **E6: plug-in capacity** (Feature 3): raise `PluginLoaderModule::kMaxPlugins` (16) to 64, refuse a load when full instead of asserting, and add a test at the limit. Manifest-driven or dynamic loading is out of scope.
- **Path fix** (Feature 3): the `.memory.json` and `dia_editor.pyi` paths resolve against the editor's out folder, not the working directory.

### Test side

- **Journey runner** (Feature 4) in `Cluiche/Tests/E2E`:
  - launch with `dia launch cluicheeditor --automation` on free ports and a per-run cache folder;
  - wait for `DIA_READY`;
  - drive the UI with a small DevTools helper: elements by `data-testid`, real input events, bounded waits, no sleeps (EVR-004);
  - check native state through `DiaClient` over the editor gateway;
  - tear down the process tree.
- **Journeys are pytest tests** with a `journey` marker; there is no separate journey format (EVR-005).
- **Standard check library** (Feature 5): reusable checks selected by risk:
  - load and registration;
  - selection;
  - filtering;
  - empty data;
  - invalid or deleted selection;
  - large datasets;
  - edit, undo and redo;
  - persistence;
  - no-mutation for read-only plug-ins;
  - reconnect.

  Checked-in project fixtures reduce reliance on a running game.
- **Evidence report** (Feature 5): a JSON report per journey. It records:
  - revision, configuration, fixture and environment;
  - status: passed / failed / flaky / inconclusive / missing / stale;
  - every attempt, append-only, so a retry never erases the original failure;
  - screenshots as evidence, logs and the editor session folder.

## Non-Responsibilities

- Who writes journeys and when. That the factory writes them from a plan's acceptance criteria before construction, and keeps them outside construct write roots, is factory governance (FactoryRuntime FPO-003, FactoryCatalogue FCA-002).
- The test-integrity gate (FactoryRuntime) and the advisory AI evaluator (FactoryCatalogue).
- Deciding which checks a plan needs (the FactoryCatalogue planner selects from this system's check library).
- Performance budgets as fixed numbers. Budgets come from measured workloads and baselines, per plug-in, and Debug timing is ballpark only (memory: quick-and-dirty perf).
- The Editor Actions MCP server on :7777 (EAPI-007). It is still possible later as another adapter over the same registry, and is not required here.
- Live-game debugging, which stays in the Inspector tier (PD-015).
- Changes to DiaDebugServer's game-side behaviour.
- Pixel-comparison gates. Screenshots are evidence only (EVR-002).
- Command effect tags and the shared `CommandMeta`. These belong to DiaAPI's Command Effect Tags feature, which Feature 1 builds on.

## Features

| # | Feature | Group | Summary | Spec | Status |
|---|---------|-------|---------|------|--------|
| 1 | Editor command gateway | Editor side | DebugServer in the editor, deferred dispatch of actions, DiaAutomation safety, cross-registration fixes | [editor-command-gateway.md](editor-command-gateway.md) | Approved |
| 2 | Automation launch and DevTools switch | Editor side | Editor flags in every config, `DIA_READY` line, isolation from saved state, `dia launch --automation` for the editor | [automation-launch.md](automation-launch.md) | Approved |
| 3 | Plug-in scaffold, capacity and path fixes | Editor side | On-pattern scaffold with wiring and a journey; full plug-in table refuses instead of asserting (cap stays 32); out-folder paths | [plugin-scaffold-refresh.md](plugin-scaffold-refresh.md) | Done |
| 4 | Editor journey runner | Test side | Fixtures, launch on free ports, DevTools helper, `DiaClient` checks, tree teardown, first journey | [editor-journey-runner.md](editor-journey-runner.md) | Done |
| 5 | Standard checks, fixtures and evidence | Test side | Check library, project fixtures, JSON evidence, statuses, retry rule, coverage check | [journey-checks-and-evidence.md](journey-checks-and-evidence.md) | Approved |
| 6 | Live-game inspector fixture | Test side | Fixture that starts a game alongside the editor and connects an inspector plug-in to it, so inspector journeys (Entity, Perf, Blackboard, Economy, AI and others) check real live data, not empty panels | [live-game-inspector-fixture.md](live-game-inspector-fixture.md) | Draft (reworked, depends on DiaInspectorDataContract F1) |
| 7 | Smoke journey for every existing plug-in | Test side | Per plug-in: a full `data-testid` contract, a native `<plug-in>.get_state` command where missing, a deploy-rule check, and one real-click smoke journey using Feature 5's checks (inspectors use Feature 6). Done when the Feature 5 coverage check reports no `missing` plug-in | Spec needed | Not started |

**Build order:** DiaAPI Command Effect Tags, then 1, 2, 4, 5, 3, 6, 7. Features 6 and 7 added 2026-12-15 (user) so every editor and inspector is covered; 7 can start on non-inspector plug-ins once 5 is Done. Feature 3's journey stub needs Feature 5's checks, and its scaffold proof runs through Feature 4.

## Decisions

| ID | Decision | Status | Binding |
|----|----------|--------|---------|
| EAU-001 | The external editor channel reuses DiaDebugServer's gateway over the existing editor actions; no new server | Accepted | Yes |
| EAU-002 | Automation endpoints (gateway, DevTools) are localhost-only and off unless `--automation` is passed | Accepted | Yes |
| EAU-003 | No new Dia headers are expected. Any new Dia public header or method (see Feature 1 ODQ 1) is escalated for sign-off before the work continues | Accepted | Yes |
| EAU-004 | Gateway calls to editor actions use DebugServer's deferred-reply path: the editor module runs each action on the main thread the frame it arrives, outside DiaAPI's lock, and replies in that frame. Reason: plug-in loads register commands, which DiaAPI forbids inside a callback (2026-12-13, user) | Accepted | Yes |
| EAU-005 | Ports: fixed defaults for humans (gateway 9003, DevTools 9222); the test harness always passes free ports and reads them back from `DIA_READY` (2026-12-13, user) | Accepted | Yes |
| EAU-006 | The editor reuses DiaAutomation's `AutomationService` for heartbeat and disconnect shutdown under `--automation`; no navigation hold (2026-12-13, user) | Accepted | Yes |
| ~~EVR-001~~ | ~~Playwright for Python is the UI driver (pinned, with a vendored patch). Raw CDP is the documented fallback~~ | Superseded by EVR-004 | — |
| EVR-002 | Pass/fail gates are deterministic: native-state checks through `DiaClient` and DOM checks by `data-testid`, all with bounded waits. Screenshots are evidence only, never a gate. AI evaluation is advisory only (see FactoryCatalogue). Amended 2026-12-13: ARIA snapshots and pixel diffs removed | Accepted | Yes |
| EVR-003 | Each plug-in ships at least one journey that exercises its UI path and checks native state. Calling a backend action directly does not count as an interaction test | Accepted | Yes |
| EVR-004 | The UI driver is a small Python DevTools helper on the harness's existing `websockets` library, using only standard DevTools domains: no Playwright, no patch, no new dependency. Reason: reuse existing tech and avoid upgrade-driven flakiness (2026-12-13, user) | Accepted | Yes |
| EVR-005 | Journeys are ordinary pytest tests with a `journey` marker, like every existing E2E scenario; no separate journey format (2026-12-13) | Accepted | Yes |

EVR-* IDs were carried over from the former EditorVerification spec so existing citations still resolve.

## Inherited Binding Decisions

| ID | Decision | How it constrains EditorAutomation |
|----|----------|------------------------------------|
| PD-002 | PU/Phase/Module | The gateway runs as a module in the editor's application flow |
| PD-006 / PD-008 | vcxproj is the source of truth | Scaffold wiring goes through `dia docs vcxproj-add`; no output-path overrides |
| PD-009 | Output location | Evidence under `Cluiche/out/` (`Cluiche/out/CluicheEditorFactory/` when run by the factory) |
| PD-015 | Tool tiers | Editor channel only; no live-game authoring. Journeys target the Editor; live-game boundary tests belong to Inspector work |
| AED-007 | Editor tier model (CluicheEditor) | The gateway exposes editor actions, not game-content writes from the Inspector |
| FAC-007 | Automated real-editor quality | The minimum journey rule (EVR-003) |
| DiaAutomation SD-AUT-001/004/007 | Service wired by an application module; connection loss primary, heartbeat backup; automation commands reset the heartbeat | EAU-006 and the runner's keep-alive |
| CLAUDE.md escalation rule | New Dia/Draoi headers need sign-off | EAU-003 |

## Open Design Questions

1. ~~**Gateway threading.**~~ Resolved 2026-12-13 from the code: EAU-004.
2. ~~**Port scheme.**~~ Resolved 2026-12-13: EAU-005.
3. ~~**Release builds.**~~ Resolved: the flags exist in every configuration, gated by `--automation` (Feature 2).
4. ~~**Patch maintenance.**~~ Gone: no Playwright, no patch (EVR-004).
5. **Selector coverage.** There are 422 `data-testid` today (corrected from 26), unevenly spread. Feature 3 ODQ 1 proposes a lint for new plug-ins, with old ones retrofitted when touched.
6. ~~**Screenshot baselines.**~~ Gone: screenshots are evidence only (EVR-002).
7. **Python test runner in `dia`.** There is no `dia` command for plain Python tests: the DiaChat confirmation tests (`Cluiche/CluicheEditor/tests/test_dia_chat_confirm.py`, from Command Effect Tags) run only by hand with `python -I -m pytest Cluiche/CluicheEditor/tests`. Decide whether the journey runner's pytest harness (`dia test e2e`) should also run such plain pytest folders, or whether a separate `dia test python` is needed. Raised 2026-12-14 by the user; to be judged when Feature 4 is specced in detail.

## Status

`Approved` (2026-12-05, user). Created for CluicheEditorFactory; amended 2026-12-05 (user) to absorb the journey runner, format, scenario library and evidence from the former EditorVerification system. Amended 2026-12-13 (user): the code survey replaced the spike; the decisions above were added (EAU-004/005/006, EVR-004/005, EVR-001 superseded, EVR-002 narrowed); the five feature specs were written and Approved (user).
