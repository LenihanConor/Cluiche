**Spec:** @docs/specs/applications/draoi/systems/draoitestdatasets/cow-checks-and-boundary-guard.md
**Status:** Done

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Record BEFORE counts | AC 7 baseline | Done | sonnet | draoi 1030, cow 2815 (sum 3845, from the Feature 3 plan); dia and cluiche untouched |
| 2 | CoW loader tests: biomes, strata + sidecar, node-kind and seed-name constants vs guarantee spec | `CoWShippedBiomes*`, `CoWShippedStrata*`, `CoWNodeKindConstants*`, `CoWSeedNameConstants*` (13 tests, 8 negative) | Done | sonnet | `Cluiche/CoW/Tests/Draoi/TestCoWShippedData.cpp` |
| 3 | CoW weather: every shipped preset parses, resolves and applies; malformed copies fail | `CoWWeatherPresets*` (2) | Done | sonnet | `Draoi/TestCoWWeatherShipped.cpp` |
| 4 | CoW weather golden over shipped terrain, shipped parameters and one preset, regenerated with `DIA_UPDATE_GOLDEN=1` | `CoWWeatherGolden*` (2) | Done | sonnet | `Golden/weather_pipeline.golden.json`; passes twice without the env var |
| 5 | Extend `test.path-literal` to Draoi Testing folders and DraoiTests; python tests | `test_arch_test_suites.py` (4 new, 18 total) | Done | sonnet | `check_draoi_boundary` in `arch_test_suites.py` |
| 6 | Wire the rule into `dia docs precommit`; fix the trivial existing violations | precommit "Draoi test boundary" OK | Done | sonnet | see Notes 4 |
| 7 | Verify ACs 1-7 | Quoted runs | Done | sonnet | |

## Notes

1. **Coverage already in CoWTests (not duplicated, AC 1).** guarantees.json load plus malformed copies: `TestGuaranteeSpec`. terrain_rules.schema.json: `TestTerrainRulesSidecar` (shipped load, broken-sidecar negative). World-gen presets: `TestWorldShapePreset` (shipped load, bad envelope, version, id). Influence kinds: `TestWeatherInfluenceCatalogue`. Biome and world-gen schemas: `TestWorldGenSchema`. Preset catalogue: `TestWeatherPresetCatalogue`. New tests fill biomes, strata + sidecar, constants and weather presets.
2. **Finding.** `coastal_storm` and `drought` cannot be applied to a generated default world (seed 1): `forcings[1].direction: no inland direction for selector` (the inland wind direction cancels on an ocean-ringed world). The apply test therefore uses the shared `MakeCoastRange` terrain with the shipped parameters and registry; the golden uses the generated shipped terrain with `rain_shadow`. Shipped data not edited; flagged for the owner of the preset data.
3. **Counts (AC 7).** Before: draoi 1030, cow 2815, sum 3845. After: draoi 1030, cow 2832 (+17), sum 3862. dia and cluiche layers not re-run (nothing touched there; only comments in Draoi Testing headers changed).
4. **Guard scope (ODQ 1).** Scans every non-binary file under `Draoi/**/Testing/**` and `Draoi/Tests/**` except `.filters`, `.vcxproj`, `.md`, and `out`/`bin`/`x64` folders. Case-sensitive: `Cluiche/` path, CoW header include, `CoW`, and Hearth/Nexus/Throne/FirstShores/WildReaches/AncientInteriors. Lowercase `cow.` format ids and `applications/cow` spec paths pass. Existing violations fixed (comments and one diagnostic string): `StratumTestIndices.h`, `BiomeTestRegistry.h`, `BiomeTestGrids.h`, `RegionTestWorlds.h`, `WeatherTestFixtures.h`, `TestValidationTypes.cpp` (Hearth/Nexus -> SiteA/SiteB, same string both sides of the assertion).
5. **AC 3.** A temporary `Draoi/HexWorld/DraoiHexWorld/Testing/ZZTmpViolation.h` (CoW include plus `Cluiche/` literal) made `dia check arch` print two `test.path-literal` violations with file and line and exit 1; removed, `dia check arch` then exits 0 (0 violations). AC 5: `dia docs precommit` prints `OK    Draoi test boundary` (new check 7).
6. **Process.** Transient LNK1104/MSB6003 from other sessions; re-run succeeded. Golden regenerated in a single process (`--shards 1`).
