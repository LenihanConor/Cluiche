# Report: Draoi tests that depend on CoW

**Parent:** @docs/specs/applications/dia/systems/diatestsuites/diatestsuites.md
**Status:** Report (2026-12-05). Found during Feature 2 task 2. No decision taken yet.

## What was found

`placement.md` placed 59 files in `DraoiTests` by their `#include` lines. Building the exe showed that **37 of them can't run without CoW**, even though none includes a CoW header. They are the 37 files now in `CoWTests` (task 2 note). They hold **756 tests** (about 4% of the suite, against 341 that stayed in `DraoiTests`).

The coupling is a runtime injection, not an include:

- `Cluiche/CoW/Tests/CoWTestAssetPaths.cpp` has a static initializer. It calls `SetTestAssetPaths` (paths to CoW's shipped `strata.json`, `biomes.json`, `biomes_extra.json`) and `SetTerrainTestConfig` (CoW's step-seed names, node-kind ids, guarantee spec and terrain rules sidecar).
- The Draoi test helpers (`DraoiHexWorld/Testing/BiomeTestRegistry.h`, `DraoiHexWorldTerrain/Testing/TerrainTestHost.h` and everything that includes them, including `WeatherTestTerrains.cpp`) read that injected config. With nothing injected they print "asset path not set" and **abort the whole exe**.
- The include scan can't see this. A runtime check is the only reliable test (`DraoiTests` crashed on `TestWeatherPreset`).

The helpers are already designed for this: they are "neutral" and the host application supplies the data. So Draoi's tests are, by design, tests of Draoi *with a host's data*. Today the only host is CoW.

Three more files outside the 37 name CoW folders directly, which the new `test.path-literal` arch rule caught: `TestBiomeLiterals` (scans the CoW source tree), `TestWeatherInfluenceCatalogue` (reads `Cluiche/Assets/CoW/Global/Weather/influence_kinds*.json`) and `TestWorldShapePreset` (reads the CoW world-gen presets). They were moved to `CoWTests` too (task 3 follow-up), leaving `DraoiTests` with 19 files and 341 tests. Option B would not bring these three back.

## Two kinds of coupling

| Kind | Files | Tests | What it needs from CoW |
|---|---|---|---|
| **Data paths only** (biome registry, weather terrains) | 29 | 611 | The *paths* of shipped `biomes.json`, `strata.json` (and the extra-biomes fixture). No CoW code |
| **Terrain config** (terrain host, regions, sites, navigation, validation, influence book) | 8 | 145 | The above, plus CoW *code constants*: `CoWStepSeedNames()`, `CoWNodeKindIds()` (CRC strings such as `"CoW.Node.Corridor"`), the shipped guarantee spec and the terrain rules sidecar |

The 8 terrain files: `TestBiomeRegistryEdge`, `TestNavigationQuery`, `TestReachabilityValidator`, `TestRegionsAndSitesTypes`, `TestSiteRules`, `TestStratumTable`, `TestTerrainTestHost`, `TestWeatherInfluenceBook`.

Seven of the 37 also read CoW assets directly (`Cluiche/Assets/CoW/Global/Weather/Presets`, `.../WorldGen/Presets`, the weather and biome schemas): `TestBiomeRegistryData`, `TestWeatherGoldens`, `TestWeatherInfluenceBook`, `TestWeatherPreset`, `TestWeatherRegression`, `TestWorldGenSchema`, `TestWeatherSidecar`.

## Should they depend on CoW?

**Not on CoW code, and the layer rule agrees.** Draoi is "reusable gameplay library, no one game's content, needs a credible second consumer". A Draoi test that links CoW code would make Draoi depend on its first consumer.

**Depending on CoW's shipped data is a weaker case, but it is still a smell:**

- *For:* the tests prove Draoi works with the data a real game ships. The weather goldens and regression tests catch a data change that would break the game. That is useful.
- *Against:* it is a CoW integration test filed under Draoi. Changing CoW's biomes can fail a Draoi test. A second game would have to supply the same values to run them. And the goal ("work on Dia independent of CoW") is not helped either way, because the dependency is Draoi to CoW, not Dia to CoW.
- *Cost of the status quo:* `dia run googletest --layer draoi` covers only 398 tests. Anyone changing Draoi weather or terrain code must also run `--layer cow` to see its main coverage. CoWTests also rebuilds when Draoi changes, which it would do anyway.

My view: Draoi's logic tests should not need a game's data, and shipped-data checks belong in `CoWTests`. But the first is a test-data project, not a migration step.

## Options

| | What | Effort | Result | Risk |
|---|---|---|---|---|
| **A. Leave in CoWTests** (current) | Nothing more | None | `DraoiTests` 19 files / 341 tests. 756 Draoi tests run under `--layer cow` | None. Honest about today's coupling |
| **B. Host in DraoiTests, CoW data by path** | Add `DraoiTestAssetPaths.cpp` to `DraoiTests` (about 15 lines). It sets the biome and strata paths to the CoW assets. Move the 29 data-path files back. The 8 terrain files stay in `CoWTests` | Small: one file plus a re-peel of 29 files | `DraoiTests` about 51 files / about 1,009 tests, builds with no CoW code. Still reads CoW *data*, so a CoW data change can fail a Draoi test | Low. Must check each of the 29 passes in `DraoiTests` (the weather tests also read preset files) |
| **C. B plus a Draoi-owned terrain config** | `DraoiTests` supplies its own terrain config using its own constants. Needs a guarantee spec and rules sidecar that don't come from CoW, so Draoi-owned copies of those data files | Medium: new data files, and goldens that hash CoW content (`weather_pipeline.golden.json`) must be re-baselined | All 37 files in `DraoiTests`. But the constants and data are copies, so they can drift from what CoW ships | Medium: duplicated content, golden re-baselines |
| **D. Draoi-owned test datasets** | Small neutral biome, strata, guarantee and rules datasets under `Draoi/*/Testing/Data/`. Draoi tests assert on those. CoW's shipped data is checked by a few CoWTests data tests | Large: rewrite expectations in about 756 tests, re-baseline every weather golden | Draoi fully independent of any game. The right end state if Draoi gets a second consumer | High. The weather goldens encode CoW's content today |

## Recommendation

1. **Finish the peel as it stands (option A)** so the migration stays a pure move with a known test count.
2. **Then do option B as a follow-up row**: it is one small file and recovers about 611 tests for `--layer draoi` with no CoW code in the exe. It also checks the claim in this report, that those 29 files need paths only.
3. **Leave C and D as a backlog row** ("Draoi-owned test datasets"), to be scheduled when Draoi gets its second consumer or a Draoi change needs to be tested without CoW's data. Not worth doing speculatively (the layer rule says no extraction without a credible second consumer).

I have not tried B. The 611/145 split comes from scanning the sources, not from running them under `DraoiTests`.


## Decision (2026-12-05)

Option B was rejected: its host file would put `Cluiche/Assets/CoW` path literals in `DraoiTests` and break `--layer draoi` without CoW data. Option D is chosen, with the existing CoW-config tests kept in `CoWTests` to check CoW's shipped data and constants. Tracked as a backlog system row.
