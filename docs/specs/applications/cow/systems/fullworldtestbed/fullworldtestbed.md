# System Spec: FullWorldTestbed

**Parent:** @docs/specs/applications/cow/cow.md  
**Testbed:** required  
**Design source:** `Output Docs/GDD/10_PrototypeStrategy/S3.5_WorldSim.md` (DesignDocs), **Locked 2026-10-20** after a Tier 2 Challenge Pass (CH-FullWorldTestbed-01…05, §7). It joined the roster as DECISION-128 / CHANGE-045, a recorded exception to Rule 1. `.cowworld` bundles are specified in its §4.  
**Origin:** 2026-10-19 world-sim product review. Outcomes C ("a testbed to demonstrate and test the work") and D ("a place to author content"). **Outcome D amended 2026-12-04 (PD-015):** authoring moves to CluicheEditor's HexWorldEditor; this stage loads and runs the content, it does not author it. This is the one testbed that runs every world layer together on one world.  
**Mockup:** no card (audit 2026-12-04); see CoWTestbedHost multi-panel-layout-v2.html (@docs/specs/applications/cow/systems/cowtestbedhost/mockups/multi-panel-layout-v2.html)  
**Systems under test:** World Generation, DraoiHexWorldWeather, DraoiHexWorldHydrology (amended 2026-11-17), DraoiHexWorldEcology, DraoiHexWorldEcologySuccession, DraoiHexWorldAssetBundle; Dia: DiaCellLayers, DiaCellHistory, DiaValueSchema

**Amended 2026-12-04 (tool tiers, PD-015):** FullWorldTestbed is a Run-only testbed that loads baked worlds; Author mode is re-homed to CluicheEditor's HexWorldEditor and Regression becomes `SLOW_` GoogleTests over the shared runner (DraoiHexWorldSimRunner, to be specced; see @docs/research/tool_tiers_hexworld_worldsim/summary.md). Live-only cards (amended 2026-12-04, PD-015 live-only cards): FullWorldTestbed is a stage plus launch presets (world bundle, scenario) plus the systems' own cards; the DraoiHexWorldAssetBundle card in the Run view is status only, and the bundle is chosen at launch (session hint, `world_bundle`, or the game default) or by an Inspector-triggered `cow.world.bundle.load`. Audit (amended 2026-12-04, audit): FullWorldTestbed has NO card of its own. The stage hosts the DraoiHexWorldEcology, DraoiHexWorldWeather and DraoiHexWorldHydrology cards plus the shared sections (`world`, `clock`, `health`, `viewer`); `LAUNCHED WITH`, scenario and watch text live in `world`, time in `clock`, health in `health`, the layer picker and cell inspector in `viewer`; relaunch buttons are cut (boot menu). See CoWTestbedHost multi-panel-layout-v2.html.
**Mockup (PD-015):** the FullWorldTestbed mockup `fullworldtestbed.html` was deleted 2026-12-04 (audit); FullWorldTestbed has no card of its own.  

**Gameplay Domains:** debug

## Summary

Each layer already has its own testbed, which is the tool for understanding and tuning that layer:

```
Dragons / game   S-4+        later
World Sim        FullWorldTestbed       ← this testbed: every layer together, authoring, whole-world proof
Ecology          EcologyTestbed         DraoiHexWorldEcology, DraoiHexWorldEcologySuccession
Rivers & floods HydrologyTestbed       DraoiHexWorldWeather + DraoiHexWorldHydrology (own spec, not written yet)
Weather          WeatherTestbed       DraoiHexWorldWeather
Terrain          World Generation         live terrain editor
```

FullWorldTestbed runs them **together on one world** in one stage (AD-005). **(amended 2026-12-04, PD-015):** the stage has one mode, Run. Author and Regression are no longer modes of this stage (see below).

- **Author (moved to HexWorldEditor, amended 2026-12-04, PD-015):** the authoring loop below is no longer in this stage. CluicheEditor's HexWorldEditor owns it, using DraoiHexWorldAssetBundle's save_as commands as services. [author-mode.md](author-mode.md) is kept as the requirements source for that HexWorldEditor workflow. The seven steps were:
  1. shape terrain
  2. bake it
  3. choose or tune a weather pack
  4. tune an ecology pack
  5. paint a start state
  6. save a bundle
  7. set it as the game's `default_world`

  Under PD-015 the answer to "can I create default terrain and tuning packs?" is CluicheEditor, not this testbed.
- **Run:** load a bundle (amended 2026-12-04, PD-015 live-only cards): at launch, not from the card; and run every layer live, with the layer viewer, selection inspector, history timeline and snapshots. HexWorldInspector can connect for analysis.
- **Regression (replaced, amended 2026-12-04, PD-015):** the whole-world checks R1 to R6 become `SLOW_` GoogleTests over the shared world-sim runner (DraoiHexWorldSimRunner, to be specced; see @docs/research/tool_tiers_hexworld_worldsim/summary.md). The in-stage Regression mode is dropped.

FullWorldTestbed hosts only the **shared** cards (DraoiHexWorldAssetBundle for loading, Layers, Selection, Timeline) (amended 2026-12-04, PD-015 live-only cards): DraoiHexWorldAssetBundle is status only, not loading. World Generation's shaping sliders are not hosted here (amended 2026-12-04, PD-015). For deep work on one layer it **launches out** to WeatherTestbed or EcologyTestbed with the same bundle. It doesn't duplicate their tools.

## Goals

1. ~~Author a default world end to end without leaving the stage.~~ **Moved to HexWorldEditor (amended 2026-12-04, PD-015).** This stage loads the authored bundle and shows it running.
2. **Watch the whole world run.** All layers are live and switchable one at a time, any area can be selected and compared, and you can scrub back and restore snapshots.
3. **Prove the world as a whole (amended 2026-12-04, PD-015: by `SLOW_` GoogleTests over the shared runner, not by an in-stage mode):**
   - reproducible across sizes and range counts
   - save/load and snapshot restore exact
   - authoring round trip exact
   - Large inside budget
   - every value described
4. **One way to deep-dive.** "Open in WeatherTestbed" and "Open in EcologyTestbed" carry the current bundle.

## Non-Goals

- **Per-layer proofs.** World Generation's guarantees, WeatherTestbed's nine weather checks, EcologyTestbed's ecology scenarios and DraoiHexWorldEcology/DraoiHexWorldWeather equation tests stay in their own testbeds and tests. FullWorldTestbed proves the combination.
- **Dragons.** S-4 adds them later, on top of this world.
- **Real art.** All layers are debug-grade (StrategicMapTestbed later).
- **Authoring and verdicts in the stage (amended 2026-12-04, PD-015).** The stage loads content and runs it. It does not author or judge it.
- **Player-facing modes.** Run is developer-only (was: Author, Run and Regression; CH-FullWorldTestbed-01, Constitution §7) Players only see New Game loading `default_world`. Shipping-build gating of the stage is a separate later item (amended 2026-10-20, FullWorldTestbed GDD lock).
- **Changing existing saves.** E1 saves are self-contained and hold the full resolved world state. A bundle is only the New Game starting point, so editing a bundle never changes an old save (CH-FullWorldTestbed-02).
- **New simulation code.** FullWorldTestbed only wires up existing modules; if it needs new behaviour, that belongs to a system.

## Architecture

### Placement

Feature-local (AD-002):
- **Code:** `Cluiche/CoW/Modules/` (FullWorldTestbed prefix).
- **Assets:** `Cluiche/Assets/CoW/Stages/FullWorldTestbed/`.
- **Stage:** `full_world_testbed.diastage`, listed as a Boot transition (AD-004).

```
SimPU (FullWorldTestbed stage)
  ├─ HexWorldAssetBundleModule        DraoiHexWorldAssetBundle: bundle load (save/bake commands stay available as services for HexWorldEditor; the stage does not drive them; amended 2026-12-04, PD-015)
  ├─ WorldGenerationModule    World Generation (Author: live shaping; Run: loads the bundle's terrain)
  ├─ GameSpeedControllerModule, RandomStreamModule, SaveLoadModule (E1)
  ├─ WeatherModule            DraoiHexWorldWeather
  ├─ HydrologyModule          DraoiHexWorldHydrology (when built; amended 2026-11-17, DraoiHexWorldHydrology). World Step order: ["weather", "hydro", "ecology"]
  ├─ EcologyModule            DraoiHexWorldEcology
  ├─ SuccessionModule         DraoiHexWorldEcologySuccession (when built)
  ├─ ValueSchemaModule        DiaValueSchema
  ├─ CellLayerViewerDomain    DiaCellLayers (all layers registered by the modules above)
  ├─ CellHistory recorder     DiaCellHistory (snapshot store = E1 adapter)
  └─ FullWorldTestbedModule        launch-outs, FullWorldTestbed panel card (amended 2026-12-04, PD-015: no Author step rail, no Regression runner)
```

```json
// full_world_testbed.diastage (config excerpt)
{
  "world_bundle": "@default",
  "history": { "track": ["ecology.producers_total", "ecology.group.herbivore", "weather.precipitation"] },
  "fullworldtestbed": { "mode": "Run", "regression": { "years": 20, "sizes": ["Small", "Standard", "Large"],
                                          "ranges": [1, 4, "max"], "seed": 42 } }
}
```

### Modes (amended 2026-12-04, PD-015: Run only)

**Author (moved to HexWorldEditor; the table is kept as the requirements source, not as stage behaviour)**

| Step | Card / command | Done when |
|---|---|---|
| 1 Shape terrain | World Generation sliders, seed, `cow.worldgen.set_size` | — |
| 2 Bake | `cow.world.terrain.bake <id>` | A baked `.wld.json` is loaded (enables step 5) |
| 3 Weather pack | `cow.world.pack.load` / tune / `pack.save_as weather <id>` | A pack is chosen, or defaults are used |
| 4 Ecology pack | `cow.world.pack.load` / tune / `pack.save_as ecology <id>` | A pack is chosen, or defaults are used |
| 5 Start state | DraoiHexWorldEcology paint on the selection, `cow.world.startstate.save_as <id>` | Optional |
| 6 Save bundle | `cow.world.bundle.save_as <id>` | The bundle is written |
| 7 Set default | `cow.world.bundle.set_default <id>` (writes `cow.diagame` `default_world`) | Refused if the terrain is an "unvalidated edit" (HexWorldEditor rule) |

- In HexWorldEditor, weather and ecology run in **preview** so tuning shows effects: the clock runs at the chosen speed and history is recorded.
- Changing terrain (step 1) resets them.
- `cow.world.bundle.set_default` is a new DraoiHexWorldAssetBundle command (amendment below).

**Run**
- Load a bundle (`cow.world.bundle.load`) and run all layers live at any game speed.
- Cards: Layers, Selection, Timeline (scrub, events, snapshots), DraoiHexWorldAssetBundle.
- HexWorldInspector shows "connected · FullWorldTestbed · Run".

**Regression (replaced 2026-12-04, PD-015: these checks become `SLOW_` GoogleTests over the shared runner; no in-stage mode, no panel lines)**

| Check | Pass (first-run numeric defaults, tunable; CH-FullWorldTestbed-03 (amended 2026-10-20, FullWorldTestbed GDD lock)) |
|---|---|
| R1 Reproducible world (covers DraoiHexWorldHydrology determinism once built (amended 2026-11-17, DraoiHexWorldHydrology): the combined hash gains DraoiHexWorldHydrology state; DraoiHexWorldEcology seasonal reservoirs and, once built, population tokens are in DraoiHexWorldEcology's participant output, so they are covered with no change (amended 2026-11-18)) | Run the bundle for **20 years** at each size (Small, Standard, Large) and **1, 4 and max** thread ranges. The combined state hash (E1 participant output) is identical within each size across range counts, and identical between repeat runs |
| R2 Save/load (DraoiHexWorldHydrology's save participant is included once built (amended 2026-11-17, DraoiHexWorldHydrology)) | In the same 20-year run, save at **year 10, mid-year, mid-season**, then load and continue. The hash at year 20 equals the uninterrupted run |
| R3 Snapshot restore | In the same run, take a snapshot at year 10 (mid-year, mid-season), run to 20, restore, run to 20 again. The hash equals the first pass |
| R4 Authoring round trip | `pack.save_as` + `startstate.save_as` + `bundle.save_as` from a tuned state, then **two fresh-process relaunches** each doing `bundle.load`. The resolved parameters and the state hash after `Initialise` + start state are identical across both. **Mismatch case:** a start state whose recorded terrain hash doesn't match is refused, and the bundle loads with no start state (CH-FullWorldTestbed-04) |
| R5 Perf at Large (adds `cow.hydro.step_ms` as a report-only line once DraoiHexWorldHydrology is built; DraoiHexWorldHydrology has no gate, its budget is TBD (amended 2026-11-17, DraoiHexWorldHydrology); the DraoiHexWorldEcology season line includes the nutrient and seasonal-presence passes, and `cow.ecology.tokens.pass_ms` (≤ 2 ms) is added once DraoiHexWorldEcology DraoiHexWorldEcologyHerds is built (amended 2026-11-18)) | Headless, Release, over 20 years at Large, on a **recorded reference machine** (CPU and core count written into the report). Reports **median and worst** tick per system: DraoiHexWorldWeather week ≤ 10 ms, DraoiHexWorldEcology season ≤ 16 ms. The worst coinciding tick is ≤ 26 ms, which is DraoiHexWorldWeather's 10 ms plus DraoiHexWorldEcology's 16 ms on a Season's last week. Render and tooling overhead are excluded |
| R6 Coverage | **Zero** undescribed keys, layers or events: `dia validate schema` is clean for every loaded file, every registered layer has a schema entry, and every emitted event type is described |

- **Gating (CH-FullWorldTestbed-05):** R1, R2 and R5 gate S-4 Dragon's Live mode. R3, R4 and R6 report but do not gate. S-4 Isolated mode is not gated.
- The report goes to `out/CoW/full_world_testbed/regression_<seed>.json`, plus `regression_<seed>.cell_history.json` for HexWorldInspector.
- No panel check lines (amended 2026-12-04, PD-015). The tests report pass or fail.

### Launch-outs

"Open in WeatherTestbed" and "Open in EcologyTestbed" transition to that stage with the current bundle id. The hand-off is a CoW-Shared **session hint**: HexWorldAssetBundleModule writes `out/CoW/session/next_bundle.json`, and the target stage loads it once in place of its `.diastage` bundle (see Resolved Decisions). (amended 2026-12-04, PD-015 live-only cards): the session hint is launch handling, so "Open in WeatherTestbed" and "Open in EcologyTestbed" are launches with the bundle as a launch preset, not card loads.

### Logging and observation

- **Channel:** `FullWorldTestbed`.
- **Info:** bundle loaded, world sim started and stopped (amended 2026-12-04, audit: author steps, regression and launch-outs are gone).
- **Error:** failed checks with the first differing field.
- **Metrics:** per-check duration, worst coinciding tick.
- **Health:** a failed regression check is reported as Degraded.

## Features

| # | Feature | Notes | Status | Spec |
|---|---|---|---|---|
| 1 | Stage and Run mode | Stage, modules, Boot transition, bundle load, shared cards, HexWorldInspector session label, mode machine and FullWorldTestbed card, CoW-Shared `HistoryDriverModule` | Approved | [stage-and-run-mode.md](stage-and-run-mode.md) |
| 2 | Author mode | **Moved to HexWorldEditor (amended 2026-12-04, PD-015); not built here.** Kept as requirements source for a HexWorldEditor workflow to be specced there | Approved | [author-mode.md](author-mode.md) |
| 3 | Regression mode | **Replaced (amended 2026-12-04, PD-015):** R1–R6 become `SLOW_` GoogleTests over the shared runner (DraoiHexWorldSimRunner, to be specced; see @docs/research/tool_tiers_hexworld_worldsim/summary.md); no in-stage mode or panel lines | Approved | [regression-mode.md](regression-mode.md) |
| 4 | ~~Launch-outs~~ **Retired 2026-12-04 (audit):** relaunching another testbed with this world is a launch (boot-menu preset or the Data Editor's "Open in testbed"), not an in-game button | Session hint, "Open in WeatherTestbed/EcologyTestbed", guard rules (saved bundle only), all-or-nothing hint and transition | Approved | [launch-outs.md](launch-outs.md) |

- **Build order (amended 2026-12-04, PD-015):** 1 → 4. Features 2 and 3 are not built in this stage.
- Feature 1 can start once World Generation Features 1 and 8, DraoiHexWorldWeather Features 1–3, DraoiHexWorldEcology Features 1–7, DraoiHexWorldAssetBundle Features 1–2 and DiaCellLayers Feature 1 exist. DraoiHexWorldEcologySuccession joins when built: its checks switch on and the combined hash gains DraoiHexWorldEcologySuccession state.

## Amendments when Approved

- **DraoiHexWorldAssetBundle:** add `cow.world.bundle.set_default <id>`. It writes `cow.diagame` `default_world` through the `source` alias, adds the bundle to the catalogue, and refuses an "unvalidated edit" terrain. Also add the session hint (`next_bundle.json`).
- **WeatherTestbed, EcologyTestbed:** honour the session hint at stage start.
- **cow.md:** register FullWorldTestbed. The GDD roster grows from 15 to 16 testbeds (AD-005 wording) (amended 2026-10-20, GDD fold-back).
- **GDD fold-back** (through the GDD session, AD-003): the GDD owns the testbed roster and what each testbed proves, so FullWorldTestbed and its R1–R6 checks must be folded back.

## Dependencies

| Dependency | Use | Status |
|---|---|---|
| World Generation (Features 1, 8; validate command) | Terrain shaping, bake, validate | Specced, not built |
| DraoiHexWorldWeather, DraoiHexWorldHydrology, DraoiHexWorldEcology, DraoiHexWorldEcologySuccession | Live layers (DraoiHexWorldHydrology added 2026-11-17; Draft system spec, not built) | Specced, not built |
| DraoiHexWorldAssetBundle | Bundles, packs, start states, bake, set default | Approved, not built |
| DiaCellLayers, DiaCellHistory, DiaValueSchema | Shared cards, history, coverage | Approved, not built |
| E1 SaveLoad, GameSpeedController, RNG streams | Save/load, clock, determinism | Done |
| HexWorldInspector (optional) | Analysis of Run and Regression output | Approved, not built |

## Binding Decisions

| Source | Decision | Constraint |
|---|---|---|
| AD-002 | Four-tier placement | Stage code is feature-local; nothing new in CoW-Shared except the DraoiHexWorldAssetBundle session hint |
| AD-003 | GDD owns the roster and what testbeds prove | FullWorldTestbed needs a GDD fold-back; until then it is a spec-tree testbed proposal |
| AD-004 | Boot transitions | FullWorldTestbed is listed in `cow_main.diaapp` Boot transitions |
| AD-005 | One stage per testbed; modes in the panel | Author, Run and Regression are panel modes of one stage |
| Size policy (2026-10-19) | Small, Standard, Large; Large is the perf gate | R1–R3 run at all sizes; R5 at Large |
| DraoiHexWorldAssetBundle Resolved Decision 2 | Start states only on baked terrain | Applies to the HexWorldEditor workflow (was Author step 5; amended 2026-12-04, PD-015) |

## Test Strategy

- **The regression checks are `SLOW_` GoogleTests (amended 2026-12-04, PD-015)** over the shared world-sim runner (DraoiHexWorldSimRunner, to be specced; see @docs/research/tool_tiers_hexworld_worldsim/summary.md). The in-stage Regression mode and its CI command are dropped.
- **GoogleTests:**
  - The combined-hash builder is stable across runs and covers each system's state.
  - The session hint is read once, then deleted.
  - (Author gating rules moved to HexWorldEditor; amended 2026-12-04, PD-015.)
- **E2E (amended 2026-12-04, PD-015):** the authoring E2E (shape → bake → save → set default → New Game) moves to HexWorldEditor. This stage's E2E loads a saved bundle and checks the hash and the launch-outs. The visual gate is checked against the mockup, minus the Author and Regression areas.

## Resolved Decisions

1. **Launch-out hand-off by session hint file** (2026-10-19). Stage transitions don't carry arguments, so HexWorldAssetBundleModule writes `out/CoW/session/next_bundle.json`, and the next stage consumes it once. Rejected: adding stage-transition arguments to DiaApplicationFlow. That would be a Dia change for one use.
2. **The combined state hash comes from E1 participant output** (2026-10-19). FullWorldTestbed hashes the JSON each E1 save participant writes (World Generation world, weather, ecology, succession, RNG, game speed). It already covers all saved state and needs no new `StateHash()` per system. A mismatch reports the first participant and key that differs.
3. **Regression uses fixed committed bundles** (superseded 2026-12-04, PD-015 by shared baked terrain-only `.cowworld` test worlds in `Cluiche/Assets/CoW/Global/Worlds/`, with prechecks at bake time and explicit reviewed re-bake) (2026-10-19; amended 2026-10-20, Feature 3): one per size, `Stages/FullWorldTestbed/regression/regression_small|standard|large.cowworld` (each a baked terrain plus packs), because a bundle holds one baked terrain. The gate doesn't move when the game's `default_world` changes. Updating one is a deliberate commit. The history export is likewise one file per size, `regression_<seed>_<size>.cell_history.json`.

## Open Design Questions

1. **Packs and start states for test worlds.** Moved to Questions for HexWorldTestWorlds in @docs/research/tool_tiers_hexworld_worldsim/summary.md (amended 2026-12-04, PD-015). (item 6)
2. **Does the FullWorldTestbed stage keep the Layers, Selection and Timeline cards unchanged?** They are shared cards and Run mode needs them, so they stay. Confirm when Feature 1 is planned. (amended 2026-12-04, audit) Layers and Selection are now the shared `viewer` section; DraoiHexWorldAssetBundle is the `world` section; the Timeline question is ODQ 3.
3. (amended 2026-12-04, PD-015 live-only cards) **Timeline card vs the Inspector.** PD-015 live-only cards moves history, timeline scrub, graphs and compare to the Inspector (HexWorldInspector). Run mode's Timeline card (DiaCellHistory timeline, snapshots) is a shared in-game card; ~~does it stay in the stage as a live scrub of the running game, or does it move to HexWorldInspector?~~ **Resolved 2026-12-04 (audit, user-approved): it moves to HexWorldInspector** (Map workspace history scrub and snapshots via Commands). The stage keeps only the shared `viewer` section.

## Status

`Approved` (2026-10-19). **Amended 2026-11-17 (DraoiHexWorldHydrology):** the stage composes all layers, World Step order `["weather", "hydro", "ecology"]`; DraoiHexWorldHydrology added to the dependency list; R1, R2 and R5 cover DraoiHexWorldHydrology; author mode may later gain a hydrology pack and start state (note only, TBD). All 4 feature specs `Approved` (2026-10-20); no plan yet. GDD `S3.5_WorldSim.md` Locked 2026-10-20; this spec mirrors CH-FullWorldTestbed-01…05.
