# Feature Spec: Bake Test Worlds (Feature 5)

**Parent:** @docs/specs/applications/draoi/systems/draoihexworldsimrunner/draoihexworldsimrunner.md (Feature 5)
**Status:** `Approved` (2026-12-10, user: "implement" after the draft was presented). Plan: @docs/specs/applications/draoi/systems/draoihexworldsimrunner/bake-test-worlds.plan.md
**Gameplay Domains:** world generation, weather
**Origin:** Backlog task "HexWorldTestWorlds" (split from World Tooling 2026-12-05); PD-015 tool tiers (@docs/research/tool_tiers_hexworld_worldsim/summary.md). Interview 2026-12-10.
**Depends on:** Feature 3 (`BakedWorld`, `IBakedWorldSource`, Done). `DraoiHexWorldTerrain` (`TerrainGenerator`, `WorldFiles.h`, `WorldJson.h`). `DraoiHexWorldWeather` (`PrevailingDirection`, already a dependency of this package through Feature 4). DraoiHexWorldAssetBundle (CoW; `cow.world_bundle`, `cow.world.terrain.bake`, `bundle.save_as`, all built).
**Consumed by:** WeatherTestbed Feature 1 rows 25 and 35 (real-integration rerun, baked ids), the `SLOW_` verdict tests (Feature 4 hook), HydrologyTestbed and EcologyTestbed stage-and-world specs (their worlds).

**Amends** the system spec's Non-Goal 2 ("baking test worlds and the bake-time prechecks"): that work is now this feature, in this package. The system spec's Features table gains row 5.

## Summary

Turns the two shared test worlds, `coast_range` and `dry_interior`, from recipe bundles (`{preset, seed, size}`, regenerated on every load) into **baked** terrain with a recorded content hash. A small Draoi library in `DraoiHexWorldSimRunner` generates a world from a recipe, runs the world's declared **prechecks** (five pure terrain functions), refuses the bake on any failure, and otherwise hands back the baked world, its hash and the precheck results. CoW wires one editor-only bake command that writes the existing baked-world file and a terrain-only bundle, and adds regression tests so a World Generation change can never silently change a test world.

## Problem

The two bundles in `Cluiche/Assets/CoW/Global/Worlds/` are recipes. Any change to World Generation changes the world under every test and baseline that uses it, with no signal, and nothing proves the worlds still have the features (a ridge across the wind, a far-from-water interior) the weather checks rely on. PD-015 moved those shape checks from per-load to bake time, but no bake exists, so WeatherTestbed rows 25 and 35 are blocked.

## Goals

1. A world is baked once, explicitly, from a recipe; the baked terrain and its hash are what every test loads.
2. Shape prechecks run at bake time and a failing precheck refuses the bake with the check id, the measured value and the margin.
3. Each world declares which prechecks apply to it; the library knows all five.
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

## Acceptance Criteria

1. **Recipes.** A recipe is `{id, displayName, preset, seed, size, prechecks[]}` (plain struct). The shipped table (CoW data, not Draoi) holds `coast_range` = highlands / 7 / Small and `dry_interior` = continental / 11 / Small, each with its declared precheck ids. Unknown precheck id in a recipe is rejected with the id named.
2. **Prechecks.** Five pure functions over terrain: `ocean_present`, `coast_band`, `interior_far_from_water`, `ridge_crosses_wind`, `lowlands_downstream`. Each returns `{id, passed, measured, threshold, margin}`. The two wind prechecks take the prevailing wind direction as an input argument (the library does not read weather configuration). Thresholds come with the recipe or a defaults struct, never hard-coded in the check.
3. **Bake.** `BakeWorld(recipe, windInput)` generates the terrain, runs exactly the recipe's declared prechecks, and returns `BakeResult`: success with the terrain, the content hash and all precheck results, or failure naming the first failing precheck (id, measured value, margin) with all results listed. No file is written by the library.
4. **Determinism.** Baking the same recipe twice in one process gives an identical hash and an identical serialised terrain (byte for byte).
5. **Hash.** The recorded hash is the content hash of the serialised baked world, the same value `BakedWorld::hash` carries (Feature 3). It is computed in one place.
6. **Explicit re-bake.** The CoW bake command is the only writer. It reports old hash, new hash and per-precheck results, and refuses a failing bake without touching existing files. Testbed menus and the Inspector never expose it (PD-015).
7. **On-disk shape.** A bake writes `Global/WorldGen/Baked/<id>.wld.json` (existing `cow.world` format, via the existing writer) and rewrites `Global/Worlds/<id>.cowworld` with `terrain: {baked: ...}` and the recorded hash. Bundle ids are unchanged, so WeatherTestbed rows 23 and 25 need no change.
8. **Regression tests.** For each shipped world: it loads through the real `IBakedWorldSource`, its loaded terrain hash equals the recorded hash, and its declared prechecks pass on the loaded terrain. A mismatch names the world, both hashes and the failing precheck.
9. **Negative tests.** For each precheck, a hand-built terrain lacking the feature fails that precheck with its id and a measured value on the failing side of the threshold; a terrain with the feature passes.
10. **Sizes.** Both worlds are Small only; asking for another size in a recipe is rejected with a clear error until a consumer needs it.
11. **Layering.** The library has no module, no singleton, no CoW include; `dia check deps` and `dia check arch` pass.

## API Design

```cpp
namespace Draoi::HexWorld::SimRunner::Bake
{
    struct Recipe
    {
        Dia::Core::StringCRC            id;
        Dia::Core::Containers::String64 displayName;
        Dia::Core::Containers::String64 preset;      // World Generation preset id
        uint64_t                        seed = 0;
        uint32_t                        size = 0;    // Small only in version 1
        Dia::Core::Containers::DynamicArray<Dia::Core::StringCRC> prechecks;   // declared ids
    };

    struct PrecheckResult
    {
        Dia::Core::StringCRC id;
        bool   passed = false;
        double measured = 0.0, threshold = 0.0, margin = 0.0;
    };

    struct WindInput { float prevailingRadians = 0.0f; };   // caller derives it (PrevailingDirection)

    struct BakeResult
    {
        bool success = false;
        Dia::Core::Containers::String256 error;             // first failing precheck, with id + values
        uint64_t hash = 0;
        std::unique_ptr<IWorldView> terrain;                // empty on failure
        Dia::Core::Containers::DynamicArray<PrecheckResult> prechecks;
    };

    BakeResult BakeWorld(const Recipe&, const WindInput&);
    PrecheckResult RunPrecheck(Dia::Core::StringCRC id, const IWorldView&, const WindInput&);
}
```

Names are indicative; the plan fixes them against the existing `DraoiHexWorldTerrain` and `BakedWorld.h` types. Public types use Dia containers (PD-004); STL only in `Testing/`.

## Tasks

| # | Task | Description |
|---|------|-------------|
| 1 | Prechecks | Five pure functions + thresholds struct; negative/positive tests on hand-built terrain (ACs 2, 9) |
| 2 | Recipe and BakeWorld | Recipe struct and validation; generate via `TerrainGenerator`, run declared prechecks, hash; determinism test (ACs 1, 3-5, 10) |
| 3 | CoW recipe table and bake command | Shipped recipe data, one editor-only shared command that writes `.wld.json` + terrain-only `.cowworld` with the hash, refuses failing bakes, reports old/new hash (ACs 6, 7) |
| 4 | First bake | Run the command for both worlds, review the hash and precheck report with the user, commit the baked files (the re-bake review gate) |
| 5 | Regression tests | Real-source load + hash + declared-prechecks test per shipped world (AC 8) |
| 6 | WeatherTestbed re-run | WeatherTestbed rows 25 and 35 re-run on the baked ids; E2E `cow/weathertestbed` green |
| 7 | Gap audit and close-out | AC map, edge tests, `dia check deps` / `arch`, precommit; system spec Features table updated |

## Binding Decisions

| ID | Decision | How this feature complies |
|---|---|---|
| PD-004 | No STL containers in public APIs | Public types above use Dia containers and `String*`; STL stays in `Testing/`. |
| PD-009 | Generated output under `out/<App>/` | The library writes nothing. The bake command is a deliberate source-asset write (the same exception `cow.world.terrain.bake` already has), editor-called only; test reports still go under `out/`. |
| PD-011 / PD-012 / PD-013 | Draoi: layers point down, no modules, scheduler-agnostic | A plain library inside the existing SimRunner package; the CoW command and recipe data live in CoW. |
| PD-015 | Testbeds load bundles, only the editor authors | The bake command is editor-only; `SLOW_` and testbeds only load and verify. |
| SimRunner SD (Decision 4) | Kit never depends on DraoiHexWorldAssetBundle | The library returns a plain `BakeResult`; CoW writes the files. |

New package dependency to confirm: `DraoiHexWorldSimRunner` gains `DraoiHexWorldTerrain` (Draoi to Draoi, downward). `dia check deps` and `dia check arch` verify it.

## Open Design Questions

1. **Where does the wind input come from?** The wind prechecks take a prevailing-wind angle. The caller must derive it from the sidecar's band and the world's latitude with `PrevailingDirection`. Is one global angle per world enough (the weather's wind varies with latitude), or should the precheck take the weather's band config and compute it per cell? Starting position: one angle taken at the map's mid latitude, recorded in the report; revisit if `ridge_crosses_wind` proves too coarse.
2. **Hash definition.** The hash must be stable across platforms and independent of float formatting. Starting position: hash the serialised `.wld.json` bytes the existing writer produces, so the recorded hash is checkable from the file alone. Confirm `WorldFiles`' output is deterministic (key order, float text) before relying on it; if not, the writer is fixed first.
3. **Do the two worlds actually pass the five prechecks today?** `dry_interior` is continental/11 and `coast_range` highlands/7, picked for the old recipe bundles, never scouted against the five prechecks. If either fails, the options are re-pick the seed (the old scout, small) or relax that world's declared list. Task 4 surfaces this before anything is committed.
