**Spec:** @docs/specs/applications/dia/systems/diainspectordatacontract/editor-topic-retention.md
**Status:** Done

## Implementation Patterns

- All retention lives in `Dia::Editor::LiveConnectionPluginBase` (`Dia/DiaEditor/Plugin/LiveConnectionPluginBase.{h,cpp}`). `RegisterGameTopic` wraps the plug-in callback: store, then forward unchanged.
- Fixed-capacity DiaCore containers, matching the class (`DynamicArrayC`, `kMaxTopics = 16`). Ordered topics keep a ring of the last N (64) payloads.
- The observe action follows the scaffold template (`Dia/DiaCLI/dia_cli/templates/plugin/Plugin.cpp.tmpl`): `EditorActionRegistryService` from `GetServices()`, `EditorActionDescriptor` with `CommandEffect::kObserve`, owner = plug-in, `DeregisterActionsForOwner` on unload.
- Tests extend `Dia/Tests/DiaTests/Integration/TestLiveConnectionPluginBase.cpp` with a fake `GameConnectionManager` (`Subscribe` is virtual).
- Ordered topics today: `app.event` (ApplicationFlow), `economy.events` (Economy), `perf.trip` (Perf). Every other topic is `kLatest`.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Base-class retention (`kLatest` / `kOrdered`, byte cap, clear on disconnect) and auto `<prefix>.get_state` observe action, skip when an action of that name exists | RED-GREEN: GoogleTest with fakes (AC1-5, AC7) | Done | sonnet | RED = compile errors vs original; LiveConnection 34 pass, Editor/Inspector 663 pass; cluicheeditor builds |
| 2 | Pass `kOrdered` for `app.event`, `economy.events`, `perf.trip`; prove all eight inspectors answer `<prefix>.get_state` over the gateway in a real editor | Real editor run over the gateway (AC6) | Done | sonnet | kOrdered on app.event/economy.events/perf.trip; AI, Economy, ScalarField linked into editor (user 2026-12-15); all 8 answer get_state in real editor; AI inspector has no UI (backlog row) |
| 3 | Close-out: scoped Dia + Cluiche googletest, observation scan, spec/plan Done | `dia run googletest --layer dia` and `--layer cluiche` | Done | sonnet | Full pipeline blocked by unrelated CoWTests Hydrology link errors; Dia 15862 + Cluiche 1195 pass; High: warn on over-cap payload (added). Low: no metric for retained bytes |
