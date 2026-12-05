# Research Summary — Tool Tiers for the HexWorld World-Sim Stack

**Session folder:** docs/research/tool_tiers_hexworld_worldsim/
**Date:** 2026-12-04

## One-Line Answer
Three tool tiers and no in-game editor (PD-015): CluicheEditor authors content and runs sims on it, CluicheInspector debugs a live game and may trigger shared commands, in-game debug visualises and tweaks; the affected world-sim specs are amended to match before any of them is built.

## Journey
1. **Explored:** Most world-sim specs encode "author in the testbed, Inspector read-only, verdicts in cards", but almost none is built. The editor can link Draoi sims natively and already ships an unused hex `CellGridCanvas`; the Inspector can already send commands; in-game card actions are a panel-only path.
2. **Ideated:** 10 candidates from the rule itself (S) to world authoring in the editor (L) and an embedded 3D spike.
3. **Evaluated:** Skipped by user choice; the recommended build order was accepted directly.
4. **Chose:** All candidates except C4 (headless CLI) and C10 (embedded 3D); C1 (rule + spec sweep) goes first because it gates the rest and is docs-only.

## Chosen Work Item
**Name:** Tool tiers programme: C1, C2, C3, C5, C6, C7, C8, C9
**Home module:** Platform spec (PD-015) and spec sweep; CoW World Tooling system (C2, C3, C5, C7); T-2 World Data Editor (C8); DiaVisualDebugger/DiaDebugServer/DiaAPI (C6 mechanism); DiaViewLaunch (C9)
**Suggested spec type:** Platform amendment + one System (World Tooling) + T-2 features + one Dia feature (C6)
**Estimated size:** L overall (C1 is S)

## Build Order After the Sweep
1. **World Tooling system spec** (CoW): shared runner (C2) → baked test worlds + GoogleTest verdicts (C7) → hex map view (C5) → in-process editor sim host (C3) → world authoring in T-2 (C8).
2. Alongside: C6 mechanism (command tags, Inspector confirmation, remote-command log; before any destructive remote command) and C9 launch-and-attach (DiaViewLaunch Features 1–3 + "open in testbed with this content").
3. Not chosen: headless CLI (C4), embedded 3D (C10).

## Key Insights from Exploration
- Editor plugins are native static libs linked into CluicheEditor.exe; GoogleTests already links DraoiHexWorldWeather outside the game, so in-process editor sims are feasible. Watch the dependency tree (DiaAttribute, DiaPathfinding).
- `Dia/DiaEditorUI/src/CellGridCanvas.tsx` is built and unused; the DiaCellLayers game-side mirror is built (16 KB / 1,000-cell chunks).
- `GameConnectionManager::SendCommand` already runs DiaAPI and sim-hosted commands remotely; T-1's read-only stance is a spec choice, not a technical limit.
- Card actions via `IDebugDomain::OnCommand` are invisible to the Inspector; the shared-command rule fixes this.
- The one built conflict is S-1's in-game terrain panel (save/export/preset save); GDD decision 3 needs a GDD fold-back.

## Discarded Candidates
| Candidate | Why discarded |
|-----------|--------------|
| C4 Headless sim CLI | Not chosen; GoogleTests + in-process editor runs cover it |
| C10 Embedded 3D viewport | Parked; launch-and-attach covers 3D |
| Streamed game view (option D) | Rejected before ideation: cost and latency |

## References
- docs/research/tool_tiers_hexworld_worldsim/explore.md
- docs/research/tool_tiers_hexworld_worldsim/ideate.md
- docs/research/tool_tiers_hexworld_worldsim/choose.md

## Questions for World Tooling
(amended 2026-12-04, PD-015) These open questions were scattered across the amended specs. They are owned here and settled when the World Tooling system spec is written. Each source spec holds a one-line pointer.

1. **Who bakes the test worlds, and the list.** The set of neutral-named terrain-only bundles beyond `coast_range` and `dry_interior`, and the bake recipe. Was F-3 Open Design Question 2.
2. ~~**Bundle sizes.**~~ **Resolved 2026-12-04 (user):** Standard and Large are the game's sizes, so they must be options. Each test world is baked at all three sizes as separate bundles (`coast_range_small`, `coast_range_standard`, `coast_range_large`, same for `dry_interior`). Testbeds pick size by picking the bundle; there is no separate size control. Verdicts run at Small; Standard and Large serve performance readouts and game-scale viewing. Was S-2.5 system B, S-2.5 stage A, S-2.6 system A, S-2.6 stage A, and the S-3 size picker.
3. **Home of the bake-time prechecks.** Confirm the S-2.5 and S-2.6 precheck predicates live in World Tooling's bake step, not in a testbed. Was S-2.6 system B.
4. **Home of `baseline.json`.** Whether it moves from the testbeds (S-2.5 Feature 2, S-2.6) to the shared runner. Was S-2.5 system C and the S-2.6 hydrology-checks note.
5. **Preview and test parity.** Whether editor run previews use the same runner, seeds and bundles as the `SLOW_` verdicts. Was T-2 Open Design Question 3.
6. **Packs and start states for test worlds.** The shared worlds are terrain-only; do regression tests apply fixed packs and start states, or defaults. Was S-3.5 Open Design Question 1.
7. **Check ownership.** Where the scenario check list (`vocabulary.json`) and the Feature 3 loader tests live once checks run as `SLOW_` GoogleTests. Was S-3 Open Design Question 1.
8. ~~**Home of the shared hex map view.**~~ **Resolved 2026-12-04 (user, audit):** one map component family (in-game `viewer`, Inspector Map, Editor map) built on `CellGridCanvas`, a shared view library not owned by T-2. T-1's HexMiniMap becomes the Map workspace over it.
