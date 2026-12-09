# System Spec: DraoiHexWorldAssetBundle

**Parent:** @docs/specs/applications/cow/cow.md  
**Origin:** 2026-10-19 product review of the world-sim stack. Outcomes B7 (clear assets: how they load and save) and D (author content in the testbeds) had no owner.  
**Consumers:** @docs/specs/applications/cow/systems/worldgeneration/worldgenerationpipeline.md, @docs/specs/applications/cow/systems/draoihexworldweather/draoihexworldweather.md, @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md, @docs/specs/applications/cow/systems/draoihexworldecologysuccession/draoihexworldecologysuccession.md, the World Generation, WeatherTestbed, EcologyTestbed and FullWorldTestbed testbeds
**Amended 2026-11-18 (DraoiHexWorldEcology expansion):** new defaults asset `flow_graph.json` (`cow.flow_graph`); start-state cell keys use DraoiHexWorldEcology node ids (`producer.grass`, `nutrient.soil`, `species.<id>.adult`); DraoiHexWorldEcology saves and start states also carry the seasonal reservoirs (save only, not start states).
**Amended 2026-11-18 (world-sim review, user decisions):** see "World-sim review amendment" below.
**Amended 2026-12-05 (naming pass + placement, user):** the F-3 "World Assets" name became DraoiHexWorldAssetBundle and `WorldAssetsModule` became `HexWorldAssetBundleModule` (naming pass, @docs/triage/naming-2026-12-05.md). Placement changes from CoW-Shared to a three-layer split: the file envelope, version handling, override merge and staleness check go to Dia (home open, see Open Design Question 4); the bundle format, resolver, participant registration interface and a read-only `BundleDescription` go to Draoi as `DraoiHexWorldAssetBundle`; `HexWorldAssetBundleModule`, the participant list, load timing, the DiaAPI commands and `default_world` stay in CoW. Only placement moves: requirements, ACs, command names and decisions are unchanged. See Placement.
**Amended 2026-12-04 (tool tiers, PD-015):** content is authored offline in CluicheEditor (HexWorldEditor), the only tool that writes content to the source tree; testbeds load bundles and run them, they do not author. Live-only cards (amended 2026-12-04, PD-015 live-only cards): the in-game card is status only; loading happens at launch (Stage Catalogue launch preset or `.diastage` `world_bundle`) or through an Inspector-triggered `cow.world.bundle.load`. Research: @docs/research/tool_tiers_hexworld_worldsim/summary.md Audit (amended 2026-12-04, audit): the world-assets status card is retired; its content is the expandable detail of the `world` section (bundle id, size, cells, hash, parts with stale badges, launched-with preset, scenario and watch text, mode), registered once by the CoWTestbedHost host with `HexWorldAssetBundleModule` as owner. Feature 5 is re-scoped as "World section detail"; the status data model is unchanged. See CoWTestbedHost multi-panel-layout-v2.html.
**Mockup (PD-015):** the world-assets status card is retired (audit 2026-12-04); see `world` section in CoWTestbedHost multi-panel-layout-v2.html (@docs/specs/applications/cow/systems/cowtestbedhost/mockups/multi-panel-layout-v2.html).  

**Gameplay Domains:** debug

## Summary

DraoiHexWorldAssetBundle is the single contract for every file the world-sim stack reads or writes, plus the commands that author those files. It is a three-layer system: Dia envelope and merge, the Draoi bundle library, and the CoW `HexWorldAssetBundleModule` (see Placement). The editor calls those commands; testbeds only load (amended 2026-12-04, PD-015).

Before DraoiHexWorldAssetBundle, each system named its own files. Some had a path and some didn't, only some were versioned, and nothing let you save a tuned world as a file the game loads. DraoiHexWorldAssetBundle fixes four things:

1. **One layout.** Every world-sim asset has a fixed home under `Cluiche/Assets/CoW/Global/<System>/`. Testbed-only files stay in `Stages/<Stage>/`.
2. **One envelope.** Every file starts with `"format"` and `"version"`, and one load-and-warn rule handles version mismatches.
3. **One loader.** `HexWorldAssetBundleModule` (CoW) uses the `DraoiHexWorldAssetBundle` library to resolve a **world bundle** (`.cowworld`): terrain, weather pack, ecology pack and start state, and applies each part to the system that owns it. Systems never read asset paths themselves.
4. **Save as.** CluicheEditor (HexWorldEditor) authors content with DiaAPI `save_as` commands. In dev launches with the source alias these write straight into the source tree and the catalogue. Testbeds never call them (amended 2026-12-04, PD-015).

The game picks its default world by naming a bundle in `cow.diagame`.

## Goals

1. **Every asset has a home.** Each world-sim asset type has one extension, one source path, one version key and one owner (the Asset Table).
2. **Author in the editor** (amended 2026-12-04, PD-015). You can do all of this in CluicheEditor (HexWorldEditor) and save the result as a source asset. Testbeds load the results; they do not author:
   - shape terrain and bake it
   - tune weather or ecology and save the changes as a pack
   - paint ecology cells and save them as a start state
   - put the pieces together into a world bundle
3. **The game loads what you authored.** New Game loads `cow.diagame`'s `default_world` bundle. A testbed's `.diastage` can name a bundle too (usually a shared test world, see the Asset Table).
4. **Whole-world reproducibility.** Loading the same bundle gives the same starting world: the same terrain, resolved parameters and start state. Save/load and determinism tests cover this.
5. **Tuning survives change.** Packs hold only overrides, so adding a parameter to a defaults file never breaks an existing pack.
6. **Visible staleness.** A pack or start state built against an older defaults file or world still loads. It logs a Warning and shows a "stale" badge, and saving it again upgrades it.

## Non-Goals

- **Defining the parameters.** Each system owns the meaning and defaults of its own parameters. DraoiHexWorldAssetBundle owns the files, the envelope, override merging, loading and saving.
- **Savegames.** `.sav` stays E1's (`out/saves/cow/`). A savegame is a running game; a bundle is a starting world.
- **Generated reports.** Runner reports, long-run output and exports for inspection stay in `Cluiche/out/CoW/` (PD-009).
- **An in-game editor** (amended 2026-12-04, PD-015; replaces the 2026-10-19 "Editor tier hosted in-game" decision). There are no authoring controls in game. CluicheEditor is the only tool that writes content to the source tree. CluicheInspector may trigger shared commands but never writes content files. Testbeds load bundles and do not save_as, bake, paint, compose bundles or set the default.
- **Shipping-build authoring.** `save_as` to source works only in dev launches with the source alias. Without the alias, the commands report that saving is unavailable.
- **Asset hot-swap mid-simulation.** Loading a bundle resets the world. Live parameter edits stay per-system (`set_param`, sliders); they are ephemeral and are never saved from game.

## Architecture

### Placement

Three layers, dependencies pointing down only (Application, Draoi, Dia; amended 2026-12-05, naming pass + placement, user; replaces the CoW-Shared placement under AD-002):

| Layer | Owns | Home |
|---|---|---|
| **Dia** | The file envelope (`format` + `version`) and its check, version handling, override merge (`Resolve` / `Diff`), pack file build and parse, and the staleness check. Generic: no hex-world vocabulary, no CoW format ids (callers pass them in) | Probably `Dia/DiaAttribute/`, next to `ParameterFile.h` / `ParamBinding.h`. **Not decided**: see Open Design Question 4. Needs AD-001 Dia sign-off, like the two DiaCLI items below |
| **Draoi: `DraoiHexWorldAssetBundle`** | The world bundle format (the `.cowworld` schema shape), `BundleResolver` and `CheckBundle`, a **participant registration interface** (each part registers under a key; the library resolves a bundle and hands each participant its part), `WorldContentHash`, and the read-only `BundleDescription` struct | `Draoi/HexWorld/DraoiHexWorldAssetBundle/` (with `Testing/`), namespace `Draoi::HexWorld::AssetBundle` (the convention of `Draoi/HexWorld/DraoiHexWorldWeather/`, namespace `Draoi::HexWorld::Weather`). A plain static library: no module, no wiring, no asset paths of its own, scheduler-agnostic (state in, state out). It does **not** hardcode CoW's participant list |
| **CoW (application)** | `HexWorldAssetBundleModule` (wiring only): which participants CoW registers (terrain, weather, ecology, ecology start state, hydro), load timing and the multi-frame load state machine on the SimPU, the DiaAPI commands (`cow.world.*`, `save_as` and the rest), `AssetLocator` and the aliases, `SourceWriter`, `CatalogueFile`, `DiagameEditor`, the asset-kind table (CoW folders, extensions and format ids), reading `default_world` from `cow.diagame`, the session hint, events, the debug domain and the world section detail | `Cluiche/CoW/Modules/HexWorldAssetBundle/`, namespace `CoW::HexWorldAssetBundle`, on the SimPU |

`BundleDescription` (proposed, from the Inspector prep brief @docs/specs/applications/cow/systems/hexworldinspector/hexworld-inspector-world-view.prep.md; **confirmed by the user 2026-12-08**, Open Design Question 5) is a plain read-only struct: per-part status, the stale flag and its reason, and override rows (key, default, override, and whether it was clamped, dropped or stale). The CoW module's describe query and HexWorldEditor consume it; the library only fills it.

Two DiaCLI changes are **Dia-tier** and need sign-off under AD-001 (see Dependencies). They are already signed off and built.

### Asset Table

Paths are relative to `Cluiche/Assets/CoW/`. Every file has `"format": "<format id>"` and `"version": <int>`. A catalogue record's `type` is the full format id; its `id` is `cow.<kind>_<asset id>` (one dot: Dia's `IsValidAssetId` allows one, and the runtime picks a handler by the text before the first dot; amended 2026-12-07).

| Asset | Extension | Source path | Format id | Owner (meaning) | Written by |
|---|---|---|---|---|---|
| Terrain rules (defaults) | `.json` | `Global/WorldGen/terrain_rules.json` | `cow.terrain_rules` (replaces bare `rulesVersion`) | World Generation | hand |
| World-shape preset (recipe) | `.worldshape.json` | `Global/WorldGen/Presets/<id>.worldshape.json` | `cow.worldshape` | World Generation | `cow.worldgen.preset.save` (exists) |
| Baked world | `.wld.json` | `Global/WorldGen/Baked/<id>.wld.json` | `cow.world` | World Generation | `cow.world.terrain.bake` |
| Weather parameters (defaults) | `.json` | `Global/Weather/weather_parameters.json` (moved from `CoW/weather_parameters.json`) | `cow.weather_params` | DraoiHexWorldWeather | hand |
| Weather pack | `.weather.json` | `Global/Weather/Packs/<id>.weather.json` | `cow.weather_pack` | DraoiHexWorldWeather | `cow.world.pack.save_as weather` |
| Species, biomes, ecology parameters (defaults) | `.json` | `Global/Ecology/species.json`, `biomes.json`, `ecology_parameters.json` | `cow.species`, `cow.biomes`, `cow.ecology_params` | DraoiHexWorldEcology | hand |
| Ecology flow graph (defaults; added 2026-11-18, DraoiHexWorldEcology expansion) | `.json` | `Global/Ecology/flow_graph.json` | `cow.flow_graph` | DraoiHexWorldEcology | hand. Not overridable by ecology packs: a pack tunes parameters, it does not change who eats whom |
| Ecology pack | `.ecology.json` | `Global/Ecology/Packs/<id>.ecology.json` | `cow.ecology_pack` | DraoiHexWorldEcology | `cow.world.pack.save_as ecology` |
| Ecology start state | `.ecostate.json` | `Global/Ecology/StartStates/<id>.ecostate.json` | `cow.ecology_start` | DraoiHexWorldEcology | `cow.world.startstate.save_as` |
| Succession rules (defaults) | `.json` | `Global/Succession/succession_rules.json` | `cow.succession_rules` | DraoiHexWorldEcologySuccession | hand |
| World bundle | `.cowworld` | `Global/Worlds/<id>.cowworld` | `cow.world_bundle` | DraoiHexWorldAssetBundle | `cow.world.bundle.save_as` (called by the editor) |
| Shared test worlds (added 2026-12-04, PD-015) | `.cowworld` | `Global/Worlds/<neutral_name>.cowworld` (e.g. `coast_range`, `dry_interior`) | `cow.world_bundle` | DraoiHexWorldAssetBundle | editor bake. Terrain-only bundles over baked terrain, terrain hash recorded; prechecks run once at bake time; a re-bake is an explicit, reviewed action. Replace "curated preset + seed" test worlds and per-load prechecks. Testbeds and `SLOW_` verdict tests load them. No weather/ecology part means defaults |
| Scenario (CoW format, WeatherTestbed Feature 4) | `.scenario.json` | `Stages/<Stage>/scenarios/<id>.scenario.json` | `cow.scenario` | WeatherTestbed | hand |
| Scenario vocabulary (checks, overlays, modes a testbed registers) | `.json` | `Stages/<Stage>/scenarios/vocabulary.json` | `cow.scenario_vocabulary` | testbed | hand, kept in step with the code by a testbed test (amended 2026-10-20, HexWorldEditor Feature 5) |
| Testbed baselines and edge cases | `.json` | `Stages/<Stage>/…` (e.g. `WeatherTestbed/baseline.json`) | per testbed | testbed | testbed commands |

Generated output (not assets): `out/CoW/weather_testbed/report_*.json`, `out/CoW/s3/longrun_*.json`, `out/CoW/worlds/` exports, `out/saves/cow/*.sav`.

### File shapes

**Pack (overrides only).** Holds only the keys that differ from the defaults, plus the defaults version it was saved against:

```json
{
  "format": "cow.ecology_pack", "version": 1,
  "base": { "format": "cow.ecology_params", "version": 3 },
  "displayName": "Lush",
  "overrides": { "grazing.rate": 0.8, "regrowth.forest": 1.25 }
}
```

Keys are dotted paths into the defaults file. Weather packs have the same shape with `cow.weather_pack` / `cow.weather_params`.

**Start state (sparse overlay).** Holds only the edited cells, applied after DraoiHexWorldEcology `Initialise`:

```json
{
  "format": "cow.ecology_start", "version": 1,
  "world": { "baked": "archipelago_s42", "hash": "9f3c…" },
  "cells": [
    { "q": 12, "r": 7, "producer.grass": 0.9, "species.red_deer.adult": 0.4 },
    { "q": 13, "r": 7, "biome": "BurnedAshland" }
  ]
}
```

`world` names the **baked** terrain it was painted on and that terrain's content hash. Start states require a baked world (Resolved Decision 2): bake first, then paint. Field names are DraoiHexWorldEcology's `set_field` names.

**World bundle.** Refers to the other files by path relative to `Global/`:

```json
{
  "format": "cow.world_bundle", "version": 1,
  "displayName": "Archipelago (lush)",
  "terrain": { "baked": "WorldGen/Baked/archipelago_s42.wld.json" },
  "weather": "Weather/Packs/harsh_winters.weather.json",
  "ecology": "Ecology/Packs/lush.ecology.json",
  "startState": "Ecology/StartStates/archipelago_s42.ecostate.json"
}
```

- `terrain` is either `{ "baked": … }` or `{ "preset": "<id>", "seed": <u64>, "size": "Small|Standard|Large" }`.
- `weather`, `ecology` and `startState` are optional; leaving one out means "use the defaults" or "no start state".
- Game config: `cow.diagame` → `"config": { "default_world": "<bundle id>" }`.
- Testbeds: a `.diastage` config may set `"world_bundle": "<id>"`. This amends SD-S1-010, which allowed only a `.wld.json` or preset + seed.

### Version rule: load and warn

| Case | Result |
|---|---|
| File `version` > the version the loader understands | **Error**: not loaded |
| Pack `base.version` < current defaults version | Loads. Unknown override keys are dropped with one Warning each, and missing keys come from the defaults. Marked **stale** |
| Start state on non-baked terrain | **Error**: `startstate.save_as` / `load` refuse; bake the terrain first |
| Start state `world.hash` ≠ loaded terrain hash | **Refused** with a Warning. The bundle loads with **no start state** (GDD FullWorldTestbed CH-FullWorldTestbed-04) (amended 2026-10-20, FullWorldTestbed GDD lock). Re-saving the start state on the current terrain (or HexWorldEditor "re-key") fixes it |
| Bundle references a missing file | **Error**: the bundle doesn't load and the previous world stays |
| Saving a stale file | Writes the current versions, which clears stale |

Format migrations are not built in v1. If a format needs a breaking change, it gets a migration then, the way E1 save participants do.

### Runtime

```
SimPU
  HexWorldAssetBundleModule (CoW application: wiring and ordering only)
    ├─ AssetLocator, SourceWriter, CatalogueFile, DiagameEditor, asset-kind table   (CoW)
    ├─ BundleLoader, PackManager, SessionHint, InitialBundlePicker                  (CoW)
    ├─ DraoiHexWorldAssetBundle library (Draoi, plain library, no module)
    │    ├─ BundleResolver       .cowworld → WorldBundleSpec (file reads are passed in by the caller)
    │    ├─ participant registry registered key → IWorldAssetParticipant; hands each its part
    │    └─ BundleDescription    read-only status and override rows
    ├─ Dia (home open, ODQ 4): AssetEnvelope (format/version read + check, StaleInfo), OverrideMerge (defaults + overrides → resolved Json; diff current vs defaults → overrides)
    └─ participants (ModuleRef, no singletons), registered by CoW:
         WorldGenerationModule  (terrain)    IWorldAssetParticipant
         WeatherModule          (weather)    IWorldAssetParticipant
         EcologyModule          (ecology, start state) IWorldAssetParticipant
```

**`IWorldAssetParticipant`** (Draoi, `DraoiHexWorldAssetBundle`; the library never names a concrete participant). Each owning CoW module provides one adapter object per kind and the CoW module registers it under its key:
- `Kind()` returns a StringCRC: for CoW, `terrain`, `weather`, `ecology`, `ecology_start`, `hydro`. The set is CoW's registration, not the library's.
- `Defaults()` returns the loaded defaults Json.
- `Apply(const Json::Value& resolved)` applies a resolved asset.
- `Capture()` returns the current values. For packs, DraoiHexWorldAssetBundle diffs these against `Defaults()` to get the overrides.

Systems keep their own live-edit commands. The library only resolves and hands out parts; applying, capturing and the load order are driven by the CoW module.

**Load order** for `LoadBundle(id)` (amended 2026-10-20, Feature 2):
1. Prepare: every file is read, checked and resolved. Nothing changes yet.
2. The current weather and ecology parameters are captured for rollback.
3. Weather and ecology parameters are applied (no initialisation).
4. Terrain: the baked world loads, or the preset + seed is generated. DraoiHexWorldEcology and DraoiHexWorldWeather initialise themselves on `WorldGenerationComplete`, so they initialise once, with the pack's values.
5. DraoiHexWorldAssetBundle waits until the weather and ecology participants report ready for the new world revision.
6. Start-state cells are applied.
7. `WorldBundleLoaded{bundleId}` is broadcast.

A failure before the terrain is accepted logs an Error, restores the captured parameters and keeps the previous world. A failure after it leaves the new world in place, skips the start state and reports `partial` (the previous world cannot be restored once World Generation has accepted a new one).

**Session hint** (amended 2026-10-19, FullWorldTestbed): stage transitions carry no arguments. To launch another testbed with the current bundle, `HexWorldAssetBundleModule` (CoW) writes `out/CoW/session/next_bundle.json` (`{bundle, from_stage}`). At start, the next stage loads that bundle once in place of its `.diastage` `world_bundle`, then deletes the file. A stale hint (older than 60 s) is ignored and deleted.

**Path aliases** (registered from `cow.diagame` `path_aliases`):
- `world` → the deployed `global/world/` tree (CoW `AssetLocator`). Present in every build; a packaged build loads from it only. In a dev launch assets are looked up in `source` first and fall back to `world` (amended 2026-10-20, Feature 4), so a saved asset loads in the same session.
- `source` → `Cluiche/Assets/CoW/`. Dev launches only; DiaCLI passes it (dia-needs #16). `save_as` needs it.

### Public Interfaces

DiaAPI commands, registered by the CoW module (command names unchanged). Every authoring action is a command, and the panel calls the same commands. All of them are registered as **JSON commands** (`RegisterCommandJson`) with `ValueParam` argument lists, so an editor over the debug server gets structured results and reasons (the legacy path returns only success or failure); console use still works because positional arguments map onto the same list (amended 2026-10-20, HexWorldEditor Feature 4).

| Command | Does |
|---|---|
| `cow.world.status` | Loaded bundle, its parts, stale flags, whether `source` is present |
| `cow.world.bundle.describe [page]` | New (2026-12-05). Read-only: the loaded bundle's `BundleDescription` (per-part status, stale flag and reason, override rows). Paginated: the sim-hosted reply cap is about 15 KB. Awaiting user confirmation with `BundleDescription` (ODQ 5) |
| `cow.world.bundle.list` / `load <id>` | List and load bundles |
| `cow.world.bundle.save_as <id> [displayName]` | Write a bundle referencing the currently loaded terrain, packs and start state |
| `cow.world.pack.list <weather\|ecology>` / `load <kind> <id>` / `clear <kind>` | Apply a pack (overrides on top of defaults) or go back to the defaults |
| `cow.world.pack.save_as <weather\|ecology> <id> [displayName]` | Diff current values against the defaults and write the overrides |
| `cow.world.terrain.bake <id>` | Write the current World Generation world to `Global/WorldGen/Baked/<id>.wld.json` |
| `cow.world.startstate.save_as <id>` / `load <id>` / `clear` | Save the edited cells (DraoiHexWorldEcology's edit set) as a sparse start state, or apply or clear one |
| `cow.world.bundle.set_default <id>` | Write `cow.diagame` `config.default_world` through the `source` alias. Refused if the bundle's terrain is an "unvalidated edit" (HexWorldEditor) (amended 2026-10-19, FullWorldTestbed) |

- `save_as` refuses to overwrite an existing id unless it is given `overwrite`.
- Catalogue writes from the game only add or update records it owns (Resolved Decision 3).
- Every write adds or updates a record in `assets.catalogue.json`, with the id, the type and the `world` tag. **The catalogue `type` is always the file's format id** (`cow.world_bundle`, `cow.weather_pack`, `cow.ecology_pack`, `cow.ecology_start`, `cow.world`, `cow.worldshape`, `cow.species`, `cow.biomes`, `cow.succession_rules`, `cow.weather_params`, `cow.ecology_params`, `cow.terrain_rules`, `cow.scenario`), so `open_asset` routing and validation use one id scheme (amended 2026-10-19, consistency pass).

**Events** (DiaMessageBus, small POD): `WorldBundleLoaded{bundleId}`, `WorldAssetSaved{kind, id}`.

**Logging:**
- Channel `WAS`.
- Info: load and save, with the path.
- Warning: stale, dropped keys, dropped cells.
- Error: unsupported version, missing file, `save_as` with no `source` alias.

**Panel** (amended 2026-12-04, PD-015): a world-assets status and load card in the CoWTestbedHost debug host for testbeds (mockup: see `world` section in CoWTestbedHost multi-panel-layout-v2.html (@docs/specs/applications/cow/systems/cowtestbedhost/mockups/multi-panel-layout-v2.html)). It shows the loaded bundle and its parts with stale badges and has a load-bundle control. It has no save, bake or clear controls. (amended 2026-12-04, PD-015 live-only cards): the load-bundle control is removed too; the card is status only. It calls only DiaAPI commands. The authoring UI (save-as dialogs, previews, set default) lives in CluicheEditor HexWorldEditor and calls the same commands.

**Callers** (amended 2026-12-04, PD-015): every authoring command (`save_as`, `bake`, `set_default`, `pack.clear`, `startstate.clear`) is a shared command. Only CluicheEditor calls them. CluicheInspector never writes content files, so it may trigger load and status commands but not these; testbed debug menus call only the load and status commands. Dev launches keep the `source` alias because the editor's sim run and tests need it.

## Features

| # | Feature | Notes | Status | Spec |
|---|---|---|---|---|
| 1 | Envelope and override merge | **Dia (home open, ODQ 4).** `AssetEnvelope`, `OverrideMerge` (resolve and diff), stale rules. Pure, with GoogleTests | Done | [envelope-and-override-merge.md](envelope-and-override-merge.md) |
| 2 | HexWorldAssetBundleModule and bundle load | **Draoi library** (`IWorldAssetParticipant`, participant registry, `BundleResolver`, `BundleDescription`) + **CoW module** (prepare-then-apply load with rollback, `default_world` from `cow.diagame`, `.diastage` `world_bundle` (`@default`), session hint, live pack and start-state commands, events, `cow.world.bundle.describe`) | Done | [world-assets-module-and-bundle-load.md](world-assets-module-and-bundle-load.md) |
| 3 | Save as | **CoW module.** `SourceWriter`, catalogue upsert, `pack.save_as`, `terrain.bake`, `startstate.save_as`, `bundle.save_as`, `bundle.set_default` (minimal text edit of `cow.diagame`); exact catalogue formatting; `validated` flag on world records; needs dia-needs #16 | Done | [save-as.md](save-as.md) |
| 4 | Deploy and aliases | **CoW module.** `world` deploy category mirroring subfolders (dia-needs #17), `world`/`source` aliases, move existing files to the Asset Table paths, catalogue types Any future catalogue `prune` must skip `author: game` records (DiaCLI preserve-subfolder-deploy, Resolved 2); `AssetLocator` (source first in dev, else `world`), the single asset-kind table, catalogue/source consistency test, runtime tolerance of format-id record types | Done | [deploy-and-aliases.md](deploy-and-aliases.md) |
| 5 | World section detail (was the world-assets panel card; card retired 2026-12-04, audit, content is the expandable detail of the `world` section) (re-scoped 2026-12-04, PD-015: status + load-bundle card for testbeds; save/bake/clear controls and the save dialog move to HexWorldEditor (amended 2026-12-04, PD-015 live-only cards): the Load control and dropdown are removed, status only) | Panel model + panel-only `IDebugDomain` + `world_assets` card in CoW's `debug-panel.html` (F-2 panel pattern); HTML mockup extended and re-approved first; status, list/load/save dialog with preview, stale and unsaved badges, disabled-with-reason; adds `save.preview`, `terrain.list` / `terrain.load` and `status.actions` | Superseded (2026-12-08) | [world-assets-panel-card.md](world-assets-panel-card.md) |
| 6 | Consumer adoption | **CoW consumers** (participant interface and contract test live in the Draoi library). World Generation, DraoiHexWorldWeather and DraoiHexWorldEcology implement `IWorldAssetParticipant`; the system and testbed specs are amended (see Consumer amendments) | Done | [consumer-adoption.md](consumer-adoption.md) |

Build order: 1 → 2 → 4 → 3 → 5. Feature 6 runs per consumer as each system's module comes into existence. Feature 1 can start now.

## Consumer amendments (applied when this spec is Approved)

- **World Generation:**
  - `preset.save` resolves through the `source` alias. The fallback to `out/CoW/presets/` stays.
  - The export default stays in `out/`; `terrain.bake` is the source-asset path.
  - SD-S1-010 gains `world_bundle`.
  - `terrain_rules.json` gains the envelope.
- **DraoiHexWorldWeather:**
  - "Parameters are not saved" becomes "saved as weather packs through DraoiHexWorldAssetBundle".
  - The parameter file moves to `Global/Weather/`.
  - The 5 named presets: see Open Q1.
- **DraoiHexWorldEcology:**
  - `cow.ecology.tuning.save`, which overwrites the defaults, stays for changing the defaults themselves. `pack.save_as` is the normal tuning path.
  - Paint and edits can be saved as a start state.
  - Files move to `Global/Ecology/`.
- **DraoiHexWorldEcologySuccession:** `succession_rules.json` moves to `Global/Succession/` and gains the envelope.
- **WeatherTestbed:** stays preset + seed only, per its own decision; it may also accept a bundle with terrain only. Its scenario files get the envelope.
- **EcologyTestbed** (amended 2026-12-04, PD-015): the authoring loop (pack, start state, bundle) is no longer in the S3 panel. It moves to CluicheEditor HexWorldEditor. EcologyTestbed loads a shared test world or a bundle and runs it; its panel shows the status and load card only. (amended 2026-12-04, PD-015 live-only cards): status only; the world is chosen at launch.

## Dependencies

| Dependency | Use | Status |
|---|---|---|
| DiaAPI `CommandRegistry` | All commands | Done |
| DiaCore Json, `PathStore` / `FilePath` | Envelope, aliases | Done |
| DiaMessageBus | Events | Done |
| CoWTestbedHost debug host (panel console, palette) | Panel card | Done |
| E1 SaveLoad | Not a dependency. Bundles are separate from saves: an E1 save is self-contained and holds the full resolved world state, so editing a bundle never changes an old save (CH-FullWorldTestbed-02). A save records the bundle id it started from, for information only | Done |
| **dia-needs #16: dev source-assets alias in `dia launch`** | `save_as` to source | **Done (2026-10-20)** — signed off under AD-001 and built |
| **dia-needs #17: catalogue deploy category that keeps subfolders (`world` tag → `global/world/<subpath>`)** | Bundle paths resolve the same way in dev and deployed builds | **Done (2026-10-20)** — signed off under AD-001 and built |
| Dia envelope and merge piece (ODQ 4) | Feature 1 | Not decided, not built; needs AD-001 sign-off |
| `Draoi/HexWorld/DraoiHexWorldAssetBundle` | Bundle library | Not built |
| World Generation module | Terrain participant | Built (2026-11); the DraoiHexWorldAssetBundle seams (path-accepting export/import, `cow.worldgen.validate {file}`, content hash) are built in Feature 6 |
| DraoiHexWorldWeather / DraoiHexWorldEcology modules | Participants | Specced, not built |

## Binding Decisions

| Source | Decision | How it constrains DraoiHexWorldAssetBundle |
|---|---|---|
| AD-001 | Ask before Dia edits | The two DiaCLI changes (#16, #17) were signed off and built (2026-10-20) from their own specs, not from DraoiHexWorldAssetBundle. The Dia envelope and merge piece (ODQ 4) is a new Dia edit and needs the same sign-off before it is built |
| PD-011 to PD-014, `draoi.md` | Layer rule: Application → Draoi → Dia; Draoi is plain libraries with no modules or wiring, scheduler-agnostic | The split in Placement: Dia envelope and merge, Draoi bundle library, CoW module wiring. Amended 2026-12-05; replaces the AD-002 CoW-Shared placement |
| PD-015 | Three tool tiers, no in-game editor; testbeds load content, they do not author it (replaces AD-005's "authoring is a panel card" reading) | Authoring is editor-driven. The in-game card is status + load only (amended 2026-12-04, PD-015 live-only cards): now status only. The `save_as` commands stay as a service the editor calls |
| PD-009 | Generated output goes under `Cluiche/out/<App>/` | Authored files are source assets in `Assets/`. Reports and exports stay in `out/` |
| PD-010 | `.diagame` is the root | `default_world` lives in `cow.diagame` config |
| PD-001 | StringCRC ids | Asset ids and participant kinds are StringCRC |

## Test Strategy

- **GoogleTests (Feature 1):**
  - Merge, then diff, round-trips to the same overrides.
  - An unknown key is dropped with a Warning.
  - A missing key falls back to the default.
  - A higher version is refused.
  - Each stale case from the version table.
- **GoogleTests (Features 2–3):**
  - Loading a bundle with fake participants applies the parts in order.
  - A missing file keeps the previous world.
  - `save_as` writes the envelope and refuses to overwrite without `overwrite`.
  - Catalogue upsert is idempotent.
- **Shared test worlds** (added 2026-12-04, PD-015): each baked world in `Global/Worlds/` loads, its terrain hash matches the recorded one, and its prechecks passed at bake time.
- **Reproducibility:** loading the same bundle twice gives identical resolved parameters and identical DraoiHexWorldEcology state hashes after `Initialise` plus the start state. Run at Small and Large.
- **Integration (with EcologyTestbed):**
  1. Editor-driven (amended 2026-12-04, PD-015): in CluicheEditor HexWorldEditor, tune → `pack.save_as` → `bundle.save_as` (an editor-hosted test, or a GoogleTest calling the commands with a temp `source` alias).
  2. Relaunch a testbed → `bundle.load`.
  3. Check the values match.
  4. Check `git status` shows the new source files.

## Resolved Decisions

1. **Dev source alias and deploy subfolders are signed off** (2026-10-19, AD-001). dia-needs #16 (`source` alias in `dia launch`) and #17 (subfolder-preserving `world` deploy category) are Approved. Each is built from its own small DiaCLI feature spec, not from DraoiHexWorldAssetBundle.
2. **Start states only on baked terrain** (2026-10-19). A start state painted on preset + seed terrain would silently break when World Generation's rules change (same seed, different cells). `startstate.save_as` and `load` refuse unless the loaded terrain is a baked `.wld.json`. Can be loosened later; tightening after work is saved is harder.
   - Rejected: allow on preset + seed and go stale on a `rulesVersion` bump.
3. **The game only adds or updates its own catalogue records** (2026-10-19). Every record `HexWorldAssetBundleModule` writes carries the `world` tag and `"author": "game"`. `dia pipeline` never deletes `author: game` records, so no lock is needed. Feature 3 tests that a pipeline run between two `save_as` calls loses nothing.

## Open Design Questions

1. **DraoiHexWorldWeather's 5 named presets** (coastal_storm, rain_shadow, winter_snow, spring_melt, drought). Are they parameter sets (weather packs → `Global/Weather/Packs/`) or forced weather states (scenarios → `Stages/WeatherTestbed/scenarios/`)? The names suggest scenarios. **DraoiHexWorldWeather Feature 6 decides** from what each preset actually changes; DraoiHexWorldAssetBundle supports either.
2. **Shared test worlds: who bakes and how many.** Moved to the HexWorldTestWorlds task (the shared runner is DraoiHexWorldSimRunner, a Draoi library with CoW wiring; amended 2026-12-04, PD-015; renamed 2026-12-05). Questions are recorded in @docs/research/tool_tiers_hexworld_worldsim/summary.md (items 1 and 2). DraoiHexWorldAssetBundle only fixes the location and the rule that prechecks run at bake time.
3. **Editor-driven integration test** (added 2026-12-04, PD-015). Does the Tune → save_as → bundle.save_as test run as a GoogleTest over the commands with a temp `source` alias, or as an editor E2E? Decide when HexWorldEditor Feature 4 is planned.
4. **Where does the Dia envelope and merge piece live** (added 2026-12-05, placement). Extend `Dia/DiaAttribute/` next to `ParameterFile.h` / `ParamBinding.h`, or add a new Dia package? Probable answer is DiaAttribute: `ParameterFile` already owns the parameter-pack envelope, `ApplyPack` merge and `SchemaHash()` staleness, so the remaining generic piece (the envelope check for non-parameter assets, `Resolve` / `Diff`, the pack file builder) may fold into it. Compare the two headers before choosing. Needs AD-001 Dia sign-off before any Dia file is added; until then Feature 1 stays unbuilt (nothing is built).
5. **`BundleDescription` shape and the describe query** (added 2026-12-05, placement; **RESOLVED 2026-12-08: approved by the user as proposed**; override rows come from `ParameterFile::ToJson(Diff)` against the sidecar defaults, filled by the CoW module; pages hold a fixed row count). Proposed from the Inspector prep brief: a plain read-only struct in the Draoi library (per-part status, stale flag and reason, override rows of key, default, override, clamped / dropped / stale), consumed by `cow.world.bundle.describe` and HexWorldEditor. Confirm the fields, and that the query is paginated to stay under the ~15 KB sim-hosted reply cap.
6. **Placement of the CoW-side pure classes** (added 2026-12-05). `CatalogueFile`, the asset-kind table and `AssetLocator` are placed in the CoW module because they carry CoW folders, format ids and aliases. HexWorldEditor (`CoWEditor`) also links `CatalogueFile` and the kind table; confirm they stay CoW (a small CoW static library the editor and runtime both link) rather than moving the generic catalogue reader to Dia.

## World-sim review amendment (2026-11-18)

Source: @docs/research/worldsim_data_driven/summary.md §0 and §0.1; kit: @docs/specs/applications/cow/systems/worldstep/worldsim-kit.md; parameters: @docs/specs/applications/dia/systems/diaattribute/parameter-files.md; biomes: @docs/specs/applications/cow/systems/worldgeneration/biome-registry.md; search helpers: @docs/specs/applications/dia/systems/diapathfinding/grid-search-helpers.md.

**Each item below supersedes any contradicting text in this spec and its features.**

1. **`hydro` is a pack kind** with a `HydrologyPackParticipant` (see consumer-adoption.md). Asset Table rows added: hydrology parameter sidecar `Global/Hydrology/hydro_parameters.schema.json` (format `cow.hydro_params`, owner DraoiHexWorldHydrology, hand-written; defaults edited by `cow.hydro.params {action: save_defaults}`), and hydrology pack `Global/Hydrology/Packs/<id>.hydro.json` (written by `cow.world.pack.save_as hydro`).
2. **Parameter-file packs follow the `dia validate schema` envelope and pack rules.** Envelope keys are `format` and `version` (`data_rules.py` `ENVELOPE_KEYS`); a file is a pack when a directory segment named `Packs` (any case) is above it (`schema_discovery.py` `_is_pack`). The Dia `AssetEnvelope` (Feature 1) must match both. The pack's `format` equals the sidecar's `for` (@docs/specs/applications/dia/systems/diaattribute/parameter-files.md).
3. **Pack merge for parameter files is `ParameterFile::ApplyPack`:** lenient (unknown key dropped with a Warning, out-of-range clamped with a Warning), atomic, and a failing constraint rejects the whole pack. The generic Dia `OverrideMerge` (Feature 1) remains for **non-parameter assets only**. The `IValueRanges` adapter is superseded: ranges come from the sidecar.
4. **No base parameter files.** `Global/<System>/` holds `<sys>_parameters.schema.json` (the sidecar, with defaults) and `Packs/`. This applies to every `cow.<sys>_params` row in the Asset Table (weather, ecology, hydro). "Save as defaults" is `cow.<sys>.params {action: save_defaults}` (dev only, in-place writer). **Pack `save_as` remains the CoW `HexWorldAssetBundleModule`'s.**
5. **Naming per §0.1:** format ids `cow.<sys>_params`; packs at `Global/<System>/Packs/<id>.<sys>.json`; save ids `cow.<sys>`.
6. **Biome-keyed content uses registry ids.** The start states' biome data uses `BiomeIndex` / registry ids.

| Superseded text | By |
|---|---|
| Asset Table rows "Weather parameters (defaults)" (`weather_parameters.json`) and "Species, biomes, ecology parameters (defaults)" (`ecology_parameters.json`) | 4 |
| Architecture `OverrideMerge  defaults + pack overrides -> resolved Json` for parameter files | 3 |
| Asset Table pack rows' separate pack format ids (`cow.weather_pack`, `cow.ecology_pack`) for parameter-file packs | 2 (see report: open) |
| Features rows 1 (envelope and override merge) and consumer adoption | 2, 3, 1 |


## Spec-6 resolutions (2026-11-18, user)

These settle open points raised while amending. Each item supersedes contradicting text above, including the world-sim review amendment.

1. **Packs (R3).**
   - A parameter pack is a sparse document of the parameter format itself (`format` = the sidecar's `for`, e.g. `cow.weather_params`, `cow.hydro_params`, `cow.ecology_params`), identified as a pack by its `Packs/` location, which matches `dia validate schema`.
   - The separate pack format ids (`cow.weather_pack`, `cow.ecology_pack`) and the `base` + `overrides` shape are superseded.
   - **Staleness:** `EvaluateStale` compares the pack's `basedOn` with the sidecar's `SchemaHash()` (Parameter Files resolution), not a defaults-file version. Load-and-warn is unchanged.
2. **Participants for parameter kinds** apply through `ParameterFile::Reload(sidecar, packs in order)`. `Defaults()`/`DefaultsSpec()` come from the sidecar.
3. **Bundles** gain a `hydro` pack part, like weather and ecology.
4. **Correction:** `terrain_rules.json` is **not** a kept defaults file. DiaAttribute Parameter Files AC 18 replaces it with `Global/WorldGen/Rules/terrain_rules.schema.json`, so World Generation follows the same no-base-file rule.
5. **Saves and start states** that hold biomes use registry ids (a biome palette).

## Status
`Approved` (2026-10-19). Features 1-4 and 6 `Done` (2026-12-07; F2 closed again 2026-12-08 after `BundleDescription` and `cow.world.bundle.describe` landed); Feature 5 `Superseded` (folded into the `world` shared section). F6 covers terrain and weather; ecology and hydro adoption ride their own systems' plans.

Amended 2026-11-18 (world-sim review decisions). Amended 2026-12-04 (PD-015 tool tiers). Amended 2026-12-05 (naming pass + placement, user). Code lives under `Draoi/HexWorld/DraoiHexWorldAssetBundle` and `Cluiche/CoW/Modules/HexWorldAssetBundle`.
