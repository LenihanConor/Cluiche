# Plan: DraoiHexWorldEcologySuccession Data & Rules (DraoiHexWorldEcologySuccession Feature 1)

**Spec:** @docs/specs/applications/cow/systems/draoihexworldecologysuccession/succession-data.md
**Status:** Not Started
**System plan:** @docs/specs/applications/cow/systems/draoihexworldecologysuccession/draoihexworldecologysuccession.plan.md (row 1)

## Start conditions

- **DiaRules Counter Rules** (@docs/specs/applications/dia/systems/diarules/counter-rules.plan.md) is Done (the shipped rule file is loaded through `RuleSet`); Tasks 6 and 7 wait for it.
- DraoiHexWorldEcology Feature 1 (Data & Flow Graph) is Done: `LoadSuccessionRules`, `SuccessionRuleTable`, `LoadReport`, `CompositeCellFields`, the compiled flow graph, the initial `succession_rules.json`, the hydro slot extension and the `WorldAssetKinds` fix. Task 3 onward need `CompiledFlowGraph` and `LoadReport`; Task 7 needs the loader.
- DraoiHexWorldEcology Feature 2 (Cell State) is Done, or at least its registered `ecology.*` field names are fixed (Task 0 reads them). Only Task 7 (rule content) needs the names.
- Tasks 1 to 4 (package, parameters, table types) depend only on built Draoi code and can start before Ecology Feature 1 is Done, using a stub flow-graph lookup; Task 5 onward wait.

## Layer placement

| Part | Path | Namespace | Tests |
|---|---|---|---|
| Package | `Draoi/HexWorld/DraoiHexWorldEcologySuccession/` | `Draoi::HexWorld::Ecology::Succession` | `Draoi/Tests/DraoiTests/EcologySuccession/` (`--layer draoi`) |
| Test helpers and data copies | `.../DraoiHexWorldEcologySuccession/Testing/` | same | used by Features 2 and 3 |
| Content | `Cluiche/Assets/CoW/Global/Ecology/Succession/` | | |
| Asset kinds, parity test | `Cluiche/CoW/World/AssetBundle/WorldAssetKinds.h`, `Cluiche/CoW/Tests/Draoi/TestCoWSuccessionShipped.cpp` | `CoW` | `--layer cow` |

Draoi edits (the new package, all its files) are pre-approved by the user 2026-12-18 (U4). No other Draoi or Dia file is touched; no Dia edit is needed.

## Implementation Patterns

Copy these built patterns; the review checks against them.

- **Package creation by hand, not `dia scaffold module`.** `dia scaffold module` only adds a sub-module inside an existing package. Follow `weather-data.plan.md` Task 1 and commit `57047287e` ("add empty DraoiHexWorldTerrain project"): `.vcxproj` + `.filters`, module doc `dia.draoi.hexworldecologysuccession.architecture.module.md` (`layer: draoi`; dependencies `draoi.hexworld`, `draoi.hexworldecology`, `dia.core`, `dia.attribute`, `dia.condition`), `Cluiche.sln` entry, `DraoiHexWorldEcologySuccession.lib` in `AdditionalDependencies` of `DraoiTests.vcxproj`, `CoW.vcxproj`, `CoWTests.vcxproj`. Template: `Draoi/HexWorld/DraoiHexWorldHydrology/DraoiHexWorldHydrology.vcxproj`.
- **Sidecar and binding.** Copy `Draoi/HexWorld/DraoiHexWorldHydrology/HydrologyParameters.h/.cpp` (`BindHydrologyParameters`, `ParamBinding<T>::Bind` for float and int32) and the sidecar shape of `Cluiche/Assets/CoW/Global/Hydrology/hydro_parameters.schema.json` (`dia.value_schema`, `for`, `entries[]` with `key`, `kind: parameter`, `type`, `min`, `max`, `default`, `bands`, `description`). Constraint syntax: whatever `weather_parameters.schema.json` uses for `snow_threshold <= melt_threshold`.
- **Sidecar tests.** Draoi tests read the copy under `Testing/Data/` (pattern `Draoi/Tests/DraoiTests/Hydrology/TestHydrologySidecarLoad.cpp`, path `Draoi/HexWorld/DraoiHexWorldHydrology/Testing/Data/hydro_parameters.schema.json`); table-driven over `Schema()`; one cached `ParameterFile` per process; byte parity with the shipped file in `Cluiche/CoW/Tests/Draoi/TestCoWHydrologyShipped.cpp`.
- **Raw-JSON records and `LoadReport`.** Follow `Draoi/HexWorld/DraoiHexWorld/BiomeRegistry.cpp` (`Load`, `RegistryError`, all-or-nothing, `Swap`) and DraoiHexWorldEcology Feature 1's loaders (`LoadSpecies`, `LoadSuccessionRules`). Build into a temporary and swap on success.
- **Selectors** use `BiomeRegistry::Find`, `FindTag`, `HasTag`, `kMaxBiomes` (254). No biome is named in the C++; ids appear only in data and in tests that read the registry.
- **No STL types in public signatures** (PD-004): `DynamicArrayC` with a fixed capacity, Reserve before Add (DynamicArray does not grow on Add; see `weather-data.plan.md` Task 2 note).
- **Test registry**: `DraoiHexWorld/Testing/BiomeTestRegistry.h` with `Testing/Data/biomes.json` (13 biomes including Alpine, Tundra, Scrub, BurnedAshland, DesertifiedPlain).
- **Rule loading in content tests**: DraoiHexWorldEcology Feature 1's `LoadSuccessionRules` and its test composite context (slots `terrain`, `biome`, `hydro`, `ecology`, `succession`). Do not re-implement either.
- **Byte identity** uses `memcmp` or string equality, never float `==` on loaded values beyond literal expected data.

### Verification cadence

- Per task: `dia run googletest --layer draoi --filter="SuccessionParameters*:SuccessionData*:SuccessionValidation*:SuccessionRules*" --shards 2` (narrow the filter to the suite the task touches).
- CoW tasks (7): `dia run googletest --layer cow --filter="CoWSuccessionShipped*:WorldAssetKinds*" --shards 2`.
- Feature-wide filter once in the verification task. No full suite (that is the ecology close-out), no sanitizer, no mutation checks. Cell data, not screenshots, for any later world check.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | Read-only inventory: confirm what exists (`Ecology` package, `LoadSuccessionRules`, `SuccessionRuleTable` fields, `LoadReport`, `CompiledFlowGraph`, `CompositeCellFields`, shipped `succession_rules.json` and its location, `WorldAssetKinds.h` rows, the registered `ecology.*` field names from Ecology Feature 2, hydro slot fields); list which later tasks are Blocked and on what | Inventory in notes; no code | Not Started | haiku | Record exact field spellings used by the 18 rules (`fire_intensity`, `drought_years`, `producer.tree`, `river_overlay`, `years_low_herbivore_inflow`, `disease_load`, `years_since_fire`, `seed_bank`, `water`, `temperature`) and that the rule file is the DiaRules document format (`guard`, `counter`, ecology extras) and accepts `band: Season`. Mark Task 7 Blocked if a name or `Season` is missing |
| 1 | Scaffold: create the package by hand (vcxproj, filters, module doc, sln, project references), empty `SuccessionTypes`, `SuccessionParameters`, `SuccessionData` file pairs, the four test files, `Testing/` and `Testing/Data/`, `Assets/CoW/Global/Ecology/Succession/`; `dia docs vcxproj-add`, `dia check sln-sync`, `dia docs registry` | Solution builds with the empty files; `dia check deps` and `dia check arch` clean | Not Started | haiku | Mechanical, TDD-exempt. U4 pre-approval recorded. Recipe: commit `57047287e` |
| 2 | RED then GREEN: `SuccessionParameters` struct, `BindSuccessionParameters`, authored `succession_parameters.schema.json` (4 rows, constraint), `Testing/Data` copy, catalogue entry | AC1, AC2, AC3, AC4: strict load; defaults equal GDD literals copied into the test; ranges; constraint refused naming both keys; Resolve clean; Snapshot fills every member; broken-sidecar fixture table (default out of range, missing default, wrong format, violated constraint) | Not Started | sonnet | Ranges come from `A3_TuningParameters.md` §1, §2 only. Note `ParameterFile::Set` compares a double with float bounds (weather-data.plan.md Task 5): pass float-rounded bounds in tests |
| 3 | RED then GREEN: `SuccessionData` types (`LegacyType`, `StagingKind`, `DeltaOp`, `BiomeSelector`, rows), `IsStaged`, `FindLegacy`, `FindEffect`, `AccelerationBonus`, `LoadSuccessionData` happy path; author `succession_data.json` and its `Testing/Data` copy | AC5, AC6, AC7, AC8: counts 16/8/5/3; all 13 x 13 pairs table-driven against the listed staging rows; every legacy row literal; negative legacy rows return null; five effects with their flags; acceleration values | Not Started | sonnet | Tables come from the spec tables, which come from GDD §4.1, §5, §8; invent none. Delta targets resolve against `CompiledFlowGraph` and the ecology field table (use Task 0's names). Reserve before Add |
| 4 | RED then GREEN: validation in `LoadSuccessionData` | AC9, AC10, AC11: one table-driven fixture list (unknown biome in each table, unknown tag, wrong format and version, unknown key, unknown delta target, bad op, unknown marker, year range faults, duplicates, bonus range, `markerOnly` with a delta); a failed load leaves previous data unchanged; valid reload replaces it | Not Started | sonnet | Each case asserts the report names file, row and field. Prove RED with quoted output |
| 5 | RED then GREEN: `ValidateSuccessionContent` (rules against tables) and `Testing/SuccessionTestData.h` (`ShippedTestData`, `DefaultTestParameters`) | AC12: shipped files pass; unstaged pair fails naming the rule id; `to: none` rule without effect fails; effect naming a missing rule fails; `markerOnly` effect on a rule with a biome `to` fails | Not Started | sonnet | Uses `SuccessionRuleTable` from Ecology Feature 1. The helper header is the shared fixture for Features 2 and 3: keep it header-only and dependency-light |
| 6 | RED then GREEN: rule-content tests (table-driven golden of the 18 rules, plus the document-format check) | AC13, AC13a, AC14, AC15, AC17: RED against the initial file shipped by Ecology Feature 1 (expected failures: ids, `RECOVERY`, forest condition, river and water fields, fire band, dry-riverbed band) | Not Started | sonnet | RED must show the listed corrections as failures; keep the golden as data in the test, not computed |
| 7 | GREEN: correct `succession_rules.json` (the nine corrections in the spec), copy to Ecology's `Testing/Data`, and run the composite-context validation | AC13 to AC17 GREEN (incl. AC13a), plus AC16: every rule validates; hydro absent disables six rules; succession absent disables the glaciation and retreat rules and the rest load | Not Started | sonnet | Blocked until Ecology Feature 1 (loader and test composite) and Feature 2 (field names, `succession.glaciated` is registered by Succession Feature 2: the test composite registers a fake `succession` slot with `glaciated`). Ecology Feature 1 owns the file schema: if `band: Season` or `to: none` plus an effect is not accepted, stop and report, do not edit the schema |
| 8 | Wire shipping: two `WorldAssetKinds` rows (array size +2), catalogue entries, `TestWorldAssetKinds` rows, `TestCoWSuccessionShipped.cpp` byte-parity test, `dia validate schema`, `dia validate` | AC18, AC19 | Not Started | sonnet | Ecology Feature 1's first task already fixed the other rows (audit A7): rebase onto it. Parity covers the sidecar, the data file and Ecology's rule copy |
| 9 | Exhaustive pass: gap audit of AC1 to AC19 (and AC13a) against the written tests, then edges: empty tables, an empty `staging` array (everything rejected), a legacy row with zero deltas, a delta targeting a node from a non-default flow graph, a selector tag with no biomes, a registry with 254 biomes, `tag:land` row overlapping an exact row (exact wins), `yearsMin == yearsMax`, a rule file with an extra rule not in the effects table | Gap list in notes; added tests pass | Not Started | sonnet | Add only what the audit shows missing. No mutation check |
| 10 | Observation scan over touched files (5 pillars): logs, traces, profiling, metrics, health; implement High findings | Scan list in notes | Not Started | haiku | Expected: the package logs nothing by design (the module logs, Succession Feature 4); validation reports go through `LoadReport`. Low findings stay in notes. A High finding that needs a metric or health-shape decision is reported, not implemented |
| 11 | Scoped verification and checks: `dia run googletest --layer draoi --filter="Succession*" --shards 2`; `dia run googletest --layer cow --filter="CoWSuccessionShipped*:WorldAssetKinds*" --shards 2`; `dia check deps`; `dia check arch`; `dia docs precommit` | Pass/fail and failing test names only | Not Started | haiku | No `SLOW_` suites in this feature. Full suite runs at the ecology close-out |

**AC coverage.** AC1 to AC4: Task 2. AC5 to AC8: Task 3. AC9 to AC11: Task 4. AC12: Task 5. AC13, AC13a, AC14 to AC17: Tasks 6 and 7. AC18, AC19: Task 8. Task 9 audits all.

## Open items

1. **Rule schema acceptance** (Task 7): `band: Season` (R2), the `RECOVERY` source, `to: none` for `glacial_retreat`, and a selector `tag:land` in `from` must be accepted by DraoiHexWorldEcology Feature 1's loader. If any is missing, that feature changes, not this one.
2. **`succession.glaciated`** is registered by Succession Feature 2; until it is built, Task 7's composite test uses a fake `succession` slot.
3. **Delta target names** depend on Ecology Feature 2's registered field list (Task 0 pins them).
