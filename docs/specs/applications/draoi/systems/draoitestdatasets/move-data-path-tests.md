# Feature Spec: Move the Data-Path Tests

**Parent:** @docs/specs/applications/draoi/systems/draoitestdatasets/draoitestdatasets.md
**Status:** `Approved` (2026-12-05, user)
**Feature #:** 2
**Depends on:** Feature 1

## Summary

Move the 29 biome-registry and weather test files (611 tests) from `CoWTests` back to `DraoiTests`. They need only data paths, so they run on the Feature 1 datasets. Weather goldens are re-baselined on neutral data.

## Problem

These files test Draoi code but sit in `CoWTests` because their data came from CoW. Seven also read CoW assets directly (weather presets, world-gen presets, schemas, influence catalogue).

## Goals

1. All 29 files build and pass in `DraoiTests` with no CoW dependency.
2. Weather goldens guard the algorithm on neutral data and live under Draoi.
3. Draoi-owned weather preset and influence fixtures replace CoW file reads.

## Non-Goals

1. The 8 terrain-config files (Feature 3).
2. Checks of CoW's shipped presets, catalogue or schemas (Feature 4).
3. Changing test logic that does not name CoW content.

## Design

- Move with `git mv` into `Draoi/Tests/DraoiTests/`, update both vcxproj/filters (`dia docs vcxproj-add`), remove from `CoWTests`.
- Fixtures: `DraoiHexWorldWeather/Testing/Data/` gets neutral presets, a small influence-kinds file and a weather schema copy. Files that read `Cluiche/Assets/CoW/...` (`TestBiomeRegistryData`, `TestWeatherGoldens`, `TestWeatherPreset`, `TestWeatherRegression`, `TestWeatherSidecar`, `TestWorldGenSchema`, and the influence book/catalogue pair) are repointed. A file whose purpose is to validate CoW's shipped file (`TestWeatherInfluenceCatalogue`, `TestWorldShapePreset`, `TestBiomeLiterals`) is not moved; it stays and is covered by Feature 4.
- Goldens: `weather_pipeline.golden.json` and any others move to `DraoiTests/Golden/`, regenerated on the neutral terrains, with the existing `GoldenStore` regenerate flow. Each golden's dataset must still exercise the pass it guards (ODQ 1 in the system spec).
- Each moved file is checked with a scoped filter run before the next.

## Acceptance Criteria

| # | Criterion |
|---|---|
| 1 | The 29 files exist under `DraoiTests`, none under `CoWTests/Draoi`; both projects build |
| 2 | No moved file contains `Cluiche/Assets`, `Cluiche/CoW` or a CoW include |
| 3 | Test count: `--layer draoi` gains the moved tests (611 minus any left in CoW by AC 4); `--layer cow` loses exactly the same number; the totals before and after match |
| 4 | A file that turns out to guard CoW data stays in `CoWTests` and is listed in the plan notes with the reason |
| 5 | Each weather golden is regenerated on neutral data; a deliberate one-parameter change in the guarded pass fails its golden (checked once by hand, not a mutation sweep) |
| 6 | `dia run googletest --layer draoi` passes; no `DISABLED_`, `GTEST_SKIP` or hollow test introduced |
| 7 | No test is weakened to pass: an expectation changes only where it named CoW content, and the plan note says which |

## Binding Decisions

| ID | Decision | Compliance |
|---|---|---|
| PD-011 | Layers point down only | Moved tests reference only Draoi and Dia |
| SD-DTS | DiaTestSuites per-layer suites and filter routing | Files go to the owning suite; filters route automatically |

## Open Design Questions

1. **Golden sensitivity** (system ODQ 1): neutral terrains may be smaller than CoW's; each golden's dataset is chosen per pass in the plan.
2. **Perf and `SLOW_` tests** (`TestWeatherPerf`, regression) may assume CoW-sized worlds; they keep their size via Draoi-owned larger terrains, or stay in CoW if they measure shipped content. Decide at the file.
