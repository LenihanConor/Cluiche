# System Spec: DiaInspectorDataContract

## Parent Application
@docs/specs/applications/dia/dia.md

**Status:** Approved (2026-12-15, user); all five features Done
**Research:** @docs/research/inspector-data-contract/summary.md
**Gameplay Domains:** tools

## Purpose

One contract for how live game data reaches editor inspectors, so that every inspector, in every game, behaves the same way and can be tested natively. Game content publishes from the PU it lives on; only streams cross PUs; the debug host has no per-domain code; the newest state is kept at both ends, so a late subscriber or a test always sees current data; and every live inspector answers a native `<plugin>.get_state`.

## Problem

Live data reaches the eight inspectors over four different paths with different threading and delivery rules (see research). Content inspectors (Blackboard, Economy, Entity, AI) either read SimPU data from MainPU, hold a raw `DebugServer*` on SimPU, or lose data sent before the editor subscribed. The host (`DebugServerHostModule`) has a fixed source list. The editor keeps nothing natively, so no inspector can be checked without reading its UI. A missing data source is invisible: the Blackboard inspector is empty in every game today.

## Responsibilities

- Editor side: retain the latest payload per subscribed topic in `LiveConnectionPluginBase`, and expose it as an auto-registered observe action `<plugin>.get_state`
- Game side: one Sim→Main publish stream carrying `{topic, payload, mode}`; the MainPU host drains it into `DebugServer::PublishTopic` (latest) or `PublishTopicOrdered` (ordered)
- Open publisher registration on the host: no fixed source list, no domain headers in the host
- Content registries (Blackboard first) on the content's PU, inside a SimPU inspector module
- Migrate the existing Sim paths (Economy raw pointer, Entity/AI `DebugServerPush`) onto the contract
- A `debug.topics` query on the game, and an E2E coverage report of inspectors with no publisher

## Non-Responsibilities

- Visual debug domains and the in-game debug panel (covered by DiaDebugDomain and Debug Domain State Snapshots)
- Main-owned application data sources (module state, streams, timing, lifecycle) beyond registering through the open host
- New inspectors or UI changes
- Wire protocol changes (`diadebugprotocol`)

## Decisions

| ID | Decision | Status | Binding |
|----|----------|--------|---------|
| IDC-001 | Game data crosses from SimPU to MainPU only by stream. No SimPU code holds a `DebugServer*` (follows the 2026-10-30 PU-boundary rule) | Accepted | Yes |
| IDC-002 | State topics are retained at both ends: the server replays the latest on subscribe (`PublishTopic`), the editor keeps the latest per topic. Event topics are ordered and keep only the last N in the editor | Accepted | Yes |
| IDC-003 | The debug host has no per-domain code or headers. Domains register publishers; the app wires them | Accepted | Yes |
| IDC-004 | A content registry lives on the PU that owns the content; games register content there, never across a PU | Accepted | Yes |
| IDC-005 | Every `LiveConnectionPluginBase` inspector answers `<plugin>.get_state` natively, from the base class, with no per-inspector code | Accepted | Yes |

## Inherited Binding Decisions

| Decision | How this system complies |
|----------|--------------------------|
| PU boundaries are streams (user rule, 2026-10-30) | IDC-001 |
| Layer boundary (CLAUDE.md) | Generic pieces in Dia (`DiaEditor`, `DiaDebugServer`) and the shared baseline; content registration stays in each game |
| EAU-003 (EditorAutomation) | Feature 1 changes an existing `DiaEditor` class; signed off at this spec's approval |

## Features

| # | Feature | Summary | Spec | Status |
|---|---------|---------|------|--------|
| 1 | Editor topic retention and native state | `LiveConnectionPluginBase` keeps the latest payload per topic (byte cap; last N for ordered topics) and registers `<plugin>.get_state` → `{connected, topics:{t:{count, ageMs, payload}}}`. Unblocks EditorAutomation F6 | [editor-topic-retention.md](editor-topic-retention.md) | Done |
| 2 | Inspector publish channel and open host | One Sim→Main `InspectorPublish` stream `{topic, payload, mode}`; host drains to `PublishTopic`/`PublishTopicOrdered`; publishers register instead of `mSources[5]`; `DebugServerPush` folds into it; sources publish through a sink interface; adds the missing `app.state` source | [inspector-publish-channel.md](inspector-publish-channel.md) | Done |
| 3 | Blackboard on SimPU | SimPU `BlackboardInspectorModule` owns the registry and source; host drops `DiaBlackboard`; Arena registers its board (CluicheTest wiring); Blackboard live journey | [blackboard-on-simpu.md](blackboard-on-simpu.md) | Done |
| 4 | Migrate Economy, Entity and AI | Economy stops holding `DebugServer*`; Entity/AI move from `NotifySubscribers` to the channel with the right mode per topic | [migrate-economy-entity-ai.md](migrate-economy-entity-ai.md) | Done |
| 5 | Topic coverage | Game answers `debug.topics`; inspectors declare their topics; E2E coverage reports inspectors with no publisher per game | [topic-coverage.md](topic-coverage.md) | Done |

**Build order:** 1, then 2, then 3 and 4 (independent), then 5. EditorAutomation F6 starts after 1; F7 after 3–5.

## Resolved Design Decisions

- **One generic stream, not a FrameStream per domain (2026-12-15, user).** Debug Domain State Snapshots used a FrameStream per domain; a per-domain stream would make the host know each domain (IDC-003). `PublishTopic` already coalesces to the latest per topic, which gives snapshot semantics.
- **`entity.inspect` stays a retained push (2026-12-15, user).** It is the currently inspected entity; latest-wins fits. Its request/reply queries are unchanged.
- **`app.state` source added in Feature 2 (2026-12-15, user).** No game published it; EditorAutomation F6 AC4 waits for it.
- **Coverage fails, with a known-gaps file (2026-12-15, user).** Feature 5.

## Open Design Questions

1. **Retention cap.** Feature 1 shipped 256 KB per topic and the last 64 events. Revisit if a domain needs more.

## Findings

- **AI topic mismatch (2026-12-15).** `AIInspectorModule` publishes `ai.budget`, `ai.utility`, `ai.rules` and `ai.htn`; `DiaAIInspectorPlugin` subscribes to `ai_budget.state`, `utility_ai.state`, `rules.state` and `htn.state`. Fixed by Feature 4 (2026-12-16): the game renamed to the plug-in's names.
- **AIInspectorModule is in no manifest (2026-12-15).** No game or stage declares it, so no AI data has ever been published, and the AI path of the publish channel (inspector-publish-channel AC5) has no live check. Fixed by Feature 4 (2026-12-16): declared in the AI decision stage manifest. The live `ai.*` check is deferred: that stage has no AI content, so it sits in Feature 5's gap list.
- **ScalarField inspector has no publisher (2026-12-15).** `DiaScalarFieldInspectorPlugin` subscribes to `scalarfield.state`; nothing in any game publishes it. Owner: Feature 5 lists it in the gaps file; no separate backlog row (decided 2026-12-16): the gap stays in Feature 5's gap list until a publisher is built in the ScalarField test stage.
- **AssetRuntime inspector has no game-side feed (2026-12-15).** It uses commands, not state topics: `asset-runtime-get-all-states` and `asset-runtime-get-stage-deps`, plus the topic `asset_runtime.transitions`. `RegisterAssetRuntimeCommands` (`Dia/DiaAssetRuntime/AssetRuntimeDebugCommands.cpp`) is called only from tests, never from a game, and nothing publishes `asset_runtime.transitions`. The panels are empty in every game. Owner: Feature 5 lists it in the gaps file (its check covers topics, not commands); no separate backlog row (decided 2026-12-16): the gap stays in Feature 5's gap list until the commands are registered in a game and the transitions topic is published.
- **State topics not retained (2026-12-15).** All three source bases publish with `PublishTopicOrdered`. Owner: Feature 2.
- **DiaAIInspector UI built (2026-12-18).** Vite UI with four tabs, deploy rules and an `aiinspector` live journey; `AIDecisionTestStage` hosts two AI actors and AIBudgetModule so all four topics publish.

## Status

Approved (2026-12-15, user), including EAU-003 sign-off for Feature 1. Features 1-5 Done (2026-12-16); Feature 5 carried its AD-001 sign-off for `DebugServer` topic bookkeeping. Remaining: ScalarField and AssetRuntime publishers. Each is listed in `inspector_topic_gaps.json` (or the Feature 5 Initial Known Gaps) and its entry must be removed when fixed.
