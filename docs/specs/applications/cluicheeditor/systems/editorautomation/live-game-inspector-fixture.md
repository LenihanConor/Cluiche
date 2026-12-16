# Feature Spec: Live-Game Inspector Fixture

**Parent:** @docs/specs/applications/cluicheeditor/systems/editorautomation/editorautomation.md
**Status:** Approved (2026-12-15, user)

## Summary

After this feature, an inspector journey can ask for a running game. The fixture starts the game the journey names, connects the editor to it with no UI clicks, and returns only when the connection is proven. The inspector then shows real live data instead of an empty panel. The Blackboard inspector is the first journey to use it.

## Problem

Inspector plug-ins (Entity, Perf, Blackboard, Economy, AI and others) only show data when the editor is connected to a running game. Feature 4's journey runner starts only the editor, so inspector journeys can test only empty panels.

## Design

### Fixture shape

A new `Cluiche/Tests/E2E/editor_live_game.py` provides a fixture that a journey declares as `game="<app>/<stage>"`, for example `cluichetest/<StageName>`. Each journey names its own game: an inspector that needs CoW data declares CoW, and one that needs engine data declares CluicheTest. The fixture does not pick a default.

It runs in this order, reusing `EditorProcess` (`editor_process.py`) and the existing game launch path in the harness:

1. Start the game through `dia launch` on a free port (EAU-005) and wait for its `DIA_READY` line.
2. Start the editor under `--automation` as today.
3. Through the gateway, call `game_connection.connect` with the game's port.
4. Poll `game_connection.get_state` until it reports connected. The poll is bounded (default 30 s, as in the `reconnect` check).
5. Hand control to the journey.

Teardown stops the editor, then the game, then verifies both process trees are gone, on pass or fail.

### Waits and failure attribution

There are no fixed sleeps (EVR-002). Every wait polls a native signal with a bounded timeout. A timeout reports the step that stalled: `game_start`, `editor_start`, `connect` or `connected`. A fixture failure is reported as a fixture failure, never as a plug-in failure. The Feature 5 retry rule applies to fixture-stage failures only.

### Evidence

The Feature 5 evidence report records the game, stage, port and time to connected. Both processes' logs are scanned for errors.

### First journey

`Cluiche/Tests/E2E/scenarios/cluicheeditor/blackboardinspector/test_live_blackboard.py` uses the fixture and the Feature 5 `load_and_register` check. It then asserts that `blackboardinspector.get_state` returns the stage's known, non-empty blackboard data. It is added to `plans/cluicheeditor/default.json`.

## Acceptance Criteria

| # | Criterion |
|---|-----------|
| AC1 | A journey declares `game=<app>/<stage>`. The fixture starts that game on a free port and tears down the game and editor, with their process trees, on pass or fail |
| AC2 | The editor connects with no UI clicks. The fixture returns only once `game_connection.get_state` reports connected, or fails with a message naming the stalled step |
| AC3 | No fixed sleeps in the fixture. Every wait is a bounded poll on a native signal |
| AC4 | The Blackboard inspector journey passes under `dia test e2e --suite cluicheeditor/default`. Its `get_state` returns known non-empty data from the stage |
| AC5 | Both processes' logs are scanned for errors. Evidence records game, stage, port and time to connected |
| AC6 | A game that fails to start, or a connection that never forms, is reported as a fixture failure, not a plug-in failure |
| AC7 | Harness unit tests (Python, no editor) cover step ordering, the failure attribution and the teardown on error, using fakes for the processes |

## Binding Decisions

| Decision | How this feature complies |
|----------|---------------------------|
| EAU-002 / EAU-005 | The game and editor use free localhost ports, read back from `DIA_READY` |
| EVR-002 | Pass/fail is native state only, with bounded waits; no pixel checks |
| EVR-003 | The Blackboard journey checks native state through a UI-loaded plug-in |
| EVR-005 | The journey is an ordinary pytest test with the `journey` marker |
| EAU-003 | Python-only, under `Cluiche/Tests/E2E`; no new Dia or Draoi headers |

## Open Design Questions

1. **Can the editor connect before the game stage is fully ready?** `DIA_READY` says the game process is up, not that the stage has built its data. If the Blackboard data is created after the first frames, the journey's non-empty check needs its own bounded poll. Decide during implementation whether the stage should publish a readiness signal.
2. **Does `game_connection.connect` work under `--automation`?** It is a native editor action, so it should. The first task should confirm this against the real editor. If it needs the UI or a native change, stop and raise it under EAU-003.
3. **Which stage feeds the Blackboard inspector?** CluicheTest has no dedicated blackboard stage. Stages that use blackboards today are AIDecision, BehaviourTree and DebugGallery. Task 1 picks one; if none gives stable keys, a small blackboard stage is a new CluicheTest change and is raised before it is built. The journey asserts known key names, and values only when the stage is deterministic.
