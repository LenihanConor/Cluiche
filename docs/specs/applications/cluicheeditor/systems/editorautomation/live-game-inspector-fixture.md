# Feature Spec: Live-Game Inspector Fixture

**Parent:** @docs/specs/applications/cluicheeditor/systems/editorautomation/editorautomation.md
**Status:** Done (2026-12-15, user; re-approved after the Task 1 spike rework)
**Depends on:** DiaInspectorDataContract Feature 1, @docs/specs/applications/dia/systems/diainspectordatacontract/editor-topic-retention.md (native `<plugin>.get_state` for inspectors)
**Research:** @docs/research/inspector-data-contract/summary.md

## Summary

After this feature, an inspector journey can ask for a running game. The fixture starts the game the journey names, connects the editor to it with no UI clicks, and returns only when the connection is proven. The inspector then shows real live data instead of an empty panel. The ApplicationFlow inspector is the first journey to use it, because its data is published by every game.

## Problem

Inspector plug-ins (Entity, Perf, Blackboard, Economy, AI and others) only show data when the editor is connected to a running game. Feature 4's journey runner starts only the editor, so inspector journeys can test only empty panels.

## Design

### Fixture shape

A new `Cluiche/Tests/E2E/editor_live_game.py` provides a fixture that a journey declares as `game="<app>/<stage>"`, for example `cluichetest/ArenaTestStage`. Each journey names its own game: an inspector that needs CoW data declares CoW, and one that needs engine data declares CluicheTest. The fixture does not pick a default.

It runs in this order, reusing `EditorProcess` (`editor_process.py`) and the harness's game launch path:

1. **Pre-check:** port 9002 is free, else fail at once as a fixture error naming the port.
2. **Start the game:** `dia launch <app> --stage <stage> --automation`, with `DIA_SESSION_LOCK_HELD=1` in its environment so the editor's `dia launch` is not blocked by the session lock.
3. **Game ready:** a `DiaClient` connects to `ws://localhost:9002` (bounded). The game prints no `DIA_READY` line.
4. **Start the editor** under `--automation` as today, with the same environment flag.
5. **Connect:** read `game_connection.get_state`. The editor auto-connects to `ws://localhost:9002` at load, so only call `game_connection.connect {"url": "ws://localhost:9002"}` when the state is `disconnected`.
6. **Connected:** poll `game_connection.get_state` until `connected` is true (bounded, default 30 s); on timeout report `lastError`.
7. Hand control to the journey.

Teardown stops the editor, then the game, then verifies both process trees are gone, on pass or fail.

### Port

The game's debug port is fixed at 9002 (`DebugServerHostModule` config in the game's `.diaapp`), and `dia launch` has no override. Live-game journeys therefore run one at a time, never in parallel, and the pre-check turns a port clash into a clear fixture error (user decision 2026-12-15). The editor keeps its free gateway and DevTools ports (EAU-005).

### Waits and failure attribution

There are no fixed sleeps (EVR-002). Every wait polls a native signal with a bounded timeout. A timeout reports the step that stalled: `port`, `game_start`, `game_ready`, `editor_start`, `connect` or `connected`. A fixture failure is reported as a fixture failure, never as a plug-in failure. The Feature 5 retry rule applies to fixture-stage failures only.

Data readiness is the journey's job: it polls the inspector's `get_state` until the topics it needs are non-empty. Because the server replays the latest state topics on subscribe (IDC-002), this does not depend on whether the editor connected before or after the game published.

### Evidence

The Feature 5 evidence report records the game, stage, port and time to connected. Both processes' logs are scanned for errors.

### First journey

`Cluiche/Tests/E2E/scenarios/cluicheeditor/applicationflowinspector/test_live_applicationflow.py` uses the fixture and the Feature 5 `load_and_register` check. It then asserts that `<applicationflowinspector prefix>.get_state` returns non-empty `app.modules` and `app.streams` topics, and that `app.modules` names at least one module of the declared stage (`DummyLevelModule` on `cluichetest/DummyStage`). `app.state` is asserted once DiaInspectorDataContract Feature 2 publishes it. It is added to `plans/cluicheeditor/default.json`.

The Blackboard live journey moves to DiaInspectorDataContract Feature 3, because no game publishes blackboard data until then.

## Acceptance Criteria

| # | Criterion |
|---|-----------|
| AC1 | A journey declares `game=<app>/<stage>`. The fixture starts that game and tears down the game and editor, with their process trees, on pass or fail |
| AC2 | The editor connects with no UI clicks. The fixture returns only once `game_connection.get_state` reports connected, or fails with a message naming the stalled step |
| AC3 | No fixed sleeps in the fixture. Every wait is a bounded poll on a native signal |
| AC4 | The ApplicationFlow inspector journey passes under `dia test e2e --suite cluicheeditor/default`. Its `get_state` returns non-empty `app.modules` and `app.streams` from the declared stage. The `app.state` assertion is added by DiaInspectorDataContract Feature 2 (AC6), which adds the game-side source |
| AC5 | Both processes' logs are scanned for errors. Evidence records game, stage, port and time to connected |
| AC6 | Port 9002 in use, a game that fails to start, or a connection that never forms is reported as a fixture failure, not a plug-in failure |
| AC7 | Harness unit tests (Python, no editor) cover step ordering, the auto-connect branch, the failure attribution and the teardown on error, using fakes for the processes |
| AC8 | The live journey passes three runs in a row |

## Binding Decisions

| Decision | How this feature complies |
|----------|---------------------------|
| EAU-002 / EAU-005 | The editor uses free localhost ports read from `DIA_READY`. The game's port is fixed (see Port); journeys using it are serialised |
| EVR-002 | Pass/fail is native state only, with bounded waits; no pixel checks |
| EVR-003 | The journey loads the inspector through the UI and checks native state |
| EVR-005 | The journey is an ordinary pytest test with the `journey` marker |
| EAU-003 | Python-only, under `Cluiche/Tests/E2E`. Native inspector state comes from DiaInspectorDataContract Feature 1 |

## Resolved Design Decisions

- **Blackboard prover replaced by ApplicationFlow (2026-12-15, user).** The Task 1 spike found no stage registers a blackboard with the debug host, the host-owned registry is on MainPU while boards are on SimPU, and no inspector keeps native state. Fixing that is the DiaInspectorDataContract system, not this fixture.
- **Fixed game port, serialised journeys (2026-12-15, user).** The game has no port override; adding one is deferred.
- **Game readiness is a WebSocket accept, not `DIA_READY`.** Only the editor writes `DIA_READY`.

- **AC4 narrowed to `app.modules` and `app.streams` (2026-12-15, user).** No game publishes `app.state`; DiaInspectorDataContract Feature 2 adds the source and the assertion.
- **`game_connection.get_state` reports `state`, not a `connected` flag.** The spike misread the reply; the fixture compares `state == "connected"`.

## Open Design Questions

1. **Stage lifetime.** Resolved for the first journey by `DummyStage`, which has no frame budget. Stages with budgets (Arena) need a check that the stage is still current; see DiaInspectorDataContract Feature 3 ODQ 1.
