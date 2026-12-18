# Feature Spec: Debug Section Registry and Tool Descriptors

**Parent:** @docs/specs/applications/dia/systems/diadebugdomain/diadebugdomain.md
**Research:** @docs/research/tool_tiers_hexworld_worldsim/summary.md (contract: @docs/research/tool_tiers_hexworld_worldsim/audit.md)
**Mockup:** @docs/specs/applications/cow/systems/cowtestbedhost/mockups/multi-panel-layout-v2.html (visual gate for the in-game rendering; approved by the user 2026-12-08)
**Status:** `Done`
**Plan:** @docs/specs/applications/dia/systems/diadebugdomain/debug-section-registry.plan.md
**Amended 2026-12-08:** task 6 placed the registry in the Main-only `DebugPanelPageModule`, which cannot serve SimPU-owned section data. The registry moves to `VisualDebuggerModule` (SimPU) and sections ride the domain state snapshot: @docs/specs/applications/cow/systems/cowtestbedhost/cow-shared-debug-sections.md (tasks 1 and 2).

## Summary

Two additions to `DiaVisualDebugger/Domain/`:

1. A **section registry**: shared panel sections (e.g. `world`, `clock`, `health`, `viewer`) are registered once by the host. Cards declare `uses` and the panel draws each shared section once instead of per card. Duplicate registration is rejected and logged.
2. A **tool descriptor**: each system describes its tools once as data (layers, overlays, parameters, commands, metrics, cell-detail rows). The in-game panel renders it now. The Inspector and Editor render the same JSON later (separate specs).

Dia ships only the mechanism. Section ids and their content are registered by the application (CoW registers `world`, `clock`, `health`, `viewer`).

## Problem

The same five things (world/launch, clock, health, layer picker, cell inspector) are hand-drawn three to five times across cards, and each system's tools are rebuilt per tier. There is no generic place to register a shared section or to describe a system's tools once.

## Goals

- Register a shared section once; cards reference it by id.
- One data description per system, rendered by every tier.
- Reuse existing registries (DiaAttribute sidecar, DiaAPI commands, MetricRegistry, DiaCellLayers) by reference; only overlays and cell-detail rows are new registrations.

## Non-Goals

- Inspector and Editor rendering (separate specs; they consume the JSON from AC 8).
- Command tags observe/control/destructive (the C6 mechanism; separate Dia feature). The descriptor carries command names only, with room for a tag field to be added.
- The CoW section contents (`world`, `clock`, `health`, `viewer` bodies) and the CoW card rewrites; those are CoWTestbedHost and WeatherTestbed rows.
- Session recording.
- New module or new package: code lives in `DiaVisualDebugger/Domain/` (placement signed off 2026-12-08).

## Acceptance Criteria

1. A section is registered once by id (`StringCRC`) with a display name and an `ISection`; it is then findable and visitable in stable registration order.
2. Registering a section id that already exists returns false, logs `DIA_LOG_ERROR`, and keeps the first registration.
3. A card declares `uses` (list of section ids). Resolving a card returns its sections in the card's declared order; each shared section is drawn once however many cards use it.
4. A `uses` id with no registered section is reported (logged once per card/id) and the card still resolves, with that section marked missing in the output.
5. Unregistering a section removes it; cards that used it are flagged missing on the next resolve. Unregistering an unknown id returns false without a crash.
6. A tool descriptor holds, per system: layers, overlays, parameters, commands, metrics and cell-detail rows. Layers, parameters, commands and metrics are held as references into the existing registries (sidecar ranges, DiaAPI command names, MetricRegistry ids, DiaCellLayers layer ids), not copies.
7. Several systems can contribute overlays and cell-detail rows to the same section (`viewer`); contributions merge in registration order and are removed when the contributing system unregisters.
8. Section and descriptor state export to deterministic, tier-neutral JSON (same input gives identical text; no panel-specific fields), built with `Json::Value`.
9. The in-game `DiaDebugPanel` draws each registered section once and renders cards from their descriptors, over the existing JSON bridge (SD-004). Visual acceptance against the mockup.
10. No system depends on the debugger for this: descriptor registration lives in the system's debugger/wiring side, not in `DiaXxx` (SD-002).
11. Tests cover each AC plus edge cases (empty registry, duplicate, unregister during visit, missing sections, contributor removed, 100+ sections). Section registry exposes counts through an `IHealthReporter`.

## API Design

Sketch; names finalised in the plan. Namespace follows the existing `Dia::VisualDebugger`.

```cpp
namespace Dia::VisualDebugger
{
    class ISection                       // like IDebugDomain: JSON in, commands out (SD-004)
    {
    public:
        virtual StringCRC GetId() const = 0;
        virtual const char* GetDisplayName() const = 0;
        virtual void GetJSONState(Json::Value&) const = 0;
        virtual bool OnCommand(StringCRC cmd, const Json::Value& args) = 0;
        virtual void Contribute(const SectionContribution&);   // overlays / cell rows from systems
        virtual void RemoveContributions(StringCRC contributor);
    };

    class DebugSectionRegistry           // owns registration order; no hard cap
    {
    public:
        bool Register(ISection&);        // false + log on duplicate
        bool Unregister(StringCRC id);
        ISection* Find(StringCRC id) const;
        template<class Fn> void VisitAll(Fn) const;
        ResolvedCard Resolve(const CardDescriptor&) const;   // sections + missing ids
    };

    struct ToolDescriptor                // references, not copies
    {
        StringCRC system;
        // layers (DiaCellLayers ids), overlays, params (sidecar keys),
        // commands (DiaAPI names), metrics (MetricRegistry ids), cell-detail rows
    };
    void WriteJSON(const ToolDescriptor&, Json::Value&);
}
```

## Tasks

| # | Task | Description |
|---|------|-------------|
| 1 | Section registry | `ISection`, `DebugSectionRegistry` Register/Unregister/Find/VisitAll, duplicate rejection, `IHealthReporter` (AC 1, 2, 5, 11) |
| 2 | Card `uses` resolution | `CardDescriptor`, `Resolve`, missing-section reporting (AC 3, 4) |
| 3 | Tool descriptor + contributions | `ToolDescriptor` referencing existing registries; `Contribute` merge/removal (AC 6, 7, 10) |
| 4 | JSON export | deterministic section + descriptor JSON (AC 8) |
| 5 | Panel integration | `DiaDebugPanel` draws sections once and renders descriptors; mockup acceptance (AC 9) |
| 6 | Exhaustive test pass | gap audit and edge tests (AC 11) |

## Binding Decisions

| Decision | How this feature complies |
|---|---|
| PD-014 Dia has no gameplay or world vocabulary | Dia holds only generic ids; `world`, `clock`, `health`, `viewer` are registered by the CoW application. Row kinds are generic (rows, overlays), not hex or cell-specific beyond DiaCellLayers ids already in Dia. |
| PD-015 Tool tiers | Descriptors are tier-neutral data so the Inspector and Editor render the same JSON; no in-game editor and no content writes. |
| SD-002 System has zero dependency on its debugger | Registration happens in the debugger/wiring side, never in `DiaXxx`. |
| SD-004 JSON bridge is the only data path to the panel | Sections use `GetJSONState` / `OnCommand`; no draw methods on `ISection`. |

## Open Design Questions

Resolved 2026-12-08 (user accepted the recommendations):

1. **Section vs domain overlap:** `ISection` is a separate small interface; it does not derive from `IDebugDomain`.
2. **Contribution ownership:** a contribution carries the owner's `StringCRC`; `RemoveContributions(StringCRC)` removes all of that owner's rows. No RAII handle.
3. **Descriptor by reference:** export validates through a caller-supplied resolver, lists dead references under `unresolved` and logs one `DIA_LOG_WARNING`; it does not drop them silently.
