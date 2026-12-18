# Audit — Purpose of every world-sim tool surface

**Date:** 2026-12-04
**Scope:** every in-game card, Inspector feature and Editor feature for the CoW world sims, as specced and mocked up after PD-015 (live-only cards).
**Method:** three read-only tier audits (in-game, Inspector, Editor) against six user goals, then a cross-tier pass. Nothing is built except S-1's panel, the DiaCellLayers viewer and the boot menu, so cuts are cheap.
**Status:** proposal. No spec or mockup has been changed from this audit yet.

Goals: **G1** see what a sim is doing now · **G2** tweak live and watch · **G3** understand over time / why · **G4** author and save content · **G5** prove behaviour · **G6** catch perf problems.
Tier fit (PD-015): in-game = G1, G2, a little G6 · Inspector = G3, remote G1/G2, G6 · Editor = G4, offline G3 via runs · Tests = G5.

## Headline

1. **Most duplication is the same five things drawn per card**: world/launch/mode, clock, health, layer picker, cell inspector. Each is drawn 3–5 times. They become shared, registered once.
2. **Each system should describe its tools once, as data, and every tier renders them.** A system already registers its layers (DiaCellLayers), parameters with ranges (DiaAttribute sidecar), commands (shared commands, soon tagged) and metrics (MetricRegistry). Add cell-detail rows and overlays. Then the in-game card, the Inspector and the Editor render the same descriptors; hand-built cards shrink to live pokes and a few readouts.
3. **The Inspector is the only place sims are seen over time**, so its core (trends, seasons, breakdown, map with history, compare, why) is mandatory. Its extras restate other views or verdicts.
4. **The Editor should not rebuild Inspector views.** A run writes a session folder and opens it in the Inspector (see Sessions).
5. **Several items restate verdicts** (world health bands, S-2.5 checks panel, A4 baseline table, S-1 Validate as pass/fail). Verdicts live in `SLOW_` tests; tools may show numbers, not judgements.

## In-game tier

**Shared sections** (registered once, cards declare `uses`):

| Section | Owner | Holds | Replaces |
|---|---|---|---|
| `world` | WorldAssets (CoW) | bundle id, size, cells, hash, parts with stale badges, launched-with preset, scenario + watch text, mode | WORLD blocks in A4, A5, S-1; S-3.5 LAUNCHED WITH; the whole F-3 card |
| `clock` | GameSpeedController / sim time | date, pause, speed, step week/season/year, Sync/Deferred (debug) | TIME in A4, A5, S-3.5 |
| `health` | host roll-up; each system adds a row | step_ms vs budget for the loaded size, S-1 stage timings, health state | per-card health and step_ms |
| `viewer` | DiaCellLayers (Dia) | one layer picker, legend, overlays registered by systems, selection with rows contributed by each system, stats, category counts | layer pickers and cell inspectors in A4, A5, S-1, S-3.5 |

**Cards** (live pokes and readouts only):

| Card | Keeps | Cut / moved |
|---|---|---|
| A4 Weather | parameters (generated from sidecar), live pokes (force storm, wind, preset), wind overlay registered with viewer | history hint row; baseline table (verdict) |
| A5 Hydrology | water input presets, forced wet/dry year, parameters, readouts (water by store, balance error as a number, A3 counters), flow/basin/flood overlays | history hint row; climate-cycle pin (slow re-spin, G3) **deferred** to editor runs |
| S-1 World Gen (testbed only) | terrain sliders with live preview, seed + Regenerate, Validate (as live feedback while shaping), stage timings → `health` | size and preset load (launch); colour-by and cell inspector (→ `viewer`) |
| A1 Ecology / S-3 | climate pokes, readouts, parameters | mode, world, size, scenario pickers (launch); change ledger (→ Inspector); tuning write-back (→ Editor); paint deferred |
| S-3.5 World Sim | **card cut**: the stage hosts A1/A4/A5 cards + shared sections | relaunch buttons (boot menu) |
| F-3 World Assets | **card cut**: becomes the expandable detail of `world` | log line (console) |
| DiaCellLayers viewer | picker, legend, overlays, selection, stats, category counts | Pin A / compare (Inspector); histogram deferred |
| Boot menu + launch presets | keep: it is where world, mode and scenario are chosen | — |

*Overrides of the tier audit:* S-1 **Validate is kept** (it is how you see a guarantee break while dragging sliders, a G2 signal, not a verdict). A5 **balance error is kept** as a plain number (a live conservation sanity check). **Sync/Deferred** stays as a debug option on `clock`.

## Inspector tier (T-1: 15 feature rows → 8 build items)

| Build order | Item | Absorbs |
|---|---|---|
| 1 | Shell and sources: **Live** (connected game) or **Session** (a saved session folder); capability flags per source; `session.save` | F1, F7 history status strip |
| 2 | Trends: series, events, CSV, saved views | F2, F10 strip chart |
| 3 | Seasons: typical year + anomaly toggle (weather default view) | F8 |
| 4 | Breakdown and distribution (tab of Trends) | F3 minus mini-map |
| 5 | **Map workspace**: one canvas, live + history scrub, delta compare, playback, period maps, species/region scope filters | F14, F3 mini-map, F10 playback, F7 delta, F13 species (as filter) |
| 6 | Compare: run compare, correlation scatter, lag scan tab | F5, F12 lag scan |
| 7 | Why panel (after A1 cause events exist); recorded upstream chain as a row | F4, F12 recorded links |
| 8 | Commands: list, args, tags, confirm, log; snapshots take/restore, scenario setup, pack swap appear here | F15, F6 navigation (as a small intent→command model), F7 take/restore, v3 Scenarios and Swap pack workspaces |

**Deferred:** F11 world health (later: near-extinction list, settle time only), F9 S-2.5 checks panel (keep only "open the failing check's history file"), F10 storm/drought tracks (until A4 events exist), F13 food-web and age-structure gap panels.
**Cut:** F12 ranked candidate-cause chains (correlation shown as cause); the v3 Hydrology workspace (a saved view of Trends/Map once A5 layers exist); a separate Overview workspace.
**No perf view in T-1:** DiaPerfInspector covers G6.

## Editor tier (T-2: 10 feature rows → 2 plugins + a Run action)

| Plugin | Features | Notes |
|---|---|---|
| **CoW Data Editor** | file list via the asset catalogue's `open_asset` route (no own tree), tables and forms, pack diff + pack-vs-pack compare, bundle composer + set default, validation, scenario editor, **Open in testbed** (single owner) | F1, F2, F3 (+F10), F4, F5; `world-data-editor.html` is its mockup |
| **CoW World Authoring** | terrain recipe + bake + preset save, cell editor + start-state painting, one shared map component; per-file lock reasons from `cow.world.status.actions` | F7, F6 (+F9); `world-authoring.html` re-cut without the step rail, run strip charts and run compare |
| **Run action** (not a plugin) | "Run N weeks" in both plugins → shared runner → writes a session folder → opens in the Inspector | F8 run half |
| **Sim Lab** (later) | generic: any registered sim, sweeps, multi-pack compare, map optional; output in Inspector views | after the shared runner exists |

**Cut:** the 7+1 step rail (Author-mode leftover; per-file lock badges replace it), the run-preview charts, scrubber and run compare (Inspector does these), scenarios as a rail step (it is the scenario editor).

## Sessions (user, 2026-12-04)

The Inspector has two sources: **Live** and **Session**. Everything that is not live produces a session folder under `Cluiche/out/CoW/sessions/<date>_<stage>/` (PD-009), so there is one format to build and test:

| Part | From |
|---|---|
| Launch info: stage, preset, bundle id + hash, scenario, mode, build | shared `world` / `launch` sections |
| Cell history (tracked layers, aggregates, snapshots) | DiaCellHistory export |
| Events (storms, floods, A1 causes, biome transitions) | bus notifications / event ledger |
| Command log (in-game menu + Inspector, timestamped) | the remote-command log |
| Perf profile (optional) | existing perf session files (`profile.jsonl`, `trips.jsonl`) |

Producers: **Save session** on a live game (shared `session.save`, optionally on disconnect or exit), the Editor **Run** action and later Sim Lab, and `SLOW_` tests (one session per run, so a failing test opens in the Inspector). Opening a session disables Commands and navigation; every over-time view works. Compare works across any two sources (live vs session, session vs session).

## Cross-tier findings

- **One map, three hosts.** In-game `viewer`, Inspector Map workspace and Editor World Authoring map are the same component family (`CellGridCanvas` + layer registry). Spec it once (World Tooling question 8 answered: a shared view library, not owned by T-2).
- **One cell-detail model.** Each system contributes rows for a selected cell; the in-game viewer, Inspector Map and Editor map all show them.
- **One parameter model.** In-game sliders (live, ephemeral) and Editor pack diff (authored overrides) render the same sidecar ranges and defaults.
- **One command surface.** In-game pokes, Inspector Commands and Editor actions call the same tagged shared commands.
- **Verdicts only in tests.** Remove judged bands from tools; show the numbers and link to the test's history file.

## Decisions for the user

1. Adopt **"each system describes its tools once; tiers render them"** (layers, overlays, params, commands, metrics, cell rows). The generic descriptor and section registry are Dia (escalation rule: needs sign-off).
2. Accept the in-game set (4 shared sections + slim cards; S-3.5 and F-3 cards cut).
3. Accept the Inspector set (8 build items, deferrals and cuts above).
4. Accept the Editor split (Data Editor + World Authoring + Run action; Sim Lab later) and the rail cut.
