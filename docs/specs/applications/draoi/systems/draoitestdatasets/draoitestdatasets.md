# System Spec: DraoiTestDatasets

**Parent:** @docs/specs/applications/draoi/draoi.md
**Status:** `Approved` (2026-12-05, user)
**Origin:** Option D of @docs/specs/applications/dia/systems/diatestsuites/draoi-cow-coupling.md (decided 2026-12-05). Peer of DiaTestSuites (Done), which created the per-layer suites this system finishes.
**Gameplay Domains:** world generation, weather

## Summary

Make `DraoiTests` independent of CoW. Each Draoi package that has tests ships a small, neutral dataset under `Draoi/<Package>/Testing/Data/` (biomes, strata, guarantee spec, terrain rules sidecar, step-seed names, node-kind ids). A new host file in `DraoiTests` injects that data through the **same injection seam** the CoW host uses today (`SetTestAssetPaths`, `SetTerrainTestConfig`). The 37 files (756 tests) now in `CoWTests` that are really Draoi logic tests move back to `DraoiTests` and assert on the neutral data. `CoWTests` keeps only checks of CoW's shipped data and constants.

## Problem

37 Draoi tests (756 of about 1,100) cannot run without CoW. No CoW header is included; the coupling is a static initializer in `CoWTestAssetPaths.cpp` that injects CoW's asset paths and code constants into Draoi's neutral test helpers. With nothing injected the exe aborts ("asset path not set"). Consequences:

- `dia run googletest --layer draoi` covers only 341 tests; weather and terrain coverage hides behind `--layer cow`.
- A CoW data change (biomes, strata, presets) can fail a Draoi test, and weather goldens hash CoW's content.
- A second game could not run Draoi's tests without supplying the same values, which breaks the Draoi admission idea ("no one game's content").

Option B (a Draoi host pointing at `Cluiche/Assets/CoW`) was rejected: it puts CoW path literals in `DraoiTests` and breaks `--layer draoi` without CoW data.

## Goals

1. `DraoiTests` builds and passes with no CoW code, no CoW asset path and no CoW constants.
2. The 756 Draoi logic tests run under `--layer draoi` on neutral Draoi-owned data; tests keep their structure, only expectations that named or hashed CoW content change.
3. Weather and other goldens that guard algorithms are re-baselined on the neutral data and live with Draoi.
4. `CoWTests` keeps the checks of what CoW ships, and one CoW weather golden over its shipped data, so a shipped-data break is still caught.
5. A guard stops the coupling returning: an arch/precommit rule forbidding `Cluiche/` paths and CoW includes in `Draoi/**` tests and `DraoiTests`.

## Non-Goals

1. No second game and no change to Draoi production code (only `Testing/` folders and `DraoiTests`). Any Draoi change needed to make helpers neutral is flagged, not made here.
2. No in-code-only test data (decided: shared neutral files per package, plus inline construction where a test already does that).
3. No rewrite of test logic that does not mention CoW content.
4. No new Dia APIs.

## Features

Build order 1 → 2 → 3 → 4 (2 and 3 can follow 1 in either order).

| # | Feature | Summary | Spec | Status |
|---|---------|---------|------|--------|
| 1 | Neutral datasets and Draoi host | Author `Testing/Data/` per package (same `Biome.*` ids with Draoi values, 3 neutral strata and guarantees, own rules sidecar, `Draoi.Node.*` ids). Add `DraoiTestAssetPaths.cpp` to `DraoiTests`. | [neutral-datasets-and-host.md](neutral-datasets-and-host.md) | Approved 2026-12-05 |
| 2 | Move the 29 data-path tests | Biome registry and weather tests move to `DraoiTests`; Draoi-owned weather preset and influence fixtures; goldens re-baselined. | [move-data-path-tests.md](move-data-path-tests.md) | Approved 2026-12-05 |
| 3 | Move the 8 terrain-config tests | Terrain host, regions, sites, navigation, validation, stratum table, influence book move onto the neutral config. | [move-terrain-config-tests.md](move-terrain-config-tests.md) | Approved 2026-12-05 |
| 4 | CoW shipped-data checks and boundary guard | `CoWTests` loader and schema checks, one CoW golden, and the `test.path-literal` arch rule extended to `Draoi/**` tests and helpers. | [cow-checks-and-boundary-guard.md](cow-checks-and-boundary-guard.md) | Approved 2026-12-05 |

## Architecture

```
Draoi/<Package>/Testing/Data/*.json     neutral, small, owned by the package
Draoi/Tests/DraoiTests/DraoiTestAssetPaths.cpp
        static init: SetTestAssetPaths(paths into Draoi/*/Testing/Data)
                     SetTerrainTestConfig(own seed names, node-kind ids, guarantee spec, sidecar)
Draoi/*/Testing/*.h                     existing helpers, unchanged (they read the injected config)

Cluiche/CoW/Tests/CoWTestAssetPaths.cpp stays: injects CoW's shipped data for CoWTests only
```

Both suites inject the same seam; each exe links exactly one host file, so no clash. Datasets are deliberately tiny (a handful of biomes and 2 to 3 strata, not CoW's content) and names are neutral (`Draoi.Node.*`, not `CoW.Node.*`).

Draoi-owned constants (step-seed names, node-kind ids) live in the `Testing/` headers so tests and host share one definition.

## Plans

Feature 1: @docs/specs/applications/draoi/systems/draoitestdatasets/neutral-datasets-and-host.plan.md. Plans for features 2 to 4 are written when each is scheduled.

## Binding Decisions

| ID | Decision | How it constrains this system |
|---|---|---|
| PD-011 | Layers point down only | `DraoiTests` and `Draoi/**/Testing` may not reference CoW code, assets or paths |
| PD-012 | Draoi packages are plain libraries | Test helpers stay in `<Package>/Testing/`; no modules |
| AD-003 | Namespaces | Test data helpers stay in `Draoi::<Package>::Testing` |

## Open Design Questions

1. **Goldens re-baseline cost.** Weather goldens (`weather_pipeline.golden.json`, others in `CoWTests/Draoi/Golden`) hash CoW content. Re-baselining on a tiny dataset may lose sensitivity; each golden needs a dataset big enough to exercise the pass it guards. Decide per golden in Feature 2, and say which CoW golden stays.
2. **Helpers that are not neutral yet.** Draoi helpers or production code may still name CoW ids (the extraction note mentions `CoW.Node.*` site ids and a `"CoW"` log category inside DraoiHexWorld). If found, flag under the escalation rule rather than editing Draoi production code here.
3. **Move or copy.** Chosen: move, with CoW keeping only shipped-data checks. If a moved test turns out to guard CoW data rather than logic, it stays in `CoWTests` and the task note says so.
