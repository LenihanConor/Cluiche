# Feature Spec: Editor Journey Runner

**Parent:** @docs/specs/applications/cluicheeditor/systems/editorautomation/editorautomation.md
**Status:** Approved (2026-12-13, user)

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
   - picks two free localhost ports and a cache folder under `Cluiche/out/e2e_reports/editor/<run-id>/`;
   - runs `dia launch cluicheeditor --automation --gateway-port --devtools-port --cef-cache [--project <fixture>]`;
   - reads stdout until `DIA_READY` (60 s limit). If the process exits or prints `DIA_FAILED` first, the result is `inconclusive` with the editor output attached (Feature 5).
2. **`editor_client`**: a `DiaClient` on the gateway port. A background keep-alive sends `dia.automation.list_checkpoints` every 10 s so the editor's heartbeat (Feature 1) does not trip during UI-only stretches.
3. **`editor_ui`**: a DevTools session to the editor's main page, found through `http://127.0.0.1:<devtools>/json`.
4. **Teardown**: `dia.app.quit` over the gateway, then a 10 s wait, then a process-**tree** kill (`taskkill /PID <dia-pid> /T /F`). The game `app_launcher` gets the same tree kill, fixing the same leak there.

### DevTools helper (`Cluiche/Tests/E2E/editor_ui.py`)

A small sync API that uses only the standard DevTools domains CEF supports (Page, Runtime, DOM, Input). It needs no `Browser.*` domain and no patch.

| Call | Does |
|---|---|
| `ui.plugin(plugin_id)` | Returns a handle scoped to that plug-in's iframe. All lookups go through a handle, so tests never search the whole shell by accident |
| `h.wait_for(testid, timeout=10)` | Waits until the element exists and is visible |
| `h.click(testid)` | Waits, scrolls into view, then sends a real mouse press and release at the element's centre (`Input.dispatchMouseEvent`, iframe offset applied) |
| `h.fill(testid, text)` | Waits, focuses, selects all, inserts text (`Input.insertText`) |
| `h.text(testid)` / `h.attr(testid, name)` / `h.count(testid_prefix)` | Reads DOM state |
| `h.wait_until(fn, timeout=10)` | Polls a condition every 50 ms |
| `ui.screenshot(path)` | `Page.captureScreenshot`, for evidence only |

### Reliability rules (enforced by the helper, not left to authors)

- **No sleeps.** Every wait is a polled condition with a limit, and the timeout error names the test ID and dumps the plug-in's DOM. The precommit test-hygiene check also flags `time.sleep` in `scenarios/cluicheeditor/`.
- **Elements only by `data-testid`**, never by CSS class, text or position.
- **Native checks wait the same way.** `wait_native(client, command, predicate, timeout=10)` repeats the query until it matches, because an action triggered from the UI completes on a later editor frame.
- **Clean start for every journey file**: a fresh editor and a fresh cache, with no saved state read (Feature 2 isolation).
- **Real input, not shortcuts.** Clicks go through input events, so a hidden or covered button fails the test the way it would fail a user. Calling a backend action directly does not count as an interaction step (EVR-003).

### Task 0: proof before anything else

Against a running Release editor started by `dia launch cluicheeditor --automation`:

1. connect to the page;
2. find the Plugin Browser iframe;
3. click a `data-testid` with real input;
4. read the resulting text;
5. take a screenshot.

If any step fails (for example, iframes turn out to be separate processes that need `Target.attachToTarget`), the helper design is amended in this spec before Task 1.

### First journey

`scenarios/cluicheeditor/pluginbrowser/test_load_plugin.py`:

1. open the Plugin Browser;
2. click Load on a plug-in;
3. wait for its panel in the UI;
4. check through `editor_client` that `plugin_browser.get_available` reports it loaded and its actions answer;
5. unload it through the UI;
6. check that its actions answer "unknown name".

This also covers Feature 1's load and unload fixes end to end.

## Acceptance Criteria

| # | Criterion |
|---|-----------|
| AC1 | Task 0 proof passes in Release, recorded in the plan notes |
| AC2 | `dia test e2e --suite cluicheeditor/default` builds, launches, runs the first journey and passes |
| AC3 | The first journey passes 20 runs in a row with no failure (flake check, run once at close-out) |
| AC4 | No `CluicheEditor.exe` or CEF subprocess survives a suite run, including after a deliberately failing test and after Ctrl+C |
| AC5 | A game suite (`cluichetest/default`) and an editor suite can run back to back with no port or process clash |
| AC6 | A missing `data-testid` fails within the timeout with a message naming the ID and the plug-in, plus a DOM dump |
| AC7 | The editor crashing mid-journey ends the test as `inconclusive` with the editor output attached, not as a hang |
| AC8 | `pyproject.toml` dependencies are unchanged (websockets, pytest, click) |
| AC9 | Helper unit tests run against a stub DevTools server (no editor needed) |

## Binding Decisions

| Decision | How this feature complies |
|----------|---------------------------|
| EVR-004 (supersedes EVR-001) DevTools helper on existing `websockets` | No Playwright, no patch, no new dependency |
| EVR-002 deterministic gates | Native-state and DOM checks with limits; screenshots are evidence only |
| EVR-003 UI path plus native check | Clicks use real input; the first journey checks native state |
| EAU-005 port scheme | Fixtures pick free ports and read them back from `DIA_READY` |
| CLAUDE.md: always through `dia launch` | The exe is never started directly |

## Open Design Questions

1. **Editor per journey file or per suite?** A fresh editor per file is the most reliable, but costs an editor start-up each time. Recommendation: per file. Revisit only if suites get slow.
2. **Background DevTools events.** The helper polls, which is simple and robust, instead of following DOM events. If polling ever proves too slow for large plug-ins, event-driven waits can be added behind the same API.
