# Cluiche Backlog

These are backlog items that are for another day, not today, i dont need the ai knowing about it all the time. I will promote as i see fit. 

### Deferred

| # | Item | Notes |
|---|------|-------|
| 6b | Extract AutomationModuleBase into DiaAutomation | Evaluate from working code after 2+ apps use it |
| DiaRig3D system | feature spec exists (`skeleton-and-pose.md`) | Needs `/spec-system` — Bone3D, Skeleton3D, Pose3D, FK, `SkeletonComponent3D`, `Rig3DAsset`. Mirrors DiaRig2D. |
| DiaAnimation3D system | feature spec exists (`clip-and-player.md`) | Needs `/spec-system` — AnimationClip3D, ClipPlayer3D, STEP/LINEAR/CUBICSPLINE, `AnimationComponent3D`. glTF animation import is build-time only. |
| DiaStateMachineEditor system | TBD | Needs `/spec-system` — editor plugin for state machine visual debugging + design-time editing. Depends on DiaStateMachine ✅, DiaEditor |
| DiaSkinning3D | TBD — needs `/spec-system` | `skinning-palette` feature already Approved; needs own system spec. SkinningManager, per-frame Matrix34 palettes, `skinningPaletteIndex` on draw commands. | DiaAnimation3D, DiaGraphics3D |
| Dia | E2E health: scenario pass remainder + checkpoint runner | Task | **Part 1, scenario pass remainder:** **Partly done 2026-11-19, cancelled by user (low value).** Done: failure output shows stdout + session log path, `dia test e2e` builds first (`--no-build` to skip), fail-fast on crash before connect, comma-separated `--scenario`; fixes for PickingModule null camera, Scene2D validation, TestStageModuleBase linger, EntityModule destroy-on-stop, assetruntime/scalarfield/celllayers scenarios (`3d83a4359..b66e0155e`). **Still open:** `test_discover_stages` full-run timeout, `geometry2d` first-entry timeout, `mesh3d_render_system` and `entityspatial` failing alone, CellLayers re-entry flake (may be fixed by the EntityModule change; unmeasured), and a CoW E2E scenario (an unfinished `test_worldgen_launch.py` + `plans/cow/default.json` edit are uncommitted in the tree). Re-open only when E2E is next needed **Part 2, AutomationService checkpoint runner:** **Spec amended and plan written 2026-11-19 (8 tasks, none started; deferred, low practical risk).** Sim-side `SimCheckpointRunnerModule` publishes a `CheckpointSnapshot` FrameStream; `RunCheckpoint` serves it (pending/stale/not-found); Sim-owned tagged by owner PU affinity inside `RegisterCheckpoint` (no call-site changes); also fixes the cross-thread registration write from `TestStageModuleBase`. AD-001 sign-off given. **Open design questions to answer before plan Task 4:** evaluate every Sim frame vs on demand; heartbeat when paused; exception catching and re-evaluation after pass. Its last task is a full E2E run, which needs the E2E row above healthy | [triage](triage/loose-ends-triage-2026-11-19.md) ; [checkpoint-registry.md](specs/applications/dia/systems/diaautomation/checkpoint-registry.md) + [plan](specs/applications/dia/systems/diaautomation/checkpoint-registry.plan.md) | Part 1: — ; Part 2: E2E baseline |
| Dia | DiaViewLaunch | System | **System spec + Features 1–3 Approved 2026-11-10, no plan or code.** Open one Inspector view of a running game from the CLI, already connected and in state, or get its data as JSON. **Ready now:** (1) game discovery record (`discovery.json` in the observation session folder, liveness by pid + process start, `ObservationSessionService`, `"port": "auto"`, `dia query games`); (2) connection token (URL token checked in the WebSocket validate handler, 403 on miss; editor, E2E and GoogleTests adopt it; `dia launch --no-auth`; stays locked without a record); (3) shared debug client + `dia query` (client moves from E2E into `dia_cli/utils`, optional echoed `request_id`, exit codes 0–6, `--list`, `reply_too_large`). Build order 1 → 2 → 3. **Not specced yet:** (4) `ViewRequest` + `dia view` (`--launch`), (5) view-state contract (editor bridge fix done 2026-11-13), (6) headless `Dia/DiaPluginHost` (spike-gated; Edge `--app`), (7) editor focus mode (fallback). **AD-001 sign-offs for Feature 1 given 2026-11-16** (DiaDebugProtocol `Discovery/`, DiaWebSocket/DebugServer `GetBoundPort` + `auto`, DiaApplicationFlow `ObservationSessionService`). **Next:** `/implement` Feature 1. Perf Inspector spec still owes a host-neutral UI statement | [diaviewlaunch.md](specs/applications/dia/systems/diaviewlaunch/diaviewlaunch.md); [discovery-record.md](specs/applications/dia/systems/diaviewlaunch/discovery-record.md), [connection-token.md](specs/applications/dia/systems/diaviewlaunch/connection-token.md), [debug-client-and-query.md](specs/applications/dia/systems/diaviewlaunch/debug-client-and-query.md) | DiaDebugServer, DiaWebSocket, DiaObservation, DiaEditor (Done); research [editor_deep_link_launch/summary.md](research/editor_deep_link_launch/summary.md) |



## E2E Orchestration Stack

Architecture redesigned 2026-05-20. Source of truth: **[docs/research/e2e_testing/design-decisions.md](research/e2e_testing/design-decisions.md)**.



## CoW: Features to Be Designed (GDD)

Testbeds whose design is not yet locked, from `TestbedRoster.md`. When a piece is locked, cross it out (`~~like this~~`); when every piece is, add the testbed's Testbed row to **Spec Work Needed → CoW**, remove it here, and log it in BACKLOG-HISTORY.md under "CoW: Designed in the GDD". Testbeds already locked (F-2, S-1, S-2, S-3, V-1) are not listed.

| # | Testbed | Absorbs (cross out when designed) | Notes |
|---|---------|-----------------------------------|-------|
| S-5 | Lineage & Hearth | Single Hearth · Hearth Economy & Lifecycle · Breeding & Drift | The dependency graph's B4/B6/C6 bucket. Depends on S-4 |
| S-6 | Dynasty | Command Chain · Clans & Politics · Apotheosis (late-game preset) | Heaviest testbed; command may split off. Depends on S-5 |
| S-7 | Endurance | Swarm & Scale · History & Save | Stress load, long-run history and save paging. Depends on S-1 to S-6 |
| V-2 | Overlays & Effects | Fog of war · Territory overlays · D3 consequence overlays | |
| V-3 | Dragon & Nest Visuals | Dragon Visuals · Nest Diorama | Genome-to-visual, lifecycle stages. Was "V-2" in the old backlog. Depends on V-1 |
| V-4 | UI & Interaction | UI kit · Input · Lineage View · Event Readability (canned events first, then live) | Was "V-3" in the old backlog. Depends on F-1 and the bus recorder (canned data) |
| A-1 | Audio | none listed | Ambient soundscape, notification sounds, time-speed-aware audio. Dia has no audio module, so the Dia spec comes first (main backlog, [dia-needs.md](specs/applications/cow/dia-needs.md) #5) |
| G-1 | First Playable | Front End · every testbed's real-visuals toggle switched on | Replaces the `FrontEnd` stub; needs all testbeds |



## Spec Work Needed (Draft or unset — review/approve before building)

| Project | Item | Spec | What's needed |
|---------|------|------|---------------|
| Dia | Audio module | — | Needs a Dia spec first; Dia has no audio module. CoW needs it for its A-1 Audio testbed |
| Dia | RenderTestPlugin (CluicheEditor) | — | Needs `/spec-system` — visual debugger panel: wipe slider, region grid, expectation authoring, AI triage panel, render targets. DiaRenderTest CLI Pipeline ✅ unblocked. Mockup: [render_test_debugger_mockup.html](research/render_offline_test/render_test_debugger_mockup.html). Research: [render_offline_test/summary.md](research/render_offline_test/summary.md) |