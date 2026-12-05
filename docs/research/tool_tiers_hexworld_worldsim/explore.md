# Research: Explore — Tool Tiers for the HexWorld World-Sim Stack

**Session date:** 2026-12-04
**Folder:** docs/research/tool_tiers_hexworld_worldsim/

## Problem Space Overview

The CoW world-sim stack (terrain, weather, hydrology, ecology, succession) has grown its tooling testbed by testbed. Each testbed card ended up doing four jobs: visualising the sim, tuning it live, authoring and saving content (`save_as`, bake, start-state paint), and judging it (live check lines, "verdict-eligible" worlds, in-stage headless runs). Test worlds are regenerated from S-1 preset + seed, so a change to terrain generation can invalidate weather and hydrology tests (hence prechecks and "invalid world, re-pick the seed"). The S-2.6 hydrology card mockup made this visible, and the user rejected the shape.

The user's direction (2026-12-04) drops the in-game editor entirely and keeps three tiers: **CluicheEditor** authors content offline and runs the sim against it; **CluicheInspector** is the live, connected debugger that shows data over time and may trigger actions remotely; **in-game debug** is visualisations plus a debug menu, and its actions are the same commands the Inspector can send. The editor's hex-world view is a 2D cell-layer map (option A); the real 3D view is launch-and-attach. Test worlds become baked bundles and verdicts move to headless/GoogleTest.

This matters because almost every approved world-sim spec encodes the old model (author in the testbed, Inspector read-only), but little of it is built. The decision is cheap now and expensive after the S-2.5 / S-2.6 / S-3 / S-3.5 / F-3 plans start.

## Existing Approaches

- **Editor + Play-in-Editor (Unreal/Unity):** one process hosts authoring and a runnable game view. Powerful, but couples the editor to the full runtime.
- **Separate tool + live link (Frostbite, many in-house engines):** editor authors data; a running game connects back for hot reload and inspection. Matches DiaDebugServer.
- **Headless simulation tools (Dwarf Fortress world gen, Factorio map preview, Houdini PDG):** the authoring tool runs the pure sim on a config and shows a 2D/thumbnail result; no game loop needed.
- **Remote debug consoles (Remotery, Tracy, Unreal Insights + console):** a live viewer that can also send console commands to the target.
- **Golden-file / fixture testing:** frozen inputs (baked worlds) checked into the repo, with explicit regeneration ("re-bake") when the generator changes.

## Design Axes

| Axis | Options | Notes |
|------|---------|-------|
| Where authoring lives | In-game card · CluicheEditor plugin · both | Direction: CluicheEditor only. F-3 save_as stays as the service the editor calls |
| How the editor runs a sim | In-process (plugin links Draoi) · headless child process (dia CLI) · attached live game | Plugins are native static libs, so in-process is possible |
| Editor world view | 2D cell map (A) · launch-and-attach (B) · embedded bgfx (C) · streamed (D) | A chosen; B for 3D; C later; D rejected |
| Inspector power | Read-only · allow-list · full command access with policy | Direction: may trigger commands |
| Action surface | Panel-only card commands · shared DiaAPI / sim-hosted commands | Today cards use a separate `IDebugDomain::OnCommand` path |
| Test inputs | Preset + seed regenerated · baked terrain-only bundles | Direction: baked bundles |
| Where verdicts run | In-game check lines · in-stage headless job · GoogleTest / CLI | Direction: GoogleTest / CLI |
| Optional systems | Bundle flag · `.diaapp` wiring + scripted inputs | Direction: wiring; bundle only picks packs |
| Tier rule home | Quoted in each spec · one platform/CluicheEditor decision | Today it lives only in a memory and quotes |

## Known Tradeoffs

- **In-process sims in the editor** give instant iteration but pull the sim's dependency tree into the editor exe (DiaAttribute → DiaEntity/DiaSaveGame/DiaValueSchema; DiaPathfinding → DiaSimTime). A headless child process isolates crashes and dependencies but adds file I/O and latency.
- **Editor-side sim vs testbed sim** can drift: the editor must run the same Draoi `Runner` code the testbed adapter runs, or results won't match the game.
- **Baked worlds** remove S-1 coupling but go stale silently unless re-bake is explicit and the bundle records the terrain hash (F-3 already has staleness rules).
- **Remote-trigger Inspector** is more useful but blurs "observe" vs "control"; it needs a policy (which commands, confirmations, what is recorded) rather than "read-only".
- **Dropping in-game authoring** removes quick "tweak and save" in the game; tweaks in-game become ephemeral unless exported.

## Known Pitfalls (C++ / game engine context)

- Linking sim libraries into a CEF host: static-init order, CRT/threading settings, and the editor's own module set must not collide with game modules (Draoi has no modules, which helps, per PD-012).
- Two command paths (`IDebugDomain::OnCommand` vs DiaAPI/sim-hosted) mean an action added to a card is invisible to the Inspector unless rules force cards onto shared commands.
- 16 KB DebugServer reply cap and 1,000-cell chunks: whole-world live maps need chunked pulls or a topic stream; an editor in-process run has no such cap.
- Determinism: an editor run with `SerialExecutor` and a game run with the parallel executor must produce identical results, or editor previews lie.
- Stale built code: S-1's in-game terrain panel is built (task 17 Done); reversing SD-S1-001 leaves code to retire or re-label.

## Cluiche-Specific Opportunities

### Relevant Existing Modules
| Module | Relevance |
|--------|-----------|
| DiaEditor (`IEditorPlugin`, `LiveConnectionPluginBase`, `WebUIBridge`) | Plugins are native static libs linked into CluicheEditor.exe; can link Draoi; live plugins get a game connection |
| DiaEditorUI (`CellGridCanvas.tsx`, `cells.ts`, `ramps.ts`) | Hex/rect cell canvas already built and exported; unused. Option A is mostly done |
| DiaDebugServer + `GameConnectionManager` | WebSocket link; `SendCommand` already executes DiaAPI and sim-hosted commands remotely; `list_commands` merges catalogues |
| DiaCellLayers (`MirrorQueries`, `ViewStatePublisher`) | Game half of the cell-layer mirror is built (`cells.layer.list/values`, `cells.view.state`); no editor plugin yet |
| DiaVisualDebugger (`IDebugDomain`, Console, `DomainStateQuery`) | In-game visualisation tier; console uses shared DiaAPI; card `OnCommand` is panel-only; `debug.domain_state` readable remotely |
| CluicheGameBaseline `DebugPanelPageModule` | Ultralight in-game panel host (debug menu) |
| DraoiHexWorldWeather (`WeatherRunner`), DraoiHexWorldTerrain (`GenerateWorld`, `WorldFiles`) | Pure, executor-injectable; already linked by GoogleTests (non-game exe) so editor linking is proven feasible |
| DiaParallelExecutor (`SerialExecutor`), DiaCellHistory (`HistoryExporter`) | Headless runs and history dumps for editor/CLI |
| DiaViewLaunch (spec only) | Discovery record, `dia view`, editor focus mode: the launch-and-attach path |
| `dia launch --stage --preset` | Exists today; editor does not launch games yet |

### Platform Decision Constraints
| Decision | Implication for this topic |
|----------|---------------------------|
| PD-001 StringCRC | Command and layer ids stay StringCRC on the C++ side; names cross the wire as strings |
| PD-002 PU/Phase/Module | Editor-side sim runs must not need a SimPU; Draoi runners are plain calls, so fine |
| PD-004 No STL in public APIs | Any new editor-host or runner API follows Dia containers |
| PD-007 C++20 | No constraint |
| PD-009 out/<App>/ | Headless run output and editor scratch results go under `Cluiche/out/`, not the asset tree |
| PD-010 .diagame/.diastage | Editor resolves the project and test bundles from `.diagame`; stage launch presets can't change module set, so "world without weather" is a separate `.diaapp`, not a preset |
| PD-011/PD-012/PD-013 Draoi | The reason in-process editor sims are possible: sims are content-free, module-free, scheduler-agnostic. Wiring stays in the app, so the editor needs its own thin adapter or a shared CoW-side "runner config" |
| PD-014 Dia agnostic | A generic "editor sim host" or cell-map plugin in Dia must carry no world vocabulary; world-specific views live in `CoW/Editor` |

### Spec impact (from survey)
| Spec | Status / built? | Conflict |
|------|-----------------|----------|
| F-3 World Assets | Approved, not built | Goal 2, Non-Goal "offline editor", AD-005 (authoring is a panel card), Feature 5 Save/Bake in card |
| S-1 World Generation | Done, **built** (panel task 17) | SD-S1-001 live terrain editor in game, SD-S1-011 save from running tool, GDD decision 3 (needs GDD fold-back) |
| S-2.5 Weather Patterns | Approved, not built | Live check lines as verdict, in-stage headless runner, preset+seed curated worlds + scout |
| S-2.6 Rivers & Floods | Approved, not built | Preset+seed worlds + prechecks, verdict-eligible in card, live check lines; `SLOW_S26Verdict` GoogleTest already fits |
| S-3 Ecology / S-3.5 World Sim | Approved, not built | S-3 tune-and-save in card; S-3.5 Author mode is a 7-step in-game authoring rail; Regression mode in-stage |
| T-1 World Sim Inspector | Approved, not built | "never edits", allow-list forbidding run/baseline commands, "Inspector reads, never tunes" in 7 features |
| T-2 World Data Editor | Approved, not built | Non-Goals "running the simulation", "runtime tuning"; already has hex `CellGridCanvas` cell editor |
| V-1 Look-Dev Panel | Draft | In-game panel saves style/presets |
| DiaViewLaunch | Approved, not built | VL-008 Inspector-tier only; tier wording |
| CluicheEditor app spec | Approved | No tier rule; Non-Goal "asset authoring" needs clarifying for world data |
| DiaAssetRuntimeInspector, DiaAIInspector | Dia specs | Read-only decisions; may stay read-only (generic) |
| F-1 harness | Done, built | No conflict; it is the in-game debug tier |

## Open Questions for Ideation

- Where does the tier rule live canonically: a platform decision (PD-015), a CluicheEditor app decision, or a CoW decision? It applies to all games, so platform level looks right.
- Editor sim hosting: in-process plugin linking Draoi, a headless `dia` runner the editor calls, or both (in-process for preview, headless for long runs and verdicts)?
- Which code owns the "run this sim on this config" glue so editor, testbed adapter and GoogleTest call the same thing? (A CoW-side runner config library, not a module.)
- Remote-trigger policy for the Inspector: everything in `list_commands`, or tagged commands (observe / control / destructive) with confirmation?
- Should card actions be forced onto shared commands (retire panel-only `OnCommand` for actions, keep it only for overlay toggles), and is a `debug.domain_command` bridge needed?
- One shared cell-map plugin (editor files + editor sim run + Inspector live mirror) or separate views over the same `CellGridCanvas`?
- What happens to the built S-1 in-game terrain panel: keep as a testbed "regenerate" debug tool without save, or retire?
- Baked test-world set: who bakes, where they live (`Global/Worlds/` vs a test-fixture folder), and how re-bake is triggered and reviewed.
- Spec migration order: amend specs in one sweep, or per system as each is planned?
