# Prep brief: HexWorldInspector "World view" (terrain and loaded bundle)

**Date:** 2026-12-05. **Not a spec.** Input for `/spec-feature`; the interview comes first. Nothing was renamed or edited elsewhere.
**Decisions already made (user, 2026-12-05):** HexWorldInspector becomes HexWorldInspector (`HexWorldInspectorPlugin`), read-only view of the whole running hex world. New scope: terrain (elevation, terrain class, biome, region layers in the live Map; terrain stats in Breakdown) and the loaded world bundle (which bundle, its parts, active pack overrides, stale warnings). DraoiHexWorldAssetBundle renames to DraoiHexWorldAssetBundle (Draoi library) + CoW module `HexWorldAssetBundleModule`.

## 1. What I read (facts that drive the recommendation)

- HexWorldInspector system spec: 8 build items; item 1 sources are Live or Session; item 4 Breakdown and distribution; item 5 Map workspace (live + history scrub, scope filters; F14 part still Draft, no feature spec); item 8 Commands (may send `cow.world.pack.load` / `cow.world.bundle.load`, destructive confirmed). Session folder already records "launch info: stage, preset, bundle id and hash, scenario, mode, build" (system spec, Sessions paragraph).
- DraoiHexWorldAssetBundle `world-assets-module-and-bundle-load.md`: `cow.world.status` already returns loaded bundle id (or `custom`/`none`), terrain source, weather/ecology pack and start state **with stale flags**, load state (`idle`/step/`partial`/`failed`), last error, participants present, and an `actions` block. `cow.world.bundle.list`, `terrain.list`, `pack.list` (stale flags, header only) exist. Events `WorldBundleLoaded`, `WorldBundleFailed`. So the "what's loaded" query largely exists already; it is a SimPU command, not a new capability.
- CoWTestbedHost `world` shared section (cowtestbedhost.md Design item 8): bundle id, size, cells, hash, parts with stale badges, launched-with preset, scenario, mode. DraoiHexWorldAssetBundle card is retired and becomes the expandable detail of `world`.
- World Generation: in-game panel shows terrain fields via `WorldGenDebugDomain` (colour-by Biome, Terrain, Region, Elevation, Latitude, Water Source) and a Cell Inspector. Open question 7 resolved: bundle terrain loads at launch, read-only. `GetWorldContentHash()` gives the 16-hex world hash that start states and bundle load compare. Mockup v3 line 24 comment says reading bundle terrain for inspection is the Inspector or the editor.
- Dia: the terrain fields are already CellLayerRegistry layers (view layer ids such as `worldgen.relief`, `worldgen.terrain_type`; see `Cluiche/CoW/Modules/WorldGen/WorldGenDebugDomain.cpp` kViewDefaultId and `IWorldGenView.h`). `Dia/DiaCellLayers/MirrorQueries.h` registers `cells.layer.list`, `cells.layer.values`, `cells.select.get`, `cells.select.stats` as read-only SimPU queries via `IMirrorQueryRegistrar` (sim-hosted, request/reply). `CellDetailRegistry.h` is the per-system cell-detail rows seam. So live terrain in the Map needs no new Dia code; terrain is static between loads, so it does not need DiaCellHistory tracking (history is for layers that change). Verify with the interview: whether `cells.layer.values` is chunked/capped for Large (replies are capped ~15 KB in DiaCellHistory; check MirrorQueries limits before promising Large worlds).
- Audit: Inspector owns "over time" views; in-game owns "now" pokes; one map in three hosts (`CellGridCanvas` + layer registry); verdicts only in tests; Inspector is not an editor.

## 2. Recommended structure

**Amend four existing items plus add one new build item (a). Do not add a second new item.**

| Existing item | Change |
|---|---|
| 1 Shell and sources | Add a header chip "world": bundle id, size, hash, load state (idle/step/partial/failed). Source capability flags: Session sources show the bundle block from the saved launch info (read-only, no live status). Add the world id/hash as the "same world" key for compare and navigation gating (already used by the file `world` id rule). |
| 4 Breakdown and distribution | Add terrain stats: terrain-class and biome cell counts, elevation distribution, per-region area, via `cells.select.stats` / `cells.layer.values`. Static for a loaded world, so shown as a snapshot, not a series. |
| 5 Map workspace | Add terrain base layers to the layer picker (elevation, terrain class, biome, region) from `cells.layer.list`. No history scrub for them (static). Region and biome double as scope filters, which item 5 already has for species/region. Cell detail panel gets the terrain rows contributed through `CellDetailRegistry`. |
| 8 Commands | Add "Reload bundle" / "Load bundle" / "Clear pack" as shortcuts to the existing `cow.world.*` commands from the World view. Destructive confirm unchanged. No new rules. |

**New item 9 "World view"** (a workspace, not a map): loaded bundle id and display name, load state and last error, partial/failed banner, parts table (terrain source, weather pack, ecology pack, hydrology pack when DraoiHexWorldHydrology lands, start state) with per-part `stale` badge and the reason, participants present or skipped, world hash and size, and **active pack overrides** (pack entries that differ from sidecar defaults, with merge-report warnings: dropped, clamped, stale). Pure read model over `cow.world.status` plus one new detail query (section 4). Build order: after item 5; item 1 only needs the header chip.

The rename from T-1 World Sim Inspector to HexWorldInspector is done (naming pass 2026-12-05, docs/triage/naming-2026-12-05.md); write the new feature spec in this folder.

## 3. Overlaps and proposed boundary

| Topic | In-game (`world` section, World Generation panel) | Inspector World view | Boundary |
|---|---|---|---|
| Bundle id, size, cells, hash | shown, glanceable | shown | Both show the id/size/hash line (same query, one source of truth). Inspector adds nothing here beyond history. |
| Parts + stale badges | one line per part, badge only | full table with the reason text and the pack-override diff | In-game: badge. Inspector: reasons, diff, merge warnings. |
| Load state / partial / failed | status text | banner with step, error, time, and the log of past loads this session | Inspector keeps the load history (it can record `WorldBundleLoaded/Failed` events); in-game shows only the current state. |
| Terrain layer colouring | World Generation colour-by (Biome, Terrain, Region, Elevation...) and click inspector | same layers in the Map picker | Overlap is accepted: one component family (audit "one map, three hosts"). In-game is for tuning while shaping (WorldGenTestbed only); Inspector is for looking at any loaded world in any stage (EcologyTestbed, DraoiHexWorldWeather, WeatherTestbed) and from a session. |
| Cell inspector | World Generation Cell Inspector (every field) | Map cell panel | Same cell-detail rows (`CellDetailRegistry`); no second definition. Inspector adds the history sparkline for dynamic layers. |
| Terrain stats | World Generation validation (guarantees pass/fail, proof paths) | counts, distributions, per-region area | Guarantee validation and proof paths stay in-game/World Generation and tests (verdicts only in tests, audit). Inspector shows plain numbers, no pass/fail. |
| Switching world | launch/boot menu | `cow.world.bundle.load` button (confirmed) | Already allowed by the 2026-12-04 amendment; World view is just a convenient place for it. |
| Authoring | none | none | Editor HexWorldEditor only. World view must not offer save_as / set_default / bake. |

## 4. Cross-system needs

HexWorldAssetBundleModule (CoW, SimPU) must expose (names stay `cow.world.*` unless the rename pass changes them):
1. `cow.world.status`: already enough for the header, parts, stale flags, load state. Check: does it include the **world hash** and the **bundle file hash**? If not, add (CoW code, in scope).
2. **New read-only query `cow.world.bundle.describe`** (observe tag): for the loaded bundle, per part: file id, envelope version, stale flag and reason, and a pack **override list** (key, default, override, clamped/dropped/stale state from the Feature 1 `MergeReport`). Needs the module to keep the last `MergeReport` per part (today it logs Warnings; the status only holds flags). Sim-hosted query on SimPU (EventStream request/reply, ~15 KB reply cap: paginate if a pack has many overrides).
3. Optional: `cow.world.bundle.history` (this session's loads with outcome and ms). Alternative: Inspector records `WorldBundleLoaded/Failed` events itself via a topic. Prefer the topic; no new command.
4. Topic: confirm `WorldBundleLoaded` / `WorldBundleFailed` reach the editor as DiaDebugServer topics. If they are bus-only, a thin CoW forwarder to `DebugServerTopicSink` is needed (CoW code).
5. Terrain: reuse `cells.layer.list` / `cells.layer.values` / `cells.select.stats`. Terrain stats in Breakdown may need a category-count stat for the terrain layers: `SelectionStats.h` already carries category counts for category layers (verify).
6. Session format: the saved launch info must carry the bundle block (id, hash, part ids and stale flags, override list) so the World view works offline. This belongs to the Dia "Session recording" feature (to be specced); the CoW part is the payload.
7. Bus-boundary rule: cross-PU access only through the sim-hosted query/topic path. The editor never reads module state directly.

**Escalation flags (CLAUDE.md rule; ask, do not place):**
- **Draoi:** DraoiHexWorldAssetBundle must expose the part/override data as a plain struct (e.g. a `BundleDescription` with per-part status and override rows) so the CoW module only wires it. Confirm that struct belongs in Draoi (it needs two consumers: the module and the HexWorldEditor Editor, so it passes the "credible second consumer" test). No module, no wiring in Draoi.
- **Dia:** none required for terrain layers. Possible Dia asks only if (a) the section/tool-descriptor registry lands and `world` should register its detail rows through it (already planned, "to be specced"), (b) the command tag policy (needed before the Reload button confirms properly), (c) session recording payload. All three are existing planned Dia specs, not new ones from this feature.
- **DiaEditor / CluicheEditor shared files:** none beyond the existing CoWEditor reference.

## 5. Mockup additions (v3.1, `mockups/world-sim-inspector-v3.html`; needs user sign-off)

1. New **World** workspace tab: header (bundle name/id, size, hash, load-state pill incl. partial and failed states), parts table with stale badges and reason, overrides table (key, default, override, state) with a filter, participants row (present/skipped), load log, buttons Reload / Load other (confirm dialog drawn) / Clear pack.
2. Header chip "world" in the shell toolbar (all workspaces) opening the World tab.
3. **Map workspace:** terrain layer group in the picker (Elevation, Terrain class, Biome, Region), static-layer state (no scrub bar, "static for this world" note), terrain rows in the cell panel, region/biome scope filter.
4. **Breakdown tab:** terrain stats block (class and biome counts, elevation histogram, region area table).
5. Session source variant: World tab read-only, "from session launch info", no live status, buttons disabled with the reason.
6. Error states: partial load banner, failed load, stale part, no bundle loaded (`custom`/`none`), bundle with a skipped participant.
7. Reconcile with the "Map and Commands workspaces have no feature spec yet" note: the Map feature spec (F14) must be written before or with this feature, because the terrain additions depend on it.

## 6. Interview questions (recommended answer first)

1. **Structure.** Amend items 1, 4, 5, 8 and add one new item "World view"? *Recommend yes (section 2); do not make terrain its own item, it is just more layers in the Map.*
2. **Order vs F14.** Spec the Map workspace feature (F14, currently Draft with no spec) first, and write World view after it? *Recommend yes: terrain layers extend a spec that does not exist yet. Alternative: fold terrain into F14's spec and make World view only the bundle part.*
3. **Override detail.** Should the World view show the full pack override diff (key, default, override, clamped/dropped), or only parts and stale flags? *Recommend full diff; it is the "why does this world behave differently" answer, and the merge report already exists. Needs `cow.world.bundle.describe`.*
4. **Terrain as history.** Show terrain only as static live layers, or also record it into DiaCellHistory for sessions? *Recommend static: save the terrain with the session only as the bundle id + hash, and reload the baked world when opening the session if the bundle still exists; warn on hash mismatch. Avoids bloating the history file.*
5. **Session without the bundle file.** If a session's bundle no longer exists or the hash differs, what does the Map show? *Recommend: bundle block still shown from launch info, terrain layers disabled with "bundle not found/hash differs"; per-cell terrain stored in the session only if you want self-contained sessions (answer to Q4).*
6. **Boundary with in-game.** Is the section 3 boundary right: in-game keeps badges, World Generation keeps validation and shaping; Inspector gets reasons, diff, load log and any-stage terrain viewing? *Recommend yes.*
7. **Actions in World view.** Include Reload / Load other / Clear pack buttons, or keep World view pure read and leave actions to the Commands workspace? *Recommend buttons that are thin shortcuts to the Commands model (same confirm, same log), because you will want to reload right after seeing a stale warning.*
8. **Large worlds.** Is the Map's live terrain required for Large (and the query cap) in v1, or Small/Standard only with Large chunked later? *Recommend all sizes, chunked, matching `cells.layer.values`; check the cap first and report back.*
9. **Rename timing.** Write the feature spec under the HexWorldInspector folder with the new names in prose and file renames in a later pass, or wait for the rename? *Recommend write now; spec-folder rename is a mechanical follow-up and DraoiHexWorldAssetBundle's own rename (DraoiHexWorldAssetBundle) should be done first or the same day so `cow.world.*` command names and module names in this spec are right.*
10. **Command names.** Do `cow.world.*` commands keep their names after the module rename to HexWorldAssetBundleModule? *Recommend yes (they describe the world, not the module); confirm so the spec can cite them.*

## 7. Gaps I could not close from reading alone
- Whether `cow.world.status` already returns world hash and bundle hash (spec text lists neither).
- Whether `WorldBundleLoaded/Failed` are forwarded to DiaDebugServer topics.
- `cells.layer.values` page size on Large worlds.
- Where the Feature 1 `MergeReport` is retained after load (probably not at all today).
