**Spec:** @docs/specs/applications/draoi/systems/draoitestdatasets/neutral-datasets-and-host.md
**Status:** Done

## Implementation Patterns

- **Data files** are trimmed copies of CoW's (`Cluiche/Assets/CoW/Global/World/{biomes,strata,guarantees}*.json`, `Global/WorldGen/Rules/terrain_rules.schema.json`, `Cluiche/CoW/Tests/Fixtures/biomes_extra.json`), then owned by Draoi. Keep the generic `Biome.*` ids and roles. Rename strata to `Shore`/`Reach`/`Interior`, sites to `Draoi.Site.A/B/C` (display names `SiteA`..), guarantee ids to `Draoi.Guarantee.*`. Keep the `format` strings the loaders require (`cow.biomes`, `cow.strata`, `cow.guarantees`, sidecar `for` values): they are hard-coded in `BiomeRegistry.cpp`, `StratumTable.cpp`, `GuaranteeSpec.cpp`, so they stay (see Notes, finding 1).
- **Paths** are repo-relative (`Draoi/<Package>/Testing/Data/...`), resolved by the existing `FindUpwards` in `BiomeTestRegistry.h`. No change to helper headers.
- **Constants** follow the CoW pattern: `NodeKindIds` and `StepSeedNames` factory functions, in `Draoi::HexWorld::Testing`, inline in new `Testing/` headers (`TestNodeKinds.h`, `TestSeedNames.h`) under `DraoiHexWorldTerrain/Testing/`. Names `Draoi.Node.Corridor` etc., `Draoi.Regions`, `Draoi.Node.Fill`.
- **`NeutralGuaranteeSpec()`**: same shape as CoW's `ShippedGuaranteeSpec()` (`GuaranteeSpecTestHelpers.h`): lazy static, loads `guarantees.json` + sidecar against `ShippedStratumTable()`, aborts with a named message on failure. Header `DraoiHexWorldTerrain/Testing/NeutralGuaranteeSpec.h`.
- **Host**: `Draoi/Tests/DraoiTests/DraoiTestAssetPaths.cpp`, a static-initialiser lambda like `CoWTestAssetPaths.cpp`, calling `SetTestAssetPaths` and `SetTerrainTestConfig`. Wired into `DraoiTests.vcxproj` and `.filters` with `dia docs vcxproj-add`.
- **Smoke tests**: `Draoi/Tests/DraoiTests/TestNeutralDatasets.cpp`, plain gtest in the style of the existing `DraoiTests` files; death tests only for the abort paths (`EXPECT_DEATH` pattern from `TestTerrainTestHost` in CoWTests).

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Author `DraoiHexWorld/Testing/Data/`: `biomes.json`, `biomes.schema.json`, `biomes_extra.json`, `strata.json`, `strata.schema.json` (Draoi values, neutral strata names, same biome ids) | Loaded by task 4 smoke tests (AC 3, 4) | Done | haiku | Independent of task 2: batched dispatch |
| 2 | Author `DraoiHexWorldTerrain/Testing/Data/`: `guarantees.json`, `guarantees.schema.json`, `terrain_rules.schema.json` (neutral site and guarantee ids) | Loaded by task 4 smoke tests (AC 5, 6) | Done | haiku | Independent of task 1 |
| 3 | Add `TestNodeKinds.h`, `TestSeedNames.h`, `NeutralGuaranteeSpec.h` under `DraoiHexWorldTerrain/Testing/` | Compiled and used by task 4 | Done | sonnet | Draoi placement, no sign-off needed |
| 4 | Add `DraoiTestAssetPaths.cpp` + `TestNeutralDatasets.cpp` to `DraoiTests` (vcxproj and filters). Smoke tests for ACs 3 to 6 and 8 | RED-GREEN: write tests first, confirm they abort with no host, then add the host and confirm pass | Done | sonnet | Solo verify: `dia run googletest --layer draoi --filter="TestNeutralDatasets*"` |
| 5 | Verify AC 1 (grep for CoW names), AC 2 (no CoW reference in `DraoiTests`), AC 7 (run `--layer draoi` with `Cluiche/Assets/CoW` temporarily renamed, restore after); gap audit and edge tests | Quoted run output | Done | sonnet | No mutation checks (standing rule) |

## Notes

1. **(Resolved 2026-12-05: format ids renamed to `draoi.*`.) Spec finding (task planning, 2026-12-05):** the Draoi loaders hard-code `format` strings `cow.biomes`, `cow.strata`, `cow.guarantees` and the helper `kBiomeKeyRef` is `cow.biomes/biomes[].id`. The neutral files must carry those strings, so AC 1's grep can only be case-sensitive `CoW` (capital) and Feature 4's guard must allow lowercase `cow.` format ids. Renaming them is a Draoi production change, out of scope here; flag as a follow-up (a generic `draoi.*` format id). Raised to the user, spec left unchanged.
2. `--layer draoi` today does not reach these tests until the host exists; before task 4 the new smoke tests abort, which is the RED.
3. **Close-out (2026-12-05).** Tasks 1-5 Done. `--layer draoi` is 350 tests (341 + 9 new), also green with `Cluiche/Assets/CoW` renamed away (AC 7). The unfiltered full suite is deferred to the DraoiTestDatasets system close-out (after Feature 4), per the standing verification cadence. Observation scan: test data and `Testing/` helpers only, no instrumentation applies. Gaps: (a) `DraoiTests.vcxproj.filters` has a Solution Explorer folder named "CoW" for older tests (cosmetic; Feature 4's guard must not flag `.filters` files or rename it); (b) the `cow.*` format ids, see note 1: promote to a backlog row if wanted (generic `draoi.*` loader ids); (c) edge tests: none added, loader failures abort and are covered by the two death tests.
