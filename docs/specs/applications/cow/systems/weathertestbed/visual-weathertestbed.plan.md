# Visual WeatherTestbed: roadmap plan

**Spec:** @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.md
**Status:** In Progress

Cross-feature roadmap (written 2026-12-09) from "WeatherTestbed works end to end" to "a developer watches the weather move in the game viewport, can switch between layers the way WorldGenTestbed switches elevation and latitude, and can open the run's record later". It orders work that lives in several specs and plans. Feature plans stay the trackers for their own rows. This plan only says **what runs next and what can run alongside it**. Each row names the plan or spec it executes.

## Direction (user decisions, 2026-12-09)

These are settled. Spec rows record them. They are not reopened in interviews.

1. **One shared in-game world view.** `WorldGenViewHost` (`Cluiche/CoW/World/WorldGen/WorldGenViewHost.h/.cpp`, about 1,060 lines, private to WorldGenTestbed) is extracted and generalised into **`DraoiHexWorldView`**, a Draoi package under `Draoi/HexWorld/`. It holds the layer switcher, hotkeys, legend, click-a-cell details, camera, overlay hosting, and a redraw when a layer's version bumps. It uses the shared grid (`WorldGenerationModule::GetHexGrid()`, already built) and DiaCellLayers / DiaBgfx `CellFieldRenderer` (Dia, already built).
2. **Placement is Draoi, wiring is CoW.** Draoi gets plain classes only, with no modules (PD-012). The module that hosts the view stays in each CoW testbed. CoW-only overlays stay in CoW: dragon-layer sites (Hearth, Nexus, thrones, starts) and guarantee evidence. `WorldCameraController` and `IWorldGenView` (CoW) either move down with the view or become a small seam, and the spec decides which. The second Draoi consumer is the HexWorld editor's 2D cell map. That map is not built yet, so it is an open design question in the spec.
3. **Sims offer, the game picks.** Each Draoi sim package (terrain, weather, later hydrology and ecology) **offers** a catalogue of the fields it can show and how to read each one per cell. A **CoW config file** chooses which of them are shown, with label, range, colour ramp and hotkey (for example `Cluiche/Assets/CoW/Global/Weather/weather_layers*.json`; a schema already exists). A field the config leaves out is never registered. Not every game wants temperature. Ranges and colours live in data ("everything tweakable").
4. **The view reaches every world-sim testbed.** WorldGenTestbed (terrain), WeatherTestbed (terrain plus weather), then HydrologyTestbed and FullWorldTestbed. Hydrology and ecology add one field offer and one CoW config each.
5. **The E2E stays the gate, and the view is how you watch it.** Showcase checks remain comparative (stage-and-world.md, Showcase amendment). The HTML report is the record you can reopen. The live view is how you watch it happen.

## Parallel lanes

```
 now ──────────────────────────────────────────────────────────────────────────►

 Lane A  build   [A1 smoke]─[A2 showcase green]─[A3 selector src]
 Lane E  build                  [E1 card model]─[E2 cmds+obs]──────[E3 card host]
 Lane B  docs    [B1 view spec + mockup]─[B2 consumer amend]─[B3 WT amend]
 Lane D  decide  [B4 storm movement, with the GDD session] ............ any time
                                │
                                ▼ (B1+B2 Approved)
 Lane C  build              [C1 plan]─[C2 DraoiHexWorldView]─[C3 terrain onto view]
                                                               │
                                                               ▼
 Lane W  build                                  [W1 weather offer+config]─[W2 host]─[W3 row 14]─[W4 eyeball]
                                                                                      │   (E3 + A2)
                                                                                      ▼
 Lane F  build                                                    [F1 watch mode]─[F2 captures]─[F3 sign-off]
 Lane G  later                                                         [G1..G4 "great"]──►[H close-out]
```

**What can truly overlap.** The dia CLI cannot use worktrees: every build hits the main repo, and MSBuild stays at `/m:2`. So **only one session builds at a time.** The safe overlap is:
- **One docs session plus one build session.** Lane B (and B4), which needs you for interviews, runs while Lane A, then Lane E, builds.
- Inside a build lane, subagents may write code in parallel only when they touch different projects (no shared vcxproj). Verification builds still run one at a time. Lane C (new Draoi project plus WorldGen) and Lane E (WeatherTestbed files in the CoW project) both touch `CoW.vcxproj`, so run them in sequence, not side by side.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| A1 | **Smoke E2E** = stage-and-world.plan.md row 23: launch on `coast_range`, wait for ready, step 4 weeks, Sync to Deferred and back, exit; no Error logs (Degraded is expected) | Scenario passes; quote the pass line | Done | sonnet | Lane A, start now. Extend the existing `cow/weathertestbed` E2E scenario. E2E does not build: `dia run` the game first, kill any leftover `CluicheTest.exe`, read the session log rather than the summary line. Update row 23 in its own plan; Done 2026-12-09, see stage-and-world row 23 |
| A2 | **Showcase green** = stage-and-world.plan.md row 36: debug the hang in `Cluiche/Tests/E2E/scenarios/cow/weathertestbed/test_weather_showcase.py` (plan `plans/cow/weathertestbed_showcase.json`), then get all four beats and every comparative check passing | `dia test e2e --suite=cow/weathertestbed_showcase --no-build` passes, and `Cluiche/out/CoW/weather_showcase/index.html` is written | In Progress | sonnet | Lane A, after A1 (shares the stage). Use a short timed run first; the likely cause is a poll loop waiting on a step that never commits. Follow the debug skill: one hypothesis, one change, stop after three failed fixes. No view is needed for this row; watch mode is F1; See stage-and-world row 36: runs end to end in ~2.5 min, 10/13 checks pass, 3 real findings (storm rain, drought land-wide) awaiting a user decision; 12 of 13 checks pass in ~2.5 min; only the storm-rain check fails and is held for B4 (user decision 2026-12-09). Go on with A3 and E1 |
| A3 | **Selector source**, BACKLOG row "WeatherTestbed selector source": supply a `CellSelectorSet` to `WeatherTestbedModule::SetSelectorSource` from the loaded bundle or presets so that `cow.weather.wind set_region` works in the stage | RED then GREEN wiring test; `set_region` resolves a named selector | Not Started | sonnet | Lane A, after A2. First add it as a row in stage-and-world.plan.md (14b), then strike the backlog row with `dia docs backlog move` |
| B1 | **Spec DraoiHexWorldView**: `/spec-feature` at `docs/specs/features/draoi/extract-hexworld-view.md` (precedent: `extract-hexworld-terrain.md`; parent `docs/specs/applications/draoi/draoi.md`). Record Direction 1 to 4 as decisions. Interview the user on: base map under a sim layer (replace terrain colours, or blend over terrain shading); week-to-week transition (snap, or fade); one coloured layer plus overlays versus split view; in-game controls (shared `clock` section enough?). Open Design Questions: editor 2D cell map as the second consumer; `WorldCameraController` / `IWorldGenView` move or seam | Spec Approved by the user | Not Started | sonnet | Lane B, start now (docs only, parallel with Lane A). **HTML mockup first** of the view (switcher, legend, overlays, click detail) and a recorded user sign-off. The spec includes the escalation check: name any Dia change the view needs and get the user's confirmation. Ask the user if they want opus for this design row (default sonnet) |
| B2 | **Consumer amendments** for "sims offer, the game picks": amend `worldgeneration/worldgen-view` (WorldGenTestbed moves onto the shared view; terrain field offer; sites and evidence overlays stay CoW) and `draoihexworldweather/weather-debug` (field offer in `Draoi/HexWorld/DraoiHexWorldWeather`, CoW `weather_layers` config; decide where `WeatherLayerRegistration`, `WeatherLayerSource`, `WeatherWindOverlay` and `WeatherCellDetails` land, today in `Cluiche/CoW/World/Weather/Debug/`) | Amendment sections Approved | Not Started | sonnet | Lane B, after B1 fixes the offer shape. Amend in place (dated amendment sections). Note in `draoihexworldhydrology/hydrology-debug` that it adopts the same pattern when its plan is redone (it already needs a Draoi re-plan) |
| B3 | **Amend WeatherTestbed** `stage-and-world.md` and its plan: (a) new row "host DraoiHexWorldView" (add `Camera2DModule` and `InputStreamModule` to `Cluiche/Assets/CoW/Stages/WeatherTestbed/misc/ApplicationFlow/weather_testbed.diaapp`, following `world_gen_testbed.diaapp`; default layer is a weather layer with wind arrows on); (b) showcase item 1: an opt-in **watch mode** where the window is visible, each beat switches to its layer (temperature/snow, precipitation, pressure, moisture) and holds each step briefly, while default CI runs stay fast; (c) items 4 and 5: the run also writes `summary.json` (per-beat measured values and check results, so a run can be verified without the HTML), and row 38 captures come from the shared view; (d) rows 14 and 18 re-pointed at the shared view; (e) fix the `.diastage` description ("engine HUD only..."). Also check whether Feature 4 (scenarios-and-walkthrough) still fits PD-015 plus the shared view, and record re-plan rows if it does not | Amendment Approved; plan rows added | Not Started | sonnet | Lane B, after B2. Docs only |
| B4 | **Storm movement decision.** Storms currently decay in place (anomaly 0.7 per week, no advection), so they never travel on screen. This is GDD TechnicalSpec §2 territory, so **do not edit the GDD**: put the question to the user, then send exact fold-back text to the CoW/GDD session. If storms are to move: a DraoiHexWorldWeather amendment plus plan row (advection), a storm-beat movement check in showcase item 3, and a re-run of `SLOW_WeatherTestbedVerdict` Test 3 | Decision recorded in the A4 weather spec | In Progress | sonnet | Lane D, any time; needs the user. Without it the weather view looks static for storms; Fold in the storm-rain finding (BACKLOG 'Storm rain and drought spill-over'): storms must also bring rain, not just move. Needs the user + GDD session |
| C1 | **Plan DraoiHexWorldView**: `/implement` writes `extract-hexworld-view.plan.md` from the approved B1 spec | Plan exists, with a Model column | Not Started | sonnet | Lane C, after B1 and B2 are Approved. Apply the speed-up pass (batch long test runs) |
| C2 | **Build DraoiHexWorldView** (the C1 plan rows): new Draoi package under `Draoi/HexWorld/`, plain classes, over the shared grid and DiaCellLayers | The C1 plan's tests; `dia check arch` (no module in Draoi, no Draoi dependency from Dia); `dia check deps` | Not Started | sonnet | Lane C. One build session. Commit per plan row |
| C3 | **Terrain onto the view**: terrain field offer, CoW terrain layer config, and WorldGenTestbed moved onto the shared view (the B2 worldgen-view amendment plan rows) | **Regression gate:** WorldGenTestbed E2E and `test_worldgen_screenshots.py` pass; same layer list and hotkeys as before; cell-dump parity on one preset | Not Started | sonnet | Lane C. Prove with cell data, not screenshots; keep one screenshot for the user's eye |
| E1 | **Card model** = stage-and-world.plan.md row 15 (`WeatherTestbedCardModel`, `WeatherTestbedCardStats`) | Row 15's tests | Not Started | sonnet | Lane E, after A2 (any time before E3). Mockup v5 is already signed off; do not re-ask |
| E2 | **Commands and instrumentation** = stage-and-world.plan.md rows 16 and 17 | Rows 16 and 17 tests | Not Started | sonnet | Lane E, after E1 |
| E3 | **Card hosting** = stage-and-world.plan.md row 18 | Row 18's tests | Not Started | sonnet | Lane E, after E1, E2 and B3(d) |
| W1 | **Weather on the view**: weather field offer (Draoi) and CoW `weather_layers` config, with the wind-arrow overlay as a view overlay (the B2 weather-debug amendment plan rows) | Amendment plan tests; layers listed from config only, and a field left out of the config is not registered | Not Started | sonnet | Lane W, after C3 |
| W2 | **WeatherTestbed hosts the view** (B3(a) row) | Manifest validates; E2E: the stage reports the view active with a weather layer | Not Started | sonnet | Lane W, after W1 |
| W3 | **Switcher wiring** = stage-and-world.plan.md row 14 (click-a-cell detail, boundary switch, layer list and hotkeys, Snow = K) | Row 14's tests | Not Started | sonnet | Lane W, after W2 |
| W4 | **Eyeball gate**: the user plays the stage, switches Elevation, Rain, Moisture and Temperature with wind on, and watches seasons, rain shadow and storms move | User says it reads right | Not Started | haiku | Lane W. Launch with `dia launch`; the user judges. Record sign-off in stage-and-world.md |
| F1 | **Watch mode** for the showcase (B3(b) row) plus `summary.json` (B3(c)) | Watch run shows each beat's layer; `summary.json` written with every check value | Not Started | sonnet | Lane F, after W4, E3 and A2 |
| F2 | **In-game captures** = stage-and-world.plan.md row 38, captured from the shared view | Row 38's test; a failed capture fails the scenario | Not Started | sonnet | Lane F, after F1. Pattern: `test_worldgen_screenshots.py` |
| F3 | **Showcase sign-off**: the user watches a watch-mode run and reviews `index.html` with captures | User sign-off recorded (closes rows 37 and 38) | Not Started | haiku | Lane F |
| G1 | **Scenarios and walkthrough** (Feature 4): in-game "what to watch" text, live check lines, walkthrough steps that switch layers on the shared view. Re-plan per B3, then build | Feature 4 plan | Not Started | sonnet | Lane G, after F3. This is the in-game "understanding" layer |
| G2 | **Storm movement build** if B4 says storms move | B4 plan rows; showcase storm check passes | Not Started | sonnet | Lane G, after B4 and F3 |
| G3 | **Baked bundles** = stage-and-world.plan.md row 35 (HexWorldTestWorlds bakes `coast_range` and `dry_interior`; the ids stay, so nothing downstream changes) | Row 35 | Blocked | haiku | Blocked on HexWorldTestWorlds. Recipe bundles work until then |
| G4 | **Features 3 and 5**: headless-runner re-plan (it predates SimRunner); time-series graphs (Inspector side) | Their plans | Not Started | sonnet | Lane G, optional for "great visual" |
| H1 | **Feature 1 close-out**: stage-and-world.plan.md rows 9 to 13, 19 and 24 to 29 (mode switch, step-one-week, Sync = Deferred equivalence, launch presets, smoke re-run, perf report, gap audit, observation scan, scoped verify, spec Done) | Spec Done | Not Started | sonnet | Last. No sanitizer and no full suite here (the weather-stack close-out owns those) |

## Execution notes

- **Docs session (needs the user):** `B1 → B2 → B3`, with B4 whenever the user is free. Start with `/spec-feature extract-hexworld-view` and the Direction section above.
- **Build session:** `A1 → A2 → A3 → E1 → E2`, then `C1 → C2 → C3 → W1 → W2 → W3 → W4 → E3 → F1 → F2 → F3`, then G and H. Resume Feature 1 rows with `/implement docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md`.
- `/clear` after each feature-sized lane (A, E, C, W, F) and give the exact resume command.
- Opus only with the user's go-ahead (default sonnet/haiku).
- Update the owning plan's row in the same commit as the code. Update this plan's row when the owning row reaches Done.
