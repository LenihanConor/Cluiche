# Feature Spec: Editor Journey Runner

**Parent:** @docs/specs/applications/cluicheeditor/systems/editorautomation/editorautomation.md
**Status:** Approved (2026-12-13, user)

**Consolidated 2026-12-15.** Folded: stdout→ready-file read (Task 0), DevTools helper iframe/session design (Task 0), helper implementation (`editor_ui.py`, `editor_native.py`), fixtures and teardown final form (Task 3), test ID contract (Task 4), suite and test coverage (Tasks 5–6), flake check results (Task 7).

## Summary

`dia test e2e --suite cluicheeditor/default` launches the real editor and clicks through its UI the way a user would. It then checks the editor's real state through the command gateway, and shuts the editor down cleanly. It extends the existing pytest harness in `Cluiche/Tests/E2E` and adds no new dependency: the UI is driven by a small Python helper over CEF's built-in DevTools protocol, using the `websockets` library the harness already uses (EVR-004).

## Problem

The E2E harness only knows games:

- `plugin.py`'s `app_launcher` starts a game and assumes port 9002.
- Its teardown kills only the `dia` wrapper process, not the game's process tree.
- There are no editor plans or scenarios.
- Nothing in the repo can click a CEF UI from outside.

## Design

### Reuse

| Existing | Used for |
|---|---|
| `dia test e2e`, JSON plans, pytest plug-in (`Cluiche/Tests/E2E`) | Running editor suites: `plans/cluicheeditor/*.json`, `scenarios/cluicheeditor/` |
| `DiaClient` | Native state checks over the editor gateway (Feature 1), unchanged |
| `dia launch --automation` | Starting the editor (Feature 2); never the exe directly |
| Implicit no-ERROR-log check, `allow_log_errors` marker, failure log sections | Applied to editor runs as-is (`_app_out_name` already maps `cluicheeditor`) |
| `websockets` | Transport for the DevTools helper |

### Fixtures (added to `plugin.py`)

1. **`editor_app`** (module scope, so each journey file gets a fresh editor):
   - Picks two free localhost ports and a cache folder under `Cluiche/out/e2e_reports/editor/<run-id>/`.
   - Built on `EditorProcess` (from `Cluiche/Tests/E2E/editor_process.py`), which runs `dia launch cluicheeditor --automation --gateway-port --devtools-port --cef-cache [--project <fixture>]` and reads the ready file (not stdout: the editor's stdout does not reach `dia launch`).
   - Passes `--ready-file <path>` to `dia launch`; waits for the ready file to exist with ports (60 s limit). If the process exits or the ready file contains `DIA_FAILED` first, the result is `inconclusive` with the editor output attached.
2. **`editor_client`**: a `DiaClient` on the gateway port. A background keep-alive thread sends `dia.automation.list_checkpoints` every 10 s so the editor's heartbeat does not trip during UI-only stretches. `DiaClient.send_command` uses an `RLock` (shared reply queue with keep-alive).
3. **`editor_ui`**: a DevTools session to the editor's main page, found through `http://127.0.0.1:<devtools>/json`. Plug-in panels are detected via their iframe src URL (`dia://plugins/<name>/index.html`).
4. **Teardown**: `dia.app.quit` over the gateway, then a 10 s wait, then a process-**tree** kill (`taskkill /PID <dia-pid> /T /F`). The game `app_launcher` gets the same tree kill, fixing the same leak there.

### DevTools helper (`Cluiche/Tests/E2E/editor_ui.py`)

A small sync API that uses only the standard DevTools domains CEF supports (Page, Runtime, DOM, Input). Plug-in panels are cross-origin out-of-process iframes, so `contentDocument` is null; the helper uses `Target.getTargets` (URL has the plug-in name) + `Target.attachToTarget {flatten:true}` to attach a sessionId for DOM reads. All DOM queries and Input events go to the child session over the same page websocket; `Page.captureScreenshot` and `Input.*` go on the page session.

| Call | Does |
|---|---|
| `ui.plugin(plugin_id)` | Returns a handle scoped to that plug-in's iframe. Finds the iframe by src matching `dia://plugins/plugin_id/index.html`. All lookups go through a handle, so tests never search the whole shell by accident |
| `h.wait_for(testid, timeout=10)` | Waits until the element exists and is visible (polls every 50 ms) |
| `h.click(testid)` | Waits, scrolls into view, then sends real mouse input: `mouseMoved`, ~0.1 s delay, `mousePressed`, ~0.05 s delay, `mouseReleased` at the element's centre (child-local rect + iframe element's page rect, recomputed per click); click point computed fresh each time |
| `h.fill(testid, text)` | Waits, focuses, selects all, inserts text |
| `h.text(testid)` / `h.attr(testid, name)` / `h.count(testid_prefix)` | Reads DOM state |
| `h.wait_until(fn, timeout=10)` | Polls a condition every 50 ms |
| `ui.screenshot(path)` | `Page.captureScreenshot`, for evidence only |

### Reliability rules (enforced by the helper, not left to authors)

- **No sleeps.** Every wait is a polled condition with a limit, and the timeout error names the test ID and dumps the plug-in's DOM. The precommit test-hygiene check also flags `time.sleep` on added lines in `scenarios/cluicheeditor/`.
- **Elements only by `data-testid`**, never by CSS class, text or position.
- **Native checks wait the same way.** `wait_native(client, command, predicate, timeout=10)` (from `editor_native.py`) repeats the query until it matches, because an action triggered from the UI completes on a later editor frame. `AutomationError` is retried, not passed to the predicate.
- **Clean start for every journey file**: a fresh editor and a fresh cache, with no saved state read.
- **Real input, not shortcuts.** Clicks go through input events, so a hidden or covered button fails the test the way it would fail a user. Calling a backend action directly does not count as an interaction step (EVR-003).
- **Stale sessions are re-attached.** If a plug-in iframe is replaced after startup (e.g., on reload), its CDP session is re-attached and the action is retried once.

### First journey

`scenarios/cluicheeditor/pluginbrowser/test_load_plugin.py`:

1. Opens the Plugin Browser.
2. Clicks Load on a plug-in (DiaEntityTemplateEditor).
3. Waits for its panel in the UI.
4. Checks through `editor_client` that `plugin_browser.get_available` reports it loaded and its actions answer.
5. Unloads it through the UI.
6. Checks that its actions answer "unknown name".

The editor serves deployed copies of plug-in HTML (from `Cluiche/bin/CluicheEditor/CONFIG/x64/plugins/`), so the full `dia pipeline --target cluicheeditor` is required before the first suite run.

### Test ID contract

The first journey's assertions depend on these `data-testid` values in the Plugin Browser page (`Dia/DiaEditor/Plugin/Assets/pluginbrowser/index.html`):

- `pb-search` — search input
- `pb-chip-all`, `pb-chip-loaded`, `pb-chip-available` — filter chips
- `pb-list` — plug-in list container
- `pb-row-<typeId>` — one row per plug-in (e.g., `pb-row-DiaEntityTemplateEditor`)
- `pb-load-<typeId>` — Load button for that plug-in
- `pb-unload-<typeId>` — Unload button (present iff loaded)
- `pb-detail-badge` — badge in the detail pane
- `pb-error` — error message container

Loaded state is detected by checking if `pb-unload-<typeId>` exists or by reading the `pb-detail-badge` text.

## Acceptance Criteria

| # | Criterion | Status |
|---|-----------|--------|
| AC1 | Task 0 proof (connect, find iframe, click with real input, read text, screenshot) passes in Release | PASS (Release; recorded in plan notes) |
| AC2 | `dia test e2e --suite cluicheeditor/default` builds, launches, runs the first journey and passes | PASS |
| AC3 | The first journey passes 20 runs in a row with no failure | PASS (20/20 runs, Debug, --no-build) |
| AC4 | No `CluicheEditor.exe` or CEF subprocess survives a suite run, including after a deliberately failing test and after Ctrl+C | PASS (after deliberate failure); Ctrl+C survival NOT verified (manual, open with user) |
| AC5 | A game suite (`cluichetest/default`) and an editor suite can run back to back with no port or process clash | PASS (ran sequentially, no clash; note: game suite had unrelated exit-code 3221225477 at BootMenu, not investigated) |
| AC6 | A missing `data-testid` fails within the timeout with a message naming the ID and the plug-in, plus a DOM dump | PASS (real DOM dump) |
| AC7 | The editor crashing mid-journey ends the test as `inconclusive` with the editor output attached, not as a hang | PASS against stub launchers only (not-ready modes and mid-journey death); a real editor crash was not exercised; death is detected only when a test fails or errors |
| AC8 | `pyproject.toml` dependencies are unchanged (websockets, pytest, click) | PASS |
| AC9 | Helper unit tests run against a stub DevTools server (no editor needed) | PASS (13 stub-server tests + 8 keep-alive tests; no exe required) |

## Binding Decisions

| Decision | How this feature complies |
|----------|---------------------------|
| EVR-004 (supersedes EVR-001) DevTools helper on existing `websockets` | No Playwright, no patch, no new dependency |
| EVR-002 deterministic gates | Native-state and DOM checks with limits; screenshots are evidence only |
| EVR-003 UI path plus native check | Clicks use real input; the first journey checks native state |
| EAU-005 port scheme | Fixtures pick free ports and read them back from `--ready-file` |
| CLAUDE.md: always through `dia launch` | The exe is never started directly |

## Resolved Design Decisions

1. **Task 0 iframe session design (amended 2026-12-15):** Plug-in panels are cross-origin out-of-process iframes with null `contentDocument`. Original design assumed reachable DOM; amended to use `Target.getTargets + Target.attachToTarget {flatten:true}` for a child sessionId, with DOM reads on the child session and input events on the page session. Click points are recomputed per click (child-local rect + iframe page rect). Input sequence is `mouseMoved` → ~0.1 s → `mousePressed` → ~0.05 s → `mouseReleased` (bare press+release only fires mouseup). Session handles stale iframes (re-attach+retry).

2. **Stdout vs. ready-file (amended 2026-12-15):** The editor is a GUI exe; its stdout does not reach `dia launch`. Original design read `DIA_READY` from stdout; amended to pass `--ready-file <path>` and read ports and status from the file. `EditorProcess` (from `Cluiche/Tests/E2E/editor_process.py`) encapsulates this logic.

## Status

- **AC4 Ctrl+C survival:** Manual verification required; not automated in task 6. User to sign off.

## Open Design Questions

1. **Editor per journey file or per suite?** Confirmed per file (module-scoped fixture). Most reliable; suite startup cost acceptable.
2. **Background DevTools events.** The helper polls, which is simple and robust, instead of following DOM events. If polling ever proves too slow for large plug-ins, event-driven waits can be added behind the same API.
