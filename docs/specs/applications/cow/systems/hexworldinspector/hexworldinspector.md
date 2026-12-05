# System Spec: HexWorldInspector

**Parent:** @docs/specs/applications/cow/cow.md  
**Origin:** 2026-10-19 world-sim product review. The user asked for "an inspector to capture more graphs, charts and data insights into behaviours".  
**Mockup:** [mockups/world-sim-inspector-v3.html](mockups/world-sim-inspector-v3.html) (amended 2026-12-04, audit: v3 is current; v1 and v2 are earlier records)  
**Built on:** @docs/specs/applications/dia/systems/diacellhistory/diacellhistory.md, @docs/specs/applications/dia/systems/diacelllayers/diacelllayers.md, @docs/specs/applications/dia/systems/diavalueschema/diavalueschema.md, @docs/specs/applications/cluicheeditor/systems/pluginbrowser/game-scoped-plugins.md

**Amended 2026-12-04 (tool tiers, PD-015):** The Inspector may trigger the game's shared commands (destructive ones confirm) but never writes content files; tuning and running sims moved to CluicheEditor and in-game debug. Live-only cards (amended 2026-12-04, PD-015 live-only cards): HexWorldInspector now owns the history, scrub, graph, compare and export-history views formerly in the WeatherTestbed and HydrologyTestbed cards; it can trigger a scenario's setup commands on a running game, and may swap a pack live with `cow.world.pack.load` or load a bundle with `cow.world.bundle.load` (destructive, so confirmed).
**Amended 2026-12-05 (world view scope, user-approved):** HexWorldInspector is one plugin with tabs (Trends, Seasons, Breakdown, Map, Compare, Why, Commands, plus the new World tab) and is the one inspector for the whole running hex world, read-only. Scope now includes terrain and the loaded world bundle, not only weather, ecology and hydrology over time. There is no separate terrain inspector or bundle inspector. Items 1, 4, 5 and 8 are amended and item 9 "World view" is new (see Features). Groundwork: [hexworld-inspector-world-view.prep.md](hexworld-inspector-world-view.prep.md). Item 9 needs a feature spec (not written; `/spec-feature` after a user interview).  
**Restructured 2026-12-04 (audit, user-approved):** the 15 feature rows are now 8 build items; see Features. Two sources (Live, Session), sessions, deferrals and cuts are listed there. @docs/research/tool_tiers_hexworld_worldsim/audit.md is the contract.  
**Mockup (PD-015):** [mockups/world-sim-inspector-v3.html](mockups/world-sim-inspector-v3.html) adds the live hex Map workspace and the Commands workspace (tag filter, argument form, destructive confirm, remote-command log shared with the in-game debug menu), and makes snapshot Restore a confirmed command. v2 stays as the earlier record. Awaiting user sign-off. The Map and Commands workspaces have no feature spec yet.  
**Mockup owed (amended 2026-12-05):** v3 must become v3.1 before sign-off. It gains: the World tab, the header world chip, a terrain layer group in the Map picker (static, no scrub), terrain stats in Breakdown, a read-only Session variant of the World tab, and error states (partial load, failed load, stale part, no bundle, skipped participant). The HTML is not edited yet.  

**Gameplay Domains:** debug

## Summary

HexWorldInspector is a CluicheEditor plugin for understanding the running hex world, read-only: how its weather, ecology and hydrology behave over time (amended 2026-12-05), plus its terrain and the loaded world bundle. It is one plugin with tabs, the one inspector for the whole hex world. It reads DiaCellHistory, either live from a running CoW game over DiaDebugServer or offline from `dia.cell_history` report files. It shows:
- time series with event markers
- breakdowns by region and biome
- distributions across cells
- a "why" panel that sums the DraoiHexWorldEcology ledger's causes
- correlations between two metrics
- run-vs-run compare, e.g. pack lush vs arid
- (amended 2026-11-16) a typical-year and anomaly view, WeatherTestbed weather check results, space-over-time views, a world health dashboard and cross-system cause chains

- (amended 2026-12-05) terrain as static map layers (elevation, terrain class, biome, region) and terrain stats, and a World view of the loaded bundle: its parts, stale badges, active pack overrides and load log

It covers the **whole world sim, weather as much as ecology** (amended 2026-11-16), and since 2026-12-05 the terrain and bundle the sim runs on. WeatherTestbed has no in-game graphs, so HexWorldInspector is the only place to see weather over time.

It mostly reads, and (amended 2026-12-04, PD-015) it may also trigger the game's shared commands. Clicking an event or "show cells" sends navigation commands back to the game so the in-game viewer jumps to the same time, selection and layer.

It is **CoW's first game-scoped editor plugin**: it exists in CluicheEditor only while `cow.diagame` is loaded. Generic Dia editors stay available in every game.

### Tool tier

This is the **Inspector** tier (amended 2026-12-04, PD-015: three tiers, no in-game editor). CluicheEditor authors content offline and is the only tool that writes content to the source tree. The Inspector is the live debugger through DiaDebugServer: it shows state over time and may trigger the game's shared commands (DiaAPI or sim-hosted, as listed by `list_commands`). In-game debug is visualisation plus a debug menu with ephemeral changes. Every debug-menu action is a shared command, so the Inspector can trigger the same action and both show the result. The Inspector also opens report files. Those are generated output, not authored assets, and it never edits content files.

Commands carry a tag (observe / control / destructive) and the Inspector confirms destructive ones and logs remote commands. That is the command tag policy (Dia feature, to be specced; see @docs/research/tool_tiers_hexworld_worldsim/choose.md). Until it lands, the Inspector may send any shared command and asks for confirmation on destructive ones.

## Goals

1. **See behaviour over time.** Any aggregate (layer × group × stat) can be plotted over the whole run, with events marked: droughts, storms, biome transitions, ecology crashes.
2. **Explain changes.** For a region and period, the panel shows the top causes of a change, summed from the DraoiHexWorldEcology ledger cause events.
3. **Find patterns.** It shows distributions across cells, breakdowns per region and biome, and correlations between two metrics.
4. **Compare runs.** Two sources are compared on aligned time: live vs file, or file vs file.
5. **Jump to the game.** Clicking an event, a cell or "show cells" moves the live game's viewer there.
6. **Every number is explained.** Labels, units and tooltips come from DiaValueSchema through the shared `ValueLabel` and `ValueTooltip`.
7. **Weather is first-class** (amended 2026-11-16). Seasonal cycles, moving storms and droughts, and the WeatherTestbed checks have views built for them, not only the generic charts.
8. **Judge the world, not just inspect it** (amended 2026-11-16). Health measures say whether the world is alive; cause chains link weather to ecology to succession.
9. **See the whole running world, read-only** (amended 2026-12-05). Terrain (elevation, terrain class, biome, region) and the loaded world bundle (id, load state, parts, stale reasons, pack overrides) are viewable in the same plugin. Nothing here writes content; Reload, Load other and Clear pack are shortcuts to the existing confirmed `cow.world.*` commands.

## Non-Goals

- **Writing content files** (amended 2026-12-04, PD-015). Authoring and saving happen only in CluicheEditor (HexWorldEditor, one plugin with Data, Map and Run tabs). The Inspector may trigger shared game commands such as tuning a live parameter, but nothing it does persists to the source tree.
- **Recording.** DiaCellHistory records; HexWorldInspector only reads.
- **In-game graphs.** The systems' own panel graphs stay in-game.
- **Running the simulation itself** (amended 2026-12-04, PD-015). HexWorldInspector does not host a sim. It opens the `dia.cell_history` output of GoogleTest and editor runs (the shared runner is DraoiHexWorldSimRunner, a Draoi library with CoW wiring; baked test worlds are the HexWorldTestWorlds task; see @docs/research/tool_tiers_hexworld_worldsim/summary.md), and may trigger a live game's own run commands as shared commands.

## Architecture

### Placement

**CoW editor code** (AD-002, CoW tier): `Cluiche/CoW/Editor/HexWorldInspector/`, in the `CoWEditor` static library.
- `CluicheEditor.vcxproj` references `CoWEditor`. That is a shared build file; AD-001 sign-off was given 2026-11-05, and the reference and `RegisterCoWEditorPlugins()` call already exist in the repo (checked 2026-11-16).
- The plugin is listed in `Cluiche/Assets/CoW/cow_editor.diaapp`, named from `cow.diagame` `editor.manifests` (Game-Scoped Plugins).

```
HexWorldInspectorPlugin : Dia::Editor::LiveConnectionPluginBase   (C++)
  ├─ subscribes   cells.history.aggregates, cells.history.events, cells.view.state
  ├─ queries      cells.history.cells, cells.select.stats, valueschema.get
  ├─ file read    "openHistoryFile" bridge request → reads dia.cell_history JSON (C++), returns chunks
  └─ navigate     sends cells.history.view / cells.select.* / cells.layer.base to the game

UI (React 18 + zustand + @dia/editor-ui + uPlot, Vite)    Cluiche/CoW/Editor/HexWorldInspector/UI/
  ├─ model/      pure TS, no React: sources, alignment, analyses (unit-tested)
  │    Source { kind: live|file, schema, groups, aggregates, events, cellQuery() }
  │    analyses: series(), breakdown(), histogram(), causes(), pearson(), alignRuns()
  ├─ store/      zustand: sources A/B, time brush, chosen metrics, selection mirror
  └─ views/      TimeSeries (uPlot), EventTimeline, Breakdown, Distribution, HexMiniMap,
                 WhyPanel, Correlation, RunCompare
```

The UI is kept separate from the analysis code (feedback rule): views call only the `model/` functions and the store, never the bridge.

### Data contracts

| Need | Source | Notes |
|---|---|---|
| Aggregates (min/mean/max per layer × group × sample) | `cells.history.aggregates` topic; file `aggregates` | Whole run |
| Events | `cells.history.events` topic; file `events` | Typed; described in DiaValueSchema (`kind: event`) |
| Per-cell values at a sample | `cells.history.cells` query (chunked); file with `--cells` | Only for tracked layers. Otherwise the view says "track this layer" and offers `cells.history.track` |
| Labels, units, ramps | `valueschema.get` (live); a schema block in the file | File exports must embed the schema so offline files explain themselves |
| Causes for the why panel | Events of type `cow.ecology.cause {group, layer, cause, delta, cells}` (`cells` = top 8 contributing cells, DraoiHexWorldEcology amendment 2026-10-20) | **DraoiHexWorldEcology contract:** each band, for each region, DraoiHexWorldEcology emits its top causes per tracked layer (from DiaCellHistory's resolution of DraoiHexWorldEcology Open Q4) |
| Live view state | `cells.view.state` | Shows the game's current base layer and selection; drives "in sync" status |

### Views (v1, all in the mockup)

- **Toolbar:**
  - connection pill, connected only while CoW is live
  - Source A (Live, or a file) and an optional Source B (compare)
  - a time-range brush shared by every view
  - Saved views (Open Q1)
- **Time series** (uPlot):
  - pick any number of metrics; axes are grouped by unit, two at most
  - event markers by type, with hover crosshair tooltips
  - the brush sets the time range
- **Event timeline:** a list filterable by type, group and time. Clicking an event navigates.
- **Breakdown:** a table of groups (regions or biomes) × chosen layers (mean over the brush), with a sparkline per row. Click a group to select it in-game.
- **Distribution:** a histogram of a tracked layer's per-cell values at the brush end, split by a grouping layer (small multiples).
- **Hex mini-map:** a tracked layer at the brush end, with the schema ramp, drawn with the shared `CellGridCanvas` from `@dia/editor-ui` (amended 2026-10-19, HexWorldEditor). Clicking a cell navigates.
- **Why panel:** choose a group, a layer and the brush period to see the summed cause deltas as a bar list. "Show cells" selects the cells that contributed most.
- **Correlation:** a scatter of metric X against metric Y over group × sample within the brush, with Pearson r and a least-squares line. Choose the lag in samples (0 by default).
- **Run compare:** with Source B set, the time series shows A and B overlaid, the breakdown shows A, B and Δ, and events from both are listed with source badges.
  - Alignment is by sample label, falling back to sample index.
  - If the two sources have different groupings (different worlds), only world-level aggregates are compared, with a warning.

### Navigation (read + navigate)

| Action | Commands sent to the live game |
|---|---|
| Click an event | `cells.history.view <sample>`, `cells.select.category <group layer> <value>` (or `cells.select.cell`), `cells.layer.base <event's layer>` |
| Click a breakdown row | `cells.select.category <group layer> <value>` |
| Why panel "show cells" | `cells.select.cells <q,r…>` with the top contributing cells (new DiaCellLayers command, requested 2026-10-20; the query language cannot name cells) |
| Click a mini-map cell | `cells.select.cell <q> <r>`, `cells.history.view <sample>` |
| "Back to live" | `cells.history.live` |

- Navigation is enabled only when Source A is Live, or when the file's `world` id matches the live game's loaded world.
- (Amended 2026-12-04, PD-015) Beyond the table, the Inspector may send any shared command the game lists through `list_commands`; destructive ones ask for confirmation. The table above is the navigation set, not an allow-list. Recording config (`cells.history.track` / `untrack`, Feature 3, amended 2026-10-20) is one such shared command.

### Logging and observation

- **Channel:** `[EDITOR] T1`.
- **Logged:** source opened or closed, file load errors, alignment warnings, query chunk failures.
- **Profiling:** UI timings in dev builds (`performance.mark`).

## Features

(Amended 2026-12-04, audit: 15 feature rows restructured into 8 build items, in build order. The old feature specs stay as the requirement sources; each carries a "Where this lives now" line. Source: @docs/research/tool_tiers_hexworld_worldsim/audit.md.)

| Item | Build item | Absorbs (requirement sources) | Status |
|---|---|---|---|
| 1 | Shell and sources: **Live** or **Session**, capability flags per source, `session.save`, history status strip. **Amended 2026-12-05:** header "world" chip (bundle id, size, hash, load state; opens the World tab); a Session shows the bundle block read-only from the saved launch info; the world id and hash are the "same world" key for compare and navigation gating | F1 [plugin-shell-and-sources.md](plugin-shell-and-sources.md), F7 status strip | Approved (rescoped) |
| 2 | Trends: series, events, CSV, saved views, strip chart | F2 [time-series-and-events.md](time-series-and-events.md), F10 strip chart | Approved (rescoped) |
| 3 | Seasons: typical year and anomaly toggle (weather default view) | F8 [seasons.md](seasons.md) | Approved (rescoped) |
| 4 | Breakdown and distribution (a tab of Trends). **Amended 2026-12-05:** terrain stats as a snapshot, not a series (terrain class and biome cell counts, elevation distribution, per-region area, via `cells.select.stats` / `cells.layer.values`) | F3 minus mini-map [breakdown-distribution-minimap.md](breakdown-distribution-minimap.md) | Approved (rescoped) |
| 5 | Map workspace: one canvas, live and history scrub, delta compare, playback, period maps, species and region scope filters. **Amended 2026-12-05:** terrain base layers in the picker (elevation, terrain class, biome, region) from `cells.layer.list`; static, no history scrub; terrain rows in the cell panel via `CellDetailRegistry`; region and biome double as scope filters. The terrain additions depend on the Map feature spec, which does not exist yet | F14 (no spec yet), F3 mini-map, F10 playback and period maps [space-over-time.md](space-over-time.md), F7 delta compare [snapshots-and-compare.md](snapshots-and-compare.md), F13 species as a filter [species-view.md](species-view.md) | Approved (rescoped); F14 part Draft, to be specced |
| 6 | Compare: run compare, correlation scatter, lag scan tab | F5 [correlation-and-run-compare.md](correlation-and-run-compare.md), F12 lag scan [cross-system-causes.md](cross-system-causes.md) | Approved (rescoped) |
| 7 | Why panel, with the recorded upstream chain as a row; gated on DraoiHexWorldEcology cause events | F4 [why-panel.md](why-panel.md), F12 recorded links | Approved (rescoped) |
| 8 | Commands: list, args, tags, confirm, log; navigation as a small intent-to-command model; snapshot take and restore; scenario setup; pack swap. **Amended 2026-12-05:** Reload bundle / Load other / Clear pack shortcuts to the existing `cow.world.*` commands (same confirm, same log, no new rules); gated on the Dia command tag policy (to be specced) | F15 (no spec yet), F6 [navigation.md](navigation.md), F7 take and restore | Approved (rescoped); F15 part Draft, to be specced |
| 9 | **World view** (new 2026-12-05): a workspace tab, read-only. Bundle id and display name, load state and last error, partial or failed banner, parts table (terrain source, weather pack, ecology pack, hydrology pack when built, start state) with stale badges and reasons, participants present or skipped, world hash and size, active pack override diff (key, default, override, clamped / dropped / stale), load log. Reads `cow.world.status` plus a new read-only query `cow.world.bundle.describe` on HexWorldAssetBundleModule (CoW module over the DraoiHexWorldAssetBundle library). The Draoi `BundleDescription` struct the query returns is proposed, awaiting user confirmation. Build after item 5 | [hexworld-inspector-world-view.prep.md](hexworld-inspector-world-view.prep.md) | **Needs feature spec** (`/spec-feature` after a user interview) |

**Deferred (amended 2026-12-04, audit):**
- F11 world health [world-health.md](world-health.md): later, only near-extinction and settle time.
- F9 WeatherTestbed checks panel [weathertestbed-checks-panel.md](weathertestbed-checks-panel.md): keep only "open the failing check's session".
- F10 storm and drought tracks: until DraoiHexWorldWeather events exist.
- F13 food-web and age-structure gap panels.

**Cut (amended 2026-12-04, audit):**
- F12 ranked candidate-cause chains (correlation must not read as cause).
- The v3 Hydrology workspace (a saved view of Trends and Map once DraoiHexWorldHydrology layers exist).
- A separate Overview workspace.
- A perf view: DiaPerfInspector covers G6.

**Sessions (amended 2026-12-04, audit).** The Inspector has two sources: **Live** and **Session**. A session is a folder under `Cluiche/out/CoW/sessions/<date>_<stage>/` (PD-009) holding launch info (stage, preset, bundle id and hash, scenario, mode, build), cell history (DiaCellHistory export), events, the command log, and an optional perf profile (`profile.jsonl`, `trips.jsonl`). Producers: **Save session** on a live game (`session.save`), the Editor Run action and later Sim Lab (HexWorldEditor), and `SLOW_` tests (one session per run, so a failing test opens in the Inspector). Opening a session disables Commands and navigation; every over-time view works. The generic session format is a Dia capability: "Session recording" (Dia, to be specced; escalation sign-off for Dia placement of tool infrastructure given 2026-12-04).

- **Build order (amended 2026-12-04, audit; item 9 added 2026-12-05, after item 5):** items 1 to 8 in order, then 9. Item 1 can start against a hand-written fixture. Item 7 waits for DraoiHexWorldEcology cause events; item 8 waits for the Dia command tag policy.
- *Superseded (audit):* the older order "1 → 2 → 6 → 3 → 8 → 9 → 4 → 5 → 7 → 10 → 11 → 12 → 13" used the old feature numbers.
- An HTML mockup already exists. The visual gate for each view is checked against v3.

## Dependencies

| Dependency | Use | Status |
|---|---|---|
| Game-Scoped Editor Plugins (CluicheEditor) | Exists only with `cow.diagame` | Approved; sign-off given 2026-11-05, `CoWEditor` reference already wired |
| DiaCellHistory Features 1, 2, 5 | Aggregates, events, cell queries, export format | Done (2026-11-04) |
| DiaCellLayers Features 2, 5 | Selection commands, view-state topic | Built (`cells.select.cells`, `cells.view.state`; AD-001 sign-off for `cells.select.cells` not recorded, see navigation plan) |
| DiaValueSchema Features 1, 3, 6 | Schema query, `ValueLabel` / `ValueTooltip`, embedded schema in exports | Built (DiaValueSchema Done) |
| DiaDebugServer, `LiveConnectionPluginBase` | Transport, plugin base | Done |
| DraoiHexWorldEcology cause events (`cow.ecology.cause`) | Why panel | Amend DraoiHexWorldEcology (see below) |
| uPlot (npm) | Time series | New dependency |
| DraoiHexWorldWeather Feature 5 (`weather.*` layers, `weather.storm` / `weather.drought` events) | Features 8, 10, 12 | Approved, not built |
| WeatherTestbed Feature 3 (`cow.weathertestbed_report` v1) and Feature 5 (history files per check) | Feature 9 | Approved, not built |
| DraoiHexWorldEcologySuccession transition events | Features 11, 12 | Approved, not built |
| DraoiHexWorldHydrology `hydro.*` layers and events (optional; amended 2026-11-17) | Features 8, 10, 12; candidate water measures | Draft, not built |

**Amendments when Approved:**
- **DraoiHexWorldEcology:** emit `cow.ecology.cause` events each band per region (top causes per tracked layer).
- **DiaCellHistory:** export files embed the value schema.
- **cow.md:** add the Tools track (HexWorldInspector, HexWorldEditor).

## Binding Decisions

| Source | Decision | Constraint on HexWorldInspector |
|---|---|---|
| CoW AD-001 | Ask before Dia / CluicheEditor / shared build edits | The `CluicheEditor.vcxproj` reference and any DiaEditor change need sign-off |
| CoW AD-002 | Four-tier placement | CoW editor code lives in `Cluiche/CoW/Editor/`; nothing CoW-specific goes into Dia |
| AED-002 | Plugins are listed in a `.diaapp` `"editor"` section | `cow_editor.diaapp` |
| AED-005 | React and DiaUICEF UI stack | React 18 + zustand + `@dia/editor-ui` |
| Game-Scoped Plugins | Game-scoped plugins are fully unavailable out of scope | HexWorldInspector is never created unless CoW is loaded |
| CH-004 | Live and file data share one format | One `Source` model serves both |
| PD-015 (amended 2026-12-04) | Three tool tiers, no in-game editor | The Inspector shows state over time and may trigger shared commands; it never writes content files. Replaces the old "Inspector reads, never tunes" rule |

## Test Strategy

- **Vitest (model/):**
  - series extraction
  - alignment by label and by index
  - histogram bins
  - breakdown means over a brush
  - Pearson r on known data, including lag
  - cause summation and top-N
  - different-world compare falls back to world level
- **React Testing Library:** each view renders from a fixture source; tooltips come from the schema.
- **GoogleTests (C++):**
  - The `openHistoryFile` handler chunks a large file.
  - It rejects files whose format or version is wrong.
  - Navigation is gated when the world doesn't match.
- **E2E:**
  1. Load `cow.diagame` with a stub game publishing fixture history.
  2. HexWorldInspector shows the time series.
  3. Clicking an event sends the expected commands.
  4. Loading `cluichetest.diagame` closes HexWorldInspector.
- **Perf:** a 40-year weekly run (2,080 samples) with 20 layers × 30 groups plots in under 300 ms and brushes at 60 fps.

## Resolved Decisions

1. **Saved views are in v1** (2026-10-19). A named view saves the chosen metrics, brush, sources and layout to `out/CoW/inspector_views/<name>.json`. Built in Feature 2.
2. **CSV export in v1, PNG later** (2026-10-19). "Export CSV" writes the current chart's series.
3. **Cause events only for tracked layers** (2026-10-19). DraoiHexWorldEcology emits `cow.ecology.cause` per region per band, top 3 causes, only for layers tracked in DiaCellHistory.

## Amendment (2026-11-04; approved by the user 2026-11-16): Feature 7, Snapshots and cell compare

**Feature spec: [snapshots-and-compare.md](snapshots-and-compare.md) (Approved 2026-11-16).** On approval the scope also gained the history status strip (event legend, tier memory against budget, Track/Untrack), decided 2026-11-16.

**Origin:** DiaCellHistory was closed with its in-game panel work deferred (snapshot list and controls, delta banner/legend/group table; Dia features 3 and 4 tasks 3.10b and 4.10). The user decided these belong in the CluicheEditor Inspector, not in the in-game debug panel. The engine side is built and tested (commands, queries, topics, export); this amendment re-homes the UI here. **This section changes nothing until approved; HexWorldInspector stays `Approved` as written.**

**Scope (new Feature 7):**
1. **Snapshot panel.** List via `cells.snapshot.list` (name, sample, label, world, size, `sameRun`, status `pending|ready|failed` with reason, orphans shown as failed). Take (`cells.snapshot.take <name> [overwrite]`), Delete (`cells.snapshot.delete`), and Restore (`cells.snapshot.restore`) with a confirm that states the consequence (same run: history after the sample is dropped, N samples; earlier session: history is reset; other grid: refused, button disabled with the reason). The 16-snapshot cap, the one-operation-in-flight rule and the name rules (1-32 of `A-Za-z0-9_-`) are shown inline. Every action is a DiaAPI/wire command (the panel calls the same commands as the console). The visual reference is the snapshot states already drawn in `docs/specs/applications/dia/systems/diacelllayers/mockups/cell-layer-viewer.html` (unapproved; port into `mockups/world-sim-inspector.html` before building).
2. **Cell compare on the mini-map.** Snapshot vs now, snapshot vs snapshot, and sample vs sample for a chosen layer, computed **in the editor** from `cells.history.cells` (per-sample cell series) and `cells.history.snapshot {name, layer, offset, count}` (chunked), drawn with the layer's delta ramp, symmetric around zero, with a fixed/auto scale (grow at once, shrink after 2 s under 40%, the same rule as DiaCellHistory F4). A per-group table of mean A, mean B and change, sorted by absolute change. This is separate from Feature 5's run-vs-run compare (aggregates over two sources).
3. **Gating.** Take and Restore change the live game, so they need a live connection whose world id matches (the Feature 6 rule); offline file sources show snapshots read-only if the file lists them (`snapshots` field), without controls.

**Requirements this places on Dia (backlog items, not part of HexWorldInspector itself):**
- **Aggregates catch-up: BUILT 2026-11-05 (DiaCellHistory Feature 6, `aggregate-catch-up.md`).** `cells.history.aggregates` takes `groups`, `stride` and a layer cursor (`next = {from, layerOffset, structure}`). **How the live source should use it:** (1) fetch `cells.history.meta`; (2) first request `{groups: ["world"], stride: N}` with N chosen so the whole run is about 100 to 200 windows (target: at most 3 queries; **not measured** because the perf check was skipped), and draw the overview; the float min/mean/max are re-aggregated per window and category layers show the last sample's counts (label them end-of-window state); (3) load other groups and `stride = 1` detail lazily for the visible layers and range, re-sending `to`, `layers`, `groups`, `stride` with each follow-up and the `next` fields; (4) on 'structure changed: restart the catch-up', refetch meta and restart. Replies stay under 15,000 bytes; one layer of the requested groups that cannot fit gives 'request fewer groups'.
- **Spec correction for decoders:** a float cell code `q` dequantises as `min + q/65534 x (max - min)` with `q = 0xFFFF` meaning NaN (DiaCellHistory export spec says /65535; fixed there on 2026-11-04). The conformance fixtures in `Dia/DiaCellHistory/Testing/Conformance/` follow the code.
- Text fields (labels, event text) are now truncated on UTF-8 boundaries, so exported files are valid UTF-8.

## Amendment (2026-11-16, approved by the user): world-sim scope, Features 8 to 12

**Origin:** design discussion on the mockup. HexWorldInspector was ecology-shaped (the mockup said "Ecology Long-Run Analysis", the why panel reads only DraoiHexWorldEcology). The data side already handles weather: DraoiHexWorldWeather Feature 5 registers seven `weather.*` layers and emits `weather.storm` / `weather.drought` events through DiaCellHistory, so they appear in Features 2 to 5 unchanged. What was missing are views built for weather and for judging a world. Each new feature needs its own `/spec-feature` interview and an approved mockup before building.

**Feature 8, Seasons.** Weather is a strong yearly cycle plus weekly noise, so a 40-year raw line is unreadable.
- Typical year: x is week of year (from the `Y<year> W<week>` sample label), the line is the mean across years and the band is the spread (min-max or p10-p90).
- Anomaly mode for any series: value minus a seasonal baseline.
- A weather default view (precipitation, temperature, snow pack, water to ground (amended 2026-11-17, DraoiHexWorldHydrology): was ground water; DraoiHexWorldHydrology owns ground water as `hydro.ground`) beside the ecology one. A water view from DraoiHexWorldHydrology layers is a candidate, TBD.
- *Resolved 2026-11-16 (seasons.md):* the baseline is the run's own typical year or a reference history file. DraoiHexWorldWeather's table isn't in history files and `baseline.json` holds check magnitudes, so neither is used.

**Feature 9, WeatherTestbed checks panel.** A new file source kind for `out/CoW/weather_testbed/report_<world>_<seed>.json` and `report_summary.json` (envelope `cow.weathertestbed_report` v1, WeatherTestbed Feature 3) plus `baseline.json`.
- Shows the verdict with its precedence reason, prechecks, each check's state and measured value against its band, and the performance block (report-only).
- Opening several reports shows each check's trend across them.
- A check links to its `dia.cell_history` file (WeatherTestbed Feature 5 writes one per check run), so a failing check opens straight into its curve.
- *Resolved 2026-11-16 (weathertestbed-checks-panel.md):* live smoke is shown, together with performance, edge-case coverage and baseline state. Live status is read-only. Needs WeatherTestbed amendments: runs per check, a report archive, and a live-smoke envelope.

**Feature 10, Space over time.** The mini-map shows one frame only.
- **Strip chart:** time on x, space on y, with rows = latitude bands or regions and colour = a layer's mean. It shows drought fronts and seasonal belts moving. Built from per-cell history, or from aggregates when the rows are groups (no per-cell budget needed).
- **One map per period:** a mini-map per decade or season.
- **Playback** of the mini-map over the brush.
- **Storm and drought tracks:** event footprints over time.
- *Resolved 2026-11-16 (space-over-time.md):* DraoiHexWorldWeather emits `weather.storm_track` per week and `weather.drought_end` (an DraoiHexWorldWeather Feature 5 amendment). Latitude rows come from a new World Generation grouping layer (World Generation amendment 7).

**Feature 11, World health dashboard.** Designer measures instead of raw layers, derived in the editor:
- **Diversity:** Shannon diversity of biome counts (category-layer aggregates).
- **Turnover:** cells changing biome per decade (DraoiHexWorldEcologySuccession transition events or a biome delta).
- **Near-extinction:** species or group layers below a floor.
- **Boom-bust:** period from autocorrelation of a series.
- **Settle time:** the time until rolling variance falls under a threshold.

Each measure is defined in a data file with DiaValueSchema descriptions, so tooltips work like every other number. Thresholds are Inspector config, not simulation tuning.
- *Resolved 2026-11-16 (world-health.md):* definitions live in a plugin JSON file whose bands cite the GDD or are marked provisional. No measure needs new DraoiHexWorldEcology data (`ecology.state` already exists). Near-extinction covers groups, and covers species where they are recorded.

**Feature 12, Cross-system causes.**
- **Chains:** a weather event in region R at week w, an ecology change in R at w+k, then succession transitions in R. They are linked by region overlap and a lag window, built from existing events, DraoiHexWorldEcology's `cow.ecology.cause` (its causes already name weather inputs, since DraoiHexWorldEcology reads rainfall, temperature and snow through `IEcologyWeatherInput`) and per-region aggregates.
- **Preset pairs:** rain → producers, snow pack → ground water (amended 2026-11-17, DraoiHexWorldHydrology): ground water is now DraoiHexWorldHydrology's `hydro.ground`; with no DraoiHexWorldHydrology, the pair uses `waterToGround`).
- **Automatic lag scan** across metric pairs, per region, to find leading indicators.
- v1 is editor-side links, labelled as "candidate" links (correlation, not proof). Only if that proves insufficient does it ask DraoiHexWorldWeather and DraoiHexWorldEcologySuccession for recorded cause events, which would be a game-side contract change.
- Meaningful only once DraoiHexWorldWeather, DraoiHexWorldEcology and DraoiHexWorldEcologySuccession are built. Fixtures are enough to build it.
- *Resolved 2026-11-16 (cross-system-causes.md):* links are recorded (DraoiHexWorldEcology cause events naming weather, and DraoiHexWorldEcologySuccession transitions naming their `source` via a small DraoiHexWorldEcologySuccession amendment) or candidate, each badged. DraoiHexWorldWeather needs no cause events. The preset pairs became Feature 11's coupling measures.

**Derived metrics and wind (2026-11-16, user decision).** Wind cannot be a vector layer without a Dia engine change, so DraoiHexWorldWeather records `weather.wind_east` and `weather.wind_north` (see DraoiHexWorldWeather `weather-debug.md`, "Wind component layers") and HexWorldInspector derives wind itself. A shared pure module `model/derived.ts` (built in Feature 2, used by Features 3, 5, 8, 10, 11, 12) defines derived metrics:
- `weather.wind_speed = hypot(east, north)` and `weather.wind_direction = atan2(north, east)` in degrees. They appear in every metric and layer picker, marked "derived".
- **Per-cell** (mini-map, strip rows from per-cell data): exact, computed per cell then aggregated.
- **Group or world level from aggregates:** computed from the mean components, so the value is the **resultant** wind and is labelled "resultant speed" (it is lower than the mean speed when directions disagree). Direction aggregates are the resultant direction. Min and max of a derived metric are not available from aggregates (shown as "n/a").
- Direction is circular: charts show it on a 0 to 360 axis with wrap-aware lines, correlations use the components (not the angle), and the anomaly mode (Feature 8) applies to the components.
- Feature 10's mini-map draws **wind arrows** from per-cell components as an overlay when a wind layer is chosen.
- **Species and groups:** every `ecology.species.<id>` and `ecology.group.<tag>` the source records appears in the grouped layer picker. EcologyTestbed records them all as aggregates (EcologyTestbed amendment). Unrecorded species are listed greyed as "not recorded".

**Change-over-time additions (2026-11-16, user request: "all").** Seven views that show *change*, each written as a "Change-over-time additions" section with its own criteria in the feature that owns it: change hot-spot map, cell trail and slope chart (Feature 3, `breakdown-distribution-minimap.md`); event density strip on the brush (Feature 2); calendar heatmap (Feature 8); composition over time (Feature 10); change badges on the health cards (Feature 11). All are drawn in the v2 mockup.

**Plan impact:** `time-series-and-events.plan.md` (add `derived.ts` and the event density strip), `breakdown-distribution-minimap.plan.md` (derived layers, hot-spot map, cell trail, slope view), `breakdown-distribution-minimap.plan.md` (derived layers in the mini-map), and later the Feature 8, 10 and 11 plans.

**Not taken (2026-11-16):** seed ensembles (N-file bands and outlier seeds). Kept as an idea.

**Mockup:** retitled World Sim (2026-11-16). **New mockup drawn 2026-11-16, approved by the user 2026-11-16 (visual gate passed for Features 8 to 12 and the shared shell): [mockups/world-sim-inspector-v2.html](mockups/world-sim-inspector-v2.html)** (six workspaces: Overview, Trends, Space, Causes, Compare, Checks; lens toggle; per-workspace state bar; Feature 7's full state set stays in the v1 tab). Original request (user, 2026-11-16): the current one is an ecology-era single screen with the Feature 7 tab bolted on, so it cannot hold Features 8 to 12. Draw a new world-sim mockup (layout and navigation for weather and ecology, plus every new view) once Features 8 to 12 are specced, and get it approved before any of their UI is built. Until then each feature spec says what its views must show.

**Ripple:** WeatherTestbed `time-series-graphs.md` named "HexWorldInspector Feature 7" as the graph viewer. It now points at Features 2, 8 and 9 (pointer-only edit, 2026-11-16).

## Open Design Questions (amended 2026-12-04, PD-015)

1. **A1. Confirmation until tags exist.** The command tag policy is chosen work, not deferred. Until it is built, how does the Inspector judge a command destructive (a hard-coded name list, or confirm every non-navigation command)? Settled when the policy spec lands.
2. **A2. Shared hex map view (amended 2026-12-05).** Settled as **HexWorldMapView**, the shared editor map component used by the HexWorldInspector Map tab and the HexWorldEditor Map tab. HexWorldInspector's own HexMiniMap (Feature 4) is reconciled into it.
3. **A3. 3D view. Closed (amended 2026-12-04, PD-015):** launch-and-attach through DiaViewLaunch (Approved, not built; chosen work) is the 3D view; embedded 3D is not chosen (choose.md).
4. **A4. Session format ownership (amended 2026-12-04, audit).** "Session recording" is a Dia capability, to be specced. Does the session folder reuse the `dia.cell_history` export as-is, or wrap it in a manifest with a version? Settled when the Dia spec lands.
5. **A5. Opening a session while connected (amended 2026-12-04, audit).** Can a Session source be open beside a Live source (for compare), or does opening one close the other? Compare across sources says yes; the gating rules for Commands need a decision.

6. **Generic DiaCellHistory inspector (amended 2026-12-05, not decided).** Trends, distributions and compare over DiaCellHistory have no CoW vocabulary. Should a generic DiaCellHistory inspector live in Dia, with CoW extending it? The CoW-specific parts would be the ecology ledger "why" causes and the region and biome groupings. If yes, this plugin shrinks to those extensions. Needs a user decision (and Dia placement sign-off under the escalation rule).
7. **Order: Map feature spec first, or World view first (amended 2026-12-05).** The terrain additions to item 5 depend on a Map feature spec that does not exist. Write the Map spec (F14) first and then World view, or fold terrain into the Map spec and make World view only the bundle part? The prep brief recommends Map first.
8. **Unresolved facts for the World view (amended 2026-12-05).** (a) Does `cow.world.status` return the world hash and the bundle file hash? If not, add them (CoW code). (b) Do `WorldBundleLoaded` / `WorldBundleFailed` reach DiaDebugServer as topics, or is a CoW forwarder to `DebugServerTopicSink` needed? (c) What is the `cells.layer.values` page size on Large worlds, and is Large required in v1? Also: HexWorldAssetBundleModule keeps no `MergeReport` after load today, so `cow.world.bundle.describe` needs it retained.

## Status

`Approved` (2026-10-19; **amended 2026-12-05:** terrain and bundle read-only scope, item 9 World view needs a feature spec, mockup v3.1 owed; amended 2026-11-16 for Features 7 to 12; **Amended 2026-11-17 (DraoiHexWorldHydrology):** ground water references in Features 8, 12 (and the world-health coupling) now point to DraoiHexWorldHydrology `hydro.*` layers; water measures for world health and tracks for space-over-time are candidates, TBD, not designed). All 13 feature specs `Approved` (8 to 13 on 2026-11-16); Feature 7 has a plan. The world-sim mockup v2 (approved, re-approved 2026-11-16 after wind, species and change-over-time additions) passes the visual gate for Features 8 to 13; none has a plan yet. Plans written 2026-11-16 for Features 1, 2, 3, 4, 6 and 7 (5 and 8 to 12 are planned when scheduled); nothing is built.

## Backlog notes (moved 2026-11-22)

Moved verbatim from the BACKLOG.md row "**#12** HexWorldInspector (F1–F6; then F7 Snapshots; then F8–F12)" so the backlog row holds only what is open. Links below are relative to `docs/`.

**Deliverable cell:** **All 6 feature specs Approved 2026-10-20, no plan.** CoW's first game-scoped CluicheEditor plugin: DiaCellHistory live or from `dia.cell_history` files; time series + events, breakdowns, distributions, hex mini-map, ledger "why" panel, correlation, run compare, saved views, CSV; read + navigate. Feature 1 can start on a fixture file. **Must implement `Save()`** (the default fails for a dirty game-scoped plugin, which blocks a game switch). **Build sign-offs (AD-001):** `CluicheEditor.vcxproj` reference and uPlot, both given 2026-11-05. DraoiHexWorldEcology cause events now carry their top contributing cells (amended 2026-10-20). **CellGridCanvas follow-up:** when the hex mini-map is first built, validate the 16 ms frame budget (104x64 hex, all layers) on the editor's GPU canvas; fall back to an offscreen-cached fill layer if it misses. **Phase 2, Feature 7 Snapshots (was #13):** Take/restore snapshots, cell compare and history status in the HexWorldInspector plugin. Spec Approved 2026-11-16; mockup ('Snapshots & Compare' tab of `world-sim-inspector.html`) approved 2026-11-16; plan written 2026-11-16 (18 tasks, none started). Take and Restore need the CoW `ISnapshotStore` adapter (E1 Feature 6); engine side is built **Phase 3, Features 8–12 (was #14):** HexWorldInspector now covers weather as much as ecology. **8** Seasons and **9** WeatherTestbed checks panel specs Approved 2026-11-16 (`seasons.md`, `weathertestbed-checks-panel.md`, no plans; 9 added WeatherTestbed `headless-runner.md` amendments A-C: runs per check, report archive, live-smoke envelope). **10** Space over time Approved 2026-11-16 (`space-over-time.md`; added World Generation consumer amendment 7 latitude bands, DraoiHexWorldWeather Feature 5 storm-track/drought-end events). **11** World health Approved 2026-11-16 (`world-health.md`; 14 measures, bands cite GDD or provisional, GDD numbers owed after first EcologyTestbed long runs). **13** Species view Approved 2026-11-16 (`species-view.md`; one-animal page, drawn in the v2 mockup; DraoiHexWorldEcology follow-ups requested: roster links in the history schema, adult/juvenile layers). **12** Cross-system causes Approved 2026-11-16 (`cross-system-causes.md`; DraoiHexWorldEcologySuccession transition event gains `rule`/`source`). All five specs done; new world-sim mockup v2 approved 2026-11-16 (`mockups/world-sim-inspector-v2.html`). Next: plans per feature when scheduled (`/implement`), all gated on HexWorldInspector Features 1, 3 and 6. Original scope: **12** Cross-system causes (editor-side candidate links first). Open questions are listed per feature in the amendment. Seed ensembles not taken. **New mockup owed:** a world-sim redesign covering Features 8-12, drawn after they are specced and approved before their UI is built

**Spec / plan cell:** [hexworldinspector.md](hexworldinspector.md) **Phase 2:** [snapshots-and-compare.md](snapshots-and-compare.md) + [plan](snapshots-and-compare.plan.md) **Phase 3:** `hexworldinspector.md` (section 'Amendment 2026-11-16')

**Depends On cell:** Game-Scoped Plugins; DiaCellHistory 1, 2, 5; DiaCellLayers 2, 5 (`cells.select.cells`); DiaValueSchema 1, 3, 6; `CellGridCanvas` for Feature 3 **Update 2026-11-04:** DiaCellHistory is Done (engine); conformance fixtures for the decoders are in `Dia/DiaCellHistory/Testing/Conformance/` (README explains encodings; float cell code is `min + q/65534 x (max-min)`, `q=0xFFFF` = NaN; replies are capped at 15,000 bytes). Proposed Feature 7 (snapshots and cell compare) is in Spec Work Needed. **Phase 2:** HexWorldInspector Features 1, 3 and 6 built first; E1 Feature 6 (`ISnapshotStore` adapter) **Phase 3:** needs real weather and ecology data (after #4 and #7); all gated on HexWorldInspector Features 1, 3 and 6.
