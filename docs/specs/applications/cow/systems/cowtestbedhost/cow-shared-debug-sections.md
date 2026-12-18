# Feature Spec: CoW Shared Debug Sections

**Parent:** @docs/specs/applications/cow/systems/cowtestbedhost/cowtestbedhost.md (Design item 8)
**Depends on:** @docs/specs/applications/dia/systems/diadebugdomain/debug-section-registry.md (Done: `ISection`, `DebugSectionRegistry`, `DebugSectionJson`, panel strip in the CluicheTest `debug-panel.html`)
**Contract:** @docs/research/tool_tiers_hexworld_worldsim/audit.md (shared sections table)
**Mockup:** @docs/specs/applications/cow/systems/cowtestbedhost/mockups/multi-panel-layout-v2.html (approved by the user 2026-12-08)
**Status:** `Done`
**Plan:** @docs/specs/applications/cow/systems/cowtestbedhost/cow-shared-debug-sections.plan.md

## Summary

CoW registers the four shared in-game sections (`world`, `clock`, `health`, `viewer`) once, so testbed cards declare `uses` instead of redrawing them.

Sections ride the panel path domains already use. The section registry moves from the Main-only `DebugPanelPageModule` into the Sim-side `VisualDebuggerModule`, beside the domain registry. Sections are packed into the same interest-gated `DomainStateSnapshot`, and section commands are dispatched by the same Sim command drain. Main stays a relay: it hands the sections part of the snapshot to the page's `updateSections`.

The feature also re-syncs the CoW copy of `debug-panel.html` and replaces the baseline's permissive resolver with real per-kind resolvers on Sim.

## Problem

The Done Dia feature put the section registry inside `DebugPanelPageModule`, which only runs on Main. That works for the Main-side `build` section. CoW's section data (world bundle, game speed, step health, cell layers) lives on SimPU, so Sim modules cannot register sections or contribute rows there without cross-thread access.

The CoW `debug-panel.html` is an older copy that cannot render sections, and dead descriptor references are never detected. WeatherTestbed plan row 33 stays Blocked until this lands.

## Goals

- Sections live where domains live (SimPU, `VisualDebuggerModule`) and use the existing snapshot and command path. No new module or stream for transport.
- Payload cost stays bounded by the existing mechanism: published only while the panel is open, capped at the snapshot budget, truncation reported to health.
- CoW registers its four sections through one registrar module; the CoW panel renders them like the CluicheTest panel does.
- Dead descriptor references show as `unresolved`.

## Non-Goals

- Rewriting the A4/A5/S-1/A1 cards to use `uses` (each owning testbed row does that; WeatherTestbed row 33 is the first).
- Inspector and Editor rendering of the same sections (separate specs).
- Pin A / compare, histogram, and anything else the audit cut from the viewer.
- Session recording and command tags.
- A per-section rate cap (the snapshot's interest window and budget are the bound).

## Acceptance Criteria

1. `VisualDebuggerModule` (SimPU) owns the `DebugSectionRegistry` and registers the built-in `build` section. Other Sim modules reach it through `ModuleRef`, as debugger modules already do for `RegisterDomain`, and call `Register` / `Contribute` / `RemoveContributions` / `RegisterDescriptor`. The registry is registered as a health reporter. `DebugPanelPageModule` no longer owns a registry.
2. The domain state snapshot carries sections next to domains. Each Sim frame, while the panel's interest window is open, the publisher also packs the sections and descriptors JSON (`WriteSectionRegistryJSON` / `WriteDescriptorsJSON`).
   - Sections are packed first, then domains.
   - Sections and domains share the same 128 KB budget.
   - Sections are not a key inside the domain map, so a domain display name cannot collide with them.
   - If the sections block does not fit, it is dropped, the snapshot is flagged truncated, and the drop is reported through the existing truncation health and warning.
3. `DebugPanelPageModule` (Main) reads the sections part of the snapshot it already receives and calls `updateSections` with it, skipping identical payloads as now. It does not build or interpret section JSON.
4. A page command whose id is a registered section (`app.onCommand(sectionId, cmd, args)`) travels on the existing `DebugPanelCommand` stream. `VisualDebuggerModule` routes it to `ISection::OnCommand` on Sim, before domain routing. An unknown id falls through to domains unchanged.
5. A CoW SimPU registrar module (`Cluiche/CoW/Debug/DebugSections/`) registers `world`, `clock`, `health` and `viewer` at start and unregisters them at stop. A second registration of an id is rejected and logged by the registry, with no extra handling.
6. `clock` shows:
   - date, pause state and speed;
   - step week / season / year;
   - the Sync/Deferred option.

   Its commands (pause, speed, step) call the existing GameSpeedController shared commands.
7. `world` shows:
   - bundle id, size, cells and hash;
   - parts, with stale badges;
   - the launched-with preset, scenario and watch text, and mode.

   Preset comes from `Application::GetCurrentPreset`; scenario, watch and mode are recorded by the stage through `CowDebugSectionsModule::SetLaunchRecord` (Application keeps only the preset).
   The `cow.world.*` commands stay the only way to change it. The F-3 World Assets detail is its expandable block.
8. `health` shows step_ms against the budget for the loaded size, plus the health state. The budget is the `cow.world_step_budget` parameter file (`Global/World/world_step_budget.schema.json`: Small 50, Standard 150, Large 400 ms, ranged, live-tweakable, a `kParam` source). Systems add rows with `Contribute`, on the same PU. S-1 stage timings are the first rows.
9. `viewer` shows one layer picker, the legend, overlays registered by systems, the selection with cell-detail rows contributed by systems, stats and category counts.
   - It is a view of the existing `CellLayerViewerDomain` and DiaCellLayers registries on SimPU, not a second implementation.
   - The domain keeps owning layers and selection.
   - Viewer state is sent once per snapshot, not duplicated between the domain and the section.
   - The domain's own card is hidden on stages whose card declares `uses viewer`.
10. Per-kind `IToolRefResolver`s run on SimPU:
    - layer ids against the DiaCellLayers registry;
    - params against the DiaAttribute sidecar;
    - commands against the DiaAPI command list;
    - metrics against MetricRegistry.

    A dead reference appears under `unresolved` with one logged warning (AC 8 of the Dia spec). The permissive resolver is removed.
11. A section whose owner is not loaded in a stage is absent. Cards that declare `uses` for it get the "missing" chip.
12. `Cluiche/Assets/CoW/Global/Presentation/UI/debug-panel.html` gains the section strip, `uses` chips with the red "missing" chip, and the tools block, matching the CluicheTest copy and mockup v2. Existing CoW panel behaviour is unchanged. The user checks it visually in Ultralight, and the CluicheTest panel is re-checked after the move.
13. Tests (GoogleTest) cover:
    - packing sections and domains together;
    - sections dropped on budget, with the flag set;
    - section command routing on Sim, and unknown ids falling through to domains;
    - each CoW section's data-to-JSON mapping;
    - a section being absent when its owner is not loaded;
    - each resolver's resolved and dead cases.

    E2E boot smoke runs on one CluicheTest stage and one CoW stage, each showing the strip with no log errors.
14. An exhaustive test pass and an observation scan close the feature (plan tasks).

## API Design

```cpp
// Dia (extension of an existing function, signed off by the user 2026-12-08):
namespace Dia::VisualDebugger::Console
{
    // DomainStateSnapshot gains a separate sections region (offset + length) in the same buffer;
    // PackDomainStates gains an optional const DebugSectionRegistry* + const IToolRefResolver*
    // and packs sections first. Exact shape fixed in the plan.
}

// CluicheGameBaseline:
//   VisualDebuggerModule: owns DebugSectionRegistry + BuildSection; GetSectionRegistry() for Sim modules;
//                         passes the registry to the publisher; routes section ids in DrainPendingCommands.
//   DebugPanelPageModule: drops its registry; forwards the snapshot's sections region to updateSections.
//   DebugSectionBridge:   RouteSectionCommand reused on Sim; BuildSectionsPayload retired or reused by packing.

namespace Cluiche::CoW::DebugSections
{
    class WorldSection  : public Dia::VisualDebugger::ISection { ... };
    class ClockSection  : public Dia::VisualDebugger::ISection { ... };
    class HealthSection : public Dia::VisualDebugger::ISection { ... };
    class ViewerSection : public Dia::VisualDebugger::ISection { ... };   // view of CellLayerViewerDomain
    class CowToolRefResolver : public Dia::VisualDebugger::IToolRefResolver { ... };
    class CowDebugSectionsModule : public Dia::ApplicationFlow::SimModule { ... };  // registrar
}
```

Names are finalised in the plan.

## Tasks

| # | Task | Description |
|---|------|-------------|
| 1 | Snapshot carries sections (Dia) | Sections region in `DomainStateSnapshot`, `PackDomainStates` packs sections first within the shared budget, truncation flag (AC 2) |
| 2 | Move registry to Sim | `VisualDebuggerModule` owns registry + `build`; section command routing on Sim; `DebugPanelPageModule` forwards the sections region only; CluicheTest re-check (AC 1, 3, 4) |
| 3 | CoW `debug-panel.html` re-sync | Port strip, chips, tools block from the CluicheTest copy (AC 12) |
| 4 | CoW registrar + resolvers | `CowDebugSectionsModule`, `CowToolRefResolver` over real registries (AC 5, 10, 11) |
| 5 | `clock` section | AC 6 |
| 6 | `world` section | AC 7 |
| 7 | `health` section | AC 8 |
| 8 | `viewer` section | View of `CellLayerViewerDomain`, no duplicate state, hide the domain card when `uses viewer` (AC 9) |
| 9 | Exhaustive test pass + E2E boot smoke | AC 13, 14 |
| 10 | Observation scan, spec-done, unblock WeatherTestbed row 33 | |

## Binding Decisions

| Decision | How this feature complies |
|---|---|
| PD-011 layers point down | CoW uses Dia's `ISection` / registry; the Dia change (task 1) adds no game vocabulary and no upward dependency. |
| PD-012 modules and wiring stay in the application | `VisualDebuggerModule` is existing baseline wiring; the registrar and all CoW `ISection` implementations live in CoW; Draoi is untouched. |
| PD-014 Dia has no gameplay vocabulary | The snapshot extension is generic ("sections"); section ids are registered by the application. |
| PD-015 tool tiers | Sections are in-game views and ephemeral; they only trigger shared commands and write no content files. |
| Standing rule: game logic on SimPU, PU boundaries are streams, no singletons | Registry, sections, resolvers and contributions run on SimPU; only the snapshot crosses to Main on the existing FrameStream, commands return on the existing EventStream; modules find `VisualDebuggerModule` by `ModuleRef`. |
| Escalation rule (Dia changes need sign-off) | Task 1 extends the existing `PackDomainStates` / `DomainStateSnapshot` in `Dia/DiaVisualDebugger/Console/` (no new header); signed off by the user 2026-12-08 with spec approval. |
| AD-001 (sign-off for CluicheGameBaseline / game assets) | Tasks 2 and 3 edit CluicheGameBaseline and a CoW asset; signed off by the user 2026-12-08 with spec approval. |

## Open Design Questions

Resolved 2026-12-08:

1. **Where sections live:** on SimPU in `VisualDebuggerModule`, beside domains. The registry in the Main-only panel module was a placement mistake in the Dia feature's task 6.
2. **Transport and payload:** the existing interest-gated, budget-capped domain snapshot; no new stream and no rate cap.
3. **Resolvers and contributions:** run on SimPU beside the registries they read.
4. **Viewer:** a view of `CellLayerViewerDomain`, with its state sent once.

Still open:

5. **Sections vs domains as one concept.** A section is structurally a domain without drawers. Keeping `ISection` separate (as decided in the Dia spec) costs a second packing loop and a second routing check. If a third pass over this code is needed, consider folding sections into `IDebugDomain` with a "shared" flag.
