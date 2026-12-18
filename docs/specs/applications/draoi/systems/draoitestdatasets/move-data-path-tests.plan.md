**Spec:** @docs/specs/applications/draoi/systems/draoitestdatasets/move-data-path-tests.md
**Status:** Done

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Record BEFORE counts (`--layer draoi`, `--layer cow`, 2 shards) | AC 3 baseline | Done | sonnet | Draoi 350, cow 3494 |
| 2 | Author Draoi weather fixtures under `DraoiHexWorldWeather/Testing/Data/` (5 presets, weather_parameters sidecar copy) | Loaded by tasks 4-5 | Done | sonnet | |
| 3 | `git mv` files that need no CoW data (and fix any CoW include), update both vcxproj and filters | Scoped filter runs | Done | sonnet | |
| 4 | Repoint and move the files that read CoW assets (BiomeRegistryData, WeatherPreset, WeatherRegression, WeatherSidecar, FieldContributions, WeatherGoldens) | Scoped filter runs | Done | sonnet | |
| 5 | Move goldens to `DraoiTests/Golden/`, regenerate on neutral data (GoldenStore flow) | Golden tests | Done | sonnet | |
| 6 | Verify ACs 1-7 (greps, counts, AC 5 hand check, final `--layer draoi` and `--layer cow`) | Quoted counts | Done | sonnet | |

## Notes

1. **Counts (AC 3).** Before: `--layer draoi` 350, `--layer cow` 3494 (3485 passed, 9 skipped). After: draoi 884 (+534), cow 2960 (-535 moved, +1 new CoW file below, net -534); sum 3844 before and after.
2. **Moved (25 files, 534 tests):** TestBiomeRegistry, TestBiomeRegistryData, TestBiomeRegistryLoad, TestFieldContributions, TestHexWorldSaveCodec, TestInfluencePreviewUpdate, TestTerrainTypes, TestWeatherDeterminism/Edges/Forcing/Goldens/InfluenceDeterminism/Initialise/Integration/Lapse/Lifecycle/Orographic/Passes/Perf/PrecipMelt/Preset/PresetApply/Regression/Transport, and `Weather/TestWeatherSidecar` (to `DraoiTests/Weather/`). Goldens `weather_pipeline.golden.json` and `weather_layers.golden.json` moved to `DraoiTests/Golden/`.
3. **Left in CoWTests (AC 4):** `TestWeatherInfluenceCatalogue` (30 tests, reads CoW `influence_kinds.json`), `TestWorldShapePreset` (26, CoW world-shape presets), `TestBiomeLiterals` (1, CoW biomes), `TestWorldGenSchema` (12, validates CoW's WorldGenTestbed `worldgen.schema.json` and `biomes.schema.json`), and the 8 Feature 3 terrain-config files. All guard CoW shipped data or belong to Feature 3. The spec's "29 files / 611 tests" counted these; 25 moved.
4. **Split:** `WeatherPresetShipped.CatalogueListsAllFivePresets` read the CoW asset catalogue, so it moved out of `TestWeatherPreset.cpp` into new `CoWTests/Draoi/TestWeatherPresetCatalogue.cpp` (same test, same body). The other `WeatherPresetShipped*` tests now load the Draoi-owned preset copies.
5. **New fixtures:** `Draoi/HexWorld/DraoiHexWorldWeather/Testing/Data/Presets/*.weather_preset.json` (5 verbatim copies of the CoW presets; the preset names are generic weather scenarios, `format` kept as `cow.weather_preset` because the loader requires it) and `weather_parameters.schema.json` (copy, "Cluiche addition" wording changed to "local addition"). The `Presets` and sidecar copies are now Draoi-owned; drift from CoW's copies is intentional and Feature 4 checks CoW's own.
6. **Repointed:** TestBiomeRegistryData reads `DraoiHexWorld/Testing/Data/biomes.json`; TestWeatherPreset and TestWeatherRegression read the Draoi presets; TestWeatherSidecar reads the Draoi sidecar copy; TestFieldContributions uses `Draoi::HexWorld::Testing::TestSession`, `NeutralGuaranteeSpec()`, `NeutralNodeKindIds()` instead of the CoW session helper.
7. **Changed literals (AC 7):** strata names in inline biome fixtures `FirstShores/WildReaches/AncientInteriors` -> `Shore/Reach/Interior` (TestBiomeRegistry, TestBiomeRegistryData comment, TestBiomeRegistryLoad, TestFieldContributions, TestHexWorldSaveCodec); `CoW.Site.DynastyStart` (a non-protected kind) -> `NeutralSiteKinds::C()` in TestFieldContributions. Goldens: golden dumps path `Cluiche/out/Draoi/golden-dumps` -> `out/Draoi/golden-dumps`. No numeric expectation changed.
8. **Goldens (AC 5):** both golden files run on hand-built Draoi worlds (`WeatherTestTerrains`, `MakeTestParams`), so they never depended on CoW data; regenerating with `DIA_UPDATE_GOLDEN=1` produced byte-identical hashes (only line endings differ in the working copy). Hand check: temporarily `meltRate` 4.5 -> 4.4 in `MakeTestParams` failed WeatherGolden.Small52Weeks, Small52WeeksForced, FixedRange17ExecutorMatchesSerialGolden and WeatherPresetGolden.FivePresetsTenFieldsMatchGolden; reverted. The CoW golden over shipped data is Feature 4.
9. **Perf (ODQ 2):** `TestWeatherPerf` and `TestWeatherRegression` already run on Draoi-owned `WeatherTestTerrains` (66x42 and larger), so they moved unchanged.
10. **Process notes:** `dia run` intermittently failed with LNK1104 on shared libs while another session was rebuilding Dia; re-running succeeded. Not caused by this feature.
11. **Gaps:** CoW's shipped presets and sidecar are no longer exercised by a loader test until Feature 4 (the five "AllFivePresetsLoad" checks now run on the Draoi copies). Dropped: not a new row, Feature 4 already owns it.
