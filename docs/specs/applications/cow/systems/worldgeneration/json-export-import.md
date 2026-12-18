# Feature Spec: JSON Export/Import

> **Strata (2026-11-21, not yet built):** Depth zones are being replaced by data-defined strata per @docs/specs/features/draoi/generic-strata.md (Approved; 7 tasks; lands before the Draoi extraction). Renames: `DepthZone` -> `StratumIndex`, `kNoZone` -> `kNoStratum`, `Cell::depthZone` -> `Cell::stratum`, `TerrainDepthZones` -> `TerrainStrata`, `zones.json` -> `strata.json`. CoW's three strata are the ordered set `depth` and keep the names FirstShores, WildReaches, AncientInteriors. World JSON key `depth_zone` becomes `stratum` (names resolve against the `StratumTable`); the schema and import refusal path follow.

**Parent:** @docs/specs/applications/cow/systems/worldgeneration/worldgenerationpipeline.md
> **Amended 2026-10-18 (Feature 9 re-scope, @regions-and-sites.md): schema v1 stores `regions` and `sites.<kind>` generically (cell, region, variant, flags). Unknown kinds round-trip unchanged. The fixed hearth/nexus/throne/start arrays are replaced by this. Full text updated when this feature is built.*

**Gameplay Domains:** simulation

## Summary

JSON Export/Import enables designers to freeze a procedurally-generated world into an editable text file, hand-edit problematic placements in any text editor, and re-import the result as an exact authored world (not a re-roll). The export format is human-readable JSON capturing full world structure (grid with biomes/terrain/regions per cell, all site arrays), and the round-trip guarantee ensures `Import(Export(world)) == world` byte-for-byte.

This feature resolves GDD decision 4's "you can't hand-edit a seed" limitation — export captures placement outcomes, not generation parameters.

## Problem

Without export/import:
- **Unlucky placement locked in** — If retry mechanism succeeds but produces a world with one badly-placed Hearth Site (e.g., too close to a rival), designers cannot fix it without regenerating from scratch (loses the rest of the good placement)
- **Binary-only iteration** — Without human-readable format, designers cannot inspect world structure outside the game or hand-author test worlds for downstream testbeds (S-2/EcologyTestbed/S-4)
- **No authored baselines** — Cannot create canonical test worlds (e.g., "symmetric world for balance testing", "minimal world for regression testing") that survive code changes to Feature 1's algorithm

With export/import:
- **Surgical edits** — Generate world → export → tweak one Hearth position in JSON → re-import, keeping the rest unchanged
- **Authored test cases** — Hand-write or export worlds for S-2/EcologyTestbed regression tests (e.g., "ecology baseline", "pathfinding stress test")
- **Version control friendly** — JSON diffs show what changed between authored worlds, unlike binary formats

## Goals

1. **Human-readable JSON format** — Designers can open `.wld.json` in any text editor, read biome names / site positions, and edit values without custom tooling
2. **Full structure capture** — Export includes all fields of `WorldStructure` (dimensions, cells array with biome/terrain/region per cell, all site arrays with positions/types)
3. **Round-trip guarantee** — `Import(Export(world)) == world` byte-for-byte identical (not "similar", not "regenerated from same seed")
4. **Validation on import** — Import fails gracefully if JSON is malformed, missing required fields, or violates structural invariants (e.g., cell count != dimensions.width * dimensions.height)
5. **Versioned schema** — JSON includes schema version tag so future format changes can migrate old files (same pattern as E1 save/load versioning)
6. **Fast export/import** — Completes within seconds for the World Generation world (Small 66×42 = 2,772 cells); does not block iteration workflow

## Non-Goals

1. **Binary format** — JSON only (human-readable trumps file size / performance for World Generation's authoring use case); if S-2/EcologyTestbed need faster loading, add binary format later
2. **Compression** — Uncompressed JSON (compression makes hand-editing harder); if file sizes become unwieldy, add gzip wrapper later
3. **Partial export** — Full world only (cannot export "just Hearth Sites" or "just biomes"); if needed for large worlds, add later
4. **Schema migration tool** — Version tag present but migration code deferred until schema actually changes (World Generation ships with v1 only)
5. **Export of live session state** — This exports world structure only (Feature 1's output); E1 (save/load) exports live ecology/dragon/clan state (not this feature's job)

## Architecture

### JSON Schema (v1)

> **Version 3 (World Generation amendment 8, built).** The file is now `cow.world` **version 3**: `world` also carries `bed_elevation` and `basin_table` (see "Version 3: bed elevation and basin table" below). The JSON block below still shows the older layout for the rest of the document. Version 3 files are written; version 2 files still import (lake-only basins, one Warning); version 1 files are rejected.

> **Amended 2026-10-19 (product review):** schema updated to match actual enums (Biome, TerrainType, RegionId), add missing terrain fields (`depthZone`, `landmass`, `terrainFlags`, `downstream`, `mainLandmass`), replace fixed site arrays with generic `sites` registry per Feature 9, add `provenance` per SD-S1-009, and use `format` + `version` convention (not `schema_version`) to match preset files and DraoiHexWorldAssetBundle envelope. Full text updated when this feature is built.

```json
{
  "format": "cow.world",
  "version": 1,
  "provenance": {
    "seed": 12345678,
    "generator_version": 1,
    "rules_version": 1,
    "preset_id": "continental",
    "params": {
      "landFraction": 0.42,
      "continents": 1,
      "islands": 4,
      "continentIslands": 0.7,
      "peninsulas": 2,
      "coastline": 0.5,
      "mountainousness": 0.55,
      "spineToRing": 0.15,
      "orientationDeg": 30,
      "passes": 2,
      "barrier": 0.6,
      "barrierForm": "Plateau",
      "ruggedness": 0.4,
      "rivers": 0.5,
      "valleyDepth": 0.4,
      "lakes": 4,
      "latitudeNorthDeg": 60,
      "latitudeSouthDeg": 20,
      "temperatureOffset": 0,
      "moistureOffset": 0
    }
  },
  "world": {
    "topology": "hex_flat_odd_q",
    "dimensions": {
      "width": 66,
      "height": 42
    },
    "main_landmass": 1,
    "cells": [
      {
        "biome": "Biome.TemperateForest",
        "terrain": "Lowland",
        "region": 3,
        "elevation": 0.35,
        "latitude": 0.42,
        "water_source": "None",
        "depth_zone": "FirstShores",
        "landmass": 1,
        "terrain_flags": 1,
        "downstream": 7
      }
      // ... 2772 cells total (width * height); cell [y * width + x]
    ],
    "regions": [
      {
        "id": 1,
        "zone": "FirstShores",
        "landmass": 1,
        "is_island": false,
        "primary_biome": "Biome.GrasslandSteppe",
        "purity": 0.72,
        "cell_count": 234,
        "centre_cell": 1145,
        "neighbours": [2, 3, 5]
      }
      // ... 10-16 mainland regions + one per other landmass
    ],
    "sites": {
      "CoW.Node.Corridor": [
        { "cell": 450, "region": 2, "variant": 0, "flags": 1 }
        // ... 2-4 per barrier
      ],
      "CoW.Node.River": [
        { "cell": 780, "region": 3, "variant": 0, "flags": 0 }
        // ... river mouths + every 7 upstream
      ],
      "CoW.Node.Hunting": [
        { "cell": 920, "region": 5, "variant": 0, "flags": 0 }
        // ... 6-15 per region
      ],
      "CoW.Node.Resource": [
        { "cell": 1200, "region": 7, "variant": 0, "flags": 0 }
      ],
      "<unknown-kind>": [
        { "cell": 1500, "region": 8, "variant": 0, "flags": 0 }
      ]
    }
  }
}
```

**Derived `regions[]` fields (amended 2026-10-20, HexWorldEditor Cell Editor):** `cells` is the truth. On import World Generation **recomputes** each region's `cell_count`, `primary_biome`, `purity`, `centre_cell` and `neighbours` from the cells (and keeps `id`, `zone`, `landmass`, `is_island` as authored where they are not derivable). A mismatch between the file's summary and the recomputed one is logged at Info and the recomputed value wins. This lets the offline cell editor change cells without reimplementing World Generation's region algorithm. The round trip `Import(Export(world)) == world` is unaffected, since an exported world's summaries are already consistent. The content hash (DraoiHexWorldAssetBundle) is taken from the file as saved, not from a re-export.

**Rationale for schema choices (amended 2026-10-19):**
- **String biome/terrain/region names** (not integer IDs): Biomes and terrain types use `StringCRC` ids ("Biome.TemperateForest", "Lowland"); region is `uint8` numeric id. Human-readable; maps to enums at import time
- **Flat cells array** (not 2D nested arrays): Simpler JSON parse; cell `[y * width + x]` mapping explicit in import code
- **Generic `sites` registry** (not fixed arrays): Feature 9 re-scope (amended 2026-10-18). Each kind (`StringCRC` id) is a `{cell, region, variant, flags}` array. Unknown kinds round-trip unchanged so authored worlds survive a build that lacks the kind
- **Provenance** (added 2026-10-19): SD-S1-009 records seed, params, preset, generator and rules versions. Import opens the world **locked**; moving a slider without `unlock: true` refuses
- **`format` + `version`** (amended 2026-10-19): Matches preset convention and DraoiHexWorldAssetBundle envelope, not `schema_version`
- **Terrain fields** (added 2026-10-19): `depth_zone` ("None" / "FirstShores" / "WildReaches" / "AncientInteriors"), `landmass` (uint8), `terrain_flags` (uint8 bitfield), `downstream` (direction 0..5 or 7 = `kNoDirection`), and world-level `main_landmass`
- **`topology`** *(amended 2026-10-14)*: names the cell layout. Only `"hex_flat_odd_q"` (Dia's rectangular `HexPathGrid` layout) is valid in v1; import fails on anything else
- **`elevation`, `latitude`, `water_source`** *(amended 2026-10-14)*: DraoiHexWorldWeather's terrain inputs. `elevation` and `latitude` are floats in [0, 1], written with 9 significant digits; `water_source` is `None` / `Ocean` / `Lake` / `River`. Import fails if a float is outside [0, 1] or `water_source` is unknown
- **Biome enum values** (amended 2026-10-19): `Ocean`, `Lake`, `GrasslandSteppe`, `TemperateForest`, `WetlandDelta`, `DesertBasin`, `AlpineMountain`, `TundraBoreal`, `Rainforest`, `VolcanicAshland` (Feature 8)
- **TerrainType enum values** (amended 2026-10-19): `DeepWater`, `ShallowWater`, `Lake`, `River`, `Lowland`, `Hills`, `Highland`, `Mountain`, `Peak`, `Cliff`, `Pass`, `Volcano` (Feature 1)

### Version 3: bed elevation and basin table

Two members are added to `world` (both required in a version 3 file):

```json
"bed_elevation": [0.0, 0.31, 0.2, ...],
"basin_table": {
  "from_lakes_only": false,
  "basins": [
    { "cells": [1026, 1027, 1092], "spill_height": 0.32359, "spill_cell": 1427 }
  ]
}
```

- `bed_elevation`: one number per cell, parallel to `cells`, each in [0, 1]. It is the raw ground height under lakes; it equals the cell's surface `elevation` everywhere except lake cells (where surface >= bed). Count must equal the cell count.
- `basin_table.from_lakes_only`: `true` when the table was rebuilt from lakes alone (no generator data), `false` for a generated world, which carries every Stage 5 depression, tiny ones included.
- `basin_table.basins`: ordered by smallest cell index. Each basin has `cells` (cell indices, ascending, no duplicates, at least one), `spill_height` (finite number, the epsilon-free fill level) and `spill_cell` (the pour-point cell, or `-1` when the basin has none).
- Unknown members of `basin_table` and of a basin object are kept out with a Warning, as elsewhere in the file.

**Validation rules (import fails, nothing is adopted):** `bed_elevation` or `basin_table` missing, wrong type or wrong cell count; a bed value that is not a finite number in [0, 1]; a basin cell outside the grid, repeated or not ascending; an empty `cells` list; a non-finite `spill_height`; `spill_cell` outside `-1..cellCount-1`; and a **spill cell that lies inside its own basin** (the pour point is always outside it). Errors name the JSON path, for example `world.basin_table.basins[3].spill_cell`.

**Round trip.** Export then import is exact: `bedElevation`, `basins` and `basinsFromLakesOnly` of the imported world equal the exported world's, and a `world_file` hand-off gives the same data as a session import and as a freshly generated world of the same seed and preset.

**Older files.**
- Version 2 (no bed, no table) still imports. Bed is set equal to the surface, the table is rebuilt from the world's lakes only (`BuildLakeOnlyBasins`: one basin per connected component of Lake cells, ordered by lowest cell index, `spill_height` = the lake surface, `spill_cell` = the outflow cell outside the lake or `-1`), `from_lakes_only` is true, and the import reports exactly one Warning: `world file "<name>" predates basin data (cow.world version 2); basins are lakes-only`.
- Version 1 files are rejected (`Unsupported cow.world version: 1`); the depth-zone layout was a hard cutover.
- Any other version (for example 4) is rejected with `Unsupported cow.world version: N`.

### Export Implementation

```cpp
Result<void> ExportWorld(const WorldStructure& world, const std::string& filePath) {
    Json::Value root;
    root["format"] = "cow.world";
    root["version"] = 1;
    
    Json::Value worldJson;
    worldJson["topology"] = "hex_flat_odd_q";
    worldJson["dimensions"]["width"] = world.dimensions.width;
    worldJson["dimensions"]["height"] = world.dimensions.height;
    
    // Serialize cells array
    for (const auto& cell : world.cells) {
        Json::Value cellJson;
        cellJson["biome"] = BiomeToString(cell.biome);        // StringCRC → string
        cellJson["terrain"] = TerrainToString(cell.terrain);
        cellJson["region"] = RegionToString(cell.region);
        cellJson["elevation"] = cell.elevation;           // written with 9 significant digits
        cellJson["latitude"] = cell.latitude;
        cellJson["water_source"] = WaterSourceToString(cell.waterSource);
        worldJson["cells"].append(cellJson);
    }
    
    // Serialize site arrays (hearths, nexuses, thrones, dynasty_starts)
    // ... similar pattern: append to JSON arrays
    
    root["world"] = worldJson;
    
    // Write to file
    std::ofstream file(filePath);
    if (!file.is_open()) {
        return Result<void>::Failure("Cannot open file for writing: " + filePath);
    }
    file << root.toStyledString();  // jsoncpp pretty-print (human-readable)
    file.close();
    
    DIA_LOG_INFO("WLD", "Exported world to %s", filePath.c_str());
    return Result<void>::Success();
}
```

**String conversion helpers:**

```cpp
std::string BiomeToString(Biome biome) {
    // Map StringCRC back to string (requires biome name registry or reverse lookup table)
    // Placeholder: hardcoded switch/map for Phase 2 biome enum
}

Biome BiomeFromString(const std::string& str) {
    // Map string to StringCRC (compile-time or runtime hash)
    return Biome{Dia::Core::StringCRC::Hash(str.c_str())};
}
```

### Import Implementation

```cpp
Result<WorldStructure> ImportWorld(const std::string& filePath) {
    // Read file
    std::ifstream file(filePath);
    if (!file.is_open()) {
        return Result<WorldStructure>::Failure("Cannot open file for reading: " + filePath);
    }
    
    Json::Value root;
    Json::CharReaderBuilder builder;
    std::string errors;
    if (!Json::parseFromStream(builder, file, &root, &errors)) {
        return Result<WorldStructure>::Failure("JSON parse error: " + errors);
    }
    
    // Validate format + version (DraoiHexWorldAssetBundle convention, amended 2026-10-19)
    std::string format = root["format"].asString();
    int version = root["version"].asInt();
    if (format != "cow.world" || version != 1) {
        return Result<WorldStructure>::Failure("Unsupported format/version: " + format + " v" + std::to_string(version));
    }
    
    // Deserialize world structure
    WorldStructure world;
    const Json::Value& worldJson = root["world"];
    
    world.dimensions.width = worldJson["dimensions"]["width"].asUInt();
    world.dimensions.height = worldJson["dimensions"]["height"].asUInt();
    
    // Validate cell count
    const Json::Value& cellsJson = worldJson["cells"];
    if (cellsJson.size() != world.dimensions.width * world.dimensions.height) {
        return Result<WorldStructure>::Failure("Cell count mismatch: expected " + std::to_string(world.dimensions.width * world.dimensions.height) + ", got " + std::to_string(cellsJson.size()));
    }
    
    // Deserialize cells
    for (const auto& cellJson : cellsJson) {
        Cell cell;
        cell.biome = BiomeFromString(cellJson["biome"].asString());
        cell.terrain = TerrainFromString(cellJson["terrain"].asString());
        cell.region = RegionFromString(cellJson["region"].asString());
        cell.elevation = cellJson["elevation"].asFloat();       // validated into [0, 1]
        cell.latitude = cellJson["latitude"].asFloat();         // validated into [0, 1]
        cell.waterSource = WaterSourceFromString(cellJson["water_source"].asString());
        world.cells.push_back(cell);
    }
    
    // Deserialize site arrays (hearths, nexuses, thrones, dynasty_starts)
    // ... similar pattern: loop over JSON arrays, construct C++ structs
    
    DIA_LOG_INFO("WLD", "Imported world from %s", filePath.c_str());
    return Result<WorldStructure>::Success(world);
}
```

**Validation on import:** Check `topology`, dimensions, cell count, per-cell `elevation`/`latitude` in [0, 1] and known `water_source`, every site position in bounds, throne count == 6, at least one PLAYER dynasty start. A world with no water cell imports with a warning, not an error (DraoiHexWorldWeather refuses to run on it, and authored test worlds may be waterless). Fail gracefully if violations found (don't return half-constructed world).

### Round-Trip Guarantee

**Test implementation:** `world1` → Export → Import → `world2`, then compare every field of `world1` and `world2`:

```cpp
bool WorldStructure::operator==(const WorldStructure& other) const {
    if (dimensions != other.dimensions) return false;
    if (cells.size() != other.cells.size()) return false;
    for (size_t i = 0; i < cells.size(); ++i) {
        if (cells[i] != other.cells[i]) return false;  // Cell::operator== checks biome/terrain/region
    }
    // ... compare hearths, nexuses, thrones, dynasty_starts arrays
    return true;
}
```

**No tolerance for floating-point drift:** Grid positions are integers (no rounding issues). StringCRC comparisons are exact (no hash collisions for Phase 2's small enum set).

## Public Interfaces

> *Amended 2026-10-15 (World Generation plan task 1):* event structs on the bus are trivially copyable, so they carry fixed `char filePath[260]` buffers, not `std::string` (the bus recorder asserts this, `DiaMessageBus/Bus.h:461`). The API functions below may still take paths as parameters.

### APIs

```cpp
// WorldGenerationModule.h (CoW/World/WorldGen/)
namespace CoW::WorldGeneration {

class WorldGenerationModule : public Dia::Core::IModule {
public:
    // Export world to JSON file at specified path
    // Overwrites existing file if present
    Dia::Core::Result<void> ExportWorld(const WorldStructure& world, const std::string& filePath);
    
    // Import world from JSON file; validates structure on load
    // Returns: success (with WorldStructure), or failure (malformed JSON, validation error)
    Dia::Core::Result<WorldStructure> ImportWorld(const std::string& filePath);
    
    // ... other Feature 3/5/6 APIs (GenerateWorld, GetProgress, Cancel)
};

} // namespace CoW::WorldGeneration
```

**Default file paths:** Export defaults to `Cluiche/out/CoW/worlds/<seed>.wld.json` (PD-009 compliance); Feature 6 (Debug Host Integration) can override path via UI.

### Events

```cpp
// Published on successful export (optional, for CoWTestbedHost debug host feedback)
struct WorldExportComplete {
    char filePath[260];   // Fixed buffer: bus messages must be trivially copyable
};

// Published on successful import (optional, for CoWTestbedHost debug host feedback).
// A small notification: the world is read via WorldGenerationModule::GetCurrentWorld() (amended 2026-10-14).
struct WorldImportComplete {
    char filePath[260];   // Fixed buffer: bus messages must be trivially copyable
    uint32_t worldRevision;
};
```

**Rationale:** Events enable CoWTestbedHost debug host to display feedback ("Exported to C:/.../.wld.json"). Optional — can log instead if events not needed for World Generation MVP.

## Dependencies

### Upstream Dependencies

| System/Feature | Why needed | Status |
|----------------|-----------|---------|
| **Feature 1 (Terrain Generator, @terrain-generator.md)** | Produces `WorldStructure` to export | Draft (re-spec 2026-10-15) |
| **Phase 2 data design** | Biome/TerrainType/Region/ApotheosisType enum names (for string serialization) | GDD in-progress (names TBD — placeholder uses arbitrary names until Phase 2 finalizes) |

### Dia Engine Dependencies

- **DiaCore** (file I/O: `std::ifstream`/`std::ofstream`, containers: `DynamicArrayC`)
- **jsoncpp** (`Json::Value`, `Json::CharReaderBuilder`, `Json::StyledWriter`) — already in `External/jsoncpp-master`, used by Dia's JSON integration
- **PD-009 compliance:** Default export path under `Cluiche/out/CoW/`

## Acceptance Criteria

### AC1 — Export Produces Valid JSON
Generate world, export to file. Open file in text editor. **Pass:** Valid JSON (no syntax errors), human-readable biome/terrain/region/site names (not integer IDs or hex dumps), pretty-printed (indented, not minified one-liner).

### AC2 — Round-Trip Guarantee (Exact Match)
Generate world, export to file, import from file, compare imported world to original. **Pass:** `imported == original` byte-for-byte (every cell, every site, every field). Test on ≥5 random worlds.

### AC3 — Import Validation (Malformed JSON)
Hand-edit exported JSON to introduce errors: (a) missing "biome" field in cell, (b) cell count != dimensions, (c) throne count != 6, (d) invalid schema version. Attempt import. **Pass:** Import returns Failure with clear error message, does not crash or return half-constructed world.

### AC4 — Hand-Edit and Re-Import
Export world, hand-edit JSON to move one Hearth Site position (change x/y coordinates), re-import. **Pass:** Imported world reflects edited position (Hearth at new location), all other data unchanged. Proves hand-editing workflow.

### AC5 — Schema Version Enforcement
Export world (schema v3). Hand-edit JSON to change `"version": 4`. Attempt import. **Pass:** Import returns Failure ("Unsupported cow.world version: 4", DraoiHexWorldAssetBundle version rule). Version 2 imports with one lake-only Warning; version 1 is rejected. Proves version gating works for future migration.

### AC6 — Export/Import Speed
Export and import a Small world (66×42 = 2,772 cells, amended 2026-10-15), ~20 sites total. Measure time for each operation. **Target: <3 seconds per operation** (does not block iteration workflow; designers can export/hand-edit/re-import within ~10 seconds total).

### AC8 — Terrain Fields and Topology *(added 2026-10-14)*
Round-trip a world containing non-trivial `elevation`/`latitude` values (including 0, 1, and values like 0.1 that are not exact in binary) and all four `water_source` values. **Pass:** every float and enum compares equal after import. Edit `"topology"` to `"square"`, set one `elevation` to 1.5, and set one `water_source` to `"Swamp"`, in turn. **Pass:** each import fails with a message naming the field. Edit a site position outside the grid. **Pass:** import fails.

### AC7 — Default Export Path (PD-009 Compliance)
Export world without specifying file path (use default). **Pass:** File written to `Cluiche/out/CoW/worlds/<seed>.wld.json` (or `Cluiche/out/CoW/worlds/world_<timestamp>.wld.json` if seed not available). Proves PD-009 compliance (all non-binary output under `out/<AppName>/`).

## Inherited Binding Decisions

### From Platform (Cluiche)

| ID | Decision | How it applies |
|----|----------|----------------|
| PD-001 | Use StringCRC for all entity/component IDs | Biome/TerrainType/Region/ApotheosisType enums serialized as strings (human-readable names), converted to StringCRC at import time via `BiomeFromString()` helpers |
| PD-004 | No STL containers in public APIs | `WorldStructure` keeps its cells in a private `std::vector` and exposes only pointers and counts (accepted deviation, see the terrain generator spec); export/import internal code can use `std::ifstream`/`std::ofstream` (not public API) |
| PD-009 | All generated non-binary output lives under `Cluiche/out/<AppName>/` | Default export path is `Cluiche/out/CoW/worlds/`; user can override via Feature 6 debug host, but default must comply |

### From Application (CoW)

| ID | Decision | How it applies |
|----|----------|----------------|
| AD-002 | Classify cross-cutting needs | Export/Import is **Feature-local** initially (lives in `WorldGenerationModule`); if other CoW systems need JSON world serialization, promote to **CoW-Shared** utility. Not Dia (too CoW-specific: uses CoW's Hearth/Nexus/world-throne types), not Baseline (no other game needs CoW's world format) |
| AD-003 | GDD owns design intent | GDD defines "export uses JSON, captures full structure not seed-only" (decision 4), round-trip guarantee (§6 Test 3), and hand-editing use case (decision 4). This spec defines JSON schema (v1 format, validation rules, string serialization) |

### From System (WorldGenerationPipeline)

| ID | Decision | How it applies |
|----|----------|----------------|
| N/A | No system-level binding decisions in parent spec | System spec has Open Design Questions but no SD- binding decisions |

## Open Design Questions

| # | Question | Impact | Resolution |
|---|----------|--------|------------|
| 1 | Should export default to `<seed>.wld.json` (deterministic filename) or `world_<timestamp>.wld.json` (avoids overwrite)? | Affects Feature 6 (Debug Host Integration) UX and AC7 test; does not block implementation (can change default easily) | Decide during Feature 6 spec (Debug Host Integration): if designers export multiple worlds per session, timestamp avoids overwrite; if they export once per seed for iteration, seed-based filename is clearer |
| 2 | Should JSON schema include generation metadata (seed, GenParams, retry count) for provenance tracking? | Nice-to-have for authored world documentation ("this world was generated from seed 12345 with Forest weight 0.8"); does not affect round-trip guarantee (metadata not part of `WorldStructure`) | Defer to later (World Generation MVP ships without metadata; add in v2 schema if designers request it) |
| 3 | Should import validate the three hard guarantees (call Feature 2 Reachability Validator)? | Hand-edited worlds might violate guarantees (designer moves Hearth to unreachable spot); import can either fail (strict) or warn (permissive) | Permissive: import succeeds but logs warning ("Imported world may violate guarantees, run validation manually"). Strict validation is Feature 2's job, not import's (designers might intentionally author broken worlds for testing) |

## Status

`Done` — 2026-11-12 (was `Approved` 2026-10-11). Amended 2026-10-14 (DraoiHexWorldWeather, hex world): `topology`, terrain fields, notification-only import event, map sizes. Plan: @json-export-import.plan.md (Done).

**Built (World Generation plan task 16), differences from the text above.** The schema is as the 2026-10-19 amendment shows, plus: `world.region_table {absorbed_cells, fragment_cells, limited_by}` (not derivable from cells); every cell carries all ten fields (all required); `provenance` is optional on import (a missing one warns) but always exported; unknown site kinds with no known name are written as `crc:xxxxxxxx` and read back to the same kind id. The API is `WorldGenSession::ExportWorld/ImportWorld` over pure `ExportWorldText/ImportWorldText` (`WorldJson.h`) and `WorldFiles.h`, not `WorldGenerationModule::ExportWorld(world, path)`; files are addressed by NAME (`[A-Za-z0-9_-]{1,64}`, extension added, no paths) in `Cluiche/out/CoW/worlds` (config `out_worlds_dir`, optional read-only `worlds_dir`), default name = the seed. Commands: `cow.worldgen.export {name?, overwrite?}` and `cow.worldgen.import {name}`. Import is all-or-nothing, opens LOCKED (SD-S1-009): `set`, `set_size`, `preset.load` and `regenerate` return `{success:false, error:"locked", locked:true, needsConfirm:true}` unless the call carries `unlock:true`, which drops the imported edits and regenerates from the recorded recipe. Region summaries (`cell_count`, `primary_biome`, `purity`, `centre_cell`, `neighbours`) are recomputed from the cells on import with the generator's own code (`RecomputeRegionRecords`); a differing file value warns and the recomputed one wins. Import does not run the Reachability Validator (open question 3: permissive). A successful import publishes `WorldGenerationComplete`; the `WorldExportComplete`/`WorldImportComplete` events were not built (replies and log lines carry the same information). Not built because they belong to the dragon layer (2026-10-18 amendment): the throne-count and PLAYER-dynasty-start import checks. AC1-AC8, system Test 3, Biome AC14 and Regions AC11/AC14 are covered by tests; AC6 measured at Small: export 14.6 ms, import 187 ms (Debug).

---

## Implementation Notes

When implementation begins (after approval), create a plan file `json-export-import.plan.md` alongside this spec. The plan must include an **Implementation Patterns** section documenting:

- JSON schema v1 full definition (all fields, types, required vs. optional)
- String conversion helpers (BiomeToString/FromString, etc.) — hardcoded maps or registry lookup?
- Validation rules on import (which invariants checked, error messages per failure type)
- Default file path logic (seed-based vs. timestamp-based filename, directory creation if missing)
- Round-trip test implementation (`WorldStructure::operator==`, field-by-field comparison)

These patterns are validated against actual implementation before tasks are marked Done.
