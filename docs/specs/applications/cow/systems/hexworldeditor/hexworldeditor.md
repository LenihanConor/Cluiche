# System Spec: HexWorldEditor

**Parent:** @docs/specs/applications/cow/cow.md  
**Origin:** 2026-10-19 world-sim product review. The user raised three needs: species, biome and rule tables will outgrow hand-editing; non-programmers will author content; many bundles and packs need browsing and comparing. They also asked for explanations on every value.  
**Mockup:** [mockups/world-data-editor.html](mockups/world-data-editor.html), the Data tab. **Owed (2026-12-05):** one merged shell mockup with Data / Map / Run tabs, built from this file and `world-authoring.html`; it needs user sign-off before any editor feature is built.  
**Built on:** @docs/specs/applications/cow/systems/draoihexworldassetbundle/draoihexworldassetbundle.md (library DraoiHexWorldAssetBundle; CoW module HexWorldAssetBundleModule), @docs/specs/applications/dia/systems/diavalueschema/diavalueschema.md, @docs/specs/applications/cluicheeditor/systems/pluginbrowser/game-scoped-plugins.md, DiaAssetCatalogueEditor (`AssetTypeEditorRegistry`, `open_asset`)  
**Sibling:** @docs/specs/applications/cow/systems/hexworldinspector/hexworldinspector.md
**Amended 2026-12-04 (tool tiers, PD-015):** HexWorldEditor becomes the host for world authoring: terrain bake and presets, pack tuning with in-process run preview, start-state painting and bundle composition move here from World Generation, FullWorldTestbed and DraoiHexWorldAssetBundle. Live-only cards (amended 2026-12-04, PD-015 live-only cards): HexWorldEditor also authors scenario files and saves tuned values (testbed tuning is ephemeral), and launches a testbed with a chosen bundle and scenario ("Open in testbed with this bundle", launch-and-attach / DiaViewLaunch).  
**Mockup (PD-015):** [mockups/world-authoring.html](mockups/world-authoring.html) covers Goals 8–11 and Features 7–10: the 7-step rail, the hex map, pack tuning with run preview and compare, start-state painting, bundle compose and set default. Its header lists open questions. (Amended 2026-12-04, audit: to be re-cut without the step rail, run strip charts and run compare.) Awaiting user sign-off. (Amended 2026-12-05: this file is merged into the one Data / Map / Run shell mockup, which is owed and is the file to sign off.)  
**Restructured 2026-12-04 (audit, user-approved):** two plugins (CoW Data Editor, CoW World Authoring) plus a Run action; the step rail is cut. Superseded by the 2026-12-05 restructure below; the step-rail cut stands.  
**Restructured 2026-12-05 (user):** one plugin with Data, Map and Run tabs; replaces the 2026-12-04 two-plugin split. Shipping stays incremental: the Data tab can ship before the Map tab. "World Tooling" is split: the shared runner is DraoiHexWorldSimRunner, baked test worlds are HexWorldTestWorlds, the map component is HexWorldMapView.  
**Amended 2026-11-18 (world-sim review, user decisions):** see "World-sim review amendment" below.

**Gameplay Domains:** debug, tools

## Summary

HexWorldEditor is a CluicheEditor plugin for editing CoW's world-sim data files offline, and (amended 2026-12-04, PD-015) the host for world authoring, including running sims on that content in-process through the shared runner (DraoiHexWorldSimRunner, to be specced; see @docs/research/tool_tiers_hexworld_worldsim/summary.md). It is **one plugin with three tabs** (restructured 2026-12-05): **Data** (tables, forms, packs, bundles, scenarios, validation, Open in testbed), **Map** (terrain recipe, seed and bake, presets, cell and brush painting, start-state placement, drawn with the shared HexWorldMapView) and **Run** (run sims on the content being edited and write a session). It covers every DraoiHexWorldAssetBundle asset type:
- **data tables:** species, biomes, succession rules
- **defaults files:** terrain rules, weather and ecology parameters
- **packs:** shown as diffs against the defaults, with compare
- **bundles**
- **scenarios**
- **baked worlds and ecology start states:** full cell editing

Every form, column and cell is generated from DiaValueSchema, so labels, units, ranges, tooltips and cross-file checks come from one definition. The Asset Catalogue opens files in HexWorldEditor through `open_asset`.
- **Validation** runs the same validator as `dia validate schema`.
- **Saving while CoW is connected** offers to reload the file in the running game.

Like HexWorldInspector (also one plugin with tabs), it is game-scoped: it exists only while `cow.diagame` is loaded.

### Tool tier

This is the **Editor** tier (amended 2026-12-04, PD-015: three tiers, no in-game editor). CluicheEditor is the only tool that writes content to the source tree. HexWorldEditor is for structured data entry, review, bulk edits and world authoring, and it may run sims on the content it is editing through the shared runner (DraoiHexWorldSimRunner, a Draoi plain library; CoW keeps which sims run and in what order). Watching a live game happens in the Inspector (HexWorldInspector), and in-game debug only makes ephemeral changes. Testbeds no longer own tuning or Save-as.

## Goals

1. **Edit tables safely.** Species, biome and rule tables are edited as tables with typed columns. Cross-file references (a species naming a biome) are checked as you type and offer "did you mean" fixes.
2. **Explain every value.** Every column, field and cell has a `ValueLabel` and `ValueTooltip` from the schema.
3. **Packs as diffs.** A pack is shown as overrides against the defaults. You can edit an override, reset it to the default, upgrade a stale pack, and compare two packs side by side.
4. **Compose bundles.** A bundle is built from pickers (terrain, weather pack, ecology pack, start state), with "used by" links in both directions.
5. **Edit cells.** Baked worlds and start states can be edited cell by cell or by brush on a hex canvas, with the same layers and ramps as the game.
6. **One truth for validity.** The editor and `dia validate schema` never disagree.
7. **Close the loop.** On save, a connected CoW game can reload the file. "Open in testbed" loads the bundle there through launch-and-attach (DiaViewLaunch) (amended 2026-12-04, PD-015 live-only cards): it launches the testbed with the bundle and, optionally, a scenario (`scenario=<id>`) as launch preset parameters.
8. **Author terrain** (amended 2026-12-04, PD-015). Set the terrain recipe and seed, bake the world, and save terrain presets here (Map tab). Moved from World Generation's in-game panel.
9. **Tune packs with a preview** (amended 2026-12-04, PD-015). Edit weather and ecology packs (Data tab) and run a preview in-process through the shared runner (Run tab), with results drawn on the 2D hex map and in charts.
10. **Paint start states** (amended 2026-12-04, PD-015). Place and paint ecology start states on a baked world (Map tab). Moved from FullWorldTestbed Author mode.
11. **Compose bundles and set the default world** (amended 2026-12-04, PD-015). Moved from FullWorldTestbed Author mode and DraoiHexWorldAssetBundle Feature 5. HexWorldEditor designs its own save and bake dialogs and previews on the `save.preview` command; DraoiHexWorldAssetBundle dropped its dialogs, so FullWorldTestbed and HexWorldEditor do not reuse them (amended 2026-12-04, PD-015).

## Non-Goals

- **Hosting the live game simulation** (amended 2026-12-04, PD-015). HexWorldEditor may now regenerate terrain and run sims on its own content through the shared runner (DraoiHexWorldSimRunner). It does not drive a live game; that is the Inspector (HexWorldInspector). Generation rules and guarantees stay owned by World Generation code; HexWorldEditor hosts the authoring UI.
- **Defining schemas.** Schema files are hand-written by developers. HexWorldEditor reads them; it doesn't author them.
- **Runtime tuning of a live game** (amended 2026-12-04, PD-015). Ephemeral tweaks are in-game debug (shared commands the Inspector can also trigger). Persisted tuning is authored here as pack edits.
- **Analysis.** That is HexWorldInspector.

## Architecture

### Placement

`Cluiche/CoW/Editor/HexWorldEditor/` in the `CoWEditor` static library, next to HexWorldInspector. It is listed in `cow_editor.diaapp`.

The hex canvas is generic, so it goes in Dia:
- The cell-grid canvas component that HexWorldInspector's mini-map and HexWorldEditor's cell editor share is a **generic** `CellGridCanvas` in `@dia/editor-ui` (`Dia/DiaEditorUI`).
- It draws flat-top hex or square grids with a ramp or palette, hover, selection and brush.
- Its placement follows the layer boundary rule: any game's editor could use it.

```
HexWorldEditorPlugin : IEditorPlugin            (C++)
  ├─ OnLoad: AssetTypeEditorRegistry::RegisterTypeEditor for
  │          every DraoiHexWorldAssetBundle format id (= catalogue type): cow.world_bundle, cow.weather_pack, cow.ecology_pack,
  │          cow.ecology_start, cow.world, cow.worldshape, cow.species, cow.biomes, cow.succession_rules,
  │          cow.weather_params, cow.ecology_params, cow.terrain_rules, cow.scenario
  │   (unregistered in OnUnload → out of scope ⇒ OS default app, per Game-Scoped Plugins)
  ├─ Tabs             Data · Map · Run (one plugin, one shell; tabs share FileService, SchemaService, CommandHistory and the dirty report)
  ├─ FileService      read/write source files (DraoiHexWorldAssetBundle envelope), catalogue upsert via DiaAssetCatalogue
  ├─ SchemaService    loads *.schema.json (DiaValueSchema loader, same code as runtime)
  ├─ ValidateService  runs `dia validate schema --json --file <f>` and parses the result
  ├─ CommandHistory   IEditorCommand per edit (undo/redo), DiaEditor CommandHistory
  └─ GameLink         if CoW is connected: reload / open-in-testbed commands

UI (React 18 + zustand + @dia/editor-ui, Vite)     Cluiche/CoW/Editor/HexWorldEditor/UI/
  model/   pure TS: documents, schema-driven field model, diff, refs index, cell edits (unit-tested)
  shell/   TabShell (Data · Map · Run) · shared document store
  views/   AssetTree · TableEditor · FormEditor · PackDiff · PackCompare · BundleComposer
           ScenarioEditor · CellEditor (HexWorldMapView on CellGridCanvas) · RunPanel · Properties · ValidationPanel
           (Data tab: AssetTree to ValidationPanel except CellEditor; Map tab: CellEditor and the terrain/bake controls; Run tab: RunPanel)
```

The UI is kept separate from the editing logic (feedback rule): views call `model/` and the bridge only through the store.

### Schema extensions (DiaValueSchema amendment)

Tables need two generic additions to DiaValueSchema. They belong in Dia because every game has tables; this was a user decision on 2026-10-19.

| Addition | Form | Meaning |
|---|---|---|
| Record paths | `"key": "species[].growth_rate"` | One entry describes a column of an array of records |
| Unique | `"unique": true` | Values must be unique within the array (ids) |
| References | `"type": "ref"` or `"ref[]"`, with `"ref": "cow.biomes/biomes[].id"` | The value must equal an id in another format's record array |
| Required in record | `"required": true` | The column must be present in every record |

- `dia validate schema` gains the ref, unique and required checks, with a closest-match suggestion.
- HexWorldEditor builds a **refs index** across all loaded files for live checks and for "used by".

### Views

- **Asset tree:** grouped by system (WorldGen, Weather, Ecology, Succession, Worlds, Scenarios). Each item has type icons, stale and invalid badges, and a dirty dot. Filter by text, type or status.
- **Table editor** (species, biomes, rules):
  - Columns come from schema record paths.
  - Cells are typed: number with unit and range, enum dropdown, ref picker with search, ref[] chips.
  - Errors are shown inline with a fix suggestion.
  - Header tooltips come from the schema.
  - Rows can be added, duplicated and deleted. Deleting a row that others reference warns and lists the referrers.
- **Form editor** (defaults files): fields grouped by `ui.group`, with sliders and inputs from the schema, and the default shown. Changing a defaults value warns which packs override that key.
- **Pack diff:** shows key, default, pack value and Δ, overrides only by default, with a "show all keys" toggle.
  - Edit, reset to default or add an override.
  - A stale banner offers "upgrade": drop unknown keys and re-base to the current version.
- **Pack compare:** two packs of the same kind side by side, highlighting differences, with copy-across.
- **Bundle composer:** pickers for each part, each showing its stale and validity state.
  - Terrain can be baked or preset + seed + size.
  - "Used by" lists the bundles that reference a file.
  - "Open in testbed" runs `cow.world.bundle.load <id>` in the connected game (amended 2026-12-04, PD-015 live-only cards): "Open in testbed with this bundle" launches a testbed through launch-and-attach with `world_bundle=<id>` and optional `scenario=<id>`; `cow.world.bundle.load` stays for an already connected game.
- **Scenario editor:** an ordered step list (setup, actions, checks) with the fields of each step type from the scenario schema (`cow.scenario`).
- **Cell editor** (baked worlds, start states):
  - Shows `CellGridCanvas` with a layer picker. Layers come from the `.wld.json` fields, using their schema ramps and palettes.
  - Tools: select (click, shift, box), brush with radius, fill selection, set field on selection.
  - The inspector shows the selected cells' values with tooltips.
  - For start states, cells are shown over their baked world. Only edited cells are saved (sparse overlay), and edited cells are outlined.
- **Validation panel:** errors and warnings with file:key and click-to-jump. It shows the last `dia validate` run and live field checks.

### Save, validate and game link

**Save flow:**
1. Live checks pass, or you confirm saving with warnings.
2. The file is written with the DraoiHexWorldAssetBundle envelope, and the version is bumped if the format requires it.
3. The catalogue record is added or updated.
4. `dia validate schema --json --file <f>` runs.
5. If CoW is connected, HexWorldEditor offers **Reload in game**: `cow.world.pack.load …`, `cow.weather.reload`, `cow.ecology.reload_data` or `cow.world.bundle.load`, depending on the type.

**Baked-world edits:**
- Saving changes the world's content hash, so start states that use the world would be **refused at load** (DraoiHexWorldAssetBundle version rule, CH-FullWorldTestbed-04) until re-keyed. HexWorldEditor lists them, and bundles using them, as broken, with an "update start states" option that re-keys them.
- World guarantees (reachability and so on, World Generation) are not re-checked offline.
- If CoW is connected, Save offers **Validate in game**: `cow.worldgen.validate <file>`.
- Otherwise the file is flagged "unvalidated edit" until it is checked.

**Undo and redo:** every edit is an `IEditorCommand`, in a per-document history.

### Logging and observation

- **Channel:** `[EDITOR] T2`.
- **Logged:** open/save, validation summary, reload sent, ref-index rebuild time.
- **Health:** a document that fails to parse is shown read-only with an error.

## Features

(Amended 2026-12-05, user: HexWorldEditor is **one plugin** (`HexWorldEditorPlugin`) with Data, Map and Run tabs, replacing the 2026-12-04 two-plugin split (CoW Data Editor, CoW World Authoring) plus a Run action. Source for the earlier regrouping: @docs/research/tool_tiers_hexworld_worldsim/audit.md. The feature spec files stay as the requirement sources, each with a "Where this lives now" line. The build items stay separate inside this one spec, so the Data tab can ship before the Map tab.)

| Tab | Features | Notes |
|---|---|---|
| **Data** (was the CoW Data Editor plugin) | F1 [plugin-shell-files-and-schema.md](plugin-shell-files-and-schema.md), which now owns the one plugin shell and the tab host, and uses the asset catalogue's `open_asset` route (no own tree); F2 [table-and-form-editors.md](table-and-form-editors.md); F3 [packs-and-bundles.md](packs-and-bundles.md) merged with F10 (bundle compose, set default) and the pack-tuning half of F8; F4 [validation-and-game-link.md](validation-and-game-link.md), the single owner of "Open in testbed"; F5 [scenario-editor.md](scenario-editor.md) | Mockup: Data tab of the merged shell (from `world-data-editor.html`). Approved (rescoped) |
| **Map** (was the CoW World Authoring plugin) | F7 terrain recipe, bake and preset save (Draft, to be specced); F6 [cell-editor.md](cell-editor.md) merged with F9 (start-state painting), drawn with HexWorldMapView | Mockup: Map tab of the merged shell (from `world-authoring.html`, to be re-cut without the step rail, run strip charts and run compare). Per-file lock reasons from `cow.world.status.actions` replace the step rail |
| **Run** (was the Run action) | F8 run half | "Run N weeks" runs the sims on the content being edited through DraoiHexWorldSimRunner, writes a session folder, and opens it in the Inspector (HexWorldInspector). The Data and Map tabs have a button that switches to the Run tab. Draft, to be specced |
| **Sim Lab** (later) | none yet | Generic, any registered sim; after the shared runner exists |

**Mockup owed (2026-12-05):** `world-data-editor.html` and `world-authoring.html` are merged into one shell with Data / Map / Run tabs. The HTML is not edited by this amendment. The merged mockup must be signed off before implementation.

**Cut (amended 2026-12-04, audit):** the 7+1 step rail (an Author-mode leftover); run-preview charts, scrubber and run compare (the Inspector does these); scenarios as a rail step (the scenario editor is the feature).

- **Build order (amended 2026-12-05):** plugin shell and Data tab 1 → 2 → 4 → 3 → 5, then Map tab 6 (with 9) → 7, then the Run tab once DraoiHexWorldSimRunner exists. The Data tab can ship before the Map tab; the Map and Run tabs are absent (or disabled with a reason) until their features are built.
- Feature 2 needs the DiaValueSchema record-path and ref extension.
- The map is one shared component family (in-game `viewer`, Inspector Map tab, Editor Map tab) called **HexWorldMapView**, built on `CellGridCanvas` (the old "World Tooling" question 8, answered 2026-12-04; World Tooling was split 2026-12-05).
- **Baked test worlds** are HexWorldTestWorlds, a task row; the Map tab bakes and saves through the same code.
- Features 7 to 10 depend on DraoiHexWorldSimRunner (to be specced) and are unspecced, except where merged above.

## Dependencies

| Dependency | Use | Status |
|---|---|---|
| Game-Scoped Editor Plugins | Exists only with `cow.diagame` | Approved, not built (AD-001 sign-off) |
| DiaAssetCatalogueEditor `AssetTypeEditorRegistry`, `open_asset` | Routing | Done |
| DiaEditor `CommandHistory` / `IEditorCommand` | Undo and redo | Done |
| DiaValueSchema (+ record paths, refs, unique) | Columns, tooltips, checks | Approved, not built; extension added by this spec |
| `dia validate schema` | One validator | Approved, not built |
| DraoiHexWorldAssetBundle | File types, envelope, catalogue types, stale rules | Approved, not built |
| `@dia/editor-ui` `ValueLabel`, `ValueTooltip`, new `CellGridCanvas` | UI | Tooltips Approved; canvas added by this spec |
| CoW commands `cow.world.*`, `cow.weather.reload`, `cow.ecology.reload_data`, `cow.worldgen.validate` | Game link | `cow.worldgen.validate` is new (World Generation amendment) |

**Amendments when Approved:**
- **DiaValueSchema:** record paths, `unique`, `required`, and `ref`/`ref[]` with validator checks.
- **`@dia/editor-ui`:** a `CellGridCanvas` component.
- **World Generation:** a `cow.worldgen.validate <file>` command that runs the guarantee validators on a baked world.
- **HexWorldInspector:** the mini-map uses `CellGridCanvas`.
- **cow.md:** register HexWorldEditor.

## Binding Decisions

| Source | Decision | Constraint on HexWorldEditor |
|---|---|---|
| CoW AD-001 | Ask before Dia / CluicheEditor / shared build edits | The `@dia/editor-ui` canvas, the DiaValueSchema extension and the `.vcxproj` reference need sign-off when built |
| CoW AD-002 | Four-tier placement | CoW editor code in `Cluiche/CoW/Editor/`; the generic canvas and schema extension in Dia |
| AED-002, AED-005 | `.diaapp` editor section; React stack | `cow_editor.diaapp`; React 18 |
| DraoiHexWorldAssetBundle | Envelope, layout, load-and-warn, start states only on baked terrain | HexWorldEditor writes the same files the same way, and refuses start states without a baked world |
| VS-004 | Strict validation | The editor uses the CLI validator; no second rule set |
| PD-015 (amended 2026-12-04) | Three tool tiers, no in-game editor; CluicheEditor is the only tool that writes content | HexWorldEditor is the world authoring host; replaces the old "testbeds tune" tier text |
| Feedback: editor actions via DiaAPI | Every action is a command | HexWorldEditor actions are registered editor actions (`EditorActionParam` / `ValueParam`), so they can be scripted |

## Test Strategy

- **Vitest (model/):**
  - schema → column model
  - ref index and "used by"
  - live checks (range, enum, ref, unique, required) and suggestions
  - pack diff, reset and upgrade
  - compare
  - cell brush, fill and sparse start-state output
  - hash change marks dependants stale
- **React Testing Library:** every view from fixtures; tooltips present for every column and field.
- **GoogleTests (C++):**
  - FileService round-trips the envelope.
  - Catalogue upsert is idempotent.
  - The validate result parses.
  - `open_asset` routes are registered on load and removed on unload.
  - Tab routing: `open_asset` on a data file opens the Data tab; on a baked world or start state it opens the Map tab.
- **E2E:**
  1. Open `species.json` from the Asset Catalogue.
  2. Enter "Forest" and see the inline error with its suggestion.
  3. Fix it and save; `dia validate` reports 0 errors.
  4. With a stub game connected, "Reload in game" sends the expected command.
- **Visual gate:** against the mockup.

## Resolved Decisions

1. **On-disk changes: watch and offer reload or keep mine** (2026-10-19). If a file open in HexWorldEditor changes on disk (for example an editor sim run or a command-line `save_as` (amended 2026-12-04, PD-015): testbeds do not save), HexWorldEditor shows "Changed on disk: Reload / Keep mine". There is no merging in v1.
2. **Unvalidated world edits: warn, block only the default world** (2026-10-19). An "unvalidated edit" baked world shows a warning everywhere. The composer refuses "set as `default_world`" for a bundle that uses it until `cow.worldgen.validate` passes.
3. **Baked worlds and start states are fully editable** (user decision 2026-10-19), with the hash and stale propagation described in Save, validate and game link.

## World-sim review amendment (2026-11-18)

Source: @docs/research/worldsim_data_driven/summary.md §0 and §0.1; kit: @docs/specs/applications/cow/systems/worldstep/worldsim-kit.md; parameters: @docs/specs/applications/dia/systems/diaattribute/parameter-files.md; biomes: @docs/specs/applications/cow/systems/worldgeneration/biome-registry.md; search helpers: @docs/specs/applications/dia/systems/diapathfinding/grid-search-helpers.md.

**Each item below supersedes any contradicting text in this spec and its features.**

1. **Form route for `cow.hydro_params`** (alongside `cow.weather_params` and `cow.ecology_params`). The per-biome maps are shown as one table by grouping maps that share a `keyRef` (`hydro.biome.soil_capacity`, `.infil_rate`, `.veg_factor`: one row per biome, one column per map).
2. **Form editors read, and share with the CLI through the conformance fixtures:**
   - sidecar `constraints`, checked and shown with both keys named;
   - `bands`;
   - `valuesFrom` enum entries, with values resolved from the named data file (the biome palette from `cow.biomes`);
   - map `default` objects;
   - the `data.incomplete-map` rule.
3. **No base parameter files.** Editing a parameter default writes the sidecar's `default` fields with the shared in-place writer, which preserves every other byte.
4. **Biome-keyed tables use `keyRef cow.biomes`.** The Biome table editor is the `cow.biomes` record file (World Generation owned).
5. **Game link.** `cow.weather.reload` becomes `cow.weather.params {action: reload}`. Hydro reloads through `cow.hydro.params {action: reload}`.
6. **Selector and scenario editing.** Preset selectors are DiaCondition `ConditionExpr` plus `derived`, so the scenario editor validates them with the same field vocabulary (`WorldCellFields`).

| Superseded text | By |
|---|---|
| Summary "defaults files: terrain rules, weather and ecology parameters" | 1, 3 |
| Architecture `open_asset` format-id list (`cow.weather_params, cow.ecology_params, ...`) | 1 |
| Game link item 5 (`cow.weather.reload`) and the Dependencies row `cow.weather.reload` | 5 |


## Spec-6 resolutions (2026-11-18, user)

These settle open points raised while amending. Each item supersedes contradicting text above, including the world-sim review amendment.

1. **Pack routing.** HexWorldEditor opens a pack by its parameter format plus the `Packs/` flag; there are no separate pack format ids.
2. **Stale banner.** It compares the pack's `basedOn` with the sidecar's schema hash ("based on an older schema"), not a defaults version.
3. **Bundles** have a `hydro` pack part in the composer.
4. **Preset formats** are `cow.<sys>_preset`.

## Open Design Questions (amended 2026-12-04, PD-015)

1. **Where the shared hex map view is specced.** The component is now named HexWorldMapView (2026-12-05); it is still to be specced, with the question tracked in @docs/research/tool_tiers_hexworld_worldsim/summary.md (item 8). Feature 6 already builds on `CellGridCanvas`.
2. **Overlap of Features 3, 6 and 10. Resolved (amended 2026-12-04, audit):** F10 merges into F3; F9 merges into F6. The original question: Bundle composition and cell editing already exist as Features 3 and 6; Feature 10 and the start-state part of Feature 9 may fold into them rather than become new specs. Decide when they are specced.
3. **Run-preview determinism and cost.** Now a question for DraoiHexWorldSimRunner, tracked in @docs/research/tool_tiers_hexworld_worldsim/summary.md (item 5).
4. **Run action ownership (amended 2026-12-04, audit).** The shared runner is DraoiHexWorldSimRunner (to be specced); the session folder format is Dia "Session recording" (to be specced). **Resolved by the 2026-12-05 restructure:** the Run tab is part of the one plugin, so its UI lives in `HexWorldEditor/UI/views/` and no cross-plugin sharing is needed.
5. **Pack tuning without run preview (amended 2026-12-04, audit).** With charts and compare gone, how much live feedback does pack tuning in F3 give before a run (diff only, or a one-number sanity readout)? Decide when F3's pack-tuning half is specced.
6. **Tab order and which tab `open_asset` opens (2026-12-05).** The tabs are ordered Data, Map, Run. `open_asset` on a data file (tables, defaults, packs, bundles, scenarios) opens the Data tab; on a baked world or start state it opens the Map tab; the plugin remembers the last tab for a bare open. Recommendation: this order and routing, with the Map and Run tabs hidden until built.
7. **One dirty report across tabs (2026-12-05).** The Data and Map tabs edit through one shared `CommandHistory` and document store, so a baked-world edit made in the Map tab shows its dirty dot, stale and unvalidated badges in the Data tab's tree. Recommendation: one store, per-document history as today; only the active tab's undo keys are live.

## Status

`Approved` (2026-10-19). All 6 feature specs `Approved` (2026-10-20); no plan yet. Build needs AD-001 sign-off (`@dia/editor-ui` canvas, DiaValueSchema extension, `.vcxproj` reference).

Amended 2026-11-18 (world-sim review decisions). Restructured 2026-12-05 (user): one plugin with Data, Map and Run tabs; a merged shell mockup is owed and unsigned.
