# Feature Spec: Neutral Datasets and Draoi Host

**Parent:** @docs/specs/applications/draoi/systems/draoitestdatasets/draoitestdatasets.md
**Status:** `Approved` (2026-12-05, user)
**Feature #:** 1

## Summary

Author small Draoi-owned datasets under `Draoi/<Package>/Testing/Data/` and add one host file, `DraoiTestAssetPaths.cpp`, to `DraoiTests`. The host injects them through the existing seam (`SetTestAssetPaths`, `SetTerrainTestConfig`), so `DraoiTests` runs with no CoW code, path or constant. No test moves in this feature; it only proves the host and data load.

## Problem

`DraoiTests` has no data of its own. The Draoi test helpers abort ("asset path not set") unless a host injects paths and terrain config, and the only host is CoW's.

## Goals

1. A neutral dataset per package that has data-dependent tests.
2. A `DraoiTests` host file injecting it; nothing under `Draoi/**` names `Cluiche/` or CoW.
3. Smoke tests proving the helpers load the data (registry, strata, session).

## Non-Goals

1. Moving existing tests (features 2 and 3).
2. Changing Draoi production code or the helper headers' behaviour. If a helper needs a signature change to be neutral, flag it (escalation rule).

## Design

| Package | Data (under `Testing/Data/`) | Content |
|---|---|---|
| DraoiHexWorld | `biomes.json`, `biomes.schema.json`, `biomes_extra.json`, `strata.json`, `strata.schema.json` | Same `Biome.*` ids and roles the tests use (Grassland, Scrub, Ocean, Lake, Volcanic, Tundra, TemperateForest, Rainforest, Wetland, Alpine, Desert, Savanna in the extra file), Draoi-owned envelopes and priorities. 3 strata, neutral names (`Shore`, `Reach`, `Interior`) with the same counts and shares shape |
| DraoiHexWorldTerrain | `guarantees.json` (+ schema), `terrain_rules.schema.json` | 3 neutral guarantees (`SiteA`/`SiteB`/`SiteC`); rules sidecar copied from CoW's, then owned and free to diverge |
| DraoiHexWorldTerrain/Testing | `TestSeedNames.h`, `TestNodeKinds.h` | `Draoi::HexWorld::Testing` constants: step-seed names and `Draoi.Node.*` node-kind ids |
| DraoiHexWorldWeather | (Feature 2) | Presets and influence fixtures are added with their tests |

`Draoi/Tests/DraoiTests/DraoiTestAssetPaths.cpp`: a static initialiser mirroring `CoWTestAssetPaths.cpp`, with repo-relative paths into `Draoi/*/Testing/Data/` and the Draoi constants. The guarantee spec comes from a Draoi `NeutralGuaranteeSpec()` helper loading `guarantees.json`.

Data starts as a trimmed copy of CoW's, then is Draoi's: no CoW identifier survives (ids that are generic terrain words stay).

## Acceptance Criteria

| # | Criterion |
|---|---|
| 1 | `Draoi/*/Testing/Data/` holds the files above; none contains `CoW`, `Hearth`, `Nexus`, `Throne`, `FirstShores`, `WildReaches` or `AncientInteriors` |
| 2 | `DraoiTestAssetPaths.cpp` is the only host in `DraoiTests`; `DraoiTests` does not reference any CoW header, project or `Cluiche/` path |
| 3 | `ShippedBiomeRegistry()` and `ExtraBiomeRegistry()` load the Draoi files; every biome id used by features 2 and 3 resolves |
| 4 | `ShippedStratumTable()` loads 3 strata with shares summing to 1 and the sidecar validates |
| 5 | A `TestSession` constructs, loads the rules sidecar and runs a small generation without abort |
| 6 | The neutral guarantee spec loads and `TestSession` installs it |
| 7 | `dia run googletest --layer draoi` builds and passes with CoW assets unreachable (checked by running with the CoW asset folder temporarily renamed) |
| 8 | Smoke tests cover each loader's failure path (missing file aborts with the named message) using the existing death-test pattern |

## Binding Decisions

| ID | Decision | Compliance |
|---|---|---|
| PD-011 | Layers point down only | Host and data reference only Draoi and Dia |
| PD-012 | Plain libraries, helpers in `<Package>/Testing/` | New helpers sit in `Testing/` folders; no modules |

## Open Design Questions

1. **Trimmed copy drift.** Starting from CoW's files risks leaving CoW-shaped numbers that look neutral but are not. AC 1's grep catches names, not values. Accepted: values need not be neutral, only owned.
2. **Where `NeutralGuaranteeSpec()` lives.** CoW's equivalent is `CoWTesting/GuaranteeSpecTestHelpers.h`; the Draoi twin belongs in `DraoiHexWorldTerrain/Testing/`, a new header in a Draoi package (Draoi placement, no Dia sign-off needed).
