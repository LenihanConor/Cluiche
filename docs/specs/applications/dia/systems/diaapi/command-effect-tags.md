# Feature Spec: Command Effect Tags

**Parent:** @docs/specs/applications/dia/systems/diaapi/diaapi.md
**Status:** Done
**Research:** docs/research/tool_tiers_hexworld_worldsim/choose.md (C6)

## Summary

Every command and editor action says what it does to the thing it runs against: **observe** (read-only), **control** (changes state, recoverable) or **destructive** (loses data or can break a live process). The tag type lives in DiaAPI and is a field on all three command registries. A command may also register a **risk check**: a per-call hook that says whether *this call, right now* is dangerous. Callers (HexWorldInspector, DiaChat) read the tag and the risk check to decide when to ask the user. DiaAPI never prompts (SD-004).

This replaces two separate, half-wired mechanisms found on 2026-12-13:

- DiaChat's confirmation gate (`dia_chat.py` `_is_destructive`) reads a `destructive` key that `EditorActionDescriptor` does not have, so it never fires.
- DiaApplicationFlowEditor has `RiskAssessor` (`V2/RiskAssessor.h`) and a second, hardcoded copy of the same six-entry list in `HandleRiskCheck` (`DiaApplicationFlowEditorPlugin.cpp`). Only tests call `RiskAssessor`, and `risk.confirm` is a no-op.

## Problem

There are three registries, each with its own metadata struct and no effect field:

| Registry | Struct | Used by |
|---|---|---|
| DiaAPI | `CommandInfo`, `CommandInfoJson` (`DiaAPI/CommandRegistry/CommandRegistry.h`) | CLI, Main-hosted commands, DebugServer fallback |
| Sim-hosted | `SimHelpInfo` (`DiaDebugServer/SimHelpInfo.h`) | SimPU commands, which covers most world-sim commands the Inspector sends |
| Editor actions | `EditorActionDescriptor` / `EditorActionEntry` (`DiaEditor/EditorAPI/`) | Editor actions; the manifest DiaChat reads |

All three already share `Dia::API::ValueParam`, so DiaDebugServer and DiaEditor already depend on DiaAPI.

A fixed per-command tag is not enough on its own for the flow editor. `manifest.applyCommand` is one action carrying about 30 sub-commands (`commandType`). Only 6 are risky, and only while the editor is live-connected to a running game. That needs a per-call check.

## Goals

1. One tag type in DiaAPI, used by all three registries.
2. `list_commands` (DebugServer) and the editor action manifest JSON carry the tag, so remote and in-editor callers read it from one place.
3. An optional per-call risk check on DiaAPI commands and editor actions.
4. The flow editor's risk logic exists once (`RiskAssessor`), registered as the risk check for `manifest.applyCommand`.
5. DiaChat's destructive gate works, driven by the tag and the risk check.
6. The descriptive fields shared by all three registries (description, category, owner, params, noArgs, effect) live once in a DiaAPI `CommandMeta`, with one JSON writer. The registries and their dispatch stay separate.
7. Editor actions running on the caller's thread (`DispatchThread::kCallerThread`, documented "read-only only") must be tagged observe, enforced at registration.
8. "Editor Actions" is the single name: `Dia/DiaEditor/EditorAPI/` becomes `Dia/DiaEditor/EditorActions/`, `EditorAPIHealthReporter` becomes `EditorActionsHealthReporter`. "DiaEditorAPI" is retired.

## Non-Goals

- Prompting or confirmation UI inside DiaAPI. Callers own it (SD-004).
- The remote-command log. That belongs to the session work (DiaObservation sessions), not here.
- Tagging every existing command in one pass (see Open Design Question 2).
- Permissions or auth.
- A risk check on sim-hosted commands. `SimHelpInfo` is plain data copied into `SimHelpStored`, and no sim-hosted command needs one yet.
- Merging the three registries. Each has its own threading model (DiaAPI: caller thread under the registry lock; sim-hosted: EventStream request/reply on SimPU; editor actions: queued to the editor main thread). Only metadata is shared.

## Design

### Types (DiaAPI/CommandRegistry/CommandEffect.h, new)

```cpp
namespace Dia { namespace API {
    enum class CommandEffect : uint8_t { kUnspecified = 0, kObserve, kControl, kDestructive };

    const char* CommandEffectToString(CommandEffect e);   // "unspecified" | "observe" | "control" | "destructive"

    struct CommandRisk
    {
        bool risky = false;
        char description[256] = {};     // human-readable, shown in the confirmation
    };

    // Per-call check. Receives the call's params; the owner supplies any context it needs (e.g. live connection).
    using CommandRiskCheck = std::function<CommandRisk(const Json::Value& params)>;
}}
```

### Shared metadata (DiaAPI/CommandRegistry/CommandMeta.h, new)

```cpp
namespace Dia { namespace API {
    struct CommandMeta
    {
        const char*       description = nullptr;   // required, non-empty
        const char*       category    = nullptr;   // e.g. "cells", "manifest"
        const char*       owner       = nullptr;   // registering system
        const ValueParam* params      = nullptr;   // caller-owned array
        unsigned int      paramCount  = 0;
        bool              noArgs      = false;
        CommandEffect     effect      = CommandEffect::kUnspecified;
    };

    // One JSON shape for every listing: description, category, owner, noArgs, effect, params[].
    void CommandMetaToJson(const CommandMeta& meta, Json::Value& out);
}}
```

Today the same fields are declared separately in `CommandInfo`, `CommandInfoJson`, `SimHelpInfo` and `EditorActionDescriptor`/`EditorActionEntry`, and written to JSON separately in DebugServer (`ApiDetail`, `AppendParams`), DiaEditor (`EditorActionParamToJson`, `EditorActionPythonModule`) and DiaChatPlugin (`manifest_getter`). After this feature each struct holds a `CommandMeta meta` and every listing calls `CommandMetaToJson`, adding only its own extras (`source`, `kind`, `hasRiskCheck`, `dispatchThread`).

| Struct | Becomes |
|---|---|
| `CommandInfo`, `CommandInfoJson` | `name`, `meta`, `version`/`example` (CLI only), `callback`, `CommandRiskCheck riskCheck` |
| `SimHelpInfo` | `meta`. `SimHelpStored` keeps its fixed-size string copies (must stay trivially copyable) plus `effect` |
| `EditorActionDescriptor` | `name`, `meta`, `dispatchThread`, `handler`, `riskCheck`. Editor actions keep their 8-param cap, checked at registration against `meta.paramCount` |
| `EditorActionEntry` | `name`, `meta`, `dispatchThread`; `meta.params` points into entry-owned storage, as the `EditorActionParamSchema` copy does today |

**Sizing.** About 90 files build these structs today (2026-12-13 grep: `CommandInfo` 27, `CommandInfoJson` 20, `EditorActionDescriptor` 12, `SimHelpInfo` 35, with overlap). Embedding `meta` breaks positional initialisers, so every registrant changes. The change is mechanical (move four or five fields into `.meta`) and is its own plan task (see Open Design Question 4).

### Caller-thread rule

`EditorActionRegistry::RegisterAction` rejects (returns false and logs an error) a descriptor with `dispatchThread == kCallerThread` and `meta.effect` other than `kObserve`. About 29 current `kCallerThread` registrations get tagged observe in the same task. Any that are not truly read-only move to `kMainThread`.

### Editor Actions rename

`Dia/DiaEditor/EditorAPI/` → `Dia/DiaEditor/EditorActions/` (about 35 files include from it), `EditorAPIHealthReporter` → `EditorActionsHealthReporter`, with the module doc, vcxproj and filters updated (`dia docs vcxproj-add`, `dia check deps`). Type names (`EditorAction*`) already match and do not change. Docs and research notes that say "DiaEditorAPI" are updated to "Editor Actions". The rename is the first plan task, so later tasks edit files at their final paths.

**Default rule.** Callers treat `kUnspecified` as `kControl`: untagged commands are never assumed safe. Queries are `kObserve` automatically: `SimKind::Query` entries and `QueryRegistry` help entries report `observe` without registrants changing anything.

### Lookup

- DiaAPI: `CommandRisk CheckCommandRisk(const StringCRC& name, const Json::Value& params)`. Not risky if the command is unknown or has no check. Same locking as `ExecuteCommand*`.
- DiaEditor: `EditorActionRegistry::CheckActionRisk(name, params)`, the same contract. Also exposed as an editor action (`actions.check_risk`) so Python and DiaChat call it like any other action.

### Serialisation

- DebugServer `BuildMergedCommandList` writes every entry through `CommandMetaToJson` (DiaAPI CLI, DiaAPI JSON, sim, main queries) and adds `"hasRiskCheck"` for DiaAPI entries. Sim and main-query entries report `effect: "observe"` when they are queries.
- The editor manifest JSON (`DiaChatPlugin` `manifest_getter`, `EditorActionPythonModule`) uses `CommandMetaToJson` too and adds `"hasRiskCheck"`. DiaChatPlugin's hand-built JSON is deleted.

### Flow editor fold-in

1. Add `RiskAssessor::AssessType(const char* commandType, bool isLiveConnected)`. `Assess(ICommand&, ...)` delegates to it, so one table of six conditions and descriptions remains.
2. `manifest.applyCommand` is registered with `effect = kControl` and `riskCheck` = a lambda that reads `params["commandType"]`, asks `mGameConnection` whether the editor is live, and calls `AssessType`.
3. `HandleRiskCheck`, `risk.check` and `risk.confirm` are removed; `actions.check_risk` replaces them (Open Design Question 3).
4. Other flow editor actions get tags: `manifest.load` / `manifest.save` = control, state and type queries = observe.

### DiaChat

`_is_destructive(fn, manifest)` becomes: confirm if `effect == "destructive"`, or if `hasRiskCheck` and `actions.check_risk(fn, params)` returns `risky`. The confirmation shows the risk description when one is present.

### Caller rule (Inspector, DiaChat)

| Tag | Confirmation |
|---|---|
| observe | never |
| control / unspecified | only when the risk check says risky |
| destructive | always |

## Acceptance Criteria

| # | Criterion | Verification |
|---|-----------|--------------|
| AC-0 | `Dia/DiaEditor/EditorAPI/` no longer exists; `EditorActions/` builds; `dia check deps` and `dia docs precommit` clean; no "DiaEditorAPI" left outside archive and history docs | Build + grep |
| AC-1 | `CommandInfo`, `CommandInfoJson`, `SimHelpInfo`, `EditorActionDescriptor` each hold a `CommandMeta` whose effect defaults to `kUnspecified`; all registrants migrated and building | Build + GoogleTest |
| AC-1b | `CommandMetaToJson` is the only writer of description/category/owner/noArgs/effect/params JSON: `ApiDetail`'s field writing, `EditorActionParamToJson` and the DiaChatPlugin hand-built JSON are gone; `list_commands` and manifest output are otherwise unchanged (existing tests pass) | GoogleTest + grep |
| AC-1c | `RegisterAction` with `kCallerThread` and an effect other than observe returns false and logs an error; every existing `kCallerThread` action is tagged observe | GoogleTest |
| AC-2 | `list_commands` reports `effect` for every entry: the registered value for commands, `observe` for sim and main queries | GoogleTest (DebugServer) |
| AC-3 | `CheckCommandRisk` returns not-risky for unknown names and commands without a check, and the hook's result otherwise | GoogleTest |
| AC-4 | `CheckActionRisk` / `actions.check_risk` mirror AC-3 for editor actions | GoogleTest |
| AC-5 | Editor manifest JSON carries `effect` and `hasRiskCheck` | GoogleTest |
| AC-6 | `RiskAssessor::AssessType` returns the same six conditions as `Assess`, and none when not live; existing `TestRiskAssessor` passes unchanged | GoogleTest |
| AC-7 | `manifest.applyCommand` risk check: RemovePU while live is risky, RemovePU offline is not, AddModule live is not | GoogleTest |
| AC-8 | `risk.check`, `risk.confirm` and the hardcoded risk list are gone; the only risk table is in `RiskAssessor` | Code review + GoogleTest |
| AC-9 | DiaChat asks for confirmation for a destructive action and for a risky `manifest.applyCommand`, and not for an observe action | pytest (dia_chat) |

## Binding Decisions

- **SD-004 (no interactive prompts).** DiaAPI only describes effect and risk; confirmation is always the caller's.
- **PD-004 (no STL in public APIs).** `std::function` is already used for callbacks in `CommandInfo` (accepted precedent); no new STL containers.
- **Layer boundary.** The tag type is generic engine capability with no game vocabulary, so it belongs in DiaAPI. HexWorldInspector (CoW) only reads it.

## Open Design Questions

All resolved 2026-12-13.

1. ~~Inspector rule for control.~~ **Resolved:** confirm only destructive, or control when the risk check says risky (the caller-rule table above). Pause, step and set speed run without a prompt; they are recoverable, and a prompt on every step trains the user to click through. Every remote command is still recorded in the session command log.
2. ~~Tagging pass scope.~~ **Resolved:** a full tagging pass. Because `kUnspecified` counts as control, a partial pass leaves read-only commands behind a needless prompt whenever their risk check fires, and misses destructive ones. Since the `CommandMeta` migration (4) already touches every registrant, each gets its tag in the same edit at no extra cost. Rule of thumb: queries/getters/list/describe = observe; set/pause/step/load = control; reload/reset/delete/overwrite/remove = destructive.
3. ~~`risk.check` compatibility.~~ **Resolved:** remove `risk.check` and `risk.confirm` now. DiaChat is the only caller and moves to `actions.check_risk` in this feature; an alias with no other caller would only be dead code.
4. ~~`CommandMeta` migration cost.~~ **Resolved:** embed `meta` and migrate all registrants, one mechanical haiku task per registry (DiaAPI CLI+JSON, sim-hosted, editor actions). The point of the feature is to declare the fields once; copying them internally would keep the four duplicate declarations.

## Status

`Done` (2026-12-14). Plan: command-effect-tags.plan.md
