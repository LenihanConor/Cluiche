# Feature Spec: DraoiHexWorldSimRunner Check Kit (Feature 1)

**Parent:** @docs/specs/applications/draoi/systems/draoihexworldsimrunner/draoihexworldsimrunner.md (Feature 1)
**Status:** `Done` (2026-12-06)
**Gameplay Domains:** world generation, weather

## Summary

Create the `DraoiHexWorldSimRunner` Draoi package and move WeatherTestbed Feature 2's already-built kit types into it, generalised to `StringCRC` layer ids (system spec decision 1). This is a mechanical move plus one generalisation; behaviour is unchanged. CoW's weather code becomes the first consumer.

## Goals

1. New plain-library package `Draoi/HexWorld/DraoiHexWorldSimRunner/` (vcxproj, filters, module doc, `Testing/`), registered in the solution, referenced by `DraoiTests` and by `CoW`/`CoWTests`.
2. Moved and renamed into namespace `Draoi::HexWorld::SimRunner`: `CheckKind`, `CheckState`, `CheckResult`, `CheckRequirements`, `CheckInputs`, `ICheck`, `EvaluateWithGuards` (now a free function in the kit), the trace interface (`IWorldSimTrace`, `IRegionMap`) and `ScriptedTrace` (in the package's `Testing/`).
3. Layers are `StringCRC` ids: `CheckRequirements.layers` becomes a short list of ids (Dia container) replacing the `uint32_t` bitmask and `LayerBit()`; `IWorldSimTrace` takes a layer id. A `LayerSet` declares the ids an adapter or check uses.
4. `WorldInfo` stops naming `WeatherTerrain`: it carries a pointer to a small `IWorldView` interface (the terrain reads the checks need) so the kit does not depend on `DraoiHexWorldWeather`. The Weather-specific fields (storm release week, spawn cell, hold weeks) move to a per-check `SetupInfo` struct owned by the weather checks in CoW.
5. The 35 existing F2 tests (`WeatherTestbedHelpers*` kit tests, `WeatherTestbedChecks*`) move to `DraoiTests` where they test kit code, and the CoW weather code keeps tests for what stays (`SeasonOfWeek`, later helpers and checks) against the new types.
6. `dia check deps` and `dia check arch` pass; Draoi still includes nothing from CoW.

## Non-Goals

- `BaselineStore`, edge-case table, report writer, verdict rule, runner, adapter (Features 2-4).
- Any change to check semantics or to the weather-specific helpers (`SeasonOfWeek`, distance, aggregates, storm tracker): they stay in CoW.

## Design

- Package depends only on Dia (DiaCore containers, strings, CRC) and `DraoiHexWorld` core. **No dependency on `DraoiHexWorldWeather`** (the Weather adapter in Feature 4 adds that).
- `WeatherLayer` stays in CoW as an enum mapped to ids by a `constexpr` table (`weather.precipitation`, ...). The 10 names follow the DraoiHexWorldWeather layer schema (`weather_layers.schema.json`).
- Terrain access: the checks read terrain through `IWorldView` (cell count, neighbours via the existing hex helpers, elevation/water/region reads they need today). The weather checks cast nothing; CoW supplies a `WeatherTerrainView` adapter.
- Files in the package: `CheckTypes.h`, `WorldSimTrace.h`, `CheckGuards.h/.cpp`, `Testing/ScriptedTrace.h`, `DraoiHexWorldSimRunner.vcxproj(.filters)`, `dia.draoi.hexworldsimrunner.architecture.module.md`.

## Acceptance Criteria

1. The package builds (Debug and Release) and is referenced by `DraoiTests`, `CoW` and `CoWTests`; `dia check deps` and `dia check arch` report no new violation.
2. No file under `Draoi/HexWorld/DraoiHexWorldSimRunner/` includes anything from `Cluiche/` or from `DraoiHexWorldWeather`.
3. Every moved test passes unchanged in meaning: the ScriptedTrace builder tests (20), the guard/harness tests (14) and the harness meta test still fail on a check with no pass+fail row.
4. `CheckRequirements` carries a list of `StringCRC` layer ids; a check requiring a layer the trace lacks returns `Pending` naming the layer by its string.
5. `WeatherLayer` to id mapping is a single table with a test that it covers all 10 layers and every id matches an entry in the layer schema file.
6. The CoW weather code (`SeasonOfWeek` and its calendar test) compiles and passes against the moved types.
7. `dia run googletest --layer draoi --filter="SimRunner*"` and `--layer cow --filter="WeatherTestbed*"` both pass with per-shard counts reported.

## Binding Decisions

PD-004 (public API uses Dia containers; STL allowed in `Testing/` helpers, as F2's `ScriptedTrace` does), PD-011/012/013 (plain Draoi library, no CoW include, scheduler-agnostic), system decisions 1 and 3 (StringCRC ids; move now).

## Open Design Questions

1. **`IWorldView` breadth.** Which terrain reads the nine checks need is only partly known (rows 7-15 are not written). Start with the reads F2's helpers and the guard code use (cell count, region id, elevation, ocean/water flags, neighbours) and grow it additively per check task; any addition to `IWorldView` after Feature 1 is a kit change reviewed here.
2. **Where `ScriptedTrace`'s terrain editing goes.** It has `MutableTerrain()` today; the view-based version needs a simple in-memory terrain implementation of `IWorldView` for tests, shipped in `Testing/`.

## Tasks

1. Scaffold the package (project, filters, sln, references, module doc). Mechanical.
2. Move `CheckTypes.h`, `WeatherTrace.h`, `Testing/ScriptedTrace.h`, guards into the package; rename namespace; layer ids; `IWorldView`. TDD: move tests first (RED against missing package), then GREEN.
3. CoW adapter: `WeatherLayer` id table, `WeatherTerrainView`, rewire `WeatherTestbedHelpers`/tests.
4. Exhaustive pass, observation scan, scoped verification (`dia check deps`, `dia check arch`, `dia docs precommit`).
