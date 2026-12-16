# Feature Spec: Migrate Economy, Entity and AI Inspector Data

**Parent:** @docs/specs/applications/dia/systems/diainspectordatacontract/diainspectordatacontract.md
**Status:** Approved (2026-12-16, user)
**Depends on:** Feature 2, @docs/specs/applications/dia/systems/diainspectordatacontract/inspector-publish-channel.md

## Summary

After this feature, no SimPU module holds a `DebugServer*`. Economy, Entity and AI publish only through the inspector stream, with the right retention per topic. The AI inspector receives data for the first time, because its topic names finally match what the game sends.

## Problem

- `EconomyInspectorModule` (SimPU) takes a raw `DebugServer*` from the `DebugServerService` ServiceStream and ticks four sources against it (IDC-001 violation).
- Entity and AI push through the stream after Feature 2, but all as `kLatest` with no per-topic review.
- **AI topic mismatch:** `AIInspectorModule` publishes `ai.budget`, `ai.utility`, `ai.rules` and `ai.htn`; `DiaAIInspectorPlugin` subscribes to `ai_budget.state`, `utility_ai.state`, `rules.state` and `htn.state`. The AI inspector never receives anything.

## Design

- **Economy:** sources activate with the Feature 2 stream sink. Strategies map as in Feature 2 (schema, instances and modifiers `kLatest`; events `kOrdered`). The module no longer reads `DebugServerService`.
- **Entity:** `entity.inspect` (the currently inspected entity) stays `kLatest` on the stream (user decision 2026-12-15). `entity.inspect_request` and the other Sim-hosted queries are unchanged.
- **AI:** Task 1 compares the game payloads with what the inspector UI expects. One side is renamed so that publisher and subscriber names match, and payload shapes are fixed where they differ. All four AI topics are `kLatest` state.
- **`DebugServerService`:** remove the `DebugServer*` service stream if Economy was its last SimPU reader. Otherwise keep it Main-only and say why in the host header.
- A `dia docs precommit` forbidden-pattern rule: no `DebugServer*` in SimPU modules under `Cluiche/CluicheGameBaseline/Modules/`.
- AI live check: an F6 journey with `game="cluichetest/AIDecisionTestStage"` shows that `ai_inspector.get_state` has count ≥ 1 on each AI topic.

## Acceptance Criteria

| # | Criterion |
|---|-----------|
| AC1 | `EconomyInspectorModule` has no `DebugServer*`; its four topics arrive in the editor with the stated modes (GoogleTest with a fake sink, plus `economy_inspector.get_state` in a live run when a stage with economy content exists, else unit only) |
| AC2 | `entity.inspect` is retained: a subscriber that connects after a push sees the last inspected entity |
| AC3 | AI publisher and subscriber topic names match; the AI live journey passes and each AI topic has count ≥ 1 |
| AC4 | The precommit rule fails on a `DebugServer*` in a SimPU baseline module and passes on the tree |
| AC5 | Existing Economy, Entity and AI GoogleTests pass, updated where the publish path changed |

## Binding Decisions

| Decision | How this feature complies |
|----------|---------------------------|
| IDC-001 | No SimPU module holds a `DebugServer*`; enforced by precommit |
| IDC-002 | Modes chosen per topic: state `kLatest`, events `kOrdered` |
| IDC-005 | Live checks use the base-class `<prefix>.get_state` |

## Open Design Questions

1. **Which side renames for AI?** Renaming the game side keeps the editor unchanged; renaming the editor side keeps any other game publishers unchanged. Task 1 checks for other publishers or subscribers of these names before choosing.
2. **Economy live proof.** No CluicheTest stage may host economy content. If none does, Economy stays unit-tested here and its live journey moves to F7.
