# System Spec: HydrologyTestbed

**Parent:** @docs/specs/applications/cow/cow.md  
**Testbed:** required  
**Design source:** `Output Docs/GDD/10_PrototypeStrategy/S2.6_RiversFloods.md` (DesignDocs repo; locked 2026-11-17 after a Tier 2 Challenge Pass; DECISION-135, CHANGE-050)  
**System under test:** @docs/specs/applications/cow/systems/draoihexworldhydrology/draoihexworldhydrology.md (DraoiHexWorldHydrology owns the hydrology tools, presets and card; this testbed hosts them). DraoiHexWorldWeather is the weather source in Coupled mode only.  
**Pattern source:** @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.md. HydrologyTestbed repeats WeatherTestbed's shape. Every difference is listed under "How it differs from WeatherTestbed".  
**Research:** @docs/research/tool_tiers_hexworld_worldsim/summary.md (tool tiers, PD-015)

**Gameplay Domains:** debug

**Rewritten 2026-12-14** to WeatherTestbed's final shape (user decisions of the same day). This version replaces the 2026-11-24 design and its 2026-12-04 tool-tier amendments. Superseded designs are under Resolved Design Decisions; earlier text is in git history.

## Summary

HydrologyTestbed is the testbed for CoW's **water layer**. It loads a terrain-only world bundle and runs DraoiHexWorldHydrology on it, alone with scripted water (Scripted mode) or fed by DraoiHexWorldWeather (Coupled mode). There's no ecology, succession or dragons. Before DraoiHexWorldEcology and DraoiHexWorldEcologySuccession read DraoiHexWorldHydrology water, it proves the six success criteria: floods travel, rivers shrink in drought but don't vanish, lakes breathe, the ice age shows and then retreats, water balances, and nothing is cut off.

```
Dragons / game   S-4+               later
Ecology          EcologyTestbed     DraoiHexWorldEcology, DraoiHexWorldEcologySuccession (read hydrology water)
Water            HydrologyTestbed ← this testbed (DraoiHexWorldHydrology)
Weather          WeatherTestbed     DraoiHexWorldWeather
Terrain          WorldGenTestbed    World Generation
```

It has the same three outputs as WeatherTestbed:

| Output | What it is | Who reads it |
|---|---|---|
| **Verdict** | `SLOW_HydrologyTestbedVerdict` (Scripted) and `SLOW_HydrologyTestbedCoupled`: the GDD's ten tests as pure numeric checks over the shared world-sim runner | CI and the developer; a hard fail names the DraoiHexWorldHydrology TechSpec section to reopen |
| **Showcase** | An E2E with four beats on a real world, comparative checks only, an HTML report and in-game captures | The user: "the water does something reasonable" |
| **Live stage** | The shared HexWorld view with hydrology layers and overlays, the DraoiHexWorldHydrology card and guided scenarios | The developer: watching and poking the water |

**Checks are the verdict; overlays explain.** The stage never judges anything (PD-015).

## Goals

1. **Prove DraoiHexWorldHydrology in isolation.** Tests 1–10 run as numeric checks in GoogleTests. The Scripted verdict never depends on DraoiHexWorldWeather. A hard fail names the TechSpec section to reopen.
2. **Show it is reasonable.** A showcase run on `coast_range`, with comparative checks and pictures you can reopen later.
3. **Understand water.** Every hydrology field and overlay can be seen on the shared view, read per cell, and poked live on a known world.
4. **Honest thresholds.** Direction and ordering checks are hard. Magnitudes the GDD doesn't state are recorded on the first run and frozen (±10%). A magnitude miss is a warning for the user, not an automatic reopen (CH-HydrologyTestbed-03).
5. **Cheap to repeat.** The testbed glue it shares with WeatherTestbed is extracted once into CoW's `HexWorldTestbedHost`. HydrologyTestbed and WeatherTestbed both use it, and EcologyTestbed and FullWorldTestbed can follow.

## Non-Goals

- **Equation correctness.** DraoiHexWorldHydrology's own GoogleTests (Features 2 and 6, including R-Reach on every Small preset) prove the pipeline on hand-built grids and generated worlds.
- **Ecology and succession.** The succession-facing counters are checked as numbers only. Lake, Wetland and DRY_RIVERBED conversion are EcologyTestbed's (CH-HydrologyTestbed-02).
- **Tuning defaults, authoring, saving.** Live sliders are ephemeral. Authoring worlds, presets and scenarios, and saving tuned values, belong to the Editor (HexWorldEditor).
- **History, scrubbing, graphs and export.** They belong to the Inspector (HexWorldInspector F2), as for WeatherTestbed.
- **New presets.** The four DraoiHexWorldHydrology presets cover it (GDD AD-08, user 2026-11-17).
- **Water rendering.** The layers are debug-grade. The look is StrategicMapTestbed's.
- **Verdicts at Standard or Large** (SD-S1-006). Verdicts run at Small.
- **Climate-cycle pinning.** Deferred: it needs a slow re-spin, and editor runs cover it.

## How it differs from WeatherTestbed

Apart from these four differences, HydrologyTestbed is a repeat.

| # | Difference | Why it is needed |
|---|---|---|
| 1 | **Two modes, Scripted and Coupled**, chosen at launch (World Step order `["hydro"]` or `["weather","hydro"]`). | A weather change must never fail a hydrology check (GDD AD-02, AD-03). |
| 2 | **Long runs**: up to 1,300 weeks (25 years: water balance, nothing cut off, the ice age) against WeatherTestbed's 4 years. | The physics is multi-decade (lakes, glaciers, reachability). |
| 3 | **Checks read a weekly summary carried as runner run data**, not per-cell layers. | 1,300 weeks of eight full layers per run is too much to keep. The summary is about 0.5 KB a week. |
| 4 | **Two SLOW tests**, Scripted and Coupled. | This keeps the Scripted verdict weather-free without a new check state. |

## Architecture

### Placement

| Where | What |
|---|---|
| `Cluiche/CoW/Testbeds/Shared/` (CoW, new) | `HexWorldTestbedHost`: bundle load, session hint, step mode, Sync/Deferred, step week and year, capture, `world`/`status` commands, selectors, scenario host, view host. Extracted from WeatherTestbed (Feature 1) |
| `Cluiche/CoW/Testbeds/HydrologyTestbed/` | Stage module, mode handling, checks, week summary, helpers, run table, card section, stub worlds (`Testing/`) |
| `Cluiche/CoW/Shared/Scenarios/` (CoW-Shared, built) | Scenario format, loader, validator (reused unchanged) |
| `Draoi/HexWorld/DraoiHexWorldSimRunner/` (Draoi, built) | Runner, `CheckRegistry`, `VerdictRule`, `BaselineStore`, `RunReport`. **Added** (confirmed by the user 2026-12-14): `Adapters/Hydrology/` and five hydrology predicates in `Bake/Prechecks` |
| `Draoi/HexWorld/DraoiHexWorldView/` (Draoi, built) | Shared in-game world view |
| `Cluiche/CoW/World/Hydrology/` (DraoiHexWorldHydrology Features 3 and 5) | `HydrologyModule`, the field offer, `hydrology_view.json`, the overlays and the card |
| `Cluiche/Assets/CoW/Stages/HydrologyTestbed/` | `hydrology_testbed.diastage`, `misc/ApplicationFlow/hydrology_testbed.diaapp`, `baseline.json`, `selectors.json`, `scenarios/` |
| `Cluiche/Tests/E2E/scenarios/cow/hydrologytestbed/` | Smoke, view, scenarios and showcase E2Es |

### Stage modules (SimPU)

```
HydrologyTestbed stage (hydrology_testbed.diaapp)
  ├─ HexWorldAssetBundleModule   loads the bundle named by world_bundle
  ├─ WorldGenerationModule       shared hex grid over the bundle's terrain
  ├─ WorldStepModule             Scripted ["hydro"] | Coupled ["weather","hydro"]; Sync by default
  ├─ DeferredStepModule, SimQueryHostModule, MessageBusHostModule, GameSpeedControllerModule
  ├─ WeatherModule               always present; stepped only when the order includes "weather"
  ├─ HydrologyModule             DraoiHexWorldHydrology; fixed (scripted) input in Scripted mode
  ├─ CellLayersModule, CellHistoryModule, DomainStateRelayModule, VisualDebuggerModule
  ├─ Camera2DModule, InputStreamModule      for the shared view
  └─ HydrologyTestbedModule      HexWorldTestbedHost + mode + hydrology card section
```

Both modes run the same modules and differ only in World Step order and HydrologyModule's input source, so a mode is a `.diastage` launch preset, not a second `.diaapp`. Switching mode means relaunching: there's no runtime order switch.

### Worlds

- The worlds are **WeatherTestbed's terrain-only recipe bundles**: `coast_range` and `dry_interior`. There are no new worlds (user 2026-11-17).

  | World | Needed for |
  |---|---|
  | `coast_range` | Tests 1, 2, 3, 4, 7, 8, 9, 10; showcase |
  | `dry_interior` | Tests 2 (drought), 3 (dry basin), 6 |

- **Shape prechecks** are five new predicates in `Bake/Prechecks`, run by the test-world tool (`cow.world.testworld.bake`), never at load:
  - `long_river`: a path of 20 or more cells from elevation ≥ 0.6 to the sea or a basin.
  - `river_crossing`: a crossing with an upstream path of 6 or more.
  - `dry_and_lake_basin`
  - `cold_high_cells`: 20 or more.
  - `corridors_and_sites`

  The thresholds are data.
- **Blocked.** Real worlds first need WeatherTestbed's precheck fix to be baked (decided 2026-12-14, Bake Test Worlds row 6). Test 3 and the `dry_and_lake_basin` precheck also need World Generation amendment 8 (basin table and bed elevation); Tests 1, 2, 4, 6 and 7 don't. Until then, the verdicts run on hand-built stub worlds (`Testbeds/HydrologyTestbed/Testing/HydrologyTestbedStubWorlds`, built over DraoiHexWorldHydrology's `Testing/HydrologyTestGrids.h`), as WeatherTestbed's do.
- **The world and mode are chosen at launch.** Presets: `coast-range` (Scripted, the default), `dry-interior` (Scripted), and `coast-range-coupled`. Config sets `world_bundle` and `mode`. The session hint applies as in WeatherTestbed.

### Checks

Each check is a named, pure C++ predicate over the weekly summary series and the world. It uses the runner's types (`CheckKind`, `CheckState`, `CheckResult`, `ICheck`, `CheckRegistry` in `Draoi::HexWorld::SimRunner`). Every hard fail carries a `reopenSection`. `hydrology-checks.md` (Feature 2) defines the ids exactly and is authoritative.

| Test | Mode | Hard checks (summary) | Default magnitudes |
|---|---|---|---|
| 1 Floods Travel | Scripted, `melt_pulse` | `Wm ≥ Wh`; mouth peak < head peak; flooding appears and clears `recovery_clear_weeks` after the last melt week; cumulative sea outflow equals input | lag `k = Wm − Wh` 3–10 weeks; the flood stays local (peak flooded cells ≤ 5% of land cells) |
| 2 Rivers Shrink, Not Vanish | Scripted, dry year and `wet_then_dry` | mean flow falls in the dry year and recovers; over half the river cells keep flowing; `low_flow_weeks` climbs; frozen weeks neither count nor reset it (CH-A5-02) | ≥ 80% of river cells keep flow |
| 3 Lakes Breathe | Scripted, `wet_then_dry` | the dry basin rises in the wet years and reaches the Lake threshold; every basin is lower at the end of the dry decade; lakebed exposed; wet flow > dry flow | wet/dry flow ratio; wet years to a Lake |
| 4 Ice Age Shows | Scripted, `ice_age` | rivers and lakes freeze; glacier mass non-decreasing in the cold and > 0 after onset; a lake lower at the end of the cold; glacier falls every warming year; the Great Thaw | years to clear (about 10); melt-flow ratio |
| 5 Water Balances | Scripted, every preset to 1,300 weeks (25 years) | weekly and cumulative balance within tolerance | worst weekly error |
| 6 Nothing Is Cut Off | Scripted, reach cycle | no crossing or corridor cell `Deep`; reachability findings unchanged every year | — |
| 7 Flash Flood and Fords | Scripted, `flash_flood_fords` | flooding occurs; the crossing is never `Deep` and is reached at least once; floods clear | — |
| 8 Weather Drives Water | **Coupled** | wettest year's mouth flow > driest's; mouth peak after the mountain melt peak; hydrology's input equals weather's published `waterToGround` | — |
| 9 Succession Counters | Scripted | the five counters match an independent replay every week | — |
| 10 Determinism | Scripted (+ Coupled variant) | identical summaries at ranges 1, 2, 7, 16 and serial; goldens match; Coupled Deferred = Sync | — |

**Coupled checks** (Test 8 and the Coupled variants of Tests 4, 6 and 10) are registered only in the Coupled SLOW test. The Scripted test never sees them.

### Verdict: two SLOW tests

- **Runner.** `HydrologyTestbedRunTable` turns the plan into a DraoiHexWorldSimRunner `RunPlan` (Feature 3 holds the table). The Draoi `HydrologyAdapter` drives DraoiHexWorldHydrology's pure `HydrologyRunner`, the same sequence `HydrologyModule` uses, so the two can't drift. Setup goes through DraoiHexWorldHydrology's typed command model bound to the runner's own simulation (the direct sink), so a scenario means the same thing live and headless.
- **Series.** After each week the adapter calls a summariser that the game supplies. HydrologyTestbed's is `SummariseWeek`, and its output is kept in the trace's run data. The adapter appends full layers only when a run asks for them. That keeps 5,200-week runs small.
- **`SLOW_HydrologyTestbedVerdict`**: the Scripted plan, no weather. **`SLOW_HydrologyTestbedCoupled`**: the Coupled runs, with weather from DraoiHexWorldWeather's adapter feeding hydrology week by week.
- **Verdict rule, baseline and report** are the runner's, as in WeatherTestbed:
  - The tests fail on `HardFail`, `InvalidWorld` and `Incomplete`. `MagnitudeMisses` warn.
  - `Stages/HydrologyTestbed/baseline.json` is keyed by world × preset.
  - Reports go to `out/CoW/hydrology_testbed/` (PD-009).
- **Performance is report-only** (DECISION-130). `cow.hydro.step_ms` and the largest river-tree size are reported and never gate anything.

### Showcase E2E

`cow/hydrologytestbed/test_hydrology_showcase.py` is standalone, not in the default suite. It runs on `coast_range` in Scripted mode and steps with `cow.gamespeed.step` only. It has four beats:

| Beat | Setup | Fields | Comparative checks |
|---|---|---|---|
| Melt pulse | `melt_pulse` preset | river flow, flooded | the mouth peaks after the head; the mouth peak is lower than the head peak; flooded cells rise and then return to zero |
| Wet then dry | `wet_then_dry`, sampled yearly | surface water, river flow, soil moisture | basin levels in the last wet year > at the end of the dry decade; flowing river cells at the end of the dry decade > 0 and < at the end of the wet years |
| Flash flood | `flash_flood_fords` | flooded, passability | flooded cells at the peak week > the week before; the crossing is never `Deep`; flooding has cleared by the last week |
| Ice age | `ice_age`, sampled yearly | ice, glacier, river flow | glacier mass at the end of the cold > at onset; it falls through the thaw; mouth flow in the first warm year > in the last cold year |

These follow the same rules as WeatherTestbed's showcase:
- Every check compares two numbers from the same run, with no tuned thresholds. A failing check names itself and prints both values.
- Every field must stay finite and in range.
- It writes `out/CoW/hydrology_showcase/index.html` and `summary.json`, plus captures from the shared view through the host's capture command.
- Watch mode (`SHOWCASE_WATCH=1`) switches to each beat's layer.

### Live stage

- **Shared view.** DraoiHexWorldHydrology offers its eight fields (`hydro.soil_moisture`, `ground_water`, `surface_water`, `river_flow`, `flooded`, `ice`, `glacier`, `passability`), and `hydrology_view.json` chooses which are shown. There are three overlays: `hydro.inundation`, `hydro.basin_fullness` and `hydro.flow_arrows`. Detail rows show in the viewer's selection block. The default layer is `hydro.river_flow` with flow arrows on and the terrain blended underneath. In Coupled mode the weather offer is listed too, so you can flip from rain to rivers.
- **Card.** The card is DraoiHexWorldHydrology's (`HydrologyDebugDomain`; mockup `draoihexworldhydrology/mockups/hydrology-card-v1.html`). It has presets (`cow.hydro.preset`), the wet and dry years, parameters (`cow.hydro.params`) and readouts (water by store, balance error, largest river tree). The shared `world`, `clock`, `health` and `viewer` sections are the host's. The HydrologyTestbed card section comes from the host, so it holds the same controls as WeatherTestbed's section (Sync/Deferred, step one week) plus **step one year** and a read-only mode row.
- **Commands are the API.** The card and debug menu post the same DiaAPI commands.

### Scenarios and walkthrough

These reuse the CoW-Shared format unchanged. There's one scenario per test plus the four presets as guided setups (14 files), in `Stages/HydrologyTestbed/scenarios/`, with `vocabulary.json` and its sync test. A scenario that needs Coupled sets the shared format's optional `mode` key. The host refuses to run a scenario whose mode doesn't match the running stage, and gives the preset to relaunch with. A scenario's `checks` are what the matching SLOW test evaluates.

## Public Interface

### Stage

`Cluiche/Assets/CoW/Stages/HydrologyTestbed/hydrology_testbed.diastage`. It is launched from the Stage Catalogue or CoWTestbedHost's debug menu, with presets `coast-range`, `dry-interior` and `coast-range-coupled`, and it proves `draoihexworldhydrology.md`.

### Commands (DiaAPI)

| Command | Owner | Purpose |
|---|---|---|
| `cow.hydrologytestbed.world`, `cow.hydrologytestbed.status`, `cow.hydrologytestbed.capture` | HexWorldTestbedHost (per-testbed prefix) | bundle status/load, stage state incl. mode, frame capture |
| `cow.scenario.list`, `run`, `walk` | CoW-Shared | scenarios |
| `cow.hydro.state`, `basins`, `find`, `params`, `preset`, `balance` | DraoiHexWorldHydrology | hydrology tools |
| `cow.gamespeed.step`, `cow.worldstep.step`, `cells.layer.*`, `cow.weather.*` (Coupled) | GameSpeed, World Step, DiaCellLayers, DraoiHexWorldWeather | stepping (year = 364 days), layers, weather |

There's no `cow.hydrologytestbed.mode`, `forced_year`, `year_step`, `cycle`, `run`, `report`, `baseline` or `livesmoke`. See Resolved Design Decisions.

### Code

```cpp
namespace CoW::Testbeds { class HexWorldTestbedHost; }        // shared stage glue (Feature 1)
namespace CoW::HydrologyTestbed {
    enum class HydrologyTestbedMode : uint8_t { Scripted, Coupled };
    class HydrologyTestbedModule;                               // owns a HexWorldTestbedHost; adds mode + card section
    struct HydrologyTestbedWeekSummary; struct HydrologyTestbedWorldInfo;
    void SummariseWeek(const HydrologySimulation&, const HydrologyTestbedWorldInfo&, HydrologyTestbedWeekSummary&);
    Draoi::HexWorld::SimRunner::RunPlan BuildRunPlan(HydrologyTestbedMode mode);
    void RegisterChecks(Draoi::HexWorld::SimRunner::CheckRegistry& registry, HydrologyTestbedMode mode);
}
namespace Draoi::HexWorld::SimRunner::Hydrology { class HydrologyAdapter; }   // Draoi, generic
```

## Features

| # | Feature | Spec | Status |
|---|---------|------|--------|
| 1 | Stage & World: **extract `HexWorldTestbedHost`** (WeatherTestbed moved onto it as the regression gate), `.diastage`/`.diaapp` with mode presets, shared-view hosting, card section, selectors, the **showcase E2E** | [stage-and-world.md](stage-and-world.md) | Approved |
| 2 | Hydrology Checks: week summary, helpers, the ten tests as checks, five bake prechecks (Draoi) | [hydrology-checks.md](hydrology-checks.md) | Approved |
| 3 | Headless Runner & Report: Draoi `HydrologyAdapter`, run table, stub worlds, the two SLOW tests | [headless-runner.md](headless-runner.md) | Approved |
| 4 | Scenarios & Walkthrough: 14 scenarios, vocabulary, mode guard | [scenarios-and-walkthrough.md](scenarios-and-walkthrough.md) | Approved |
| 5 | History & Graphs | [history-and-graphs.md](history-and-graphs.md) | Deferred to HexWorldInspector F2 (2026-12-14) |

**Build order:**
- Feature 2 starts once DraoiHexWorldHydrology Feature 2 exists (built), on scripted series.
- Feature 3 follows DraoiHexWorldHydrology Features 3 and 6 (presets, `ScriptedWaterInput`).
- Feature 1 follows DraoiHexWorldHydrology Features 3 and 5 (module, offer, card). The host extraction can start earlier, on WeatherTestbed alone.
- Feature 4 follows Features 1 and 3.
- **First full verdict:** Features 2 and 3 on stub worlds. Real worlds come after the precheck fix is baked, and Test 3 also waits for World Generation amendment 8.

## Binding Decisions

| ID | Decision | How it applies |
|----|----------|----------------|
| PD-002 | ProcessingUnit/Phase/Module | `HydrologyTestbedModule` is a SimModule on SimPU; the runner owns its own simulation |
| PD-004 | No STL in public APIs | Results, summaries and reports use Dia containers and fixed strings |
| PD-009 | Output under `Cluiche/out/<AppName>/` | `out/CoW/hydrology_testbed/`, `out/CoW/hydrology_showcase/` |
| PD-012 | No modules in Draoi | Adapter and prechecks are plain Draoi code; the module, host and wiring stay in CoW |
| PD-015 | Tool tiers | No verdict in the stage; verdicts are `SLOW_` GoogleTests; cards are live-only |
| AD-002 | Four-tier dependency model | `HexWorldTestbedHost` is CoW, extracted now because HydrologyTestbed is its second consumer |
| AD-003 | GDD owns design intent | Deviations below go to the GDD session; the GDD is never edited from here |
| AD-005 | One stage per testbed | One stage; mode and world are launch presets |
| GDD AD-02/03 | Two modes; verdict runs Scripted | The Scripted SLOW test has no weather module and no Coupled checks |

## Deviations from the GDD

To fold back into `S2.6_RiversFloods.md` through the GDD session:

1. Graphs are an Inspector concern, not an in-game panel (as WeatherTestbed).
2. Coupled checks run in their own `SLOW_` test, so the Scripted verdict is exactly the GDD's weather-free set (AD-03 allows one Coupled smoke; this lists four Coupled checks).
3. The mode is a launch choice. Switching mode means relaunching.
4. Forced wet and dry years are DraoiHexWorldHydrology presets on the card, not a testbed control.
5. Tests 5 and 6 run 25 years (1,300 weeks), not the GDD's 100. The long-horizon reachability proof stays with DraoiHexWorldHydrology Feature 6's own R-Reach `SLOW_` test.
6. The roster row in `TestbedRoster.md` ("spec not yet written") is stale.

## Dependencies

**Requires:** DraoiHexWorldHydrology Features 1–3, 5 and 6; DraoiHexWorldWeather (built, Coupled only); DraoiHexWorldSimRunner, DraoiHexWorldView, DraoiHexWorldAssetBundle, CoWTestbedHost, the CoW-Shared scenarios and WeatherTestbed (built); World Generation amendment 8 and the precheck decision (real worlds only).

**Required by:** EcologyTestbed Living mode and FullWorldTestbed, which trust hydrology water only after this passes, and DraoiHexWorldEcologySuccession's five hydrology-driven rules (thresholds tuned here).

## Test Strategy

- **Unit (Feature 2):** each helper and check against scripted series with known answers. Each check has a pass case and a fail case, enforced by a registry-driven test. Each precheck passes and fails at its threshold.
- **Unit (Feature 4):** the 14 scenarios load and validate against the real command export; the vocabulary sync test passes.
- **Integration:** runner vs live module give identical summaries for 52 weeks; Sync = Deferred; WeatherTestbed's whole suite still passes on `HexWorldTestbedHost` (the extraction gate).
- **Verdict:** both SLOW tests over the stub worlds at Small.
- **E2E:** smoke, view, scenarios and the showcase.
- **Sign-off gates (by eye):** playing the stage in both modes, the showcase in watch mode with its report, and the wording of the 14 scenarios.

## Resolved Design Decisions

1. **Rinse and repeat of WeatherTestbed** (user, 2026-12-14). Only the four listed differences are allowed.
2. **Separate sim modules, no combined "HexWorld" module** (user, 2026-12-14). World Step already composes stages from config, and "a world without a system" (Scripted mode, weather alone) needs separate modules. *Instead:* the testbed glue is shared through `HexWorldTestbedHost`.
3. **Two SLOW tests replace the `CoupledOnly` check state** (2026-12-14). *Replaced:* a sixth check state listing Coupled checks inside the Scripted report. *Why:* there's no new state in the Draoi runner, and the Scripted verdict simply never registers Coupled checks.
4. **Weekly summary as run data** (2026-12-14). *Replaced:* a feature-local series type outside the runner. *Why:* the checks stay on the shared runner while long runs stay small.
5. **Verdicts are `SLOW_` GoogleTests, not in-stage** (PD-015, 2026-12-04). *Replaced:* an in-stage headless runner with progress and cancel, live check lines, DiaAutomation, and `cow.hydrologytestbed.run/report/baseline/livesmoke`.
6. **Worlds are recipe bundles; prechecks are a test-world tool step** (2026-12-04, narrowed 2026-12-10 with WeatherTestbed). *Replaced:* `hydrology_testbed_worlds.json`, per-load prechecks, the size picker and a verdict-eligible flag.
7. **The mode is a launch preset** (2026-12-14). *Replaced:* a panel mode switch, then `cow.hydrologytestbed.mode`. *Why:* the modes differ only in World Step order, and a runtime order switch isn't supported.
8. **Forced years are presets** (DraoiHexWorldHydrology readiness amendment, 2026-12-13). *Replaced:* `cow.hydrologytestbed.forced_year` and the live `ScaledWaterInput`. `ScaledWaterInput` survives only inside the run table, for Test 2's dry-year run.
9. **Year-step is `cow.gamespeed.step days=364`** (2026-12-14). *Replaced:* `cow.hydrologytestbed.year_step`.
10. **History & Graphs deferred to the Inspector** (2026-12-14, as WeatherTestbed 2026-12-13).
11. **Live-only card, shared sections, card owned by DraoiHexWorldHydrology** (PD-015, 2026-12-04; hydrology readiness amendment 2026-12-13). *Replaced:* a HydrologyTestbed card with world, time, layer and inspector blocks. The old `mockups/hydrologytestbed-card.html` is retired.
12. **Climate-cycle pin deferred** (2026-12-04).
13. **Scripted carries every hard verdict check** (GDD AD-03, 2026-11-24). It's useful before Coupled runs exist.
14. **Baseline tolerance ±10% relative**, and ±10% or ±1 cell for counts (GDD §6, 2026-11-24).
15. **Test 1's 3–10 week lag is expected on Small, with a modest flood** (user, 2026-12-14). `melt_pulse` is a moderate melt, not a map-drowning one. The Default check `t1.flood_is_local` (peak flooded cells ≤ 5% of land) guards that. A `k` under 3 is a tuning fix (`RELEASE_MIN`/`RELEASE_SLOPE`), not a reopen.
16. **Long runs are 25 years (1,300 weeks), a quarter of the GDD's 100** (user, 2026-12-14). This cuts the Scripted SLOW work from about 57,000 to about 14,000 weekly steps. `ice_age` (about 1,300 weeks) already fits. The 100-year reachability proof stays with DraoiHexWorldHydrology Feature 6's R-Reach.
17. **The showcase takes seconds** (user, 2026-12-14). Long beats are sampled yearly and export only at their frames. Launching the game adds its own fixed time on top.
18. **The shared testbed code is a composed host, not a base class** (2026-12-14). `HexWorldTestbedHost` is owned by each testbed module, which forwards its lifecycle to it. See stage-and-world.md.

## Open Design Questions

None open. The three questions from the first rewrite are settled under Resolved Design Decisions 15 to 18.

## Status

**Status:** `Approved` (2026-12-14, user). Rewritten the same day from the 2026-11-24 design. No code. Plan: hydrologytestbed.plan.md. Next: implement (see the plan for the build order).

**Known blockers:**
- Real worlds wait on the baked precheck fix (Bake Test Worlds row 6, decided 2026-12-14). Test 3 also waits for World Generation amendment 8 (consumer-amendments row 14).
- DraoiHexWorldHydrology Features 3, 5 and 6 are still being built.
