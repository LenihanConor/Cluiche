**Spec:** @docs/specs/applications/dia/systems/diainspectordatacontract/blackboard-on-simpu.md
**Status:** In Progress

The spec has no task list; tasks are derived from its Design and acceptance criteria. Order matters: 1 → 2 → 3 → 4 (each touches code the next reads).

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | New SimPU `BlackboardInspectorModule` (header, cpp, vcxproj + filters, tests vcxproj): owns `BlackboardRegistry`, runs `BlackboardInspectorSource` with an `InspectorPublishStreamSink` on the `InspectorPublish` writer, `GetRegistry()`, source ticked in `DoUpdate` | RED-GREEN: AC1, AC2 (fake-sink GoogleTest: board registered → in `blackboard.state` with slots; unregister → gone) | Done | sonnet | 6 tests (RED: LNK2019 before module; GREEN 28 pass in `*Blackboard*`). Source ticked with constant (1,1) counts because the base returns early on 0 connections |
| 2 | Host cleanup and manifests: drop `mBlackboardRegistry`, `GetBlackboardRegistry()` and `DiaBlackboard` include from `DebugServerHostModule.h`; stop registering the blackboard source in `InspectorSourcesModule` (and its stop-time topic list); add `BlackboardInspectorModule` (stage `all`, channel `InspectorPublish` writes) to `cluiche_main.diaapp` and `cow_main.diaapp` | AC3: `dia check deps`, `dia check arch`, build; `--layer cluiche` filter `*Inspector*` | Done | sonnet | deps/arch clean; 83 `*Inspector*` tests pass; manifests validate (also fixed missing `channels` on InspectorSourcesModule from F2) |
| 3 | Arena wiring (CluicheTest): `ModuleRef<BlackboardInspectorModule>`; register `mGlobalBlackboard` in `DoStart`, unregister in `DoStop`; add the dependency to Arena's stage manifest; ODQ 1 (keep Arena current) decided here | AC4: build + live check in task 4 | Pending | sonnet | |
| 4 | Live journey `blackboardinspector/test_live_blackboard.py` on the F6 fixture (`game="cluichetest/ArenaTestStage"`): `blackboard_inspector.get_state` has a board with the Arena keys | AC5, AC6: `dia test e2e --suite cluicheeditor/default`, 3 runs in a row | Pending | sonnet | |
