# Feature Spec: DraoiHexWorldView (shared in-game hex world data view)

**Parent:** @docs/specs/applications/draoi/draoi.md (extraction specs; placement decided 2026-12-09)
**Status:** `Approved` (2026-12-09, user). **Mockup:** v4 **signed off by the user 2026-12-09** ([mockups/hexworldview.html](mockups/hexworldview.html)); build tasks 2 onward are unblocked. Do not re-ask.
**Origin:** User, 2026-12-09: WeatherTestbed draws nothing in the viewport; the terrain testbed's view (elevation, latitude, ...) is the model, and weather, hydrology and ecology need the same. Roadmap: @docs/specs/applications/cow/systems/weathertestbed/visual-weathertestbed.plan.md (Direction, rows B1 to W4).
**Depends on / ordering:** DiaCellLayers, DiaBgfx `CellFieldRenderer` (Dia, built); `DraoiHexWorld` core (built); the terrain extraction (Done 2026-11-22). Unblocks WeatherTestbed row W2 and the Hydrology and Ecology testbeds.

## Summary
Extract the map view that today lives inside CoW's `WorldGenViewHost` (about 1,060 lines, private to the WorldGen testbed) into a Draoi package, `DraoiHexWorldView`. It owns the hex grid registration, layer switcher, hotkeys, legend, click-a-cell detail, camera and overlay hosting, and re-uploads a layer when its version changes. Draoi sim packages (terrain, weather, later hydrology and ecology) **offer** the fields they can show; a **CoW config file** chooses which fields appear, with label, range, ramp and hotkey. Every CoW testbed then hosts the same view, and a developer watches the data change in the game viewport while the sim runs.

## Goals
- One view, any hex-world sim: WorldGenTestbed moves onto it with no behaviour change; WeatherTestbed gains a live weather map; Hydrology and Ecology testbeds add one offer and one config each.
- A field a game does not want (for example temperature) is never registered, listed, hot-keyed or exposed through `cells.*` commands.
- Weather is watchable: snap to each committed week, or fade between weeks (a live attribute).
- Terrain context under a sim layer: an optional elevation shade toggle.
- The view is read-only (PD-015): it shows and inspects; it never edits or writes content.

## Non-goals
- Editing, painting or saving worlds (HexWorldEditor, offline).
- The 3D strategic map (DraoiHexWorldRender3D, DiaToonShading): a different renderer.
- A split or side-by-side view; the view shows one coloured layer plus overlays (user decision 2026-12-09, a later feature).
- Its own play/pause/step strip: time controls stay in the shared `clock` section (user decision 2026-12-09).
- Per-sim registration code in the CoW weather/hydrology debug plans beyond the offer and config shape (those plans are amended by roadmap row B2).
- History, timeline and scrub (HexWorldInspector).

## Design

**Naming (user 2026-12-09).** In the panel this is the **HexWorld Viewer**: a shared section (registered once by the host, at the top, listed in each card's `uses:`), not a card. Each system's tools are its own card.

### Package and layering
`DraoiHexWorldView` under `Draoi/HexWorld/`. Plain classes, no modules (PD-012). It includes Dia (DiaCellLayers, DiaBgfx cell-field types, DiaCore debug draw, DiaMaths) and `DraoiHexWorld` core only. Nothing in a sim package depends on the view; the two small interfaces sims implement live in core (below).

### Two seams in `DraoiHexWorld` core (new headers; AD-001 note under Binding Decisions)
- `IHexWorldFieldOffer`: what a sim package can show. A list of `FieldOffer { id, group, kind (continuous | categorical), read(float* out, count), version() }`, plus `Dimensions()`, `Revision()`, `Availability()` (ready + reason) and the shared grid. Terrain's `WorldLayerSource` becomes the first implementer; weather's `WeatherCellFields` / `WeatherLayerSource` the second.
- `IHexWorldOverlay`: `{ id, label, defaultEnabled, available(), Draw(IDebugDraw&, selection) }`. Overlays that need only Draoi data move with the package that owns the geometry (terrain: rivers, selection neighbours, region edges, markers via `WorldOverlayGeometry`; weather: wind arrows). CoW content overlays stay in CoW (dragon-layer sites, dynasty starts, guarantee evidence).

### What moves, what stays
Moves into `DraoiHexWorldView`: grid and registry registration and in-place rebuild on size change; layer binding; uploader and viewer construction; `Update` (input to camera to pointer frame) and `Draw` (base resolve, version-gated upload, CellField draw request, overlays, selection outline, hover); colour-mode (layer) switching, legend, selection API (the generic half of `IWorldGenView`); overlay hosting and its draw budget; `WorldCameraController` (a plain class over DiaMaths; the terrain extraction spec kept it in CoW because it had one consumer, which this feature reverses).

Stays in CoW: the module that owns a view instance per testbed (`WorldGenTestbedModule`, `WeatherTestbedModule`, ...); `Camera2DModule` / `InputStreamModule` binding (the view only sees the existing function **ports**: window size, get/set camera, read input); registration of `CellLayerViewerDomain` with the debug-domain registry and of `DebugLayer()` with the debug layer manager (PD-012: debug-domain wiring is application code; the view exposes both objects); CoW-only overlays; the site-kind and guarantee extensions of `IWorldGenView` (a CoW interface that extends the generic one); the layer config files.

### Config picks, sims offer
A CoW **view config** (JSON, schema'd, one per testbed or sim; for example `Cluiche/Assets/CoW/Global/Weather/weather_view.json`) lists the offered fields to show, in picker order, with `group`, `label`, `hotkey`, `min`/`max`, `ramp` and `default`. Where a ValueSchema sidecar already carries these (`weather_layers.schema.json`: `cow.weather.layers/<field>`), the sidecar is the source and the config only lists ids and order. Rules:
- An offered field not in the config is never registered.
- A config entry naming an unknown offer id is a startup error naming the file and id; the view builds with the rest.
- A duplicate hotkey is logged once and the first entry wins (existing `HotkeyTable` behaviour).
- **Only loaded systems appear (user decision 2026-12-09).** Layers, overlays, hotkeys, selection rows and the system's card exist only because a loaded system offered them. A stage without a system (for example no weather) has no option for it anywhere: no `Precipitation` entry, no `R` hotkey, no wind overlay, no weather rows, no `cells.*` reply naming it.
- **Loaded but not ready is greyed (user decision 2026-12-09).** `IHexWorldFieldOffer` reports `Availability { ready, reason }` (for example "weather spinning up", "weather Failing", "reloading bundle"). A not-ready system's layers and overlays stay listed but disabled with the reason; their hotkeys do nothing. If the active layer becomes unavailable the view falls back to the default terrain layer and logs once; it does not switch back on its own.
- **Selection rows stay in the HexWorld Viewer (user 2026-12-09), not in system cards.** The active layer's system is listed first and open, with the active layer's row marked; other systems show a one-line summary until opened. "Pin to map" keeps the rows in a small panel in the game view that updates as weeks commit. Cards may use the selected cell as a tool input (for example Force storm), but do not show the analysis.
- Look numbers are attributes with sidecar ranges, never literals (everything tweakable): `transition_ms`, `shade_strength`, `overlay_alpha`, marker scales.

**Mockup audit rules (user 2026-12-09, from the v3 audit).**
- **Hotkeys come only from the CoW view config** (or the sidecar it points at). Camera keys are reserved: `W A S D`, `Q E`, arrows, `+ -`, `Home`. A config hotkey on a reserved key is refused with one log line, and the layer stays selectable from the picker.
- **Terrain layers ship with no hotkeys.** That keeps today's behaviour for AC 2 (WorldGenTestbed has none). A testbed config may add them later. Weather keeps its sidecar keys (`m t p r c k`).
- **The picker is a two-level tree: system, then the owner's group**, for example World Generation ▸ Climate ▸ Temperature. Groups collapse and a filter box narrows the list. Terrain alone offers 36 layers in 9 groups, so a flat list does not scale.
- **Same label, different owner.** When two loaded systems offer the same label (World Generation's climate `temperature` and `moisture` and Weather's), both labels are qualified by owner, for example "Temperature (World Generation)" and "Temperature (Weather)". The hotkey goes to the entry the config names. A second claim on the same key is the existing first-wins log line.
- **Only `kind: field` entries are layers.** The sidecar's history event entries (`weather.storm`, `weather.storm_track`, `weather.drought`, `weather.drought_end`, `hydro.flood_start`, ...) are not offered as layers. A system that wants them on the map registers an overlay.
- **Terrain's Rivers overlay stays terrain's.** Hydrology adds its own layers (`hydro.river_flow` and the rest) and its inundation overlay (hydrology-debug). The two are different data and both can be on.

### Week-to-week transition
`transition_ms` (live attribute; 0 = snap, the default): on a layer version bump the view keeps the previous upload, draws it, and crossfades to the new one over `transition_ms` of **wall** time, so a running clock reads as continuous change. A paused or stepped clock lands on the exact committed data. The view always holds exactly two uploads per visible layer. Mechanism is a spike (task 0): two CellField layers drawn with an alpha ramp if the renderer supports per-layer alpha; if it does not, the needed Dia change is flagged under the escalation rule and the fade is deferred (snap ships).

### Terrain shade
`terrain_shade` toggle (panel label "Terrain under layer"; default off, and the weather and hydrology configs turn it on at 0.35): mixes the **Relief look** (`worldgen.relief`: terrain colours plus hillshade, the default base layer) with the active data layer. `shade_strength` (panel label "Terrain mix") is the mix: 0 shows the data only and 1 shows the terrain only. It is not applied when Relief itself is the active layer. Same two-layer mechanism as the fade; same spike. **Clarified 2026-12-09 (user question):** the week transition (panel label "Week blend") only blends last week's values into this week's on the same layer. It never fades the layer out to terrain; only Terrain mix shows terrain.

### Controls the view owns
Layer switcher (grouped), per-layer hotkeys, legend, overlay toggles, click-a-cell selection and hover, camera pan and zoom. Cards drive it through the same commands the UI uses (DiaAPI rule): `cells.*` sim-hosted commands registered through the injected `IMirrorQueryRegistrar`. Play, pause, step and speed are not its job.

### Threading
SimPU only, as today. Every call comes from the thread that owns the viewer. No mutex-guarded cross-PU reads (PU boundaries are streams).

## Acceptance Criteria
1. `DraoiHexWorldView` builds with includes of Dia and `DraoiHexWorld` core only; no `CoW`, no `Modules/`, no module class, no debug-domain registration; `dia check arch` and `dia check deps` pass.
2. **Terrain parity.** WorldGenTestbed on the shared view has the same layer ids, groups and hotkeys, the same overlays and toggles, and identical per-layer cell dumps and hashes as before; world-gen goldens are byte-identical; the WorldGen screenshot E2E passes.
3. **Config picks.** A field offered but absent from the config is not registered (not in the picker, hotkey table or `cells.*` output); an unknown id in the config is an error naming file and id while the rest builds; a duplicate hotkey is logged once.
3c. **Hotkeys and labels.** A config hotkey on a reserved camera key is refused with one log line and the layer is still in the picker. Two loaded offers with the same label are both shown qualified by owner. Sidecar event entries are never registered as layers. WorldGenTestbed registers no layer hotkeys.
3a. **Absent systems are absent.** In a stage with terrain and hydrology only, the picker, hotkey table, overlay list, selection and `cells.*` output name no weather or ecology field; adding the weather module adds them with no view change.
3b. **Not ready is greyed.** A loaded system reporting not ready shows its layers and overlays disabled with the reason; its hotkeys are inert; an active layer that goes unavailable falls back to the default terrain layer with one log line; ready again re-enables them without changing the active layer.
4. **Sims offer.** Weather implements `IHexWorldFieldOffer` for its committed fields; a fake sim with two fields (and no CoW) builds a working view in a Draoi test.
5. **Version-gated redraw.** A new committed revision re-uploads the active layer within one frame pair; an unchanged revision uploads nothing (`UploadCount`); a layer switch uploads once.
6. **Transition.** With `transition_ms` 0 a new week shows the exact committed values on the next draw; with a non-zero value the drawn alpha ramps from the previous upload to the new within `transition_ms` and lands on the exact values; pausing during a fade completes it. (If the spike finds a Dia change is needed, AC 6 and 7 become deferred and the notes say so.)
7. **Terrain shade.** The toggle draws the shade layer at `shade_strength` over the active layer and removes it cleanly; off by default.
8. **Click and hover.** Click selects one cell; detail rows come from the registered `CellDetailRegistry` providers; an off-map click clears.
9. **Overlays.** An `IHexWorldOverlay` registered by a package or by CoW appears in the overlay list with its label and default state, draws only when enabled and available, and the debug-draw drop count is surfaced.
10. **Rebuild.** A size or dimension change rebuilds the grid in place (stable registry address, layers re-registered, one flush update), as today.
11. **Teardown.** `Teardown()` is idempotent and a second visit to the stage leaks no registrations, commands, layers, overlays, details, uploader or viewer.
12. **Tweakables.** `transition_ms`, `shade_strength`, `overlay_alpha` and marker scales are attributes with sidecar ranges and no literal in code.
13. **Instrumentation.** Build/teardown and config errors are logged; `Draw` has a `DIA_PROFILE_SCOPE`; upload count, dropped lines and read failures are metrics; the view reports a health state (Failing when a config error left it with no layers).
14. **Threading.** All view entry points assert they run on the owning thread in Debug.

## Tasks
| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | Spikes (read-only plus a throwaway test): (a) can `CellFieldRenderer` draw two layers with per-layer alpha so crossfade and shade need no Dia change; (b) where `WeatherLayerSource` / `WorldLayerSource` fit `IHexWorldFieldOffer`; (c) size each `WorldGenViewHost` method as generic, terrain-owned or CoW-owned | Findings in notes; a Dia change is flagged, not made | Not Started | sonnet | Escalation rule: a new Dia header or API stops here for the user |
| 1 | Mockup `mockups/hexworldview.html`: layer switcher with groups and hotkeys, legend, overlay toggles, shade and fade controls, click detail, weather and terrain examples | Opens in a browser; user sign-off recorded here | Done | sonnet | **Signed off 2026-12-09 (v4).** v1 to v4 iterations: host-layout-v2 look, HexWorld Viewer + tools-only cards, real layer ids, audit rules, Week blend vs Terrain mix, selection rows |
| 2 | RED then GREEN: core seams `IHexWorldFieldOffer`, `IHexWorldOverlay` and fakes in `DraoiHexWorld/Testing/` | AC 4 (fake sim) | Not Started | sonnet | New core headers: AD-001 sign-off first |
| 3 | RED then GREEN: view config schema, loader and validation | AC 3, AC 12 | Not Started | sonnet | Reuse the DiaValueSchema sidecar path |
| 4 | Move `WorldCameraController`; build the view core (grid, registry, uploader, viewer, `Update`, `Draw`) against fakes | AC 1, AC 5, AC 10, AC 11, AC 14 | Not Started | sonnet | `dia docs vcxproj-add`; one build at a time |
| 5 | Overlay hosting, selection, hover and detail wiring | AC 8, AC 9 | Not Started | sonnet | |
| 6 | Transition and terrain shade (per spike) | AC 6, AC 7 | Not Started | sonnet | Defer with a note if a Dia change is needed |
| 7 | Terrain implements the offer; terrain overlays move to the terrain package; WorldGenTestbed onto the shared view; CoW keeps sites, starts and evidence. **World Generation card clean-up (user 2026-12-09):** audit `WorldGenDebugDomain.cpp` and `debug-panel.html` against card v3.2; colour modes, legend, overlay and site-kind toggles and inspector rows leave the card for the HexWorld Viewer section; stage timings go to the health row; the card keeps terrain shape sliders, seed/Random/Regenerate/Cancel and Validate | AC 2 | Not Started | sonnet | Parity by cell dumps and hashes, one screenshot for the user's eye |
| 8 | Instrumentation and health | AC 13 | Not Started | sonnet | |
| 9 | Exhaustive gap audit and edge tests (empty config, no layers, size change mid-fade, two views alive, teardown during fade) | Gap list in notes | Not Started | sonnet | No mutation checks |
| 10 | Observation Opportunity Scan; scoped verification (`dia run googletest --filter` on the touched suites, `dia check arch`, `dia check deps`, `dia docs precommit`) | Pass or fail, failing names only | Not Started | sonnet | |
| 11 | Close-out: plan rows Done, `dia docs spec-done`, update the Draoi parent spec | Spec Done | Not Started | haiku | |

## Binding Decisions
| Decision | How this feature complies |
|---|---|
| PD-011 Layers point down only | The view includes Dia and `DraoiHexWorld` only; sims never include the view (the two seams sit in core); CoW includes both. |
| PD-012 Draoi has no modules | `DraoiHexWorldView` is classes only. `Camera2DModule`/`InputStreamModule` binding, debug-domain registration and `DebugLayer()` registration stay in the CoW module; the view takes function ports and exposes the objects. |
| PD-013 Sims are scheduler-agnostic | The view reads a sim's committed state through the offer; it never steps or schedules a sim and runs on the owner's thread. |
| PD-014 Dia has no world vocabulary | Nothing new in Dia unless the task 0 spike proves per-layer alpha is missing; then the generic API ("draw a cell-field layer with alpha") needs sign-off. The two new seams are Draoi core, not Dia. |
| PD-015 No in-game editor | The view is a read-only inspection surface; it never writes content. |
| Escalation rule (CLAUDE.md) | This feature adds headers to Draoi (core and the new package) from a CoW-driven task, so the placement was confirmed with the user on 2026-12-09 (Draoi view, CoW wiring). |

## Open Design Questions
1. **Is the view really a Draoi package yet?** Inside one game it is one consumer family (four CoW testbeds), which the 2026-11-21 terrain spec treated as failing the admission test for `WorldCameraController`. The case now is the user's second game plus the HexWorldEditor's 2D cell map; if the editor renders its map differently (outside the debug-draw path), the second consumer is weaker. Cost of being wrong is small (moved files), so this ships as Draoi; revisit if neither consumer uses it by the time the editor map is built.
2. **Crossfade and shade depend on per-layer alpha in the cell-field renderer.** If absent, either add a generic Dia draw option (needs sign-off) or ship snap only and drop the shade. The task 0 spike decides; ACs 6 and 7 are written to defer cleanly.
3. **Who writes the registration code for each sim?** Today CoW's `WeatherLayerRegistration` and `WorldLayerSource` register layers themselves. This spec defines the offer and the config; whether weather's offer implementation lives in `DraoiHexWorldWeather` or stays a CoW adapter (weather's registration is bound to the CoW sidecar today) is decided in the weather-debug amendment (roadmap row B2), not here.

## Status
Approved 2026-12-09 by the user; mockup v4 signed off the same day (task 1 Done). Interview answers recorded: layered base map with optional shade toggle; snap plus fade toggle in this spec; one layer plus overlays; view owns layer, overlay and inspect only. **Plan:** @extract-hexworld-view.plan.md (written 2026-12-09).
