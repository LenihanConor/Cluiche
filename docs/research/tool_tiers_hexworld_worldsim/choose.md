# Research: Choice — Tool Tiers for the HexWorld World-Sim Stack

**Date:** 2026-12-04
**Chosen candidates:** C1, C2, C3, C5, C6, C7, C8, C9 (all except C4 Headless sim CLI and C10 Embedded 3D viewport)

Evaluate was skipped by user choice: the candidates are pieces of one direction the user had already set. The user chose the set and accepted the recommended build order.

## Rationale
Together these deliver the direction: one tier rule (C1) and one action surface (C6); one shared runner (C2) used by the editor (C3), testbeds and tests (C7); one map view (C5) for editor and Inspector; authoring moved into CluicheEditor (C8); and launch-and-attach (C9) as the 3D view. C1 is docs-only and goes first because nearly every affected spec is Approved but unbuilt.

## What Was Ruled Out
| Candidate | Reason not chosen |
|-----------|------------------|
| C4 Headless sim CLI | Verdicts run as GoogleTests (C7) and the editor runs sims in-process (C3); revisit only if long runs hurt the editor |
| C10 Embedded 3D viewport | Launch-and-attach (C9) covers 3D; parked |

## Build Order
1. **C1 + C6 rule:** PD-015 and the spec sweep (started 2026-12-04).
2. **C2** shared runner → **C7** baked test worlds + `SLOW_` GoogleTest verdicts → **C5** hex map view → **C3** in-process editor sim host → **C8** world authoring in T-2.
3. **C6 mechanism** (command tags observe / control / destructive, Inspector confirmation, remote-command log) and **C9** (DiaViewLaunch Features 1–3 + editor "open in testbed with this content") can run alongside step 2; C6 must land before the Inspector sends destructive commands.

## Build Order (amended 2026-12-04, audit)
Source: audit.md. Set after the audit, in addition to the order above:
1. **Dia:** section registry and tool descriptors (each system describes its tools once; tiers render them), session recording (generic session folder format), command tags (observe / control / destructive).
2. **World Tooling** (CoW): shared runner, test worlds, one map view family on `CellGridCanvas`.
3. **T-1 Inspector in 8 items:** shell and sources (Live or Session), Trends, Seasons, Breakdown and distribution, Map workspace, Compare, Why panel, Commands.
4. **T-2 Editor as two plugins plus a Run action:** CoW Data Editor, CoW World Authoring, and "Run N weeks" writing a session folder that opens in the Inspector. Sim Lab later.

## Pre-Spec Commitments
- No in-game editor. Only CluicheEditor writes content to the source tree; in-game tweaks are ephemeral.
- Inspector may trigger shared commands; it never writes content files.
- Every debug-card action is a shared (DiaAPI or sim-hosted) command; `IDebugDomain::OnCommand` only for view-local toggles.
- Editor runs sims in-process through one shared runner that testbeds and GoogleTests also use.
- Editor world view is a 2D cell map over `CellGridCanvas` (sources: file, editor run, live mirror); 3D is launch-and-attach.
- Test worlds are baked terrain-only bundles; verdicts are `SLOW_` GoogleTests, not card lines.
- A world without a system is expressed by `.diaapp` wiring plus scripted inputs.
- GDD changes go to the GDD session as fold-back text.

## Next Step
After the sweep: `/spec-system` World Tooling (CoW: C2, C3, C5, C7), T-2 feature specs for C8, a Dia feature spec for the C6 mechanism, and `/implement` DiaViewLaunch Feature 1 for C9.
