# Feature Spec: Blackboard Inspector Data on SimPU

**Parent:** @docs/specs/applications/dia/systems/diainspectordatacontract/diainspectordatacontract.md
**Status:** Approved (2026-12-16, user; sign-off given for `BlackboardInspectorModule` and its manifest entries; ODQ 2: register other boards when their F7 journeys come)
**Depends on:** Feature 2, @docs/specs/applications/dia/systems/diainspectordatacontract/inspector-publish-channel.md

## Summary

After this feature, the blackboard registry lives on SimPU, next to the boards. A game module registers its boards there, and the Blackboard inspector shows them live. Arena is the first stage to register a board, and a live journey proves the inspector shows its keys.

## Problem

`DebugServerHostModule` (MainPU) owns `mBlackboardRegistry` and polls it with `BlackboardInspectorSource` on Main. Boards live on SimPU (Arena, BehaviourTree, DebugGallery are all `PUAffinity::kSim`). Registering a board there would be a raw cross-PU read, so no game does, and the inspector is empty everywhere.

## Design

- New SimPU module `BlackboardInspectorModule` in `Cluiche/CluicheGameBaseline/Modules/`, shaped like `EconomyInspectorModule`. It owns the `Dia::Blackboard::BlackboardRegistry`, runs `BlackboardInspectorSource` on SimPU, and publishes `blackboard.state` (`kLatest`) through the Feature 2 stream sink.
- Game modules reach it with a `ModuleRef<BlackboardInspectorModule>` (no singleton) and call `GetRegistry().Register(...)` in `DoStart` and `Unregister(...)` in `DoStop`.
- The host drops `mBlackboardRegistry`, `GetBlackboardRegistry()` and its `DiaBlackboard` include.
- The module is added to the baseline app manifests that host inspectors (`cluiche_main.diaapp` and CoW's equivalent), on the Sim PU.
- `ArenaTestStageModule` registers its board (keys `wave_num`, `total_kills`, `wave1_cleared`, `wave2_cleared`, `powerup_collected`). This is CluicheTest wiring.
- Live journey `Cluiche/Tests/E2E/scenarios/cluicheeditor/blackboardinspector/test_live_blackboard.py`, using the F6 fixture with `game="cluichetest/ArenaTestStage"`: `blackboard_inspector.get_state` reports a board containing the Arena keys.

## Acceptance Criteria

| # | Criterion |
|---|-----------|
| AC1 | `BlackboardInspectorModule` runs on SimPU; a board registered by a Sim module appears in `blackboard.state` with its slots (GoogleTest with a fake sink) |
| AC2 | Unregistering a board removes it from the next `blackboard.state` |
| AC3 | `DebugServerHostModule` no longer includes `DiaBlackboard` or owns a registry; `dia check deps` and `dia check arch` are clean |
| AC4 | Arena registers and unregisters its board with the stage lifecycle |
| AC5 | The Blackboard live journey passes under `dia test e2e --suite cluicheeditor/default`, three runs in a row |
| AC6 | No Main code reads the registry or any board (only the stream crosses) |

## Binding Decisions

| Decision | How this feature complies |
|----------|---------------------------|
| IDC-001 / IDC-004 | Registry and source on SimPU; data crosses by stream only |
| IDC-003 | Host loses its blackboard code |
| No singletons without sign-off | Access by `ModuleRef` |
| Layer rule | Generic module in the baseline; Arena's registration in CluicheTest |

**Sign-off needed at approval:** new `CluicheGameBaseline` module `BlackboardInspectorModule` (header and cpp) and its manifest entries.

## Open Design Questions

1. **Arena's lifetime under the journey.** Arena hit its frame budget and returned to Boot in the F6 spike. The journey needs Arena to stay current long enough. Options: an automation preset with no budget, or check the current stage before asserting. Decide in Task 1.
2. **Other boards.** BehaviourTree and DebugGallery also hold boards. Register them now (one line each) or when their journeys come (F7)? Recommendation: when their journeys come.
