# Plan: DraoiHexWorldSimRunner Check Kit (Feature 1)

**Spec:** @docs/specs/applications/draoi/systems/draoihexworldsimrunner/check-kit.md
**Status:** In Progress

Moves WeatherTestbed F2's built kit types into the new Draoi package. Each CoW `.cpp` that tests compile needs a `CoWTests.vcxproj` `ClCompile` entry; Draoi sources need entries in `DraoiTests.vcxproj` only if tests compile them directly (check how `DraoiHexWorldWeather` is consumed by `DraoiTests` first).

## Implementation Patterns

- Package folder `Draoi/DraoiHexWorldSimRunner/`, vcxproj modelled on `Draoi/DraoiHexWorldWeather/DraoiHexWorldWeather.vcxproj`; solution folder per `dia check sln-sync`; module doc `dia.draoi.hexworldsimrunner.architecture.module.md` (YAML `dia.module.v1`, layer draoi), listed in `Draoi/dia.draoi.root.architecture.module.md` `dependent_modules`.
- Namespace `Draoi::HexWorld::SimRunner`. Files: `CheckTypes.h`, `WorldSimTrace.h` (`IWorldSimTrace`, `IRegionMap`, `IWorldView`), `CheckGuards.h/.cpp` (`EvaluateWithGuards`), `Testing/ScriptedTrace.h`, `Testing/InMemoryWorldView.h`.
- Layer ids: `using LayerId = Dia::Core::StringCRC;` `CheckRequirements.layers` is a Dia `DynamicArrayC<LayerId>` (or fixed small array type used elsewhere in Draoi); no bitmask.
- Public API uses Dia containers and `String*` (PD-004); STL only inside `Testing/` and private implementation.
- CoW keeps: `WeatherLayer` enum plus a `constexpr` table to ids and `WeatherTerrainView : IWorldView` in `Cluiche/CoW/Shared/Weather/WeatherTestbed/`; `SeasonOfWeek` and later helpers/checks use the Draoi types.
- Tests: kit tests live in `Draoi/Tests/DraoiTests/` (suite prefix `SimRunner`), CoW tests keep suite prefix `WeatherTestbed*`.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | Scaffold the `DraoiHexWorldSimRunner` package: vcxproj + filters, solution entry, project references from `DraoiTests`, `CoW`, `CoWTests` (follow how `DraoiHexWorldWeather` is wired), module doc, root module-doc `dependent_modules`, one empty header and a smoke test `SimRunnerPackage.Links` | Builds; `dia check deps`, `dia check arch`, `dia check sln-sync` report nothing new | Done | sonnet | Mechanical but cross-project; no new ProjectReference beyond those three. Layer rule: Draoi may not include CoW; Package scaffolded by hand from Weather pattern (scaffold tool is submodule-only); refs DraoiTests, CoW, CoWTests; deps 168 OK, arch 0 violations; smoke test passes. CluicheTests not referencing it yet |
| 1 | RED then GREEN: move `CheckTypes.h`, `WeatherTrace.h` (to `WorldSimTrace.h`), guards and `Testing/ScriptedTrace.h` into the package with `StringCRC` layer ids and `IWorldView` + `InMemoryWorldView`; move the 20 ScriptedTrace and 14 guard/harness tests from `CoW/Tests/Weather/TestS25{Helpers,Checks}.cpp` to `DraoiTests` | AC 1-4; tests moved unchanged in meaning; RED first (tests compile-fail against missing types), then GREEN | Done | sonnet | Do not edit weather-specific tests (`SeasonOfWeek`, calendar agreement) in this task. Layer-by-name `Pending` detail: "needs layer weather.temperature in week 4"; 39 SimRunner tests pass (2 shards); deps 168 OK, arch 0. WorldInfo has no size (WorldSize is terrain-package only; revisit in runner feature). Old CoW copies still present until task 2 |
| 2 | RED then GREEN: CoW side: `WeatherLayer` to id table (single `constexpr` table, test it covers all 10 layers and every id appears in `Assets/CoW/Global/Weather/weather_layers.schema.json`), `WeatherTerrainView : IWorldView`, delete the old CoW copies, rewire `WeatherTestbedHelpers` and `SeasonOfWeek` tests to include the Draoi headers; remove `CheckTypes.h`/`WeatherTrace.h`/`ScriptedTrace.h`/`WeatherTestbedWeatherChecks.*` kit parts from CoW and from both vcxprojs | AC 5, 6; CoW scoped tests pass | Not Started | sonnet | `WeatherTestbedWeatherChecks.h/.cpp` keeps `AllChecks()` (the CoW registry) but includes the Draoi `ICheck` |
| 3 | Exhaustive pass: gap audit of the 7 ACs, edge tests (empty layer list, unknown layer id, duplicate ids, requirements with zero weeks), observation opportunity scan (kit is pure: expect nothing) | Edge tests pass | Not Started | sonnet | No mutation checks (project rule) |
| 4 | Scoped verification: `dia run googletest --layer draoi --filter="SimRunner*" --shards 2`, `dia run googletest --layer cow --filter="WeatherTestbed*" --shards 2`, `dia check deps`, `dia check arch`, `dia docs precommit` | All pass | Not Started | haiku | Report pass/fail only |
| 5 | Close-out: plan rows Done, `dia docs spec-done` is NOT run (system spec has more features); update system spec Features table row 1 to Done; update WeatherTestbed F2 plan: tasks 1-2 note "moved to DraoiHexWorldSimRunner", rows 7-16 now target the Draoi types | Docs updated | Not Started | haiku | |
