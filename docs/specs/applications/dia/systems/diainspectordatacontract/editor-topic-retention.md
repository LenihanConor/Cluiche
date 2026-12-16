# Feature Spec: Editor Topic Retention and Native State

**Parent:** @docs/specs/applications/dia/systems/diainspectordatacontract/diainspectordatacontract.md
**Status:** Approved (2026-12-15, user)

## Summary

After this feature, every live inspector keeps the newest data it received for each game topic, and answers a native observe action `<plugin>.get_state` with it. Tests and tools can read what an inspector is showing without reading its UI. No inspector needs its own code for this.

## Problem

`LiveConnectionPluginBase::RegisterGameTopic` (`Dia/DiaEditor/Plugin/LiveConnectionPluginBase.{h,cpp}`) passes each payload to the plug-in's callback, which forwards it to the web UI. Nothing is kept natively. None of the eight inspectors (AI, ApplicationFlow, AssetRuntime, Blackboard, Economy, Entity, Perf, ScalarField) has a native `get_state`, so EVR-003 journeys cannot check native state.

## Design

- `RegisterGameTopic(topic, callback, mode = kLatest)`. The base class wraps the callback: it stores the payload, then calls the plug-in's callback unchanged.
  - `kLatest`: keep the newest payload, a receive count and the receive time.
  - `kOrdered`: keep the last N payloads (default 64) and a count.
  - A payload over the byte cap (default 256 KB, serialised size) is not stored; the entry records `truncated:true` and the size. The callback still runs.
- On disconnect the retained data is cleared; `connected:false` is reported.
- On load the base class registers an observe action `<prefix>.get_state` through `EditorActionRegistryService` (pattern: the scaffold template `Dia/DiaCLI/dia_cli/templates/plugin/Plugin.cpp.tmpl`), owner = the plug-in, and deregisters it on unload. `<prefix>` is the existing `connectionPrefix`.
- Reply: `{connected, topics: {<topic>: {count, ageMs, truncated, payload | events[]}}}`.
- Plug-ins that already define a `<prefix>.get_state` keep theirs; the base class skips registration and logs once at info.
- Existing inspectors change only where a topic is an event stream (pass `kOrdered`): `app.event` and any `*.events` / trip topics.

## Acceptance Criteria

| # | Criterion |
|---|-----------|
| AC1 | A fake `GameConnectionManager` delivering a payload to a registered topic makes `<prefix>.get_state` return it with `count` 1; a second payload replaces it and `count` is 2 (`kLatest`) |
| AC2 | `kOrdered` keeps the last N in order; N+1 deliveries drop the oldest |
| AC3 | An over-cap payload is not stored, `truncated` is true, and the plug-in callback still runs |
| AC4 | Disconnect clears retained data and reports `connected:false`; reconnect re-subscribes as today |
| AC5 | The action is registered on load and gone after unload (owner deregistration) |
| AC6 | All eight inspectors answer `<prefix>.get_state` in the editor with no per-inspector code beyond `kOrdered` flags |
| AC7 | GoogleTest covers AC1–AC5 with fakes; `dia pipeline --target cluicheeditor` builds |

## Binding Decisions

| Decision | How this feature complies |
|----------|---------------------------|
| IDC-002 | Latest kept per state topic; ordered topics keep the last N |
| IDC-005 | One base-class implementation, no per-inspector state code |
| EAU-003 | Changes an existing `DiaEditor` class only; no new public header. Sign-off given at system approval |
| EVR-002 | Native state is the gate; the UI path is unchanged |

## Open Design Questions

1. **Action vs. handler name clash.** Some inspectors may already register a UI handler under a `*.get_state` name. Task 1 lists them; the base class only skips when an *action* of that name exists.
2. **Payload copies.** Storing `Json::Value` copies costs a copy per message (Perf at 10 Hz). If it shows in a profile, store only when the topic is queried at least once (lazy retention).
