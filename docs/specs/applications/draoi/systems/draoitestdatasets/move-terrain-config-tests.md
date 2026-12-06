# Feature Spec: Move the Terrain-Config Tests

**Parent:** @docs/specs/applications/draoi/systems/draoitestdatasets/draoitestdatasets.md
**Status:** `Approved` (2026-12-05, user)
**Feature #:** 3
**Depends on:** Feature 1 (Feature 2 for shared weather data)

## Summary

Move the 8 terrain-config test files (145 tests) back to `DraoiTests`: `TestBiomeRegistryEdge`, `TestNavigationQuery`, `TestReachabilityValidator`, `TestRegionsAndSitesTypes`, `TestSiteRules`, `TestStratumTable`, `TestTerrainTestHost`, `TestWeatherInfluenceBook`. They need CoW code constants as well as data: seed names, node-kind ids, the guarantee spec and the rules sidecar. The Draoi equivalents come from Feature 1.

## Problem

These tests use `TestSession` and `TestNodeKinds()`, which read the injected terrain config. They assert on `CoW.Node.*` ids, the shipped guarantee spec (Hearth/Nexus/Throne) and CoW strata names.

## Goals

1. All 8 files pass in `DraoiTests` on the neutral config.
2. Assertions that named CoW content (node ids, site names, strata names, guarantee counts) now name the Draoi equivalents.

## Non-Goals

1. Changing `TerrainTestHost.h` behaviour.
2. Testing CoW's real guarantee spec or node kinds (Feature 4).

## Design

- Same move mechanics as Feature 2.
- `TestTerrainTestHost` checks the host itself, including the unset-config abort via `ResetTerrainTestConfigForTest()`; it moves unchanged apart from the data names, and must re-set the Draoi config after its death test so later tests are unaffected.
- `TestSiteRules`, `TestRegionsAndSitesTypes` and `TestNavigationQuery` use guarantee and node-kind names; the plan lists each literal replaced. `CoW.Site.DynastyStart` becomes a neutral site id.
- `TestStratumTable` asserts shares and names for the shipped strata; it switches to the Draoi strata and a check that the CoW strata load stays in Feature 4.
- Neutral guarantee spec content decides some counts (3 guarantees); tests keyed to counts use the spec's own size, not literals where practical.

## Acceptance Criteria

| # | Criterion |
|---|---|
| 1 | The 8 files exist under `DraoiTests`, none under `CoWTests/Draoi`; both projects build |
| 2 | No moved file contains `CoW`, `Hearth`, `Nexus`, `Throne`, `FirstShores`, `WildReaches`, `AncientInteriors` or a `Cluiche/` path |
| 3 | The 145 tests pass in `DraoiTests`; `--layer cow` loses exactly 145 |
| 4 | `TestTerrainTestHost` death test passes and the Draoi config is restored afterwards (a later `TestSession` in the same run succeeds) |
| 5 | Every changed literal is listed in the plan notes (old, new, reason); no assertion is loosened |
| 6 | `dia run googletest --layer draoi` passes with no skipped or disabled test |

## Binding Decisions

| ID | Decision | Compliance |
|---|---|---|
| PD-011 | Layers point down only | Config and data come from Draoi |
| PD-012 | Plain libraries | No module added |

## Open Design Questions

1. **Neutral rule sidecar values.** The terrain rules drive generation results some tests assert on (counts, coverage). If neutral values change a result materially, the assertion is re-derived from the Draoi sidecar, and the plan note says so. Risk: this is the likeliest place for a test to be quietly weakened; review each diff.
2. **Death-test config reset** can leak into other tests running in the same shard; confirm with the sharded run, not only a filter.
