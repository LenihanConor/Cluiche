# Research: Ideate — Tool Tiers for the HexWorld World-Sim Stack

**Input:** docs/research/tool_tiers_hexworld_worldsim/explore.md

The user has already set the direction (three tiers, no in-game editor, 2D editor map). Candidates are therefore the building blocks of that direction plus the real alternatives where explore left a choice open (in-process vs headless sim hosting, embedded 3D). Several candidates combine; evaluate ranks them as the first work item and a build order.

## Candidates

### Candidate 1: Tool Tiers Decision + Spec Sweep
**Home module/system:** Platform spec (new PD-015) + CluicheEditor app spec; amendments to F-3, S-1, S-2.5, S-2.6, S-3, S-3.5, T-1, T-2, V-1 look-dev, DiaViewLaunch
**Size:** S (docs only; ~1 week across specs)
**Description:** Write the tier rule once as a platform decision: CluicheEditor authors offline content and may run sims on it; CluicheInspector is the live debugger and may trigger commands under a policy; in-game debug is visualisation plus a debug menu; there is no in-game editor; every action is a shared command. Then amend each affected spec in one sweep: reverse F-3 AD-005 and its "offline editor" Non-Goal, reverse S-1 SD-S1-001/SD-S1-011 (GDD decision 3 goes to the GDD session), move S-3.5 Author mode into T-2, strip verdicts and preset+seed worlds from S-2.5/S-2.6/S-3, widen T-1 from "never tunes" to a trigger policy, lift T-2's "running the simulation" Non-Goal.
**Primary value:** Every later plan starts from the same rule instead of nine specs that encode the old one.

### Candidate 2: Shared World-Sim Runner Config
**Home module/system:** CoW-Shared `Cluiche/CoW/Shared/WorldRun/` (plain library, no module); extracted to Draoi later only if a second game needs it
**Size:** M
**Description:** One function family, "run these sims on this bundle for N weeks with this executor, write a history dump": resolves a `.cowworld` (terrain + packs), builds the Draoi runners (`WeatherRunner`, later hydrology/ecology) in the app's stage order, with scripted inputs for absent systems (world without weather = scripted water input). The editor, testbed adapters, the headless CLI and `SLOW_` GoogleTests all call it, so a preview in the editor and a verdict in a test run the same code with the same determinism.
**Primary value:** Removes the drift risk between editor previews, testbeds and tests.

### Candidate 3: In-Process Editor Sim Host
**Home module/system:** `Cluiche/CoW/Editor/` plugin (native half links Candidate 2 + Draoi packages); generic job/cancel plumbing in DiaEditor if needed
**Size:** M
**Description:** A CoW editor plugin that runs Candidate 2 on a worker thread inside CluicheEditor.exe with progress, cancel and a results cache, then publishes cell layers to the editor UI. Needs a dependency audit (DiaAttribute → DiaEntity/DiaSaveGame/DiaValueSchema, DiaPathfinding → DiaSimTime) and a check that the editor's module set doesn't collide.
**Primary value:** Instant "tweak a pack, re-run 52 weeks, see the map" loop with no game running.

### Candidate 4: Headless Sim CLI
**Home module/system:** small console exe or GoogleTests-style runner target + `dia sim run` in DiaCLI
**Size:** M
**Description:** `dia sim run --bundle coast_range --weeks 260 --out out/CoW/sim/<id>/` runs Candidate 2 out-of-process and writes `dia.cell_history` dumps plus a stats summary. The editor can call it for long runs (crash isolation, no editor dependency growth); CI and the user can call it directly; S-2.5/S-2.6 headless-runner specs collapse onto it.
**Primary value:** Long runs and regression verdicts without a game or editor, matching "cell data over pixels".

### Candidate 5: Hex World Map View (Option A)
**Home module/system:** generic `CellMapView` in DiaEditorUI over the existing `CellGridCanvas` (Dia, no world vocabulary) + CoW world wrapper in `CoW/Editor`
**Size:** M
**Description:** One map view with three sources behind one interface: a file (baked `.wld.json`, history dump), an editor sim run (Candidate 3/4), or a live game through the DiaCellLayers mirror (`cells.layer.list/values`, `cells.view.state`, 1,000-cell chunks). Layer picker, ramps, cell inspector, time scrubber over history. Used by T-2 (author) and T-1 (inspect).
**Primary value:** One view for editor and Inspector; the unused canvas becomes the centre of world tooling.

### Candidate 6: Unified Action Surface + Inspector Trigger Policy
**Home module/system:** DiaVisualDebugger + DiaDebugServer (generic) + DiaAPI command metadata
**Size:** S–M
**Description:** Rule: debug-card actions are DiaAPI or sim-hosted commands; `IDebugDomain::OnCommand` stays only for view-local toggles (overlay on/off). Commands carry a tag (observe / control / destructive). The Inspector may send observe and control commands freely and destructive ones with confirmation; every remote command is logged. Optional `debug.domain_command` bridge for legacy cards. The in-game menu and the Inspector then show each other's changes because both read the same state.
**Primary value:** "Change it in the menu or remotely, see it in both" becomes structural, not per-card discipline.

### Candidate 7: Baked Test-World Fixtures + Test-Tier Verdicts
**Home module/system:** `Cluiche/Assets/CoW/Global/Worlds/` (or a `TestWorlds/` subfolder) + F-3 bundle format + GoogleTests `SLOW_` verdict suites
**Size:** S–M
**Description:** Bake a small shared set (`coast_range`, `dry_interior`, ...) to terrain-only `.cowworld` bundles with the terrain hash recorded. Prechecks run once at bake time. A `dia` re-bake command regenerates them on purpose and shows a diff of shape stats for review. S-2.5/S-2.6/S-3 verdicts become `SLOW_` GoogleTests over Candidate 2 on these bundles; testbeds just "load example".
**Primary value:** S-1 changes stop silently breaking weather and hydrology tests.

### Candidate 8: World Authoring in CluicheEditor (T-2 expansion)
**Home module/system:** T-2 World Data Editor (`CoW/Editor`), consuming F-3 `save_as` services, Candidates 3/5
**Size:** L
**Description:** The editor workflow that replaces in-game authoring: terrain recipe + seed + bake, weather/ecology pack tuning as diffs with a "run preview" button, start-state painting on the map, bundle compose and set-default. Absorbs S-3.5 Author mode and the authoring half of S-1's panel and F-3 Feature 5.
**Primary value:** The single place content is made, matching the user's "create content offline and test against the sim".

### Candidate 9: Launch-and-Attach from the Editor
**Home module/system:** DiaViewLaunch Features 1–3 + editor "Open in testbed with this bundle"
**Size:** M
**Description:** Build DiaViewLaunch's discovery record and `dia view`, add an editor action that launches a testbed with the current bundle (session hint / `.diastage world_bundle`) and auto-attaches the Inspector. This is the 3D view (option B) without embedding.
**Primary value:** See authored content in the real renderer in one click.

### Candidate 10: Embedded 3D Viewport Spike (Option C)
**Home module/system:** DiaEditor native child window + DiaBgfx3D + DraoiHexWorldRender3D
**Size:** L (spike S, full feature L)
**Description:** Spike whether the CEF host can parent a bgfx child window and render DraoiHexWorldRender3D in-process. Only the feasibility answer is in scope now.
**Primary value:** Keeps the "perfect world" option measurable instead of speculative.

## Coverage Map

- **Tier rule axis:** C1 (rule), C6 (action surface and Inspector power).
- **Sim hosting axis:** C2 (shared core) with both hosts, C3 (in-process) and C4 (headless), so evaluate can pick one or both.
- **World view axis:** C5 (option A), C9 (option B), C10 (option C); option D was rejected and is not a candidate.
- **Test inputs and verdicts axis:** C7.
- **Authoring axis:** C8, built on C2/C3/C5 and F-3's services.
- **Scope range:** S (C1, C6, C7) to L (C8, C10). C1 is docs-only and gates the rest; C2 is the shared code most others depend on.
