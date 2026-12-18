# Feature Spec: Inspector Publish Channel and Open Host

**Parent:** @docs/specs/applications/dia/systems/diainspectordatacontract/diainspectordatacontract.md
**Status:** Done
**Plan:** @docs/specs/applications/dia/systems/diainspectordatacontract/inspector-publish-channel.plan.md
**Research:** @docs/research/inspector-data-contract/summary.md

## Summary

After this feature, an inspector data source publishes through one small sink interface and does not care which PU it runs on. On MainPU the sink is the debug server. On SimPU it is one generic `InspectorPublish` stream that the host drains. State topics are retained, so a late subscriber gets the current value at once. The host no longer has a fixed list of sources or any domain headers. The game also starts publishing `app.state`.

## Problem

- `IInspectorDataSource::Activate(DebugServer*)` (`Dia/DiaDebugServer/IInspectorDataSource.h`) ties every source to the server object, so SimPU sources need a raw `DebugServer*` (Economy) or a separate push path (Entity/AI on `DebugServerPush`).
- All three source bases (`InspectorDataSourceBase.h`) publish with `PublishTopicOrdered`, which is not retained. State topics reach a late subscriber only on their next change. This breaks IDC-002.
- `DebugServerHostModule` builds a fixed `mSources[kSourceCount = 5]` in `DoStart`, so each new domain edits the host.
- No source publishes `app.state`, so the ApplicationFlow inspector's state view is always empty (found by EditorAutomation F6).

## Design

### Sink interface (Dia, existing header)

- `IInspectorDataSource.h` gains `IInspectorPublishSink { virtual void Publish(StringCRC topic, const Json::Value& payload, PublishMode mode) = 0; virtual unsigned int GetSubscriberCount(StringCRC topic) const = 0; }` and `enum class PublishMode { kLatest, kOrdered }`.
- `Activate(DebugServer*)` becomes `Activate(IInspectorPublishSink*)`.
- Base classes map their strategy to a mode: `ChangeDetectedSourceBase` and `PeriodicSourceBase` publish `kLatest`; `EventDrivenSourceBase` publishes `kOrdered`.
- `DebugServer` implements the sink: `kLatest` → `PublishTopic`, `kOrdered` → `PublishTopicOrdered`.

### Sim→Main channel (CluicheGameBaseline)

- `InspectorPublishEvent { StringCRC topic; PublishMode mode; Json::Value payload; }` on one EventStream, `InspectorPublish`. It replaces `DebugServerPushEvent` and the `DebugServerPush` stream.
- `InspectorPublishStreamSink` (Sim side) implements the sink by writing the event. The subscriber count it reports comes from a Main→Sim count snapshot on the existing debug service path, or is treated as "unknown, publish" (ODQ 1).
- The host drains `InspectorPublish` once per update, before `mServer.Tick()`, into the server sink.
- Entity and AI modules write `InspectorPublishEvent` instead of `DebugServerPushEvent` (mode `kLatest`, same topic names). Topic and mode fixes are Feature 4.

### Open host

- `DebugServerHostModule::RegisterSource(std::unique_ptr<IInspectorDataSource>)` (Main only, before or after start) replaces `mSources[5]`. Fixed capacity of 32; a full table logs an error and refuses.
- The app wiring registers the Main sources (module state, stream state, timing, lifecycle, blackboard until Feature 3) instead of the host constructing them.

### `app.state` source

- A Main change-detected source publishes `app.state` from `IDebugStateProvider` (current stage, transitioning, shutting down). The payload shape matches what `DiaApplicationFlowInspectorPlugin` already forwards (Task 1 confirms it).
- EditorAutomation F6's ApplicationFlow journey gains its `app.state` assertion (F6 AC4).

## Acceptance Criteria

| # | Criterion |
|---|-----------|
| AC1 | A source on a fake sink publishes `kLatest` for change-detected and periodic strategies and `kOrdered` for event-driven |
| AC2 | `DebugServer` as sink: a `kLatest` topic published before a client subscribes is delivered right after the subscribe ack; a `kOrdered` topic is not replayed |
| AC3 | An `InspectorPublishEvent` written on SimPU is delivered by the host to subscribers in the next Main update, with its mode preserved |
| AC4 | The host has no `kSourceCount`; 32 sources register, the 33rd is refused with an error and the host keeps running |
| AC5 | `DebugServerPushEvent` and the `DebugServerPush` stream are gone; Entity and AI inspector data still arrive in the editor (`<prefix>.get_state` count ≥ 1 in a live run) |
| AC6 | `app.state` is published; the F6 ApplicationFlow journey asserts it non-empty and passes |
| AC7 | Dropped `InspectorPublish` events are counted and logged (stream full) |
| AC8 | GoogleTest covers AC1–AC4 and AC7 with fakes; `dia check deps` and `dia check arch` are clean |

## Binding Decisions

| Decision | How this feature complies |
|----------|---------------------------|
| IDC-001 | SimPU sources publish only through the `InspectorPublish` stream |
| IDC-002 | State strategies publish `kLatest`, which the server retains and replays |
| IDC-003 | Sources are registered by the app; the host has no domain code |
| PD-011 to PD-014 layers | The sink interface stays in `DiaDebugServer` (generic); the stream, event type and host stay in `CluicheGameBaseline` |

**Sign-off needed at approval:** `IInspectorDataSource.h` (Dia) changes its `Activate` signature and gains the sink interface. No new Dia header. New `CluicheGameBaseline` types: `InspectorPublishEvent`, `InspectorPublishStreamSink`, the `app.state` source.

## Open Design Questions

1. **Subscriber gating on SimPU.** Today sources early-out when nobody subscribes, using counts read from the server. Across the stream they need a Main→Sim count snapshot, or they publish regardless (cost: serialising state nobody reads). Recommendation: publish regardless at first, and measure. Add the snapshot only if profiling shows a cost.
2. **Payload copies through the stream.** `Json::Value` copies per event. Fine for current sizes; revisit if a domain pushes large payloads every frame.
