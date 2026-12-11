# Implementation Plan: Debug Section Registry and Tool Descriptors

**Spec:** @docs/specs/applications/dia/systems/diadebugdomain/debug-section-registry.md
**Status:** Done

## Rules for every task

- One subagent per task, brief per `.claude/skills/dispatch.md` (link headers by file + symbol, inline decisions). Run the Stage 0 mechanical gate on every DONE report, then spec compliance, then code quality.
- Commit after each task with the plan row updated in the same commit (`dia docs plan`). The user commits when subagent commits are denied.
- New public API is TDD: quote RED before GREEN. Fresh quoted run output for every code task.
- Scoped runs while iterating: `dia run googletest --layer dia --filter="*Section*" --shards 2`. One full Dia-layer run at close-out. No mutation checks, no sanitizer, no Release gates.
- Speed-up pass: tasks 1-4 are all in one directory and one test file family, so they run strictly in series (shared headers and vcxproj). The only parallel pair is task 5 (mockup check) with task 1.
- Files go in `Dia/DiaVisualDebugger/Domain/` and are wired with `dia docs vcxproj-add DiaVisualDebugger "Domain\\<File>" --filter Domain`. Tests go in `Dia/Tests/DiaTests/DiaVisualDebugger/` (new vcxproj entries via the same command for DiaTests).

## Implementation Patterns

Follow the existing neighbours in `Domain/`:

- **Registry shape:** mirror `DiaDebugDomainRegistry` (`Domain/DiaDebugDomainRegistry.h`): value type owned by the panel module (not a singleton, no `GetStatic`), `#ifdef DIA_DEBUG` guard, `Register/Unregister/Find/VisitAll/GetCount/Clear`. Differences: duplicate registration returns `false` and calls `DIA_LOG_ERROR` (no assert); registration order is kept in a vector with an id-to-index lookup so iteration is stable (domain registry uses unordered maps, which are not).
- **Section interface:** mirror `IDebugDomain` (`Domain/IDebugDomain.h`): `GetJSONState(Json::Value& out)` and `OnCommand(StringCRC, const Json::Value&)`, no draw methods (SD-004). The spec sketch says `JsonWriter`; the code uses `Json::Value`, so use `Json::Value` and amend the spec sketch in task 1.
- **Not derived from IDebugDomain** (Open Q 1, confirmed 2026-12-08): `ISection` is a separate small interface so `uses` resolution stays simple and `IDebugDomain` is untouched. A section may still be a domain's backing object via composition.
- **Contributions** (Open Q 2, confirmed 2026-12-08): a contribution carries the contributor's `StringCRC`; `RemoveContributions(StringCRC)` removes all of that owner's rows. No RAII handle, because systems unregister explicitly in module shutdown, matching `Unregister(IDebugLayerRegistry&)`.
- **Descriptor references** (Open Q 3, confirmed 2026-12-08): `WriteJSON` validates each reference through a caller-supplied resolver (like `ISchemaKeyResolver` in `Domain/`), emits resolved entries, and lists dead ones under an `unresolved` array plus one `DIA_LOG_WARNING`. It does not silently drop them.
- **Health and logs:** registry implements `IHealthReporter` (section count, duplicate rejections, missing-uses count). Logs via `DIA_LOG_*` per the neighbouring modules.
- **Naming:** `Dia::VisualDebugger` namespace, `m` members, `k` constants, `StringCRC` ids, DiaCore containers where they integrate (the neighbouring registry uses `std::`, so either is acceptable here; match `DiaDebugDomainRegistry`).
- **Tests:** stub `ISection` and a stub resolver in `Dia/DiaVisualDebugger/Testing/` (test helpers ship with the library), tests in `Dia/Tests/DiaTests/DiaVisualDebugger/TestDebugSectionRegistry.cpp` etc.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | **RED/GREEN:** `ISection`, `DebugSectionRegistry` (Register/Unregister/Find/VisitAll/Clear, duplicate rejected + logged, stable order, `IHealthReporter`), stub section in `Testing/`; amend spec JSON sketch to `Json::Value` | AC 1, 2, 5 | Done | sonnet | New Dia headers in DiaVisualDebugger/Domain: placement signed off 2026-12-08; ISection + DebugSectionRegistry; RED (LNK2019) then GREEN 15/15; dia check deps clean; spec JSON sketch amended to Json::Value |
| 2 | **RED/GREEN:** `CardDescriptor` (`uses` list) and `Resolve` returning ordered sections plus missing ids; log missing once per card + id | AC 3, 4, 5 | Done | sonnet | Unregister then resolve flags missing; CardDescriptor/ResolvedCard + Resolve; missing logged once per card+id; RED LNK2019 then GREEN 27/27 (suite DebugSectionResolve in TestDebugSectionRegistry.cpp); deps clean |
| 3 | **RED/GREEN:** `ToolDescriptor` (layers, overlays, params, commands, metrics, cell rows, by reference) and `Contribute` / `RemoveContributions` merge in registration order | AC 6, 7, 10 | Done | sonnet | Check the descriptor does not make any `DiaXxx` depend on the debugger (`dia check deps`); ToolDescriptor, SectionContribution, registry Contribute/RemoveContributions/descriptors; RED LNK2019 then GREEN 47/47; deps clean |
| 4 | **RED/GREEN:** deterministic JSON for sections and descriptors (`WriteJSON`, resolver, `unresolved` list) | AC 8 | Done | sonnet | Same input gives byte-identical text; no panel-specific fields; DebugSectionJson: WriteToolDescriptorJSON/WriteSectionRegistryJSON/WriteDescriptorsJSON + IToolRefResolver; RED LNK2019 then GREEN 61/61; ids numeric CRC, only systemName is a string; deps clean |
| 5 | Mockup gate: confirm `mockups/multi-panel-layout-v2.html` is the approved visual and list what `debug-panel.html` must change (shared section strip, card `uses` chips) | visual acceptance by the user | Done | haiku | Mockup `multi-panel-layout-v2` approved by the user 2026-12-08; recorded in the spec. Remaining: list the debug-panel.html changes when task 6 starts |
| 6 | `DiaDebugPanel` integration: panel module owns the registry, pushes `sections` JSON, `debug-panel.html` draws each section once and renders cards from descriptors, section commands route to `ISection::OnCommand` | AC 9; `dia run cluichetest` boots; user visual check | Done | sonnet | After 4 and 5. Touches `CluicheGameBaseline`/CluicheTest assets: needs AD-001 sign-off, ask the user before dispatch. JS cannot be run in Ultralight by the agent; AD-001 signed off 2026-12-08. DebugSectionBridge + panel module owns registry + updateSections + CluicheTest debug-panel.html strip/chips; RED 4/12 then GREEN 12/12, headless Chrome 17/17, boot smoke OK. User visual check in Ultralight passed 2026-12-08. CoW debug-panel.html copy needs re-sync |
| 7 | Exhaustive test pass: gap audit against the 11 ACs, edge tests (empty registry, duplicate, unregister during visit, missing sections, contributor removed, 100+ sections), full Dia-layer run once | AC 11 | Done | sonnet | No mutation checks. Explicit task per standing rule; AC-to-test map done, 20 edge tests added (no bugs found); scoped dia 81/81; full dia layer 15110 ran 0 failed; cluiche bridge 12/12; deps+arch clean |
| 8 | Observation opportunity scan, implement High findings; `dia docs spec-done`; update the backlog row and the CowTestbedHost / WeatherTestbed row 33 unblock notes | none | Done | haiku | Suggestions only for Low findings. Say fix / promote / drop for each remaining gap; Observation scan: no High findings (DIA_LOG_ERROR/WARNING on failure paths, IHealthReporter registered, DIA_TRACE_ZONE on PushSectionsToPanel). Low: payload is built every frame before the identical-check (no DIA_PROFILE_SCOPE/metric); permissive resolver in baseline. Gaps: CoW html re-sync + CoW registrations + real resolvers promoted to backlog row; Low items stay here. Spec Done, backlog row moved to history |

## Order and parallelism

1 and 5 in parallel. Then 2, 3, 4 in series (shared files). 6 after 4 and 5. 7 and 8 last.

## Closes / unblocks

- CoWTestbedHost shared-section row (`cowtestbedhost.md` line 45) and WeatherTestbed `stage-and-world.plan.md` row 33 (still also needs the CoW registrations and mockup sign-off).
- DiaCellLayers `viewer` section registration.
