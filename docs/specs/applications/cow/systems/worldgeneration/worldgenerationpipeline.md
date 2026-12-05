# System Spec: WorldGenerationPipeline

> **Strata (2026-11-21, not yet built):** Depth zones are being replaced by data-defined strata per @docs/specs/features/draoi/generic-strata.md (Approved; 7 tasks; lands before the Draoi extraction). Renames: `DepthZone` -> `StratumIndex`, `kNoZone` -> `kNoStratum`, `Cell::depthZone` -> `Cell::stratum`, `TerrainDepthZones` -> `TerrainStrata`, `zones.json` -> `strata.json`. CoW's three strata are the ordered set `depth` and keep the names FirstShores, WildReaches, AncientInteriors. `Cell::depthZone` becomes `Cell::stratum`; strata count and bands are data and regions are grown inside strata.

**Parent:** @docs/specs/applications/cow/cow.md  
**Amended 2026-12-04 (tool tiers, PD-015):** the in-game panel stays a testbed debug tool with ephemeral changes; preset save, bake and world-file export/import move to CluicheEditor HexWorldEditor; the "Bundle terrain" picker moves to launch (PD-015 live-only cards). Audit (amended 2026-12-04, audit): the World Generation card (testbed only) keeps terrain sliders with live preview, seed + Regenerate and Validate (live feedback while shaping, not a verdict); stage timings go to the `health` section; colour-by and the cell inspector go to `viewer`; size and preset load go to launch. Shared sections (`world`, `clock`, `health`, `viewer`) are registered once by the CoWTestbedHost host and cards declare `uses`; see CoWTestbedHost multi-panel-layout-v2.html.  
**Mockup (PD-015):** [worldgeneration-editor-mockup-v3.html](worldgeneration-editor-mockup-v3.html) shows the panel as a debug tool with save, export and import removed; its header lists the built-code removals. Awaiting user sign-off; v2 stays the record of the built panel.  
**Testbed:** required  
**Design source:** `Output Docs/GDD/10_PrototypeStrategy/S1_WorldGeneration.md` (DesignDocs repo)

**Gameplay Domains:** simulation

## Summary

WorldGenerationPipeline (WLD) is CoW's world data generation system. It produces a seeded, deterministic world structure — grid (terrain/biome/region per cell), a region table, and a **generic site set** — and validates the guarantees registered against it. *(Re-scoped 2026-10-18: World Generation builds terrain, biomes, regions and the geography nodes (corridors, rivers, Hunting Grounds, Resource Deposits), plus a site hook for the dragon layer only; Hearth Sites, Nexus Nodes, world-throne sites, dynasty starts and their three hard placement guarantees — Hearth↔Nexus reachability, dynasty minimum spacing, world-throne reachability — are the dragon layer's, registered through the hook. See @regions-and-sites.md.)* WLD is a **data pipeline only**: it generates static world structure, not live simulation state (no DraoiHexWorldEcology tick state, no dragon/clan/dynasty runtime state).

The system supports **runtime generation** with debug-adjustable parameters (seed, terrain and climate sliders, placement tuning), **export to human-readable JSON** for hand-editing, **import from JSON** for loading authored worlds, **retry mechanism** with sub-seeds when placement guarantees fail, and **timeout/failure handling** that routes through CoW's Cancel path (GDD decision 5).

WorldGenerationPipeline enables CoW's testbed iteration workflow: generate → inspect → tweak parameters → regenerate, all from CoWTestbedHost's debug host without leaving the game (GDD decision 3). It resolves **PARK-P6-001** (worldgen timeout/failure behavior).

## Problem

CoW requires worlds that are:
- **Structurally correct** — every registered guarantee must hold. World Generation enforces the region layout; the dragon layer adds the three GDD placement guarantees (Hearth↔Nexus reachability, dynasty minimum spacing, world-throne existence/reachability) or the world is unplayable for dragons
- **Deterministic** — same seed always produces byte-for-byte identical output, including retry sequences
- **Authorable** — designers must be able to export a procedural world, hand-edit problematic placements in a text editor, and re-import the result
- **Tunable** — designers need fast iteration (generate → inspect → tweak → regenerate under 5 seconds) without switching to a separate tool
- **Validated** — reachability checks use injected navigation profiles (B2's body-plan rules plug in later), not naive graph connectivity
- **Failure-safe** — unlucky seeds or unsatisfiable parameters must not hang forever or silently return broken worlds

Without this system, every downstream testbed (S-2/EcologyTestbed ecology, S-4 dragons, S-5+ lineage/clans) would be blocked on placeholder worlds, and tuning world generation quality would require manual binary editing or separate standalone tools.

## Goals

1. **Seeded deterministic generation** — Same outer seed → same retry sequence → same world output, byte-for-byte identical across runs
2. **Registered guarantees enforced** — Retry mechanism ensures every successfully-generated world satisfies every registered guarantee. World Generation registers `WorldLayoutGuarantee`. The dragon layer registers the GDD's three: (a) every Hearth Site reachable from at least one Nexus Node, (b) dynasty starting positions respect minimum spacing, (c) all six world-throne sites exist (one per Apotheosis type) and are reachable from Ancient Interiors
3. **Export/import round-trip** — Export world to JSON, hand-edit, re-import as exact match (not a re-roll)
4. **Debug-adjustable parameters** — Seed, terrain and climate sliders, placement tuning exposed via CoWTestbedHost's debug host (no app restart needed)
5. **Timeout and failure handling** — Hard timeout prevents infinite hangs; unsatisfiable seeds route through Cancel's discard-and-return path with distinguishing assert/message
6. **Fast iteration** — Regeneration (seed or parameter change) completes under 5 seconds (GDD §7 metric)
7. **Debug-grade visualization that explains the data** — A `WorldGenDebugDomain` (`IDebugDomain`) shows every per-cell field (colour-by Biome, Terrain, Region, Elevation, Latitude, Water Source), a click-to-inspect cell inspector, the regions and every registered site kind, and why each guarantee passed or failed (proof paths, violations, per-attempt retry history). Not StrategicMapTestbed's real tile art *(amended 2026-10-15)*

## Non-Goals

1. ~~**Real/tuned generation algorithm**~~ — *Superseded 2026-10-15 (SD-S1-003):* World Generation no longer uses a near-random placeholder. It builds a rule-based world per GDD `GeographyAndRegions.md`. Still a non-goal: final art-quality tuning, which comes from playtesting
2. **DraoiHexWorldEcology state** — WLD produces world structure (grid, sites, regions); DraoiHexWorldEcology (ecology tick pipeline) and DraoiHexWorldEcologySuccession (succession) initialize runtime state on top of that structure
3. **Live simulation** — No ticking, no dragons, no clans; those are S-2/EcologyTestbed/S-4's responsibility
4. **Standalone WorldDesign editor** — World Generation uses CoWTestbedHost's in-game debug host for iteration (ephemeral, no saving). *(Amended 2026-12-04, PD-015: terrain authoring, preset save and bake belong to CluicheEditor HexWorldEditor, not to World Generation.)*
5. **StrategicMapTestbed visual polish** — Debug-grade rendering only (colored tiles + site markers); StrategicMapTestbed owns real tile art and camera controls
6. **Network synchronization** — CoW is single-player; no lockstep worldgen across clients

## Architecture

### Output Contract

WorldGenerationPipeline produces:

```cpp
struct WorldStructure {
    GridDimensions dimensions;       // width × height in cells (hex grid, see Hex Grid below)
    std::vector<Cell> cells;         // terrain (Feature 1), biome (Feature 8), region (Feature 9) per cell
    RegionTable regions;             // 10-16 mainland regions + one per other landmass (Feature 9)
    SiteSet sites;                   // generic, per registered kind; empty in World Generation until a layer registers kinds (Feature 9 hook).
                                     // Dragon layer kinds: Hearth, Nexus, Throne (x6), DynastyStart (replaces the old fixed lists)
    WorldProvenance provenance;      // seed, WorldShapeParams, preset, generator + rules versions (SD-S1-009)
    uint8_t mainLandmass;            // landmass id holding the Ancient Interiors
};

// Amended 2026-10-15: terrain fields per Feature 1 (terrain-generator.md), which defines the enums.
struct Cell {
    // Terrain (Feature 1)
    float elevation;         // [0, 1]; ocean 0, land >= kCoastElev, lake = surface; read by DraoiHexWorldWeather (orographic lift)
    float latitude;          // [0, 1]; 0 = equator, 1 = pole; read by DraoiHexWorldWeather (solar heating)
    WaterSource waterSource; // None / Ocean / Lake / River; read by DraoiHexWorldWeather (evaporation source)
    TerrainType terrain;     // DeepWater .. Volcano, derived from elevation + slope + water; navigation table key
    DepthZone depthZone;     // None (ocean) / FirstShores / WildReaches / AncientInteriors
    uint8_t landmass;        // 0 = ocean; 1.. per connected landmass
    uint8_t terrainFlags;    // Coast, Ridge, Barrier, Pass, Volcanic, RiverCrossesBarrier
    uint8_t downstream;      // river cells: direction 0..5 to the next cell; kNoDirection otherwise
    // Biomes (Feature 8)
    Biome biome;  // enum (amended 2026-11-10: StringCRC is not trivially copyable); BiomeId(b) gives the StringCRC. GDD's 8 biomes + Ocean/Lake (SD-S1-005)
    // Regions (Feature 9)
    RegionId region;         // 10-16 regions grown inside depth zones
};
```

**No ecology state** (DraoiHexWorldEcology's species populations, resource levels), **no dragon/clan/dynasty state** (B6/C1/C2 runtime) — structure only. Ancient Interiors is a `depthZone`, not a region (amended 2026-10-15). `elevation`, `latitude` and `waterSource` are static terrain, not simulation state: DraoiHexWorldWeather reads them and never writes them.

### Hex Grid

*Amended 2026-10-14 (DraoiHexWorldWeather).* The world is a **hex grid**, stored as a rectangle of `width × height` cells.

- **Layout:** **flat-top** hexes, **odd-q offset** (odd columns shifted half a cell down). Row index grows downward (south). `GridCoord{x, y}` is the offset coordinate, and the cell index is `y * width + x`, so flat arrays and the JSON cell array keep their shape.
- **Direction order:** 6 directions `d = 0..5`, at on-screen angle `30° + d × 60°` counter-clockwise (a flat-top hex has no east or west neighbour): `0` NE, `1` N, `2` NW, `3` SW, `4` S, `5` SE. This is the order DraoiHexWorldWeather depends on.
- **One hex grid, in Dia (decided 2026-10-14).** The grid and topology are Dia's `Dia::Geometry2D::HexTopology` and `HexPathGrid(width, height)` (rectangular flat-top odd-q layout), specified in @docs/specs/applications/dia/systems/diapathfinding/hex-rectangular-grid.md. World Generation defines no hex graph or topology of its own. Neighbours, `kNoCell`, `Distance`, `DirectionFromAngle`, `DirectionVector` and the cell geometry (`CellCenter`, `CellFromPoint`) all come from there, so World Generation, the reachability search, the renderer and DraoiHexWorldWeather share one definition. The old radius-based `HexPathGrid` could not hold a map (1,261 cells at most); the Dia feature extends the same class rather than adding a second one.
- **Prerequisite:** the Dia feature is `Done` (2026-10-14); World Generation is unblocked on the hex grid.
- **No world wrap.** Edges are hard; `NeighbourAt` returns `kNoCell` past them.

### Map Sizes

*Amended 2026-10-14, re-scoped 2026-10-15, re-scoped 2026-10-19.* The world-sim stack supports and tests three sizes:

| Size | Dims (width × height) | Cells | Role |
|------|----------------------|-------|------|
| Small (default) | 66 × 42 | 2,772 | Dev/testbed default |
| Standard | 80 × 52 | 4,160 | Acceptance target |
| Large | 104 × 64 | 6,656 | Release perf gate for world-sim stack |

**Small is the dev default.** World Generation acceptance tests, performance targets and debug-draw budgets are measured at Small. **Standard and Large are acceptance targets** (amended 2026-10-19): the world-sim stack (World Generation, DraoiHexWorldWeather, DraoiHexWorldEcology) must pass acceptance at Standard and meet the Large perf gate for release. Nothing in the code is size-specific: the generator, validator and renderer take any `dimensions` from 1×1 up to 128×128 (the tested range of the Dia grid).

**Per-size budget scaling (amended 2026-10-19).** Where a spec states only a Small budget, Standard and Large budgets scale by cell count from Small: Standard ≈ ×1.5 (4,160 / 2,772 = 1.501), Large ≈ ×2.4 (6,656 / 2,772 = 2.401), unless stated otherwise.

**Validate a baked world (amended 2026-10-19, HexWorldEditor).** `cow.worldgen.validate <file>` loads a `.wld.json` and runs the guarantee validators (reachability and the rest) without regenerating. It returns pass/fail with the violating cells. HexWorldEditor uses it to clear its "unvalidated edit" flag after hand edits to a baked world.

**Size picker (amended 2026-10-19).** The WorldGenTestbed exposes a size picker through a dedicated `cow.worldgen.set_size` DiaAPI command (args: `Small` | `Standard` | `Large`); changing size regenerates the world. F6 Goal 10 amended: size display becomes a picker.

**Test coverage (amended 2026-10-19).** Determinism and acceptance tests run at all three sizes. Large tests carry a `SLOW_` prefix where the run time is expensive.

### Three Hard Guarantees *(moved to the dragon layer, 2026-10-18)*

These three are the GDD's guarantees on Hearths, Nexus nodes, dynasty starts and world-thrones. World Generation no longer places those sites, so World Generation does not enforce them; the dragon layer registers the sites and these guarantees through the Feature 9 site hook (@regions-and-sites.md). Feature 2 still specifies them. World Generation enforces `WorldLayoutGuarantee`. When registered, they must hold for every successfully-generated world (enforced by retry mechanism):

1. **Hearth↔Nexus reachability:** Every Hearth Site is reachable from at least one Nexus Node via traversable paths under the injected navigation profiles
2. **Dynasty minimum spacing:** Every pair of dynasty starting positions (player + rivals) respects the minimum spacing rule (exact value TBD by placeholder algorithm)
3. **World-throne existence/reachability:** All six world-throne sites exist (one per Apotheosis type) and are each reachable from the Ancient Interiors

**Validation uses injected navigation profiles** (`INavigationProfile` → DiaPathfinding `IPathCostProvider`), not naive graph connectivity — "reachable" means a path exists under at least one profile, per GDD open question #3. World Generation ships a placeholder terrain-table profile; B2 injects one profile per body plan when built. The three guarantees are also injected (`IWorldGuarantee`), so later systems can add guarantees without editing World Generation.

### Retry Mechanism with Sub-Seeds

```
1. Generate world from outer seed
2. Validate three hard guarantees
3. If all satisfied → return world
4. Else: retry with deterministic sub-seed (outer seed + attempt counter)
5. Repeat up to MAX_RETRY_ATTEMPTS
6. If exhausted → Failure path
```

**Deterministic:** Same outer seed always produces same retry sequence and same final outcome (success with specific placement, or fallthrough to Failure).

**Timeout overrides retry:** If total generation time (including all retries) exceeds hard timeout, Failure path triggers immediately.

### Export/Import: JSON for Hand-Editing

**Export format:** Human-readable JSON capturing full world structure (grid, biomes, terrain, sites) — not seed-only, because you can't hand-edit a seed (GDD decision 4).

**Use case:** Designer generates world → exports to `my_world.wld.json` → hand-edits one bad Hearth Site placement in a text editor → re-imports into World Generation or downstream testbeds.

**Round-trip guarantee:** Import(Export(world)) == world, byte-for-byte identical (not similar, not a re-roll).

**Distinct from E1 save/load:** E1 serializes live session state (ecology runtime, dragon positions, clan economies); WLD export freezes a procedural result into an authored asset (same spirit as GDD Phase 12's landmark dragons).

### Timeout and Failure Paths

Both route through **Cancel's existing discard-and-return path** (reuses Phase 6 mechanism, GDD decision 5):

```
Timeout:   total generation time exceeds hard timeout → Cancel + "TIMEOUT" assert/message
Failure:   retries exhausted or actual generation error → Cancel + "FAILURE" assert/message
Manual:    player clicks Cancel button → Cancel + "MANUAL_CANCEL" assert/message
```

**Distinguishing messages ensure** they're never conflated. Timeout wins over retry (prevents infinite hangs on unlucky seeds while preserving determinism).

### Layered Debug Rendering (GDD decision 8)

**Base layer (always on):** Relief hillshade (default; Feature 7 colour modes cycle through Biome, Terrain, Region, Elevation, Latitude, Water Source and Relief)

**Toggleable overlays:**
- Sites (one toggle per registered site kind, e.g. the dragon layer's Hearth/Nexus/world-throne markers; none in World Generation)
- Regions (boundary overlays)

**Rationale:** Prevents visual clutter when debugging one specific concern (e.g., "are Hearth Sites well-distributed?" doesn't need dynasty-start markers). Matches EcologyTestbed's layered emergence visualization pattern (GDD decision 7).

### Data Dependencies

1. **B2's body-plan traversability** — no longer a blocker. Navigability is injected (`INavigationProfile`); World Generation ships a placeholder terrain-table profile and B2 supplies the real profiles later (GDD open question #3).

2. **DraoiHexWorldEcology's species biome-affinity data** — Optional, for design reference toggle. If not externalized, cut the toggle (doesn't block World Generation's core pipeline).

## Public Interfaces

### APIs

```cpp
// WorldGenerationModule API (CoW-Shared)
class WorldGenerationModule : public IModule {
public:
    // Generate world from seed + parameters; blocks until complete or timeout
    // Returns: success (with WorldStructure), or failure (timeout/unsatisfiable)
    Result<WorldStructure> GenerateWorld(uint64_t seed, const GenParams& params);
    
    // Export world to JSON file at specified path
    Result<void> ExportWorld(const WorldStructure& world, const std::string& filePath);
    
    // Import world from JSON file; validates structure on load
    Result<WorldStructure> ImportWorld(const std::string& filePath);
    
    // Query current generation progress (for debug UI progress bar)
    GenerationProgress GetProgress() const;

    // Read access to the current accepted world (generated or imported).
    // nullptr until the first world is accepted. SimPU only: the pointer is valid until the next
    // accepted world, so consumers must not hold it across frames; re-read when GetWorldRevision() changes.
    const WorldStructure* GetCurrentWorld() const;

    // Incremented every time a new world is accepted (WorldGenerationComplete or import).
    uint32_t GetWorldRevision() const;
};

struct GenParams {
    WorldShapeParams shape;                // Terrain sliders (Feature 1) + climate offsets (Feature 8); trivially copyable
    PlacementParams placementParams;       // Regenerate-time site parameters; empty in World Generation, a site kind adds its field when specced (Feature 9)
    uint32_t maxRetryAttempts;             // Bounded retry count (default TBD)
    float timeoutSeconds;                  // Hard timeout (default TBD)
    GridDimensions dimensions;             // Map size; default Small 66 × 42 (see Map Sizes)
};
```

### World assets participant (DraoiHexWorldAssetBundle, amended 2026-10-20, DraoiHexWorldAssetBundle Feature 6)

> **NOT BUILT — DraoiHexWorldAssetBundle Feature 6** (marked 2026-11-13). Nothing in this section exists in code: no `TerrainParticipant`, no `IWorldAssetParticipant`, no `Apply`/`Capture`, no `GetWorldContentHash()`, no `ITerrainBaker`, no `SetWorldValidated`. The contract was agreed on 2026-10-20 but no task was ever added to World Generation's plan, and World Generation closed `Done` on 2026-11-13 with it outstanding — so this reads as implemented and is not. It lands with DraoiHexWorldAssetBundle Feature 6. Two parts additionally conflict with World Generation's **built** API and need amendment before they can be honoured: `ITerrainBaker::Bake(absolutePath)` and `Apply({"baked": path})` require path-based file access, but World Generation's shipped export/import addresses files by **name** only inside `out_worlds_dir`. See @docs/specs/applications/cow/systems/worldgeneration/consumer-amendments.md amendments 4 and 6.

`WorldGenerationModule` owns a `TerrainParticipant` (kind `terrain`) that DraoiHexWorldAssetBundle's loader uses; the module does not inherit the interface (@docs/specs/applications/cow/systems/draoihexworldassetbundle/consumer-adoption.md).

- **`Apply(spec)`:** `{ "baked": path }` imports the file (it opens **locked**, SD-S1-009); `{ "preset", "seed", "size" }` loads the preset's `WorldShapeParams`, sets the dimensions from `size` and requests a regeneration. Failure returns false and changes nothing.
- **Import publishes `WorldGenerationComplete`** like a generated world (seed from the file's provenance, `retryAttempts` 0), so DraoiHexWorldEcology and DraoiHexWorldWeather initialise from imported worlds by the same path.
- **Terrain source:** `Capture()` reports `baked` (with id and hash) for a baked or locked-imported world, `preset` (with preset, seed, size) while the parameters still equal the preset's, and `edited` once sliders or placements have changed. Bundles save only the first two.
- **`GetWorldContentHash()`:** a 64-bit FNV-1a hash of the world's canonical export text (sorted keys, no whitespace), 16 lower-case hex digits. Start states record it as `world.hash`; bundle loading compares it.
- **`ITerrainBaker::Bake(absolutePath)`** exports the current world for DraoiHexWorldAssetBundle's `terrain.bake`; afterwards the world counts as baked with that id.
- **`cow.worldgen.validate`** reports its result to DraoiHexWorldAssetBundle (`SetWorldValidated(relPath, ok)`, by module reference), which updates the catalogue record's `validated` flag.
- `IsReady(rev)` is `GetWorldRevision() >= rev`.

### World hand-off (SD-S1-010, built 2026-11-12)

A stage names its world in the `config` object of its `WorldGenerationModule` entry in the `.diaapp`/`.diastage` manifest. At most one of these keys; any two is an error:

| Key | World | When it loads |
|---|---|---|
| `world_file` | `"<name>"`: the file `<name>.wld.json` found in `out_worlds_dir`, then `worlds_dir`. Imported all-or-nothing and opens **locked** (SD-S1-009). `seed` and `size` keys are ignored (a Warning is logged) | The first frame after the module's start deferral and any `HoldGeneration` holds, so dependants started after World Generation have subscribed to `WorldGenerationComplete`; loads even with `auto_generate` off |
| `preset` | `"<id>"`: the preset's shape with the config's `seed` and `size` (defaults as today), then a Regenerate, so regions and sites are placed. Deterministic: the same preset, seed and size give the same world | At the end of configuration; generated on the same first frame |
| `world_bundle` | DraoiHexWorldAssetBundle bundle id. **Not built** (DraoiHexWorldAssetBundle is spec only): rejected as a failure, the seam is the key name | n/a |

With none of the keys the module behaves as before (`seed`/`size`/`auto_generate`/`regenerate_on_start` unchanged).

Consumers read the world through `GetCurrentWorld()` (nullptr until revision 1), `GetWorldRevision()` and `IsReady(rev)` (`GetWorldRevision() >= rev`), and learn of it from `WorldGenerationComplete` (an imported world publishes it like a generated one, `retryAttempts` 0).

**Failure.** A key of the wrong type or empty, two sources, `world_bundle`, an unknown or invalid preset id, or a missing, invalid or corrupt world file or world name: `GetHandoffError()` holds the reason, the module logs it at Error, reports health **Failing** (`world_handoff_failed`) and stays started. No substitute world is generated: `GetCurrentWorld()` stays nullptr and the revision stays 0 until an explicit action (`regenerate`, `set`, `import`, ...). A failed import changes nothing (no half world).

Tests: `WorldHandoff.*` in `TestWorldGenCommands.cpp`. Plan: @world-handoff.plan.md.

### Events

**Published by WorldGenerationModule:**

```cpp
// Published on successful generation (GDD Phase 7)
// A small notification, not a payload: bus messages are small POD, so the world itself is
// read through WorldGenerationModule::GetCurrentWorld() (amended 2026-10-14).
struct WorldGenerationComplete {
    uint64_t seed;
    uint32_t retryAttempts;  // 0 if first attempt succeeded
    uint32_t worldRevision;  // matches GetWorldRevision() at publish time
};
// Subscribers: A2/GameSpeedController (resets to season 0, paused), DraoiHexWorldEcology/Ecology (initializes grid state), 
//              DraoiHexWorldWeather/Weather (re-reads terrain, re-runs spin-up), C4/Dynasty (schedules rival arrival waves)

// Published on timeout/failure
struct WorldGenerationFailed {
    FailureReason reason;  // TIMEOUT / UNSATISFIABLE / ERROR
    char message[128];    // Fixed buffer (truncated); distinguishing text per GDD decision 5
};
```

**Subscribed by WorldGenerationModule:**

```cpp
// Triggered by CoWTestbedHost's debug host "Regenerate" button
struct WorldRegenerationRequested {
    uint64_t seed;
    GenParams params;
};

// Triggered by CoWTestbedHost's debug host "Export World" button
struct WorldExportRequested {
    char filePath[260];   // Fixed buffer: bus messages must be trivially copyable
};

// Triggered by CoWTestbedHost's debug host "Import World" button
struct WorldImportRequested {
    char filePath[260];   // Fixed buffer: bus messages must be trivially copyable
};

// Triggered by CoWTestbedHost's debug host Cancel button or timeout
struct WorldGenerationCancelled {
    CancelSource source;  // MANUAL / TIMEOUT / ERROR
};
```

## Dependencies

### Upstream Systems (must exist before World Generation implementation)

| System | Why needed | Status |
|--------|-----------|---------|
| **F-2 Core Runtime** | RNG determinism (same seed → same retry sequence), GameSpeedController integration (time controls for debug), band resolver (if WLD uses DiaAttribute Feature 7) | Approved (backlog row) |
| **CoWTestbedHost** | Debug host integration (seed/param inputs, Regenerate button, Export/Import UI, Cancel button) | Approved (backlog row) |
| **DiaPathfinding** | `IPathCostProvider` injection point and `FindPath<TGraph>` for reachability (Done). B2 is **not** a dependency: its body-plan profiles are injected later | Done |
| **DiaPathfinding: Rectangular Hex Grid** | `HexPathGrid(width, height)` and `HexTopology` (see Hex Grid). The only hex graph; World Generation adds none | Done (2026-10-14) |
| **Dia debug-draw budget** ([dia-needs](../../dia-needs.md) #13) | Raise `DebugFrameData::kGeometryCapacity` from 2,048 to 8,192 for Feature 7's line and marker overlays. Blocks Feature 7 only | Done |
| **Dia CellField renderer** ([dia-needs](../../dia-needs.md) #14) | GPU-retained per-cell colour layer for the hex tiles, colour modes and grid lines; reused later by DraoiHexWorldWeather/WeatherTestbed/EcologyTestbed overlays. Blocks Feature 7 only | Spec Approved 2026-10-15, not built |
| **DiaDebugDomain** | `IDebugDomain` + DiaDebugPanel: the CoWTestbedHost debug host for World Generation's controls, inspector and drawers (Features 6 and 7) | Done |
| **DraoiHexWorldEcology species biome-affinity data** | Optional for design reference toggle | Optional — cut the toggle if not externalized |

### Dia Engine Dependencies

- **DiaSimTime** (RandomStreamManager for seeded RNG)
- **DiaSaveGame** (if WLD reuses serialization helpers for JSON export/import, or just uses jsoncpp directly)
- **DiaCore** (containers, CRC, file I/O)
- **DiaGraphics** (for debug-grade tile rendering via ICanvas or DiaBgfx)
- **DiaMessageBus** (for event pub/sub: `WorldGenerationComplete`, `WorldRegenerationRequested`, etc.)

## Features

| # | Feature | Description | Spec | Status |
|---|---------|-------------|------|--------|
| 1 | Terrain Generator *(was Placeholder Generation Algorithm; re-specced 2026-10-15)* | Rule-based world per GDD `GeographyAndRegions.md`: continent, coast, islands, mountain spine, second barrier, rivers carving valleys, lakes, depth zones; per-cell elevation, latitude and water source. Driven by `WorldShapeParams` sliders + presets, shaped live (sliders only add or remove what they control). Rules fixed and documented; each stage viewable as a layer | @terrain-generator.md | Approved 2026-10-18 |
| 2 | Reachability Validator | Runs injected world guarantees (three built-in hard guarantees) using injected navigation profiles (placeholder now, B2 body plans later) over a hex path graph; not naive graph connectivity. Each `GuaranteeResult` keeps its evidence (proof paths, violating cells/pairs) for the debug view | @reachability-validator.md | Approved |
| 3 | Retry Mechanism | Deterministic sub-seed retry (outer seed + attempt counter) when guarantees fail; bounded attempt count; same outer seed → same retry sequence. Keeps a `GenerationReport` (one entry per attempt: sub-seed, failed guarantee ids) for the debug view | @retry-mechanism.md | Approved |
| 4 | JSON Export/Import | Human-readable JSON format capturing full world structure (grid, biomes, terrain, sites); round-trip guarantee (Import(Export(world)) == world) | @json-export-import.md | Approved |
| 5 | Timeout and Failure Handling | Hard timeout monitors total generation time; timeout/unsatisfiable/error route through Cancel's discard-and-return with distinguishing assert/message | @timeout-failure-handling.md | Approved |
| 6 | CoWTestbedHost Debug Host Integration | `WorldGenDebugDomain` panel: seed input, terrain and climate (`temperatureOffset`, `moistureOffset`) sliders, placement param sliders, Regenerate, Export/Import, progress, Cancel; plus the **Cell Inspector** (every field of the selected cell) and **Validation** section (per-guarantee result and per-attempt retry history) | @cowtestbedhost-integration.md | Approved |
| 7 | Layered Debug Rendering | `WorldGenDebugDomain` drawers: tile layer coloured by Biome / Terrain / Region / Elevation / Latitude / Water Source, grid lines, region edges, Sites, Dynasty Starts, Guarantee Evidence (proof paths, violations), selected-cell highlight, Design Reference (optional). Needs dia-needs #13 and #14 (CellField) | @layered-debug-rendering.md | Approved |
| 8 | Biome Classification *(new, 2026-10-15)* | Biomes fall out of terrain by rule, as live pipeline stages 12–14: temperature (latitude + elevation) and moisture (distance to water + latitude-banded rain shadow) → the GDD's 8 biomes + Ocean/Lake as shared ids; pinned water/volcanic/alpine/wetland cells; climate scoring; zone fix-up; forbidden-neighbour fix-up. Two live sliders (`temperatureOffset`, `moistureOffset`) replace `biomeWeights[]`. First-guess biomes that DraoiHexWorldEcologySuccession/DraoiHexWorldWeather evolve | @biome-classification.md | Approved 2026-10-18 |
| 9 | Regions, Nodes and Site Hook *(split out of Feature 1, 2026-10-15; re-scoped 2026-10-18)* | 10–16 contiguous mainland regions within depth zones (one region per other landmass), each with a primary biome; built-in geography nodes (2–4 corridors per barrier, river nodes, Hunting and Resource nodes to 6–15 per region, 80–150 in total); `WorldLayoutGuarantee`; and a generic site hook for dragon-layer kinds only (`SiteRegistry`, `ISitePlacer`) so the dragon layer can add Hearth, Nexus, world-throne, dynasty-start and node kinds, with their guarantees, export and drawing, without editing World Generation | @regions-and-sites.md | Approved 2026-10-18 |
| 10 | Biome Registry *(new, 2026-11-18, world-sim review)* | One data registry `Global/World/biomes.json` (`cow.biomes`) owns every biome fact: id, name, colour, tags, zones, forbidden pairs, climate envelope, pin, plateau role, roles (ocean, lake, fallback). The `Biome` enum is deleted; code uses `BiomeIndex` with roles and tags, so a new biome is data-only. Includes the DiaValueSchema `valuesFrom` palette, the `data.incomplete-map` rule, and the per-terrain-type profile maps (`terrain_navigation.json` folded in). Goldens bit-identical. Supersedes the 2026-11-13 enum decision. Builds after DiaAttribute Parameter Files | @biome-registry.md | Approved 2026-11-18 |

## Acceptance Criteria

### Test 1a — Generation Success Rate
Generate worlds across 100 random seeds at the Small preset (66 × 42). Record how many succeed (every registered guarantee satisfied; in World Generation that is `WorldLayoutGuarantee`, the dragon layer adds its three) vs. fallthrough to Failure (exhausted retry attempts). **Target: ≥95% success rate** (GDD §6, §7).

### Test 1b — Guarantee Compliance
For all successfully-generated worlds from Test 1a, confirm every registered guarantee holds (World Generation: `WorldLayoutGuarantee`; the dragon layer extends this to Hearth↔Nexus reachability, dynasty minimum spacing and world-throne existence/reachability). **Target: 100% compliance** — zero violations among successful generations (GDD §6, §8).

### Test 1c — Terrain Contract for DraoiHexWorldWeather *(added 2026-10-14)*
For every world generated in Test 1a: every cell has `elevation` and `latitude` in [0, 1] and a valid `waterSource`; at least one cell has `waterSource != None` (DraoiHexWorldWeather asserts this); and for every cell `NeighbourAt` is symmetric (if B is A's neighbour in direction `d`, A is B's neighbour in direction `(d + 3) mod 6`). **Target: 100%.**

### Test 2a — Generation Determinism
Generate a world with a specific seed, record output, regenerate with same seed. Confirm byte-for-byte identical (every cell's biome/terrain/region, every site placement). Test on ≥10 seeds, including at least one that triggers retries. **Target: 100% match** (GDD §4, §6).

### Test 2b — Debug-Adjustable Regeneration
Via CoWTestbedHost's debug host, change seed, then separately change the `moistureOffset` climate slider, regenerating after each change. Confirm each regeneration reflects changed input and completes within **under 5 seconds** (GDD §7 metric).

### Test 3 — Export/Import Round Trip
Generate world, export to JSON, reload. Confirm reloaded world is identical to exported one (not re-roll of same seed, not similar-but-different). **Target: exact match, every field** (GDD §6, §7).

### Test 4 — Timeout Path
Force generation past hard timeout (injected delay). Confirm auto-cancels through discard-and-return with assert/log message explicitly identifying "TIMEOUT", distinct from manual Cancel and Failure (GDD §6, §8).

### Test 5 — Failure Path
Force generation error (not merely slowness). Confirm routes through discard-and-return with assert/log message explicitly identifying "FAILURE", distinct from timeout and manual Cancel (GDD §6, §8).

### Test 5a — Guarantee Retry and Fallthrough
Force a first attempt that violates a registered guarantee (World Generation uses a test site kind and a test guarantee that fails on attempt 0; the dragon layer later adds e.g. a narrow map making Hearth↔Nexus unreachable). Confirm generation retries with sub-seed and either succeeds within bounded attempts, or — for engineered-to-never-succeed seed — falls through to Failure rather than returning world that violates guarantee. Confirm outer seed produces same retry sequence and outcome every time (GDD §6).

## Inherited Binding Decisions

The following binding decisions from parent specs apply to this system:

### From Platform (Cluiche)

| ID | Decision | How it applies |
|----|----------|----------------|
| PD-001 | Use StringCRC for all entity/component IDs | Biome, TerrainType, Region enums use StringCRC for comparison; site types use StringCRC IDs |
| PD-002 | ProcessingUnit/Phase/Module architecture | WorldGenerationModule lives on SimPU (generation is deterministic sim-time work, not wall-clock); CoWTestbedHost debug host lives on MainPU (UI input) |
| PD-004 | No STL containers in public APIs | WorldGenerationModule API uses Dia containers (DynamicArrayC, HashTable) for WorldStructure fields, not std::vector/std::map |
| PD-007 | C++20 is required | Placeholder generation can use C++20 features (concepts, std::span, constexpr improvements) |
| PD-009 | All non-binary output under `Cluiche/out/<AppName>/` | Exported `.wld.json` files default to `Cluiche/out/CoW/worlds/` (user can override path via debug host). Source baked worlds from `cow.world.terrain.bake` go to `Assets/CoW/Global/WorldGen/Baked/<id>.wld.json` (amended 2026-10-19, DraoiHexWorldAssetBundle) |
| PD-010 | `.diagame` is project root; typed imports route loading | World Generation stage declared in `CoW.diagame` as a `stage` import; `.diastage` contains stage metadata (name, manifest path) |

### From Application (CoW)

| ID | Decision | How it applies |
|----|----------|----------------|
| AD-001 | CoW edits to Dia require ask permission | If WLD hits a gap in Dia (e.g., RNG API missing feature, serialization helper needed), flag for approval before editing Dia; propose capability, don't silently add it |
| AD-002 | Classify cross-cutting needs (Dia / CluicheGameBaseline / CoW-Shared / Feature-local) | WorldGenerationModule is **CoW-Shared** (reused by S-2/EcologyTestbed/S-4 stages but specific to CoW's mechanics); placeholder algorithm is **Feature-local** (stays in World Generation until proven reusable) |
| AD-003 | GDD owns design intent; spec tree owns implementation | GDD `S1_WorldGeneration.md` defines pass/fail metrics, three hard guarantees, testbed purpose; this spec defines WorldGenerationModule API, retry mechanism implementation, event contracts |
| AD-004 | Promote BootMenuModule; dev builds boot to debug menu | World Generation stage launches from CoWTestbedHost's debug menu (no `--s1` flag; menu selection only); relies on promoted BootMenuModule being in CluicheGameBaseline |
| AD-005 | One stage per testbed; modes chosen in-panel | World Generation is one `.diastage` listed as Boot transition; if World Generation later gains modes (e.g., "Single Cell" vs "Living Ecology"), they're chosen via in-stage panel, not separate stages |

## System Decisions

| ID | Decision | Rationale | Status | Binding |
|----|----------|-----------|--------|---------|
| SD-S1-001 *(amended 2026-12-04, PD-015)* | World Generation is a **live terrain tuning testbed** that runs in game: sliders and presets shape the world in near real time, rendered by the game's own view. Changes are ephemeral (live `set_param`/sliders, no save). Authoring (recipe, seed, bake, preset save) is CluicheEditor HexWorldEditor, with a 2D hex cell map over `CellGridCanvas.tsx`. The Inspector never writes content. *(Was: live terrain editor; next step a CluicheEditor Inspector-tier panel.)* | The game already has the renderer, hex view, live module and panel; CluicheEditor has no world viewport. What you see is what DraoiHexWorldWeather/DraoiHexWorldEcology run on | Accepted 2026-10-15 | Yes |
| SD-S1-002 | **Every editor action and query is a DiaAPI command** (`cow.worldgen.*`, JSON commands). The panel invokes the same commands; there is no second path. Actions queue a request (thread-safe) and apply on the next SimPU frame; queries read a snapshot published per revision; during slider drags only the last value per frame applies | Anything the panel does can be scripted (Python, automation, DiaChatPlugin, a future editor panel). One typed command model, UI on top (UI/business separation) | Accepted 2026-10-15 | Yes |
| SD-S1-003 | **Rule-based world, not random noise.** Feature 1 is re-specced as a Terrain Generator following the physical rules of GDD `02_WorldLore/GeographyAndRegions.md` (Locked 2026-07-17): continent, coast, peninsulas, islands, mountain spine, second barrier, rivers that run downhill and carve valleys, lakes in basins, depth zones. Noise (dia-needs #15) is raw material inside the rules, never the result. **Deviates from World Generation GDD decision 1** ("placeholder is naive"); the GDD owns that decision (AD-003), so the GDD needs updating | The world must look and feel like a world, and DraoiHexWorldWeather needs coasts and mountains for coastal rain, rain shadows and snow | Accepted 2026-10-15 (GDD fold-back pending) | Yes |
| SD-S1-004 | **Live shaping.** Designer inputs are `WorldShapeParams` sliders (land vs sea, mountainousness, ruggedness, river density, lakes, coastline complexity, islands, peninsulas) + saved presets (e.g. Continental, Archipelago, Highlands). The pipeline is staged with cached results; a slider re-runs from its first affected stage in the same frame. Sliders are thresholds/weights over seed-fixed fields, so they add or remove only what they control (more lakes adds lakes; nothing reshuffles). Live preview never places sites, validates or retries; those run on Regenerate. Rules are fixed in code and documented step by step, constants in a tuning file, and every stage result is viewable as a layer: **transparent, not tweakable in the UI** | Near-real-time shaping makes it a tool; stability makes it feel like shaping, not rerolling | Accepted 2026-10-15 | Yes |
| SD-S1-005 | **Terrain first, then biomes.** Feature 1 (Terrain) and Feature 8 (Biome Classification) are separate. Biomes fall out of terrain by rule (temperature from latitude + elevation, moisture from distance to water + rain shadow) into the GDD's 8 biomes + Ocean and Lake, as shared `StringCRC` ids, honouring zone rules and forbidden neighbours. World Generation supplies these first-guess biomes because DraoiHexWorldWeather's temperature needs a biome per cell before it can run; DraoiHexWorldEcologySuccession/DraoiHexWorldWeather evolve them later. Regions and Sites become Feature 9 | Keeps terrain testable and viewable on its own; avoids an DraoiHexWorldWeather ↔ biome circularity | Accepted 2026-10-15 | Yes |
| SD-S1-006 | **Three map sizes** (66 × 42 Small, 80 × 52 Standard, 104 × 64 Large). Small is the dev default; Standard and Large are acceptance targets and the Large perf gate applies to the whole world-sim stack (World Generation, DraoiHexWorldWeather, DraoiHexWorldEcology). Per-size budgets scale by cell count from Small (Standard ≈ ×1.5, Large ≈ ×2.4) unless stated otherwise. Code accepts any size up to 128 × 128 | Amended 2026-10-19, product review: the world-sim stack ships at all three sizes | Accepted 2026-10-15, amended 2026-10-19 | Yes |
| SD-S1-007 | **Debug view = `WorldGenDebugDomain` + CellField.** One `IDebugDomain` holds the panel and drawers on SimPU. Hex tiles, colour modes and grid lines render through the Dia CellField renderer (dia-needs #14: runtime geometry per map size, per-cell value texture, palette/ramp shader); overlays use debug draw with the budget raised to 8,192 (#13). Rejected: a 32,768 budget with immediate-mode tiles (CPU cost grows with size and overlays), a baked mesh asset per size (fixed sizes, drifts from `HexTopology`, colours baked in), and bending the 3D mesh path (lit shader, no updates, two cameras) | One renderer serves World Generation, DraoiHexWorldWeather's 8 overlays, WeatherTestbed, EcologyTestbed and fog of war | Accepted 2026-10-15 | Yes |
| SD-S1-008 | **Retry never changes the shaped world.** Terrain and biomes are fixed by seed + `WorldShapeParams`. When a guarantee fails, retries re-roll only Regions and Sites (Feature 9) with sub-seeds. If the terrain itself can't satisfy a guarantee (e.g. no room for Ancient Interiors), generation fails with a reason naming the guarantee and the terrain cause; it never silently reshapes | What you shaped in preview is what Regenerate keeps | Accepted 2026-10-15 | Yes |
| SD-S1-009 | **Provenance and locked imports.** Every export records its seed, `WorldShapeParams`, preset name and generator version. An imported world opens **locked**: sliders show its recorded params but moving one asks whether to drop the edits and regenerate. Regenerating from the recorded provenance reproduces the un-edited world | Hand edits are never lost by accident; any world can be traced back to its recipe | Accepted 2026-10-15 | Yes |
| SD-S1-010 | **World hand-off to other stages.** A stage names its world in its `.diastage` config: a `.wld.json` asset, preset + seed (deterministic), or `"world_bundle": "<id>"` (DraoiHexWorldAssetBundle, amended 2026-10-19). `WorldGenerationModule` loads it at stage start (import or generate) and the world is read through `GetCurrentWorld()`. WeatherTestbed, EcologyTestbed and DraoiHexWorldWeather get their worlds this way | This is what makes World Generation the foundation for weather and biomes | Accepted 2026-10-15, amended 2026-10-19 | Yes |
| SD-S1-011 | **Presets are authored assets.** Preset files (`WorldShapeParams` + display name, versioned JSON) live under `Cluiche/Assets/CoW/` and deploy through the asset pipeline. Saving a preset from the running tool writes the source asset (not `out/`), through a DiaAPI command. *(Amended 2026-12-04, PD-015: only CluicheEditor HexWorldEditor writes the source asset. The in-game `preset.save` is to be removed or re-pointed; in-game `preset.load` stays.)* | Presets are inputs a designer keeps and shares, unlike generated output (PD-009) | Accepted 2026-10-15 | Yes |

## Open Design Questions

| # | Question | Impact | Resolution |
|---|----------|--------|------------|
| 1 | What are the exact placeholder algorithm parameters? (biome distribution weights, minimum-spacing value, reachability-check implementation, bounded retry-attempt count, hard timeout value) | Affects GenParams struct and default values; doesn't block World Generation implementation (these are tunable defaults) | **Superseded 2026-10-15:** the designer-facing inputs are `WorldShapeParams` sliders + presets (SD-S1-004); rule constants live in a tuning file. Retry count and timeout stay tunable defaults |
| 2 | ~~Is B2's terrain traversability data externalized yet?~~ | Was blocking | **Resolved 2026-10-13:** navigability is injected via `INavigationProfile` (DiaPathfinding `IPathCostProvider`); World Generation ships a placeholder profile and no longer waits on B2. See reachability-validator.md |
| 3 | Is DraoiHexWorldEcology's species biome-affinity data externalized? | Design Reference toggle only; can cut if not externalized without blocking World Generation core pipeline | Optional — if not externalized by World Generation Feature 7 implementation, cut the Design Reference toggle (non-blocking) |
| 5 | Undo/redo for slider and preset changes? | Tool ergonomics. Cheap now that every action is a DiaAPI command (keep a command history) | **Resolved 2026-10-15: out.** Feature 6 keeps it as a non-goal |
| 6 *(added 2026-12-04, PD-015)* | When HexWorldEditor lands, do the in-game Export/Import and `cow.worldgen.export`/`import` commands stay as shared commands (HexWorldEditor and tests call them, in-game buttons removed), or move to a HexWorldEditor-only surface? | Decides what the panel cleanup removes versus what the shared command set keeps | **Recommended:** keep the commands (SD-S1-002: one command model, also used by tests and the world-sim runner), remove the in-game buttons and path inputs |
| 7 *(added 2026-12-04, PD-015)* | ~~Does the debug panel load a shared baked bundle's terrain for inspection?~~ **Resolved 2026-12-04 (user): yes.** A "Bundle terrain" picker (any size, e.g. `coast_range_standard`) loads it read-only; any slider or Regenerate replaces it without a confirm (mockup v3 scenario `#world=bundle`). Needs a load-bundle command once DraoiHexWorldAssetBundle is built. **(amended 2026-12-04, PD-015 live-only cards): the picker moves to launch.** A stage may launch with `world_bundle`; World Generation's panel keeps sliders, Regenerate, layers, Validate and the Cell Inspector, and shows the loaded bundle read-only. The mockup's `#world=bundle` scenario is to be re-cut (pending) | Adds one shared command (used by launch and the Inspector, not a panel control) |
| 4 | Should a future standalone WorldDesign (CluicheEditor-based) toolset be built? | Out of scope for World Generation (GDD decision 3 chose in-game iteration), but GDD leaves this open as "genuinely open" for later | **Resolved 2026-10-15 (SD-S1-001), reversed 2026-12-04 (PD-015):** yes. Authoring is CluicheEditor HexWorldEditor with a 2D hex cell map; the in-game panel is a tuning testbed only. No in-game editor |

## Status

`Done (original scope)` — 2026-11-13 (was Approved 2026-10-11). The qualifier is deliberate and follows the DiaCellHistory precedent (`Done — 2026-11-04 (engine scope)`): the original scope is complete, and six consumer obligations found after close live in the Approved child feature named under **Outstanding after close** below. Amended 2026-10-14 for DraoiHexWorldWeather: hex grid (Dia's rectangular `HexPathGrid` and `HexTopology`; map-size presets Small/Standard/Large), per-cell `elevation`/`latitude`/`waterSource`, world read accessor, `WorldGenerationComplete` reduced to a notification. No code existed, so the JSON schema stays at v1. Amended 2026-10-15: World Generation targets the Small map only (Standard and Large deferred); the debug view is a `WorldGenDebugDomain` that explains the data (colour-by per-cell field, cell inspector, guarantee evidence, retry history), which adds evidence to `GuaranteeResult`, a `GenerationReport` to the retry loop, and a Dia debug-draw budget raise (dia-needs #13). Same day: tiles and grid move to a Dia CellField renderer (dia-needs #14), and #13 shrinks to 8,192. Same day: Feature 1 becomes a rule-based Terrain Generator shaped live by sliders (re-spec pending; deviates from World Generation GDD decision 1), and Biome Classification (8) and Regions and Sites (9) are added; build order is terrain, then biomes, then the rest. Amended 2026-10-18: Feature 8 spec'd (climate offsets replace `biomeWeights[]`); Feature 9 re-scoped at the user's direction to regions, the geography nodes (corridors, rivers, Hunting and Resource) built in, and a generic site hook used only by the dragon layer, with Hearths, Nexus nodes, thrones and dynasty starts (and their three GDD guarantees) moved to it.

**Outstanding after close (added 2026-11-13).** `Done` covers World Generation's original scope. Six consumer obligations found afterwards are **not** built and are specced as a child feature: @consumer-amendments.md (**Approved** 2026-11-13) — the shared `Biome` enum widened 10 → 13 (gates DraoiHexWorldWeather Feature 1 and DraoiHexWorldEcology Feature 2), the `WorldGenerationModule` partial-registration name leak, exposing the shared `WorldHexGrid`, a path-accepting export seam, a file-taking `cow.worldgen.validate`, and the not-built marker on the World assets participant section above. Note the project rule that a system cannot be `Done` while a child feature is unapproved: `Done` is retained here because the original scope genuinely is, and the new scope is scoped to that child rather than reopening the whole system — revisit if that reads wrongly.

**Follow-up (added 2026-12-04, PD-015).** The built panel (plan task 17) still carries preset save, Export, Import and bake controls. Once HexWorldEditor authoring exists, remove them or re-point them to load-only (a testbed loads baked `.cowworld` content and runs it; it does not author it). No code or plan change is made by this amendment. Open: see Open Design Question 6.

**Plan:** @worldgenerationpipeline.plan.md
**World hand-off plan (SD-S1-010, task 16b):** @world-handoff.plan.md

---

## Implementation Notes

When implementation begins (after approval), create a plan file `worldgenerationpipeline.plan.md` alongside this spec. The plan must include an **Implementation Patterns** section documenting:

- WorldGenerationModule class structure (init/shutdown, API entry points)
- Retry mechanism state machine (attempt counter, sub-seed derivation)
- JSON schema for export format (cell array, site arrays, version tag)
- Event wiring (which events WorldGenerationModule publishes/subscribes, handler signatures)
- Debug rendering layer registration (base layer + toggle IDs for CoWTestbedHost's host)

These patterns are validated against actual implementation before tasks are marked Done.
