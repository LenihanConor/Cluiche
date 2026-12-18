**Spec:** @docs/specs/applications/dia/systems/diainspectordatacontract/inspector-publish-channel.md
**Status:** Done

The spec has no task list; tasks are derived from its Design and acceptance criteria. Orchestrator implemented directly (no subagent dispatch) at the user's request to run the feature to the end.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Dia: `IInspectorPublishSink` + `PublishMode`; `Activate(IInspectorPublishSink*)`; bases map strategy to mode; `DebugServer` implements the sink | AC1, AC2: fake-sink tests, `Sink_*` loopback tests | Done | sonnet | 47 Dia tests pass |
| 2 | Baseline: `InspectorPublishEvent`, `InspectorPublishStreamSink`; Entity/AI write it; host drains before `Tick`; `DebugServerPushEvent` and stream removed; 3 manifests updated | AC3, AC7: sink + forward tests | Done | sonnet | |
| 3 | Open host: `RegisterSource`/`UnregisterSource`, cap 32; `InspectorSourcesModule` wires the Main sources | AC4: cap test | Done | sonnet | New module added to cluiche_main + cow_main |
| 4 | `AppStateSource` publishing `app.state` | AC6 unit side | Done | sonnet | Payload: stage, transitioning, shuttingDown |
| 5 | F6 ApplicationFlow journey asserts `app.state`; live run proves AC5 (Entity/AI) and AC6 | E2E | Done | sonnet | F6 journey passes live (app.state); entity.inspect arrives over InspectorPublish live. AIInspectorModule is in no manifest, so AI is covered by unit tests only |
| 6 | Close-out: full suite, observation scan, spec Done | `dia pipeline --target googletest` | Done | sonnet | Dia 15866, Cluiche 1203, Draoi 2265, CoW 5079 pass. deps/arch clean. Observation scan: no High findings (drops and refused registrations already log). Low: no metric for forwarded-publish count or source count. |
