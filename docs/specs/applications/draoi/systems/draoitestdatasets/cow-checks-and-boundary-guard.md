# Feature Spec: CoW Shipped-Data Checks and Boundary Guard

**Parent:** @docs/specs/applications/draoi/systems/draoitestdatasets/draoitestdatasets.md
**Status:** `Approved` (2026-12-05, user)
**Feature #:** 4
**Depends on:** Features 2 and 3

## Summary

Keep `CoWTests` checking what CoW ships, now that the logic tests have moved, and add a guard that stops the coupling returning.

## Problem

Once the 37 files move, CoW's shipped data (`biomes.json`, `strata.json`, guarantees, weather presets, influence kinds, world-gen presets, schemas) is no longer exercised by the Draoi logic tests. Nothing would stop a Draoi test from reaching into CoW again.

## Goals

1. `CoWTests` loads and validates every shipped file the moved tests used to cover implicitly.
2. One CoW golden protects the shipped weather data end to end.
3. A mechanical rule fails the build if `Draoi/**` or `DraoiTests` names a CoW path or identifier.

## Non-Goals

1. Duplicating Draoi logic tests in CoW.
2. Editing shipped CoW data.

## Design

**CoW checks.** `CoWTestAssetPaths.cpp` stays (injects CoW's data for `CoWTests`). Files that guard shipped data stay put: `TestBiomeLiterals`, `TestWeatherInfluenceCatalogue`, `TestWorldShapePreset`, and the shipped-data tests from Features 2 and 3. Add small tests for gaps: shipped `biomes.json` and `strata.json` load against their schemas; the shipped guarantee spec loads and matches CoW's node-kind and seed-name constants; every CoW weather preset parses and applies; one `weather_pipeline` golden over the shipped terrain and preset, kept in `CoWTests/Golden`.

**Guard.** Extend the existing `test.path-literal` arch rule (in `dia check arch`, also run by `dia docs precommit`): within `Draoi/**` and `Draoi/Tests/**`, flag any `Cluiche/` path literal, `#include` of a CoW header, or the identifiers `CoW` and the shipped site/strata names. Allowlist: `draoi.md`-style prose is not scanned (code and data under `Testing/` only). The rule reports file and line.

## Acceptance Criteria

| # | Criterion |
|---|---|
| 1 | `CoWTests` has a test per shipped file: biomes, strata (+ sidecar), guarantees, terrain rules sidecar, weather presets, influence kinds, world-gen presets; each fails on a malformed copy used as a negative case |
| 2 | One CoW weather golden over shipped data exists and passes; its regeneration uses the same `GoldenStore` flow |
| 3 | `dia check arch` fails with a clear message when a `Cluiche/` path literal, CoW include or `CoW` identifier is added under `Draoi/**` or `Draoi/Tests/**` (shown by a deliberate temporary violation, then removed) |
| 4 | The rule passes on the repo after Features 2 and 3 |
| 5 | `dia docs precommit` runs the rule |
| 6 | `dia run googletest --layer cow` passes; `--layer draoi` unchanged |
| 7 | Total test count across all layers is not below the count before DraoiTestDatasets started (nothing silently dropped) |

## Binding Decisions

| ID | Decision | Compliance |
|---|---|---|
| PD-011 | Layers point down only | The guard enforces it for Draoi tests and helpers |

## Open Design Questions

1. **Rule scope.** Scanning `Draoi/**` source as well as tests may flag legitimate leftovers (the `CoW.Node.*` ids and `"CoW"` log category noted in the extraction). Start by scanning only `Testing/` folders and `DraoiTests`; widen when production code is clean.
2. **Coverage of the shipped-data tests.** Coverage of the moved logic tests used to catch shipped-data breaks incidentally; the new loader tests replace that only for load and schema validity, not behaviour. Behaviour on shipped data stays with the `SLOW_` regression tests.
