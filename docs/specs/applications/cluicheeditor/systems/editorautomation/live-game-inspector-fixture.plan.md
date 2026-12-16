**Spec:** @docs/specs/applications/cluicheeditor/systems/editorautomation/live-game-inspector-fixture.md
**Status:** In Progress (paused: spec reworked, waits on DiaInspectorDataContract F1 and re-approval)

## Implementation Patterns

- Python only, under `Cluiche/Tests/E2E`. New module `editor_live_game.py` beside `editor_process.py` / `editor_checks.py`.
- Reuse `EditorProcess` (`editor_process.py`, `extra_env` for `DIA_SESSION_LOCK_HELD`), the game launch in `plugin.py` `app_launcher` (add an `env` pass-through), `DiaClient.connect` for game readiness, `wait_native` / `check` / `step` / `fail` (`editor_checks.py`), Feature 5 evidence (`editor_evidence.py`).
- `game_connection.connect` takes `{"url": "ws://localhost:9002"}`; `game_connection.get_state` returns `{connected, state, url, lastError}`. Check whether the gateway wraps replies under `data` before polling.
- Waits are bounded polls on native signals only (EVR-002). No `time.sleep` for synchronisation.
- Fixture failures are a distinct exception type carrying the stalled step (`port`, `game_start`, `game_ready`, `editor_start`, `connect`, `connected`).
- Journeys are plain pytest tests with the `journey` marker (EVR-005).

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Spike (read-only, no commits): answer ODQ 1-3 | Findings report | Done | sonnet | Findings in @docs/research/inspector-data-contract/summary.md; spec reworked (prover → ApplicationFlow, fixed port 9002, session-lock env, auto-connect) |
| 2 | `editor_live_game.py` fixture: port pre-check, start game, game ready, start editor, auto-connect branch, poll connected, teardown, fixture-failure attribution, evidence fields | RED-GREEN: Python unit tests with fake processes (AC1-3, 5-7) | Done | sonnet | Can start before DiaInspectorDataContract F1 lands; 77 harness tests pass (25 new); RED shown for plugin/evidence wiring only; real dia launch path unproven until task 3 |
| 3 | ApplicationFlow inspector journey `scenarios/cluicheeditor/applicationflowinspector/test_live_applicationflow.py` + `plans/cluicheeditor/default.json` entry | Real run: `dia test e2e --suite cluicheeditor/default` (AC4) | Done | sonnet | Needs DiaInspectorDataContract F1 (native get_state); Suite 5/5; DummyStage; connected in 7.4 s; fixture fix: get_state has state, not connected bool. AC4 partial: game never publishes app.state, so journey asserts app.modules + app.streams (raised to user) |
| 4 | Close-out: three runs in a row (AC8), coverage check, spec/plan Done | `dia test e2e` x3, harness pytest | Done | sonnet | 3 runs in a row 5/5 (47 s, 53 s, 109 s); 82 harness tests pass; no leftover processes. Spec Done held: AC4 app.state decision pending |
