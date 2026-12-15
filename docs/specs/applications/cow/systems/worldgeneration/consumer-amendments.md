# Feature Spec: Consumer Amendments

**Parent:** @docs/specs/applications/cow/systems/worldgeneration/worldgenerationpipeline.md

**Gameplay Domains:** simulation

> **Related:** WorldGenTestbed moves onto the shared DraoiHexWorldView (2026-12-09): see @layered-debug-rendering.md Amendment (2026-12-09) and @docs/specs/features/draoi/extract-hexworld-view.md. That work is tracked separately in extract-hexworld-view task 7.

## Summary

Six changes World Generation owed its downstream consumers, found by the DraoiHexWorldWeather dependency audit and the DraoiHexWorldAssetBundle audit on 2026-11-13, after World Generation closed `Done` the same day. They are collected into one feature so they share a single build, test run and golden check.

Only the **first** is urgent: the shared biome list gates DraoiHexWorldWeather Feature 1 and DraoiHexWorldEcology Feature 2. The rest are either small cleanups or prerequisites for DraoiHexWorldAssetBundle, which is not built.

| # | Amendment | Urgency |
|---|---|---|
| 1 | Widen the shared `Biome` list 10 → 13 | **Gates DraoiHexWorldWeather F1 and DraoiHexWorldEcology F2** |
| 2 | Fix the `WorldGenerationModule` partial-registration name leak | Bug in shipped code |
| 3 | Expose the shared `WorldHexGrid` | Gates DraoiHexWorldWeather F5 and DraoiHexWorldEcology F9 layer registration |
| 4 | A path-accepting export seam for `ITerrainBaker::Bake` | **Moved to DraoiHexWorldAssetBundle Feature 6 (2026-11-16)** |
| 5 | `cow.worldgen.validate` takes a file | **Moved to DraoiHexWorldAssetBundle Feature 6 (2026-11-16)** |
| 6 | Mark the DraoiHexWorldAssetBundle participant section "Not built" | Spec text only, no code |
| 7 | Latitude band grouping layer | HexWorldInspector Feature 10 (added 2026-11-16) |
| 8 | Persist bed elevation and the basin table in `.wld.json` (format version 2), and keep fixed sites out of real basins | DraoiHexWorldHydrology (added 2026-11-17, Proposed; aligned to locked GDD 2026-11-17, CHANGE-048) |

## Problem

World Generation's system spec was marked `Done` on 2026-11-13 with an agreed-but-unbuilt obligation in it and three consumer requirements its built API cannot satisfy. Each was found independently:

- **The biome list.** DraoiHexWorldEcology and DraoiHexWorldEcologySuccession *write* biomes (`Scrub`, `BurnedAshland`, `DesertifiedPlain`) that World Generation's 10-value enum cannot represent. The user decided 2026-11-13 that there should be **one** biome list, because species affinity JSON, layer palettes, the inspector, saves and HexWorldEditor's editor all want one vocabulary.
- **The DraoiHexWorldAssetBundle participant.** `worldgenerationpipeline.md` has a "World assets participant" section (amended 2026-10-20) promising `TerrainParticipant`, `Apply(spec)`, `Capture()`, `GetWorldContentHash()`, `ITerrainBaker::Bake()` and `SetWorldValidated()`. None exist in code, the plan has no task for them, and — unlike the sibling `world_bundle` row — the section carries no "not built" marker, so World Generation reads as though they exist.
- **Two frozen APIs.** World Generation's file API is name-only (`[A-Za-z0-9_-]{1,64}`, fixed `out_worlds_dir`), but DraoiHexWorldAssetBundle needs path-based baking. `cow.worldgen.validate` runs on the current in-memory world only, but four consumers need to validate a baked file on disk.
- **One real bug.** A partial command registration permanently leaks sim-hosted names.

## Goals

1. **One biome list** serving World Generation, DraoiHexWorldWeather, DraoiHexWorldEcology and DraoiHexWorldEcologySuccession, with the subset World Generation may generate expressed as a predicate rather than a second type.
2. **No silent name leak** when registration partially fails.
3. **One shared hex grid**, reachable by every system that registers cell layers.
4. **A path-accepting file seam** that coexists with the name-only default.
5. **Honest spec text:** nothing in World Generation claims a capability that does not exist.

## Non-Goals

- **Building the DraoiHexWorldAssetBundle participant itself.** Amendment 6 marks it; the implementation lands with DraoiHexWorldAssetBundle Feature 6, in DraoiHexWorldAssetBundle's plan.
- **Changing biome classification behaviour.** The three appended values are never produced by classification. Existing worlds, `biomeIndex` values and goldens are unchanged.
- **Zone or adjacency rules for the succession biomes.** See amendment 1.
- **A second biome type.** Explicitly rejected (see Resolved Design Decisions).

## Amendment 1 — one shared biome list (10 → 13)

Append DraoiHexWorldEcologySuccession's three succession outputs to the existing enum. **Do not renumber.**

```cpp
// Cluiche/CoW/World/WorldGen/TerrainEnums.h
enum class Biome : uint8_t {
    Ocean, Lake, GrasslandSteppe, TemperateForest, WetlandDelta,
    DesertBasin, AlpineMountain, TundraBoreal, Rainforest, VolcanicAshland,  // 0-9, generated
    Scrub, BurnedAshland, DesertifiedPlain,                                   // 10-12, DraoiHexWorldEcologySuccession only
    Count                                                                     // 13
};
constexpr int kGeneratedBiomeCount = 10;
bool IsGeneratedBiome(Biome b);     // b < Biome::Scrub
```

Appending keeps every serialized `biomeIndex` value and `.wld.json` biome name valid, and leaves `BiomeClassify` untouched — it simply never emits 10–12.

**Zone validity and adjacency stay classification predicates.** `IsBiomeValidInZone` and `AreBiomesForbidden` return `false` for the three succession outputs, and their doc comments say so. Succession may legitimately create adjacencies classification forbids — a `BurnedAshland` next to a `WetlandDelta` after a fire — so these must not be used to validate a live world.

**Acceptance criteria**

1. `Biome::Count == 13`; the first ten values keep their current order and numeric values.
2. `IsGeneratedBiome` is true for exactly indices 0–9.
3. `BiomeId` returns `Biome.Scrub`, `Biome.BurnedAshland`, `Biome.DesertifiedPlain` for the new values, and `BiomeFromId` round-trips all 13.
4. `BiomeName` returns display names for all 13.
5. `IsBiomeValidInZone` and `AreBiomesForbidden` return `false` for the three new values in every zone and pairing.
6. The `biomeIndex` cell layer registers with `categoryCount == 13` and its palette supplies 13 distinct colours.
7. `WorldJsonBiomeName` and `WorldJsonParseBiome` handle all 13; a `.wld.json` naming a succession biome imports without error.
8. **After any generation, every cell satisfies `IsGeneratedBiome(cell.biome)`** — run across all four presets at Small, seeds 1–3. This test is the replacement for the type safety a second enum would have given.
9. `worldgen_layers.golden.json` is **unchanged** — the golden hashes layer values, and `biomeIndex` values stay 0–9. A changed golden means something renumbered.

## Amendment 2 — the partial-registration name leak

`WorldGenerationModule.cpp:636` sets `mCommandsRegistered` to the AND of all 18 registrations, and `UnregisterCommands` (`:641`) early-returns when that is false. So if even one registration fails, the names that *did* register are never unregistered. They persist in the always-on `SimQueryHost`, and because a re-entry then registers nothing (all duplicates) and leaves the flag false, the leak compounds on every stage visit.

DiaCellLayers and DiaCellHistory already roll back correctly on partial failure (`CellLayerViewerDomain.cpp:902`, `SnapshotCommands.cpp:418`), so this is a one-module divergence from an established pattern.

**Acceptance criteria**

10. A forced partial registration failure leaves **zero** `cow.worldgen.*` names registered — the successful ones are rolled back in the same call.
11. Enter → exit → enter on the World Generation stage registers and unregisters the full set each time, with no duplicate-rejection errors on the second entry.
12. The rollback path logs one Error naming the command that failed.

## Amendment 3 — expose the shared `WorldHexGrid`

DiaCellLayers registration requires `CellLayerDesc::grid` to point at a `Dia::Graphics::CellGridDesc`, and World Generation, DraoiHexWorldWeather and DraoiHexWorldEcology must all register against the **same** one. Today the grid is created and owned inside `WorldGenViewHost`, which is `#ifdef DIA_DEBUG` and private to World Generation's view.

Ownership moves to `WorldGenerationModule`, which exposes it. Scope stays `DIA_DEBUG`, matching its only consumers (every cell-layer registrant is debug-only), so Release pays nothing.

**Acceptance criteria**

13. `WorldGenerationModule` exposes the grid (`GetHexGrid()`), and `WorldGenViewHost` uses that instance rather than creating its own.
14. The grid is rebuilt when world dimensions change (a regenerate at a new size) and every registered layer sees the new `CellGridDesc`.
15. Two independent registrants given `GetHexGrid()` produce layers on one grid — the viewer reports a single grid, not two.
16. In Release the grid is not built and no consumer references it.

## Amendment 4 — a path-accepting export seam

> **Moved to DraoiHexWorldAssetBundle Feature 6 on 2026-11-16** (`draoihexworldassetbundle/consumer-adoption.md`, "World Generation seams moved here"). Not built here: no consumer exists until DraoiHexWorldAssetBundle does. ACs 17–20 are now that feature's DraoiHexWorldEcology–DraoiHexWorldWeather.

World Generation's built export addresses files by **name** only, inside `out_worlds_dir`. DraoiHexWorldAssetBundle needs `ITerrainBaker::Bake(absolutePath)` writing to `Global/WorldGen/Baked/<id>.wld.json`, and `Apply({"baked": path})` reading a locator-resolved path. World Generation's own spec promises `Bake(absolutePath)` at `:224` without noticing its Feature 4 shipped the name-only form.

Add a path-accepting seam **alongside** the name-only default, which is unchanged: `cow.worldgen.export` keeps writing to `out_worlds_dir` by name.

**Acceptance criteria**

17. A path-accepting export writes a byte-identical `.wld.json` to an arbitrary absolute path, outside `out_worlds_dir`.
18. A path-accepting import reads such a file and behaves exactly as the name-based import (same locked state, same `WorldGenerationComplete`).
19. The name-only command surface is unchanged: `cow.worldgen.export {name}` still refuses path separators.
20. Path traversal outside the caller-supplied root is refused and logged.

## Amendment 5 — `cow.worldgen.validate` takes a file

> **Moved to DraoiHexWorldAssetBundle Feature 6 on 2026-11-16** (same section). ACs 21–24 are now that feature's B1–B4.

Built as current-world-only with `nullptr, 0` params (`WorldGenerationModule.cpp:608`); `WorldGenSession::Validate` reads no file and refuses with `"no world generated yet"`. Four consumers need the file form — DraoiHexWorldAssetBundle Features 3 and 6, HexWorldEditor Feature 4, and FullWorldTestbed Author mode's "run Validate in game" lock — because the point is validating a **baked file on disk** that is not the loaded world. `SetWorldValidated(relPath, ok)` also needs a relative path the no-arg form cannot produce.

**Acceptance criteria**

21. `cow.worldgen.validate {file}` loads a `.wld.json`, runs the guarantee validators against it and reports the result **without** changing the loaded world or its revision.
22. `cow.worldgen.validate` with no argument keeps its current behaviour exactly.
23. The reply carries the validated file's path relative to its root, so a caller can key a catalogue record.
24. A missing, malformed or dimension-invalid file is a clean failure reply, not a crash or a world change.

## Amendment 6 — mark the DraoiHexWorldAssetBundle participant section "Not built"

Spec text only. `worldgenerationpipeline.md:216-226` gains a "Not built — DraoiHexWorldAssetBundle Feature 6" marker in the style of the `world_bundle` row at `:236`, so no reader believes the participant exists.

The implementation stays DraoiHexWorldAssetBundle's. Two items in that section need DraoiHexWorldAssetBundle's attention when it is scheduled, and are recorded here rather than silently inherited:

- **`GetWorldContentHash()`** is specified as FNV-1a 64 over canonical export text. The only hashes in code are the per-layer debug `LayerHash` and test-only helpers — neither is a document hash, neither is stable across formatting.
- **The shared helper placement.** DraoiHexWorldAssetBundle expects `WorldContentHash(Json)` to live in `CoWWorldAssetsCore`, which would make World Generation link an DraoiHexWorldAssetBundle library. World Generation's spec never agreed to that build dependency. Decide at DraoiHexWorldAssetBundle Feature 6 whether World Generation links it or owns its own copy.

**Acceptance criteria**

25. The section carries an explicit not-built marker naming DraoiHexWorldAssetBundle Feature 6.
26. The two open items above are recorded in DraoiHexWorldAssetBundle's Feature 6 spec or its plan, not left only in World Generation.

## Amendment 7 — latitude band grouping layer (2026-11-16, approved with HexWorldInspector Feature 10)

Requested by @docs/specs/applications/cow/systems/hexworldinspector/space-over-time.md, so HexWorldInspector's strip chart can have latitude rows over the whole run (DiaCellHistory only keeps whole-run aggregates for grouping layers).

- `WorldLayerSource` registers `world.latitude_band`, a category layer.
- **8 equal-width bands** over the map's latitude range, computed from the stage-11 `latitude` layer. Enum ids `band_0` (northmost) to `band_7`. Labels give the band's degree range from the world's north and south extent (for example `60–52°N`).
- Schema `ui` carries `history.group: true` and a sequential palette.
- **Static per world.** Recomputed on regenerate and on import (it is a derivable layer, so it joins the list rebuilt after import).
- CoW code only, so no AD-001 sign-off.

**Acceptance criteria**

27. `world.latitude_band` is registered with 8 values, `band_0` contains the northmost row and `band_7` the southmost, and every land and water cell has exactly one band.
28. Band edges are equal in latitude across the map's range; labels are degree ranges from the world's extent.
29. The layer's schema flags it as a history grouping layer, so DiaCellHistory records aggregates for each band.
30. The World Generation golden file gains `world.latitude_band` (updated with `DIA_UPDATE_GOLDEN=1`); every other layer's hash is unchanged, and a test checks that.
31. After import and after regenerate the layer matches a freshly generated one.

## Amendment 8 — persist bed elevation and the basin table, and keep fixed sites out of real basins (2026-11-17, DraoiHexWorldHydrology; aligned to locked GDD 2026-11-17, CHANGE-048)

**Status:** `Approved` (decided by the user 2026-11-17; approved to build 2026-12-14, ACs 32-37; **AC 38 deferred**, see Corrections 2026-12-14). Touches Draoi (`DraoiHexWorld`, `DraoiHexWorldTerrain`); the user signed off the new Draoi fields 2026-12-14.

**Corrections 2026-12-14 (found against the code):**
- `kWorldJsonVersion` is already 2 (bumped for depth_zone to stratum). This amendment bumps **2 to 3**. Wherever the text below says 1 to 2 or version 1, read 2 to 3 and version 2 (and version 1 if still accepted): older files import lakes-only.
- The terrain, basin and `WorldJson` code lives in `Draoi/HexWorld/DraoiHexWorldTerrain/`, and `WorldStructure` in `DraoiHexWorld`, not CoW. New fields: a bed elevation array, a basin table and `basinsFromLakesOnly` on `WorldStructure`.
- **AC 35 wording:** Stage 5's spill cell lies *outside* its basin, so a spill cell **inside** its own basin is the malformed case (not "not in the basin"). Done in the import validator.
- **AC 37 as built:** version 2 is the oldest accepted version; version 1 stays rejected. A lake-only basin's spill cell is a deterministic reconstruction (lowest Ocean/River neighbour outside the lake), because the export keeps flow direction on river cells only.
- **Bed elevation as built:** raw ground under lakes, the surface elevation elsewhere (Hydrology contract: bed equals elevation off-lake).
- **Found while building (Hydrology F1, fixed):** in-basin flow directions could form A to B to A cycles on real beds. `BuildFlowDirections` now only routes to neighbours strictly closer to the pit by hop count, preferring a lower bed. The dead-end rule is the spec's own choice (hydrology-data.md open question 5).
- **AC 38 is deferred** (user, 2026-12-14): no Hearth, Nexus or world-throne placer exists in non-test code, so there is nothing to filter. Revisit when those placers are built. The threshold source (Hydrology `basin.min_cells` / `basin.min_capacity`, helper in the lower library) is decided then.

Requested by @docs/specs/applications/cow/systems/draoihexworldhydrology/draoihexworldhydrology.md (Grid and terrain ingest). The GDD World Generation locked the same two items on 2026-11-17 (CHANGE-048, World Generation decisions 11 and 12). The goal is that DraoiHexWorldHydrology gets the same data from an imported, `world_file` or DraoiHexWorldAssetBundle baked world as from a freshly generated one.

- `.wld.json` gains **raw/bed elevation** (the ground under lakes; `Cell::elevation` is the lake surface) and the **basin table**: per basin its cells, spill height and spill cell.
- The `cow.world` format **version bumps** (1 → 2). Import accepts the new version and reads both back.
- **Version 1 files still import** (user decision 2026-11-17). They hold no raw heights, so nothing can be rebuilt. Import accepts them with:
  - a basin table made only of World Generation's lakes: each lake's cells, with spill height equal to the lake surface and spill cell equal to its outflow cell;
  - bed elevation equal to `Cell::elevation`;
  - a flag `basinsFromLakesOnly = true`, so DraoiHexWorldHydrology knows those lakes cannot fall or grow and no other basin can fill;
  - one Warning naming the file.

  Re-exporting writes version 2 with that same lake-only table. A re-bake from the seed restores full basins. Refusing version 1 files was rejected because it would break existing authored worlds and DraoiHexWorldAssetBundle bakes.
- Flow direction is **already rebuilt on import**, so it is not persisted. DraoiHexWorldHydrology needs full-grid flow direction and corridor/crossing sites, which World Generation already provides.
- A drainage-rule change in World Generation never silently changes an old world's basins, because the basins are read, not recomputed.
- Rejected: rebuilding the basin table on import, and DraoiHexWorldHydrology running its own priority-flood.
- **World Generation writes every basin.** World Generation does not filter. Tiny depressions (fewer than 3 cells, or capacity below 1.0 wu) are in the table like any other. **DraoiHexWorldHydrology decides which are real basins** (DraoiHexWorldHydrology `MIN_BASIN_CELLS` 3, `MIN_BASIN_CAPACITY` 1.0 wu, GDD A5 TechnicalSpec 1.2); the rest route through and never flood. Note only, no World Generation work.
- **Fixed sites stay out of real basins (new).** World Generation never places a Hearth Site, Nexus Node or world-throne cell below a real basin's spill height, so no lake DraoiHexWorldHydrology grows can drown one. Only **real** basins constrain placement, so tiny depressions do not. Corridors and crossings may lie in basins: DraoiHexWorldHydrology protects them and keeps them at worst `Fordable`. The site-placement code (World Generation Feature 9, built) needs a placement filter. The "real basin" test uses DraoiHexWorldHydrology's two thresholds. Where those two numbers live for World Generation (a shared constant or a `world_parameters` value) is TBD.
- Draoi code (see Corrections 2026-12-14); the user signed off the new fields.

**Acceptance criteria**

32. A generated world's export contains bed elevation for every cell and a basin table (cells, spill height, spill cell) for every basin, and the format version is 2.
33. Import of a version 2 file reproduces bed elevation and the basin table exactly; export, import, export is byte-identical.
34. An imported world, a `world_file` world and a freshly generated world with the same seed give identical bed elevation and basin tables.
35. A malformed basin table (a cell index out of range, a spill cell not in the basin, a basin with no cells) fails import cleanly with the field named.
36. The World Generation layer goldens are unchanged, and `reachability-validator` results on an imported world are unchanged.
37. A version 1 file imports:
    - it produces one Warning;
    - its basin table holds exactly World Generation's lakes (spill height = lake surface);
    - bed elevation equals `Cell::elevation`;
    - `basinsFromLakesOnly` is true.

    Re-exporting it writes version 2 with the same lake-only table, and `basinsFromLakesOnly` survives the round trip.
38. Over successfully generated worlds, no Hearth Site, Nexus Node or world-throne cell lies below a real basin's spill height (target 100%, zero violations, like the World Generation hard guarantees). A depression under 3 cells or under 1.0 wu capacity is not a real basin and does not exclude a site. The reachability validator still passes with the filter on.

## Public Interfaces

```cpp
namespace CoW::WorldGeneration {
    // Amendment 1
    enum class Biome : uint8_t { /* 13 values, see above */ };
    constexpr int kGeneratedBiomeCount = 10;
    bool IsGeneratedBiome(Biome b);
}

namespace CoW {
    class WorldGenerationModule {
        // Amendment 3 (DIA_DEBUG)
        const WorldGeneration::WorldHexGrid* GetHexGrid() const;
    };
}
```

Amendment 8 (amended 2026-11-17, DraoiHexWorldHydrology) adds fields to the world export record and bumps `cow.world` to version 2; no new public type is expected beyond the basin table record, whose shape is settled in the plan.

Amendments 4 and 5 extend existing entry points rather than adding public types; their exact shapes are settled in the plan, because both must preserve the built name-only surface unchanged.

## Binding Decisions

| ID | Decision | How it applies |
|----|----------|----------------|
| PD-001 | StringCRC for ids | `BiomeId` keeps returning `StringCRC`; the enum is the storage form, strings are the JSON form |
| AD-001 | Sign-off for engine edits | **None needed.** Every change is CoW code under `Cluiche/CoW/` |
| AD-003 | GDD owns design intent | The three succession biome ids are DraoiHexWorldEcologySuccession's existing GDD content; this feature only makes them representable. No new design, nothing owed to the DesignDocs owner |
| SD-S1-010 | World hand-off contract | Unchanged. Amendments 4 and 5 add seams beside the hand-off, never replace it |

## Dependencies

**Requires:** nothing unbuilt. World Generation, DiaCellLayers, DiaValueSchema and `SimQueryHostModule` are all built.

**Required by:**
- **DraoiHexWorldWeather Feature 1** and **DraoiHexWorldEcology Feature 2** — amendment 1 only.
- **DraoiHexWorldWeather Feature 5** and **DraoiHexWorldEcology Feature 9** — amendment 3.
- **DraoiHexWorldAssetBundle Features 3, 4 and 6** — amendments 4, 5 and 6.
- **HexWorldEditor Feature 4**, **FullWorldTestbed Author mode** — amendment 5.
- **DraoiHexWorldEcologySuccession** — amendment 1 (`ApplyBiomeTransition` needs the three values to exist).
- **HexWorldInspector Feature 10** — amendment 7.
- **DraoiHexWorldHydrology** (Draft; GDD locked 2026-11-17, CHANGE-048) — amendment 8. DraoiHexWorldHydrology cannot be built for imported worlds without it, and fixed sites could be drowned by growing lakes without the placement rule.

## Test Strategy

- **Biome:** ACs 1–9 as unit tests, plus the generation-wide invariant (AC 8) across four presets × three seeds at Small, and a golden re-run to prove AC 9.
- **Leak:** a fake registrar whose Nth registration fails, asserting zero names remain (AC 10); a stage re-entry test (AC 11) — the pattern the CellLayers E2E flakes live in.
- **Grid:** two registrants on one grid (AC 15); a regenerate at a different size (AC 14); a Release compile check (AC 16).
- **Paths:** round-trip export/import to a temp directory outside `out_worlds_dir` (ACs 17–18); the name-only surface regression (AC 19); a traversal attempt (AC 20).
- **Validate:** file form against a known-good and a known-bad baked world (ACs 21, 24); the no-arg regression (AC 22); the relative-path reply (AC 23).
- **Close-out:** gap audit and edge-case pass; scoped `--filter` while iterating; one full `--shards 2` run at the end. No mutation checks.

Scoped filter for iteration: `*Biome*:*WorldGen*:*Terrain*`.

## Resolved Design Decisions

1. **One biome list, not two types** (user decision 2026-11-13). A second `RuntimeBiome` (13) beside `Biome` (10) was proposed and rejected: it would have given compile-time proof that classification cannot emit a succession biome, but at the cost of two palettes, two name tables and a mapping call at every system boundary — and `IBiomeSeasonalBaseline` would have had to take the wider type anyway, since DraoiHexWorldWeather declares it and DraoiHexWorldEcology implements it. Cohesion won; AC 8 is the replacement for the lost type safety.
2. **Append, never renumber.** Keeps existing `biomeIndex` values, `.wld.json` names and the committed goldens valid, and leaves `BiomeClassify` untouched.
3. **Zone validity and adjacency remain classification predicates** and return `false` for the three new values, rather than being given invented rules. Succession is not classification.
4. **The name-only file surface is preserved.** Amendments 4 and 5 add seams; they do not migrate the built commands, because three specs and a shipped test suite depend on the current behaviour.
5. **The DraoiHexWorldAssetBundle participant is marked, not built.** Its consumer does not exist yet, and building an interface with no consumer invites exactly the drift this feature is cleaning up.

## Open Design Questions

1. ~~**Does World Generation's system spec stay `Done`?**~~ **Resolved 2026-11-13 (approved):** World Generation keeps `Done`, because its original scope genuinely is complete and this new scope is held in a child feature rather than reopening the system. World Generation's Status carries an "Outstanding after close" paragraph naming this spec, and the World assets participant section carries a NOT BUILT banner, so nothing reads as implemented that is not.
2. ~~**Should amendments 4 and 5 be deferred into DraoiHexWorldAssetBundle's plan instead?**~~ **Resolved 2026-11-16 (user): yes, moved into DraoiHexWorldAssetBundle Feature 6.** They have no consumer until DraoiHexWorldAssetBundle is built, and consolidating them here was justified by "one build, one test run". If DraoiHexWorldAssetBundle slips a long way, they are speculative work in World Generation's tree. The alternative is shipping amendments 1–3 now and moving 4–5 into DraoiHexWorldAssetBundle Feature 6. Amendment 1 is urgent either way.
4. ~~**Version 1 files after the bump.**~~ **Resolved 2026-11-17 (user):** version 1 files import with a lake-only basin table, bed elevation equal to the surface, `basinsFromLakesOnly = true` and a Warning (Amendment 8, AC 37). Refusing them was rejected.
3. **Does the `biomeIndex` palette need designed colours?** AC 6 requires 13 distinct colours. The three succession biomes are visually meaningful — burned, scrubbed, desertified — so the palette may want deliberate hues rather than the next three from the categorical list. Cheap to change later; worth asking whoever owns the layer palettes.

## Status

**Status:** `Approved` (2026-11-13). **Amended 2026-11-17 (DraoiHexWorldHydrology):** amendment 8 added, `Proposed`. **Aligned to locked GDD 2026-11-17 (CHANGE-048):** amendment 8 gains the fixed-site placement rule (AC 38) and the note that World Generation writes all basins while DraoiHexWorldHydrology filters. No conflict on version 1 import: the GDD (CHANGE-048 note, World Generation decision 11, DraoiHexWorldHydrology EC-15) now matches the user's accept-in-lakes-only-mode decision (AC 37).

**Status (original):** `Approved` (2026-11-13). Found by the DraoiHexWorldWeather dependency audit and the DraoiHexWorldAssetBundle audit, both the same day, after World Generation closed `Done`. No plan yet — create `consumer-amendments.plan.md` when implementation starts.

**Update 2026-11-16:** amendments 1–3 are built (plan rows 1–9 Done). Amendments 4 and 5 moved to DraoiHexWorldAssetBundle Feature 6, and AC 26 (the two `GetWorldContentHash` open items) is met there. Amendment 6 was applied 2026-11-13. This feature is complete for World Generation's purposes; ACs 17–24 are tracked in DraoiHexWorldAssetBundle.

**Update 2026-11-16 (later):** amendment 7 (latitude band grouping layer) added for HexWorldInspector Feature 10. Not built; it needs a plan row before implementation.

**Blocking (historical):** DraoiHexWorldWeather Feature 1 and DraoiHexWorldEcology Feature 2 (amendment 1 only). Amendments 2 and 3 are independent; 4, 5 and 6 are DraoiHexWorldAssetBundle gated.
