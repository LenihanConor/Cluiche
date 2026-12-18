# Research: Inspector Data Contract

**Date:** 2026-12-15. **Trigger:** EditorAutomation Feature 6 spike (live-game inspector fixture) found that no content inspector can be checked natively, and that the obvious fix (register Arena's board with `DebugServerHostModule`) breaks the PU-boundary rule.
**Outcome:** @docs/specs/applications/dia/systems/diainspectordatacontract/diainspectordatacontract.md

## Today

```
GAME                                                        EDITOR (8 inspectors)
SimPU                          MainPU (DebugServerHostModule)
                               A  mSources[5] fixed list ──┐
                                  Module/Stream/Timing/    │
Arena/BT/Gallery boards ✗────►    Lifecycle/Blackboard     │
 (never registered)               (Blackboard reads a      │
                                   Main-owned registry)    │
B Economy module ── raw DebugServer* (service stream) ─────┤
C Entity/AI modules ─ DebugServerPush stream ─► Notify ────┤── ws ─► LiveConnectionPluginBase
D Perf/CellLayers ── PublishTopic (thread-safe, retained) ─┘          └─ payload → UI only
```

Evidence:

- `Cluiche/CluicheGameBaseline/Modules/DebugServerHostModule.h`: `kSourceCount = 5`, `mSources[...]` built in `DoStart`; owns `mBlackboardRegistry` on MainPU and includes `DiaBlackboard`.
- `BlackboardInspectorSource` polls that registry on Main. `GetBlackboardRegistry()` has no non-test callers. Arena, BehaviourTree and DebugGallery stages are `PUAffinity::kSim` and keep their boards locally.
- `EconomyInspectorModule` (Sim) takes a raw `DebugServer*` from the `DebugServerService` ServiceStream and ticks its four sources on SimPU.
- `EntityInspectorModule` and `AIInspectorModule` (Sim) write `DebugServerPushEvent` to the `DebugServerPush` stream; the host calls `NotifySubscribers`: no retention, so data sent before a subscribe is lost.
- `DebugServer::PublishTopic` is thread-safe, keeps the newest payload per topic and replays it after a subscribe ack. `PublishTopicOrdered` is thread-safe, FIFO and not retained.
- Editor: AI, ApplicationFlow, AssetRuntime, Blackboard, Economy, Entity, Perf and ScalarField inspectors derive from `LiveConnectionPluginBase` (`Dia/DiaEditor/Plugin/`). `RegisterGameTopic` forwards to the UI; nothing is kept natively. `kMaxTopics = 16` per plug-in. No inspector has a native `get_state`.

## Problems at scale

1. **PU crossing.** Content lives on SimPU; the blackboard registry and its source live on MainPU. Registering a Sim board there is a raw cross-PU read (rule: PU boundaries are always streams, 2026-10-30).
2. **Closed host.** Every new domain edits `DebugServerHostModule` and couples the baseline to that domain.
3. **Four delivery semantics.** Path C loses early data; path D replays it. The same inspector can be deterministic or racy depending on which path its domain used. This is the timing flakiness behind the Feature 6 question.
4. **No native state in the editor.** No inspector is testable natively (EVR-003), so every journey would read the UI.
5. **A missing data source is silent.** Blackboard is empty in every game today; nothing reports it.

## Precedents

- **Debug Domain State Snapshots** (`diadebugserver/domain-state-snapshots.md`, Done 2026-11-03): Sim-owned debug domains serialise on SimPU into a FrameStream snapshot per domain (user-chosen 2026-11-02).
- **Economy event race fix** (2026-11-02, `b2a01f2d`): `PublishTopicOrdered` called from SimPU through the service pointer.
- **Sim-Hosted Queries**: on-demand Main→Sim request and reply over EventStreams.

These precedents disagree on the Sim→Main publish route (FrameStream per domain, direct thread-safe publish). The system spec settles it (IDC-001, ODQ 1).

## Target

```
SimPU                              MainPU host (generic)            Editor
content ─► domain publisher ─► stream {topic,payload,mode} ─► drain ─► PublishTopic(latest)
(boards,    (one per domain,   (the only PU crossing)                  PublishTopicOrdered(events)
 economy,    on content's PU)                                              │ ws (replay on subscribe)
 entities)                                                                 ▼
                                                    LiveConnectionPluginBase: keep latest per topic
                                                    + auto `<plugin>.get_state` ──► UI and gateway
```

| Rule | Meaning |
|---|---|
| R1 One publish contract | Domain publishers post `{topic, payload, latest\|ordered}` on one Sim→Main stream; the host drains into `PublishTopic` / `PublishTopicOrdered` |
| R2 Open host | Publishers register; no `kSourceCount`, no per-domain includes in the host |
| R3 Registries live with content | Blackboard registry moves to a SimPU module; games register boards on their own PU |
| R4 Editor keeps state once | `LiveConnectionPluginBase` keeps the latest payload per topic and auto-registers `<plugin>.get_state` |
| R5 Missing sources are visible | The game answers `debug.topics`; the E2E coverage check reports inspectors with no publisher |

## Scale check

| Change | Cost |
|---|---|
| New inspector | Editor: no native code. Game: one publisher plus wiring |
| New game | Wire the publishers it wants and register content on its PU |
| New topic in a domain | No host change |
| Tests | One generic fixture; journeys assert `get_state` topics are non-empty; replay removes the race |
| Threads | Only streams cross PUs |

## Risks

- Entity inspector pushes look like replies to inspect requests; they may need ordered delivery, not latest. Verify before migrating.
- Retained payloads cost editor memory (entity lists): cap retained bytes per topic.
- Ordered topics keep only the last N in `get_state`.
- R4 changes `DiaEditor` (EAU-003 sign-off). R1–R3 change `CluicheGameBaseline` and each inspector's game side.
