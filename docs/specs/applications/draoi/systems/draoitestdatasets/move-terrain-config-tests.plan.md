**Spec:** @docs/specs/applications/draoi/systems/draoitestdatasets/move-terrain-config-tests.md
**Status:** Done

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Record BEFORE counts (`--layer draoi`, `--layer cow`, 2 shards) | AC 3 baseline | Done | sonnet | Draoi 884, cow 2960 |
| 2 | `git mv` the 8 files to `DraoiTests`, update both vcxproj and filters | Build | Done | sonnet | CoW lost 8 ClCompile entries + 8 filter entries; DraoiTests gained 8 via `dia docs vcxproj-add` |
| 3 | Replace CoW names with neutral equivalents; repoint sidecar path | Scoped runs | Done | sonnet | See Notes 2-3 |
| 4 | Add post-death-test check to `TestTerrainTestHost` (AC 4) | `TerrainTestHostAfterDeath.ConfigStillSetAndSessionWorks` | Done | sonnet | See Notes 4 |
| 5 | Verify ACs 1-6 (greps, counts, `--layer draoi` 2 shards and 1 shard, `--layer cow`) | Quoted counts | Done | sonnet | |

## Notes

1. **Counts (AC 3).** Before: draoi 884, cow 2960 (total 3844). After: draoi 1030 (+146), cow 2815 (-145, exactly the moved tests); total 3845. The +1 is the new `TerrainTestHostAfterDeath` test (note 4).
2. **Only far fewer CoW references than the spec expected.** The 8 files were already on `Draoi::HexWorld::Testing` helpers (`TestSession`, `TestNodeKinds()`, `ShippedStratumTable()`, host config), so most needed no edit; the neutral host (Feature 1) supplies the Draoi config. No test needed the CoW guarantee spec or a node-kind id by literal.
3. **Changed literals (AC 5; no numeric expectation changed, no assertion loosened, nothing re-derived from the sidecar, ODQ 1 did not trigger):**
   - TestBiomeRegistryEdge line 152: inline biome zones `FirstShores/WildReaches/AncientInteriors` -> `Shore/Reach/Interior` (Draoi strata names).
   - TestStratumTable `ShippedFileLoadsThreeStrataInOrder`: `Name(1..3)` `FirstShores/WildReaches/AncientInteriors` -> `Shore/Reach/Interior`; `IndexOf("FirstShores")` -> `"Shore"`, `IndexOf("AncientInteriors")` -> `"Interior"` (Draoi strata.json names).
   - TestStratumTable `RegistryResolvesStratumNamesAgainstTable`: table-missing-a-stratum names `{FirstShores, WildReaches, Other}` -> `{Shore, Reach, Other}` (same intent: a table lacking `Interior`).
   - TestStratumTable `RenamedStrataGiveIdenticalLayoutAndHash`: the Draoi names now collide with the old rename targets, so rename targets `{Shore, Wilds, Core}` -> `{Coast, Wilds, Core}`; text replacements `FirstShores->Shore, WildReaches->Wilds, AncientInteriors->Core` -> `Shore->Coast, Reach->Wilds, Interior->Core`. Assertions (hash equal, `Name(3) == "Core"`) unchanged.
   - TestStratumTable `BiomesForStrata` helper: `body.find("FirstShores")` -> `body.find("Shore")` (marks a non-None zones list).
   - TestWeatherInfluenceBook `ReadShippedSidecar`: path `Cluiche/Assets/CoW/Global/Weather/weather_parameters.schema.json` -> `Draoi/HexWorld/DraoiHexWorldWeather/Testing/Data/weather_parameters.schema.json` (Draoi-owned copy from Feature 2).
   - Comments only: TestSiteRules header ("no CoW vocabulary" -> "no game vocabulary", "non-CoW kinds" -> "neutral kinds"); TestTerrainTestHost header (`CoWTestAssetPaths.cpp` -> `DraoiTestAssetPaths.cpp`).
   - `CoW.Node.*`, `CoW.Site.DynastyStart` and guarantee-spec names did not appear in these 8 files, so none changed.
4. **Death test (AC 4, ODQ 2).** `UnsetConfigAbortsWithMessage` runs `ResetTerrainTestConfigForTest()` inside the `EXPECT_DEATH` child, so the parent's config is never reset and no explicit re-set is needed. Added `TerrainTestHostAfterDeath.ConfigStillSetAndSessionWorks` (defined after it, same suite order) that calls `TestSidecarText()` and builds a `TestSession`; it passes in the sharded run (`--shards 2`) and `--shards 1`, and the many later `TestSession` users in the same process pass.
5. **Left behind:** none; all 8 files moved. `TestWeatherInfluenceCatalogue` and `TestWeatherPresetCatalogue` stay in `CoWTests/Draoi` (CoW data, Feature 4).
6. **Process:** transient LNK1104 on shared libs (other sessions rebuilding Dia); re-run succeeded.
