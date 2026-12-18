# System Spec: EcologyTestbed

**Parent:** @docs/specs/applications/cow/cow.md  
**Testbed:** required  
**Design source:** `Output Docs/GDD/10_PrototypeStrategy/S2_SingleCellEcology.md` and `S3_LivingEcology.md` (DesignDocs repo; S-2 and S-3 merged here 2026-10-18)  
**System under test:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (DraoiHexWorldEcology owns the ecology tools; this testbed hosts them)  
**Pattern source:** @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.md and @docs/specs/applications/cow/systems/hydrologytestbed/hydrologytestbed.md. EcologyTestbed follows HydrologyTestbed's shape.  
**Research:** @docs/research/tool_tiers_hexworld_worldsim/summary.md (tool tiers, PD-015)

**Gameplay Domains:** debug

**Consolidated 2026-12-14.** Re-shaped 2026-12-14 to the WeatherTestbed/HydrologyTestbed pattern and needs user re-approval. Every amendment up to this date (2026-11-18 ecology expansion, 2026-12-04 tool tiers PD-015) is folded into the body. Superseded designs are listed under Resolved Design Decisions with the reason. Earlier text is in git history.

## Summary

EcologyTestbed is the testbed for CoW's **ecology layer**. It loads a world bundle and runs DraoiHexWorldEcology on it, alone with scripted weather (Controlled mode) or fed by DraoiHexWorldWeather and DraoiHexWorldHydrology (Living mode). There's no dragons or game content. Before the game depends on ecology results, it proves the GDD's S-2 and S-3 success criteria: food webs emerge from data, populations rise and fall with the seasons, succession triggers show, the nutrient cycle balances, seasonal visitors arrive and depart, and fish runs spawn upstream.

```
Dragons / game   S-4+               later
Ecology          EcologyTestbed   ← this testbed (DraoiHexWorldEcology, DraoiHexWorldEcologySuccession)
Water            HydrologyTestbed   DraoiHexWorldHydrology
Weather          WeatherTestbed     DraoiHexWorldWeather
Terrain          WorldGenTestbed    World Generation
```

It has the same three outputs as WeatherTestbed and HydrologyTestbed:

| Output | What it is | Who reads it |
|---|---|---|
| **Verdict** | `SLOW_EcologyTestbedVerdict` (Controlled) and `SLOW_EcologyTestbedLiving`: the GDD's S-2 and S-3 tests as pure numeric checks over the shared world-sim runner | CI and the developer; a hard fail names the DraoiHexWorldEcology spec section to reopen |
| **Showcase** | An E2E with four beats on a real world, comparative checks only, an HTML report and in-game captures | The user: "the ecology does something reasonable" |
| **Live stage** | The shared HexWorld view with ecology layers and overlays, the DraoiHexWorldEcology card and guided scenarios | The developer: watching and poking the ecology |

**Checks are the verdict; overlays explain.** The stage never judges anything (PD-015).

## Goals

1. **Prove DraoiHexWorldEcology in isolation.** The GDD's S-2 tests run as numeric checks in a GoogleTest. The Controlled verdict never depends on DraoiHexWorldWeather or DraoiHexWorldHydrology. A hard fail names the spec section to reopen.
2. **Show it is reasonable.** A showcase run on a sandbox world, with comparative checks and pictures you can reopen later.
3. **Understand ecology.** Every ecology field and overlay can be seen on the shared view, read per cell, and explained by cause through DraoiHexWorldEcology's change ledger.
4. **Honest thresholds.** Direction and ordering checks are hard. Magnitudes the GDD doesn't state are recorded on the first run and frozen (±10%). A magnitude miss is a warning for the user, not an automatic reopen.
5. **Shared guided scenarios.** The scenario format is CoW-Shared and reused by HydrologyTestbed and FullWorldTestbed.

## Non-Goals

- **Equation correctness.** DraoiHexWorldEcology's own GoogleTests prove the pipeline on hand-built grids. The scenarios here show the behaviour.
- **Authoring, tuning defaults or saving.** Live sliders are ephemeral. Authoring worlds, scenarios and species packs, and saving tuned values, belong to the Editor (HexWorldEditor).
- **History, scrubbing, graphs and export.** They belong to the Inspector (HexWorldInspector F2), as for WeatherTestbed and HydrologyTestbed.
- **Shaping terrain or proving weather/water.** Those are WorldGenTestbed's, WeatherTestbed's and HydrologyTestbed's jobs. EcologyTestbed loads worlds and runs ecology on them.
- **Dragons.** No step 9 input. S-4 adds dragons later.
- **Succession transition logic.** DraoiHexWorldEcologySuccession owns the rules. DraoiHexWorldEcology evaluates them and raises triggers.
- **Ecology rendering.** The layers are debug-grade. The look is StrategicMapTestbed's.
- **Verdicts at Standard or Large.** Verdicts run at Small.
- **New presets.** The Controlled-mode pinned climate and two sandbox worlds cover it.

## How it differs from WeatherTestbed and HydrologyTestbed

Apart from these differences, EcologyTestbed repeats the HydrologyTestbed pattern.

| # | Difference | Why it is needed |
|---|---|---|
| 1 | **Two modes, Controlled and Living**, chosen at launch (World Step order `["ecology"]` or `["weather","hydro","ecology"]`). | Controlled proves ecology alone; Living proves with live weather and water. |
| 2 | **Pinned climate in Controlled mode**: biome seasonal baseline × sliders, region overrides. | Repeatable tests without DraoiHexWorldWeather. |
| 3 | **DraoiHexWorldEcologySuccession is optional**. Without it, succession triggers are counted and published but no biome changes. | Ecology ships before succession. |
| 4 | **Checks read flow-graph nodes, nutrient books, seasonal-presence reservoirs and the change ledger carried as runner run data**. | These are ecology-specific structures. |

## Architecture

### Placement

| Where | What |
|---|---|
| `Cluiche/CoW/Testbeds/Shared/` (CoW, extracted by HydrologyTestbed Feature 1; not built yet) | `HexWorldTestbedHost`: bundle load, session hint, step mode, Sync/Deferred, step week and year, capture, `world`/`status` commands, selectors, scenario host, view host (extracted from WeatherTestbed) |
| `Cluiche/CoW/Testbeds/EcologyTestbed/` | Stage module, mode handling, checks, helpers (health index, roster stability, nutrient books), run table, card section, pinned climate, stub worlds (`Testing/`) |
| `Cluiche/CoW/Shared/Scenarios/` (CoW-Shared, built) | Scenario format, loader, validator (reused unchanged) |
| `Draoi/HexWorld/DraoiHexWorldSimRunner/` (Draoi, built) | Runner, `CheckRegistry`, `VerdictRule`, `BaselineStore`, `RunReport`. **Added:** `Adapters/Ecology/` |
| `Draoi/HexWorld/DraoiHexWorldView/` (Draoi, built) | Shared in-game world view |
| `Cluiche/CoW/World/Ecology/` (DraoiHexWorldEcology F9) | `EcologyModule`, the field offer, `ecology_view.json`, the overlays and the card |
| `Cluiche/Assets/CoW/Stages/EcologyTestbed/` | `ecology_testbed.diastage`, `misc/ApplicationFlow/ecology_testbed.diaapp`, `baseline.json`, `selectors.json`, `scenarios/` |
| `Cluiche/Tests/E2E/scenarios/cow/ecologytestbed/` | Smoke, view, scenarios and showcase E2Es |

### Stage modules (SimPU)

```
EcologyTestbed stage (ecology_testbed.diaapp)
  ├─ HexWorldAssetBundleModule   loads the bundle named by world_bundle
  ├─ WorldGenerationModule       shared hex grid over the bundle's terrain
  ├─ WorldStepModule             Controlled ["ecology"] | Living ["weather","hydro","ecology"]; Sync by default
  ├─ DeferredStepModule, SimQueryHostModule, MessageBusHostModule, GameSpeedControllerModule
  ├─ WeatherModule               always present; stepped only when the order includes "weather"
  ├─ HydrologyModule             always present; stepped only when the order includes "hydro"
  ├─ EcologyModule               DraoiHexWorldEcology; pinned climate in Controlled mode
  ├─ (SuccessionModule)          DraoiHexWorldEcologySuccession, when built; registers with EcologyModule
  ├─ CellLayersModule, CellHistoryModule, DomainStateRelayModule, VisualDebuggerModule
  ├─ Camera2DModule, InputStreamModule      for the shared view
  └─ EcologyTestbedModule        HexWorldTestbedHost + mode + ecology card section + pinned climate
```

Both modes run the same modules and differ only in World Step order and EcologyModule's input source, so a mode is a `.diastage` launch preset, not a second `.diaapp`. Switching mode means relaunching: there's no runtime order switch.

### Worlds

- The worlds are **terrain-only recipe bundles**, the same as WeatherTestbed's and HydrologyTestbed's: `coast_range` and `dry_interior` (both Small). Each `.cowworld` holds the recipe, and World Generation regenerates the terrain deterministically on load.

  | World | Must contain | Used by |
  |---|---|---|
  | `coast_range` | ocean coast, coastal lowlands, rivers, forest, grassland | Tests 1–10, 12–17; showcase |
  | `dry_interior` | inland cells ≥ 8 hex steps from any water | Tests 6, 11 (drought, year quality) |

- **Shape prechecks belong to the test-world tool, not the stage** (`cow.world.testworld.bake`, HexWorldTestWorlds). Nothing checks the world shape at load time.
- **The world and mode are chosen at launch.** Use the `.diastage` preset (`coast-range-controlled` is the default, `dry-interior-controlled`, or `coast-range-living`) or set `world_bundle` and `mode` in config. The editor's "Open in testbed with this bundle" uses the same config value.
- **Launch-out:** at stage start the module reads DraoiHexWorldAssetBundle's session hint (`out/CoW/session/next_bundle.json`). If the hint can't be loaded, it falls back to the configured bundle.
- **Sizes:** each size is a separate bundle. Verdicts run at Small (66 × 42).

### Modes (Controlled vs Living)

| | Controlled | Living |
|---|---|---|
| World Step order | `["ecology"]` | `["weather","hydro","ecology"]` |
| Weather input | Pinned climate (biome seasonal baseline × sliders, region overrides) | DraoiHexWorldWeather's same-step working fields (`GetWorkingFields`), pointed at by `EcologyWeekInput` at `LatchInputs` and read in `Run` |
| Water input | Pinned climate rainfall only; no rivers, no floods, no ice | DraoiHexWorldHydrology's same-step working fields: soil moisture, river and mean flow, flooded, `Inundated()`, ice, passability, low-flow weeks |
| DraoiHexWorldEcologySuccession | Optional (triggers counted, no transitions unless debugged) | On once built (transitions applied) |
| Purpose | Understand, tune, guided S-2 tests | Emergence, guided S-3 tests, long-run |

Switching mode means relaunching. The mode is a launch choice. DraoiHexWorldEcology's `cow.ecology.*` tools work in both modes.

The panel shows which systems are present: World (bundle id, size), Weather (pinned or DraoiHexWorldWeather), Hydrology (pinned or DraoiHexWorldHydrology), DraoiHexWorldEcologySuccession (present or absent). Without DraoiHexWorldWeather, Living mode is disabled and the panel says why. If DraoiHexWorldEcologySuccession is absent, Living mode runs without it: triggers are counted and published, and no biome changes except through `cow.ecology.apply_transition`.

### Pinned climate (Controlled mode)

`EcologyTestbedClimateInput` fills the input arrays at `Capture`. It is deterministic and has no RNG.

- **Base:** each cell's weekly temperature is the ecology params sidecar map `ecology.biome.temperature_<season>` for the cell's biome and the current season. Its weekly rainfall is `ecology.biome.rainfall_baseline[season] / 13` (the same sidecar map).
- **Global sliders:** a rain multiplier, a temperature offset, and a year scale (GOOD 1.3 / AVERAGE 1.0 / BAD 0.7). These values are defined here and scale the base.
- **Region overrides:** the same three values per World Generation region, painted from the panel. These let a user set up gradients such as a dry interior or a wet coast.
- **Snow:** `SnowCover` is true while the temperature is below `snow_threshold`.
- **Water:** Controlled mode has no `hydro` stage, so the hydrology arrays are null and the ecology defaults apply: water from precipitation, river ratio 1.0 on the static course, no floods, no inundation, nothing blocks a run.

**Climatology source** (deferred): once DraoiHexWorldWeather is built, `EcologyTestbedClimatologyInput` can run `WeatherSimulation` headless for N years over the loaded world and cache per-cell weekly means, then replay them. Pinned rainfall then has realistic coasts and rain shadows, but the same weather every year. This is Feature 5 and not part of the initial build.

### Checks

Each check is a named, pure C++ predicate over a recorded trace of DraoiHexWorldEcology's committed state, the change ledger, nutrient books, seasonal reservoirs and the world. Results use the runner's `CheckResult`: id, `CheckKind` (`Hard` or `Default`), state (`Pass`, `Fail`, `MagnitudeMiss`, `Pending`, `InvalidWorld`), `measured`/`threshold` as `double`, detail text and `reopenSection`. The types (`CheckKind`, `CheckState`, `CheckResult`, `ICheck`, `CheckRegistry`) live in `Draoi::HexWorld::SimRunner`. `ecology-checks.md` (Feature 2) defines all check ids exactly and is authoritative.

| Test | Mode | Hard checks | Default magnitudes |
|---|---|---|---|
| 1 Producer/Consumer States | Controlled | state only moves one tier; matches health bands | — |
| 2 Age Structure | Controlled | maturation after N seasons; no births without adults | — |
| 3 Breeding Seasons | Controlled | births only in breeding season | — |
| 4 Competition | Controlled | capacity drops with competitors | capacity ratio |
| 5 Pack/Herd | Controlled | Allee below `min_viable`; pack bonus above | — |
| 6 Year Quality | Controlled | GOOD growth > AVERAGE > BAD across years | growth ratios |
| 7 Pressure Effect | Controlled | prey avoids high predator scent (ledger: migration out) | migration-out ratio |
| 8 Succession Counters | Controlled | counter rises and decays per rule; trigger at 1.0 | — |
| 9 Events | Controlled | cluster events fire at minimum size | — |
| 10 Functional Groups | Controlled | group total = sum of tagged species | — |
| 11 Emergence | **Living** | by-eye scenario; event counts > 0; no extinctions | — |
| 12 Weather Response | **Living** | wet cells grow more grass than dry; spring melt pulse | growth ratio |
| 13 Nutrient Balance | Controlled | books close every band to tolerance | worst error |
| 14 Nutrient Flow | Controlled | overgrazed cells lose `nutrient.soil`; floodplain cells gain; burn leaves pulse | — |
| 15 Seasonal Visitors | Controlled | arrival only on listed edges; departure returns to reservoir; hunted year → smaller next arrivals | — |
| 16 Fish Run | **Living** | run splits at forks by flow; stops at ice/low flow; die-off raises upstream nutrients | — |
| 17 DraoiHexWorldEcologySuccession | **Living** (needs DraoiHexWorldEcologySuccession) | transitions follow staging; ≥ 10% of cells transitioned | — |
| 18 Determinism | Controlled (+ Living variant) | identical state at ranges 1, 2, 7, 16 and serial; goldens match | — |

**Living checks** (Tests 11, 12, 16, 17 and the Living variant of Test 18) are registered only in the Living SLOW test. The Controlled test never sees them.

### Verdict: two SLOW tests

- **Runner.** `EcologyTestbedRunTable` turns the plan into a DraoiHexWorldSimRunner `RunPlan` (Feature 3 holds the table). The Draoi `EcologyAdapter` drives DraoiHexWorldEcology's `EcologySimulation`, the same sequence `EcologyModule` uses, so the two can't drift. Setup goes through DraoiHexWorldEcology's command executor bound to the runner's own simulation, so a scenario means the same thing live and headless.
- **Series.** The adapter accumulates weather inputs and latches due bands as the runner steps through weeks. It carries the change ledger, nutrient books and seasonal reservoirs as run data. Full layers are appended only when a run asks for them.
- **`SLOW_EcologyTestbedVerdict`**: the Controlled plan, no weather or hydrology. **`SLOW_EcologyTestbedLiving`**: the Living runs, with weather and hydrology from their adapters feeding ecology week by week.
- **Verdict rule, baseline and report** are the runner's, as in WeatherTestbed and HydrologyTestbed:
  - The tests fail on `HardFail`, `InvalidWorld` and `Incomplete`. `MagnitudeMisses` warn.
  - `Stages/EcologyTestbed/baseline.json` is keyed by world × mode × scenario.
  - Reports go to `out/CoW/ecology_testbed/` (PD-009).
- **Performance is report-only.** `cow.ecology.band_ms` and species/node counts are reported and never gate anything.

### Showcase E2E

`cow/ecologytestbed/test_ecology_showcase.py` is standalone, not in the default suite. It runs on `coast_range` in Controlled mode and steps with `cow.gamespeed.step` only. It has four beats:

| Beat | Setup | Fields | Comparative checks |
|---|---|---|---|
| Breeding seasons | deer and elk in one cell, `isolate_cell`, step 4 Seasons | species populations | deer births only in Spring; elk in Spring and Fall |
| Year quality | GOOD/AVERAGE/BAD climate years, 4 Seasons each | producer biomass | GOOD growth > AVERAGE > BAD |
| Nutrient flow | Controlled fire on one cell, 2 Years | `nutrient.soil` | burned cell's nutrient pulses then decays; neighbour unaffected |
| Succession counters | drought setup, step to trigger | `succession_progress` | drought counter rises and fires at 1.0 |

These follow the same rules as WeatherTestbed's and HydrologyTestbed's showcases:
- Every check compares two numbers from the same run, with no tuned thresholds. A failing check names itself and prints both values.
- Every field must stay finite and in range.
- It writes `out/CoW/ecology_showcase/index.html` and `summary.json`, plus captures from the shared view through the host's capture command.
- Watch mode (`SHOWCASE_WATCH=1`) switches to each beat's layer.

### Live stage

- **Shared view.** DraoiHexWorldEcology offers its fields (`ecology.state`, `ecology.health`, `ecology.producers_total`, `ecology.producer.<id>`, `ecology.group.<tag>`, `ecology.species.<id>`, `ecology.nutrient.<pool>`, `ecology.detritus.<id>`, `ecology.pressure.*`, `ecology.succession_progress`), and `ecology_view.json` chooses which are shown. There are several overlays: `ecology.migration` (decimated arrows), `ecology.runs` (fish runs along rivers), cluster events. Detail rows show in the viewer's selection block. The default layer is `ecology.producers_total` with the terrain blended underneath. In Living mode the weather and hydrology offers are listed too.
- **Card.** The card is DraoiHexWorldEcology's (`EcologyDebugDomain`). It has the pinned climate controls (Controlled mode), live sliders (`cow.ecology.params`) and readouts (state distribution, group totals, nutrient books, seasonal reservoirs). The shared `world`, `clock`, `health` and `viewer` sections are the host's. The EcologyTestbed card section comes from the host, so it holds the same controls as WeatherTestbed's and HydrologyTestbed's sections (Sync/Deferred, step one week, step one year) plus a read-only mode row.
- **Commands are the API.** The card and debug menu post the same DiaAPI commands.

### Scenarios and walkthrough

These reuse the CoW-Shared format unchanged. There's one scenario per test plus the sandbox presets as guided setups (about 20 files), in `Stages/EcologyTestbed/scenarios/`, with `vocabulary.json` and its sync test. A scenario that needs Living sets the shared format's optional `mode` key. The host refuses to run a scenario whose mode doesn't match the running stage, and gives the preset to relaunch with. A scenario's `checks` are what the matching SLOW test evaluates.

## Public Interface

### Stage

`Cluiche/Assets/CoW/Stages/EcologyTestbed/ecology_testbed.diastage`. It is launched from the Stage Catalogue or CoWTestbedHost's debug menu, with presets `coast-range-controlled`, `dry-interior-controlled` and `coast-range-living`, and it proves `draoihexworldecology.md`.

### Commands (DiaAPI)

| Command | Owner | Purpose |
|---|---|---|
| `cow.ecologytestbed.world`, `cow.ecologytestbed.status`, `cow.ecologytestbed.capture` | HexWorldTestbedHost (per-testbed prefix) | bundle status/load, stage state incl. mode, frame capture |
| `cow.scenario.list`, `run`, `walk` | CoW-Shared | scenarios |
| `cow.ecology.*` | DraoiHexWorldEcology | ecology tools (params, records, ledger, set_field, paint, isolate_cell, ignite, etc.) |
| `cow.gamespeed.step`, `cow.worldstep.step`, `cells.layer.*`, `cow.weather.*` (Living), `cow.hydro.*` (Living) | GameSpeed, World Step, DiaCellLayers, DraoiHexWorldWeather, DraoiHexWorldHydrology | stepping, layers |

There's no `cow.ecologytestbed.mode`, `climate.set`, `climate.region`, or `longrun` commands (see Resolved Design Decisions).

### Code

```cpp
namespace CoW::Testbeds { class HexWorldTestbedHost; }        // shared stage glue (extracted from WeatherTestbed)
namespace CoW::EcologyTestbed {
    enum class EcologyTestbedMode : uint8_t { Controlled, Living };
    class EcologyTestbedModule;                               // owns a HexWorldTestbedHost; adds mode + card section + pinned climate
    class EcologyTestbedClimateInput;                         // fills input arrays at Capture; biome baseline × sliders
    struct EcologyTestbedRunData;                             // ledger, nutrient books, seasonal reservoirs
    Draoi::HexWorld::SimRunner::RunPlan BuildRunPlan(EcologyTestbedMode mode);
    void RegisterChecks(Draoi::HexWorld::SimRunner::CheckRegistry& registry, EcologyTestbedMode mode);
}
namespace Draoi::HexWorld::SimRunner::Ecology { class EcologyAdapter; }   // Draoi, generic
```

## Features

| # | Feature | Spec | Status |
|---|---------|------|--------|
| 1 | Stage & World: **reuse `HexWorldTestbedHost`** (extracted by HydrologyTestbed Feature 1, which this feature waits for), `.diastage`/`.diaapp` with mode presets, shared-view hosting, card section, pinned climate (biome baseline × sliders, region overrides), selectors, the **showcase E2E** | TBD | Draft |
| 2 | Ecology Checks: pure helpers (health index, roster stability, group sums, nutrient books, seasonal reservoir accounting), the 18 tests as Hard/Default checks, baseline store | TBD | Draft |
| 3 | Headless Runner & Report: Draoi `EcologyAdapter`, run table, stub worlds, the two SLOW tests | TBD | Draft |
| 4 | Scenarios & Walkthrough: about 20 scenarios (10 Controlled S-2, 7 Living S-3, 3 nutrient/seasonal), vocabulary, mode guard | TBD | Draft |
| 5 | Climatology Source | TBD | Deferred to later (2026-12-14) |

**Build order:**
- Feature 1 follows DraoiHexWorldEcology Features 1–9 (data, state, equations, passes, state, events, module, save, debug).
- Feature 2 starts once DraoiHexWorldEcology F3 (cell equations) exists, on scripted series.
- Feature 3 follows DraoiHexWorldEcology F7 (module) and Feature 2.
- Feature 4 follows Features 1 and 3.
- **First full verdict:** Features 2 and 3 on stub worlds.

Living mode lights up with DraoiHexWorldWeather and DraoiHexWorldHydrology, and succession checks light up with DraoiHexWorldEcologySuccession.

## Binding Decisions

| ID | Decision | How it applies |
|----|----------|----------------|
| PD-002 | ProcessingUnit/Phase/Module | `EcologyTestbedModule` is a SimModule on SimPU; the runner owns its own simulation |
| PD-004 | No STL in public APIs | Results, summaries and reports use Dia containers |
| PD-009 | Output under `Cluiche/out/<AppName>/` | `out/CoW/ecology_testbed/`, `out/CoW/ecology_showcase/` |
| PD-012 | No modules in Draoi | Adapter and checks are plain Draoi code; the module, host and wiring stay in CoW |
| PD-015 | Tool tiers | No verdict in the stage; verdicts are `SLOW_` GoogleTests; cards are live-only |
| AD-002 | Four-tier dependency model | `HexWorldTestbedHost` is CoW (second consumer: HydrologyTestbed); pinned climate stays feature-local |
| AD-003 | GDD owns design intent | Deviations below go to the GDD session; the GDD is never edited from here |
| AD-005 | One stage per testbed | One stage; mode and world are launch presets |

## Deviations from the GDD

To fold back into `TestbedRoster.md`, `S2_SingleCellEcology.md` and `S3_LivingEcology.md` through the GDD session:

1. **S-2 and S-3 (EcologyTestbed) merge into EcologyTestbed**, a single stage with Controlled and Living modes. S-2 and S-3 retire from the roster.
2. Graphs and history are an Inspector concern, not an in-game panel (as WeatherTestbed and HydrologyTestbed).
3. Living checks run in their own `SLOW_` test, so the Controlled verdict is exactly the GDD's weather-free set.
4. The mode is a launch choice. Switching mode means relaunching.
5. Pinned climate controls are on the card (Controlled mode), not a testbed command set.
6. Long-run checks run headless over DraoiHexWorldSimRunner. The ≤ 5-minute budget is kept.
7. No single-cell world. S-2 tests run on Small sandbox worlds with `isolate_cell`.
8. Verdicts are `SLOW_` GoogleTests, not in-stage (PD-015).
9. The roster row in `TestbedRoster.md` ("spec not yet written") is stale.

## Dependencies

**Requires:** DraoiHexWorldEcology (F1–F9, F10–F11), DraoiHexWorldSimRunner, DraoiHexWorldView, DraoiHexWorldAssetBundle, CoWTestbedHost (shared sections, `HexWorldTestbedHost`), GameSpeedController, DiaCellLayers, DiaCellHistory, SimQueryHost, World Step. All built.

**Soft dependencies (modes and checks light up as they arrive):**
- **DraoiHexWorldWeather (Living mode).** Without it, Living mode is disabled. WeatherTestbed should pass before Living-mode results are trusted.
- **DraoiHexWorldHydrology (Living mode).** Without it, Living mode runs on weather alone with no rivers, no floods, no ice. HydrologyTestbed should pass before Living-mode water results are trusted.
- **DraoiHexWorldEcologySuccession (Living Test 17).** Without it, succession triggers are counted and published but no biome changes.

**Required by:** FullWorldTestbed (pattern source) and S-4 (dragon layer).

## Test Strategy

- **Unit (Feature 2):** each helper and check against scripted series with known answers. Each check has a pass case and a fail case, enforced by a registry-driven test.
- **Unit (Feature 4):** the about 20 scenarios load and validate against the real command export; the vocabulary sync test passes.
- **Integration:** runner vs live module give identical state for 40 Seasons; Sync = Deferred; pinned climate is deterministic and matches the ecology params sidecar maps.
- **Verdict:** both SLOW tests over the stub worlds at Small.
- **E2E:** smoke, view, scenarios and the showcase.
- **Sign-off gates (by eye):** playing the stage in both modes, the showcase in watch mode with its report, and the wording of the about 20 scenarios.

## Resolved Design Decisions

1. **Rinse and repeat of HydrologyTestbed** (user, 2026-12-14). Only the four listed differences are allowed.
2. **Mode is a launch preset** (2026-12-14). *Replaced:* a panel mode switch, then `cow.ecologytestbed.mode`. *Why:* the modes differ only in World Step order, and a runtime order switch isn't supported.
3. **Pinned climate on the card** (2026-12-14). *Replaced:* `cow.ecologytestbed.climate.*` commands. *Why:* fewer commands, and the sliders are ephemeral.
4. **Verdicts are `SLOW_` GoogleTests, not in-stage** (PD-015, 2026-12-04). *Replaced:* a headless runner on a worker job in the stage plus live check lines, reported through DiaAutomation. *Why:* a testbed loads and runs content, it doesn't judge it; one verdict path.
5. **Worlds are recipe bundles loaded at launch; shape checks are a separate tool step** (PD-015, 2026-12-04, narrowed 2026-12-10). *Replaced:* curated preset + seed worlds checked on every load, then baked bundles with a terrain hash.
6. **Cards are live-only; shared sections are the host's** (2026-12-04). The world picker, history, scrub, graphs, export and the scenario section all left the card. *Why:* one card that works in the game too.
7. **One shared world view; sims offer, the game picks** (2026-12-09). *Why:* every world-sim testbed needs the same switcher.
8. **A showcase with comparative checks alongside the verdict** (2026-12-08). *Why:* the user wanted to see that the ecology is reasonable on real terrain, and comparisons need no calibration.
9. **Graphs belong in the Inspector** (2026-11-16, fully deferred 2026-12-13). *Replaced:* an in-game graph panel.
10. **Baseline tolerance ±10% relative** (as WeatherTestbed and HydrologyTestbed). DraoiHexWorldEcology is deterministic, so frozen values reproduce exactly until code or parameters change.
11. **Stage-owned named selectors** (user, 2026-12-09, as WeatherTestbed). The stage owns `selectors.json`.
12. **Two SLOW tests replace a check-state flag** (2026-12-14). *Replaced:* a `LivingOnly` check state inside the Controlled report. *Why:* there's no new state in the Draoi runner, and the Controlled verdict simply never registers Living checks.

## Open Design Questions

None open at the system level. Feature-level questions go in each feature spec.

## Status

**Status:** `Draft`. Re-shaped 2026-12-14 from the Approved 2026-10-18 design (amended 2026-11-18 ecology expansion, 2026-12-04 tool tiers) to the HydrologyTestbed/WeatherTestbed pattern agreed that day. Needs your re-approval. No plan, no code.

**What changed:**
- **Structure:** repeats HydrologyTestbed's shape with four differences (Controlled/Living modes, pinned climate, succession optional, ecology-specific run data).
- **Shared code:** reuses `HexWorldTestbedHost`, extracted from WeatherTestbed by HydrologyTestbed Feature 1 (not built yet).
- **Features:** 1 Stage & World (host + presets + showcase), 2 Ecology Checks, 3 Headless Runner (two SLOW tests), 4 Scenarios, 5 Climatology (deferred).
- **Stale references fixed:** World Step Capture/Commit (not "frame after week 13"), ecology params sidecar maps (not `IBiomeSeasonalBaseline` + `biomes.json`), input arrays latched at Capture (not `IEcologyWeatherInput` implementations), DraoiHexWorldHydrology Approved (not "not written yet"), DiaCellLayers (not CellField), `Cluiche/CoW/Testbeds/EcologyTestbed/` paths, `cow.ecology.params {action...}` and `cow.ecology.records {action...}` commands, hand-written messages in `EcologyMessages.h`.
- **Modes:** launch presets (not panel switch), both run the same modules, differ only in World Step order and input source.

**Known blockers:** DraoiHexWorldEcology Features 1–11 (data, state, equations, passes, state, events, module, save, debug, nutrients, seasonal presence) are still being built.
