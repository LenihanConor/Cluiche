# Feature Spec: Bake Test Worlds (Feature 5)

**Parent:** @docs/specs/applications/draoi/systems/draoihexworldsimrunner/draoihexworldsimrunner.md (Feature 5)
**Status:** `Done` (2026-12-10, user: "implement" after the draft was presented). Plan: @docs/specs/applications/draoi/systems/draoihexworldsimrunner/bake-test-worlds.plan.md
**Gameplay Domains:** world generation, weather
**Origin:** Backlog task "HexWorldTestWorlds" (split from World Tooling 2026-12-05); PD-015 tool tiers (@docs/research/tool_tiers_hexworld_worldsim/summary.md). Interview 2026-12-10.
**Depends on:** Feature 3 (`BakedWorld`, `IBakedWorldSource`, Done). `DraoiHexWorldTerrain` (`TerrainGenerator`, `WorldFiles.h`, `WorldJson.h`). `DraoiHexWorldWeather` (`PrevailingDirection`, already a dependency of this package through Feature 4). DraoiHexWorldAssetBundle (CoW; `cow.world_bundle`, `cow.world.terrain.bake`, `bundle.save_as`, all built).
**Consumed by:** WeatherTestbed Feature 1 rows 25 and 35 (real-integration rerun, baked ids), the `SLOW_` verdict tests (Feature 4 hook), HydrologyTestbed and EcologyTestbed stage-and-world specs (their worlds).

**Amended 2026-12-10 (plan task 0 discovery, user decisions):** (1) the Draoi library is **prechecks only** over a finished `WorldStructure`; **CoW generates and bakes** because a same-as-load world needs CoW's rules sidecar, step-seed names, node kinds, site registry, guarantee spec and biome registry; (2) the recorded hash is the existing catalogue `terrain_hash` computed by the existing `WorldContentHash` (FNV-1a over canonical JSON, 16-char hex), not a new function and not a new `.cowworld` field; (3) regression tests read the baked file directly, no new `IBakedWorldSource`. ACs 3, 5, 7, 8, 11, the API and tasks below are the amended versions.

**Amends** the system spec's Non-Goal 2 ("baking test worlds and the bake-time prechecks"): that work is now this feature, in this package. The system spec's Features table gains row 5.

## Summary

Turns the two shared test worlds, `coast_range` and `dry_interior`, from recipe bundles (`{preset, seed, size}`, regenerated on every load) into **baked** terrain with a recorded content hash. A small Draoi library in `DraoiHexWorldSimRunner` holds the five bake-time **prechecks** (pure functions over a finished `WorldStructure`) and the recipe's declared-precheck validation. CoW generates each world with its own fully configured World Generation, runs the declared prechecks through the library, refuses the bake on any failure, and otherwise writes the existing baked-world file and a terrain-only bundle through the existing savers (the hash goes in the catalogue record). Regression tests make a World Generation change that alters a test world a test failure.

## Problem

The two bundles in `Cluiche/Assets/CoW/Global/Worlds/` are recipes. Any change to World Generation changes the world under every test and baseline that uses it, with no signal, and nothing proves the worlds still have the features (a ridge across the wind, a far-from-water interior) the weather checks rely on. PD-015 moved those shape checks from per-load to bake time, but no bake exists, so WeatherTestbed rows 25 and 35 are blocked.

## Goals

1. A world is baked once, explicitly, from a recipe; the baked terrain and its hash are what every test loads.
2. Shape prechecks run at bake time and a failing precheck refuses the bake with the check id, the measured value and the margin.
3. Each world declares which prechecks apply to it; the library knows all five and validates declared ids.
4. The bake is deterministic and its output byte-identical for the same recipe and code.
5. Drift is a test failure: a loaded baked world whose hash differs from the recorded one fails, and so does a world whose declared prechecks no longer pass.
6. Re-baking is an explicit, reviewed action; nothing re-bakes implicitly.

## Non-Goals

1. Baking Standard or Large (Small only now; added when a consumer needs them, no speculative bakes).
2. Weather, ecology or hydrology parts of a bundle: bundles stay terrain-only (defaults for the rest).
3. Check content, thresholds of the weather checks, run tables (game content, stay in CoW; SimRunner Non-Goal 1).
4. A bake UI. The editor's bake action calls the CoW command; the UI is HexWorldEditor's.
5. Testbeds baking or saving: they only load (PD-015).
6. Changing World Generation or how terrain is generated.
7. A Draoi `BakeWorld` that generates terrain. Generation needs CoW's content context and stays CoW (amended 2026-12-10).
8. A real `IBakedWorldSource` over baked files (not needed here; separate when a consumer needs it).

## Acceptance Criteria

1. **Recipes.** A recipe is `{id, displayName, preset, seed, size, prechecks[]}` (plain struct). The shipped table (CoW data, not Draoi) holds `coast_range` = highlands / 2 / Small and `dry_interior` = continental / 6 / Small, each with its declared precheck ids. Unknown precheck id in a recipe is rejected with the id named.
2. **Prechecks.** Five pure functions over terrain: `ocean_present`, `coast_band`, `interior_far_from_water`, `ridge_crosses_wind`, `lowlands_downstream`. Each returns `{id, passed, measured, threshold, margin}`. The two wind prechecks take the prevailing wind direction as an input argument (the library does not read weather configuration). Thresholds come with the recipe or a defaults struct, never hard-coded in the check.
3. **Prechecks over a world.** `RunPrechecks(recipe, world, wind)` runs exactly the recipe's declared prechecks over a finished `WorldStructure` and returns every result plus the first failure (id, measured value, margin). It generates nothing and writes nothing. The CoW bake generates the world with the same configured generation CoW uses at load (so baked equals what a load would produce), calls it, and on any failure refuses the bake.
4. **Determinism.** Generating and exporting the same recipe twice in one process gives identical serialised terrain bytes and an identical hash.
5. **Hash.** The recorded hash is the existing `WorldContentHash` of the baked `.wld.json` document, stored as `terrain_hash` in the catalogue record (what `terrain.bake` and `bundle.save_as` already do). No second hash function is added.
6. **Explicit re-bake.** The CoW bake command is the only writer. It reports old hash, new hash and per-precheck results, and refuses a failing bake without touching existing files. Testbed menus and the Inspector never expose it (PD-015).
7. **On-disk shape.** A bake writes `Global/WorldGen/Baked/<id>.wld.json` (existing `cow.world` format, through the existing `TerrainSaver`) and rewrites `Global/Worlds/<id>.cowworld` as `terrain: {baked: ...}` (through the existing `BundleSaver`); the hash is recorded in the catalogue record. No new `.cowworld` field. Bundle ids are unchanged, so WeatherTestbed rows 23 and 25 need no change. Catalogue ownership of the two existing hand-authored bundle records is checked first; if the saver refuses to overwrite them, the plan surfaces it to the user.
8. **Regression tests.** For each shipped world the test reads the baked `.wld.json` directly, recomputes `WorldContentHash` and compares it with the catalogue `terrain_hash`, imports the world (`ImportWorldText`) and runs its declared prechecks on it. A mismatch names the world, both hashes and the failing precheck.
9. **Negative tests.** For each precheck, a hand-built terrain lacking the feature fails that precheck with its id and a measured value on the failing side of the threshold; a terrain with the feature passes.
10. **Sizes.** Both worlds are Small only; asking for another size in a recipe is rejected with a clear error until a consumer needs it.
11. **Layering.** The library has no module, no singleton, no CoW include and no dependency on DraoiHexWorldAssetBundle; it depends on `DraoiHexWorldTerrain` for `WorldStructure`. `dia check deps` and `dia check arch` pass.
12. **Cell-data reads.** Prechecks read only baked `WorldStructure` cell data (`waterSource`, `landmass`, `terrainFlags`, `terrain`, `elevation`, `latitude`) plus a local hex distance search. They never use generator layers (`coastDistance`, `waterDistance`, `ridgeMask`), which are not rebuilt on import.

## API Design

```cpp
namespace Draoi::HexWorld::SimRunner::Bake
{
    struct Recipe                       // plain data; the shipped table is CoW content
    {
        Dia::Core::StringCRC            id;
        Dia::Core::Containers::String64 displayName;
        Dia::Core::Containers::String64 preset;      // World Generation preset id
        uint64_t                        seed = 0;    // 1..2^53
        uint32_t                        size = 0;    // Small only in version 1
        Dia::Core::Containers::DynamicArray<Dia::Core::StringCRC> prechecks;   // declared ids
    };

    struct Thresholds { /* minOceanCells 200, minCoastCells 40, minInteriorCells 30, minRidgeCells 6,
                           minLowlandCells 20, ridgeElevation 0.6, lowlandElevation 0.4, ... defaults from the old spec */ };

    struct PrecheckResult
    {
        Dia::Core::StringCRC id;
        bool   passed = false;
        double measured = 0.0, threshold = 0.0, margin = 0.0;
    };

    struct WindInput { float prevailingRadians = 0.0f; };   // radians ccw, 0 = east (WindDirection.h); caller derives it

    struct PrecheckReport
    {
        bool allPassed = false;
        Dia::Core::Containers::DynamicArray<PrecheckResult> results;   // declared order
        Dia::Core::Containers::String256 firstFailure;                 // id + measured + margin, empty when allPassed
    };

    bool ValidateRecipe(const Recipe&, Dia::Core::Containers::String256& error);
    PrecheckResult RunPrecheck(Dia::Core::StringCRC id, const WorldStructure&, const Thresholds&, const WindInput&);
    PrecheckReport RunPrechecks(const Recipe&, const WorldStructure&, const Thresholds&, const WindInput&);
}
```

CoW side (not Draoi): the recipe table, a bake that generates through its configured World Generation, calls `RunPrechecks`, and on success writes through `TerrainSaver` and `BundleSaver`; one editor-only command `cow.world.testworld.bake {id}`.

Names are indicative; the plan fixes them against `WorldStructure`/`WorldJson.h`. Public types use Dia containers (PD-004); STL only in `Testing/`.

## Tasks

| # | Task | Description |
|---|------|-------------|
| 1 | Prechecks | Five pure functions over `WorldStructure` + thresholds struct; negative/positive tests on hand-built terrain (ACs 2, 9, 12) |
| 2 | Recipe and RunPrechecks | Recipe validation; run declared prechecks, first-failure report (ACs 1, 3, 10) |
| 3 | CoW recipe table and bake command | Shipped recipe data; generate through configured World Generation; run prechecks; refuse failing bakes without touching files; write via `TerrainSaver` + `BundleSaver`; report old/new hash and per-precheck results; determinism test (ACs 4-7) |
| 4 | First bake | Run the command for both worlds, review hash and precheck report with the user, commit baked files (the re-bake review gate) |
| 5 | Regression tests | Read baked file, recompute hash vs catalogue `terrain_hash`, import, declared prechecks pass (AC 8) |
| 6 | WeatherTestbed re-run | WeatherTestbed rows 25 and 35 on the baked ids; E2E `cow/weathertestbed` green |
| 7 | Gap audit and close-out | AC map, edge tests, `dia check deps` / `arch`, precommit; system spec Features table updated |

## Binding Decisions

| ID | Decision | How this feature complies |
|---|---|---|
| PD-004 | No STL containers in public APIs | Public types above use Dia containers and `String*`; STL stays in `Testing/`. |
| PD-009 | Generated output under `out/<App>/` | The library writes nothing. The bake command is a deliberate source-asset write (the same exception `cow.world.terrain.bake` already has), editor-called only; test reports still go under `out/`. |
| PD-011 / PD-012 / PD-013 | Draoi: layers point down, no modules, scheduler-agnostic | A plain library inside the existing SimRunner package; the CoW command and recipe data live in CoW. |
| PD-015 | Testbeds load bundles, only the editor authors | The bake command is editor-only; `SLOW_` and testbeds only load and verify. |
| SimRunner SD (Decision 4) | Kit never depends on DraoiHexWorldAssetBundle | The library returns a plain `PrecheckReport` and does not hash or write; CoW hashes with the existing `WorldContentHash` and writes through the existing savers. |

New package dependency to confirm: `DraoiHexWorldSimRunner` gains `DraoiHexWorldTerrain` (Draoi to Draoi, downward). `dia check deps` and `dia check arch` verify it.

## Open Design Questions

1. **Where does the wind input come from?** The wind prechecks take one prevailing-wind angle per world, derived by CoW with `PrevailingDirection` from the sidecar band at the map's mid latitude and recorded in the report. Wind actually varies with latitude (the band flips sign across it), so one angle may be coarse. Revisit if `ridge_crosses_wind` proves unreliable. (Discovery 2026-12-10: convention radians, ccw, 0 = east, y down.)
2. ~~Hash definition~~ **Resolved 2026-12-10:** the existing `WorldContentHash` (canonical JSON) and the catalogue `terrain_hash`. Note the exported world embeds `provenance` (seed, generator_version, rules_version, biome_registry_hash, preset_id), so the hash also changes on a rules, biome or generator change; that is intended, since the baked world is then stale.
3. ~~Do the two worlds pass the prechecks?~~ **Resolved 2026-12-14 (user):** both failed the first diagnostic (`coast_range`: `ridge_crosses_wind` 4/6, `lowlands_downstream` 10/20; `dry_interior`: `interior_far_from_water` 0/30 on Small).
   - **`dry_interior`:** (Done 2026-12-14: with 6, continental seed 11 had 0 interior cells, so seeds 1-200 were swept; lowest passing is 6, interior 45/30.) `interiorMinDistance` goes from 8 to **6** steps, matching the drought preset's own `far_water` definition (6+ hex steps from water). Check that WeatherTestbed's Test 6 and 7 inland bands still agree with it.
   - **`coast_range`:** (Done 2026-12-14: lowest passing seed is 2, lowlands 22/20.) re-pick the `highlands` seed with a sweep (seeds 1 to 200, the four declared prechecks; take the lowest passing seed) and keep the thresholds.
   - **If no seed passes,** the cause is the mid-latitude wind choice (Question 1), and it goes back to the user. Thresholds are not relaxed silently.
   - Row 6 then bakes both worlds for the user's review.
4. **Hand-authored bundle records.** `SourceWriter` refuses to overwrite catalogue records it did not author, and the two existing `.cowworld` entries are hand-authored. The bake command may need an ownership change on those two records; the plan's CoW task checks first and asks.
