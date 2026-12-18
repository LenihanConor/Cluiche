# Plan: Event Detection (DraoiHexWorldEcology Feature 6)

**Spec:** @docs/specs/applications/cow/systems/draoihexworldecology/ecology-events.md
**Status:** Not Started
**System plan:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.plan.md (row 6)

**Start conditions.** Needs these ecology features Done: Feature 1 (Data & Flow Graph: `LoadReport`, `CompositeCellFields`, species and graph tables, `EcologyRecords`, the `WorldAssetKinds` fix), Feature 2 (`EcologyFields`, `EcologySimulation` shell, the `ecology` slot, `RegisterCellFields`), Feature 4 (band scheduler, lifeboat pass), Feature 5 (resolver output, trigger list). The container, loader and flood fill (tasks 2 to 5, 7) are pure logic and can start on hand-built grids as soon as Feature 2's types exist; tasks that wire into the scheduler (8) wait for Feature 4.

**Layer placement.**
- Package code: `Draoi/HexWorld/DraoiHexWorldEcology/` (`Draoi::HexWorld::Ecology`). Tests: `Draoi/Tests/DraoiTests/Ecology/`, run with `--layer draoi`.
- One asset and one table row: `Cluiche/Assets/CoW/Global/Ecology/event_catalogue.json`, `Cluiche/CoW/World/AssetBundle/WorldAssetKinds.h` and its test (`--layer cow`).
- Draoi edits are inside the new package: pre-approved by the user 2026-12-18 (U4). No Dia edits.

## Implementation Patterns

Check each task against these before marking it Done.

- **Raw-JSON validator.** Copy the shape of `Draoi/HexWorld/DraoiHexWorld/BiomeRegistry.cpp` (`LoadFromText`, a typed error naming file, record, field) but report through Feature 1's `LoadReport`, like `LoadSuccessionRules`. No `JsonDefinitionLoader` (A8).
- **Conditions.** `Dia::Condition::ConditionExpr::LoadFromJson` then `Validate(const IConditionContext&, errors)`. The disabled-on-absent-slot rule uses the same helper Feature 1 wrote for succession rules (U1); do not write a second one.
- **Working vs committed.** Follow `HydrologySimulation` (`Draoi/HexWorld/DraoiHexWorldHydrology/HydrologySimulation.h`: `Capture`/`Run`/`Commit`, committed copies served while a step is in flight). `GetLastEvents()` serves the committed container; the working one is filled in `Run`.
- **Flood fill.** Explicit stack and a reused `visited` byte array, neighbours through `HexTopology::NeighbourAt(cell, 0..5)` (as `Dia/DiaPathfinding/HexNeighbours.h` does); no recursion, no per-call allocation after the first Run.
- **No allocation in steady state.** Reserve at `Initialise`; assert capacity unchanged in the AC1 test.
- **Order is part of the contract.** Every array is filled in the order named in the spec's Order list; tests compare whole containers, not counts.
- **Tests.** Hand-built grids and a fake `WorldCellFields` context (Feature 2's `Testing/` helpers); no sim needed for the flood fill. RED then GREEN with quoted output (`.claude/skills/tdd.md`). Dispatch per `.claude/skills/dispatch.md`.

### Verification cadence

Per task: `dia run googletest --layer draoi --filter="<Suite>*" --shards 2` for the suite the task touches. The feature-wide filter (`EcologyEvents*:EventCatalogue*:ClusterDetection*`) runs only in the verification task. No full suite, no sanitizer, no mutation checks. The perf row is a ballpark number, not a Release rig. Cell data is compared from data, never screenshots.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | Inventory (read-only): confirm Feature 1 to 5 symbols exist (`LoadReport`, `CompositeCellFields`, `EcologyFields`, lifeboat pass, trigger list, `RegisterCellFields` parameterised by fields); read `AttributeSchema.h:41` to confirm no list-of-objects sidecar kind; note final `kWorldAssetKinds` array size | Written inventory in Notes; list what is Blocked | Not Started | haiku | Blocked rows get "Blocked until <feature>"; if `RegisterCellFields` cannot take an `EcologyFields*`, record it for Feature 2 before task 7 |
| 1 | Scaffold: add `EcologyEvents`, `EventCatalogue`, `EventDetection` (.h/.cpp) and the three test files to `DraoiHexWorldEcology` and `DraoiTests` | Both projects compile | Not Started | haiku | `dia docs vcxproj-add DraoiHexWorldEcology ...` and `DraoiTests ...`; mechanical |
| 2 | `EcologyEvents` container: record types, `Clear`, `Add*`, read accessors, order rules, capacity reserve | AC1, AC4, AC15 | Not Started | sonnet | RED then GREEN; the container is not saved (no codec) |
| 3 | `EventCatalogue`, `LoadEventCatalogue` and validation (fail loudly; disable on absent slot) | AC18, AC19 | Not Started | sonnet | RED then GREEN; one test per validation fault, each asserting file, entry and field in the report |
| 4 | Shipped `event_catalogue.json` (3 entries, GDD constants), one `WorldAssetKinds` row plus the assertion, `PathStore` path | AC16 (shipped file loads against shipped roster/graph, no warnings) | Not Started | sonnet | Array size is Feature 1's final count plus this row (Succession Feature 1 adds two more; assert the whole table, not the count; R7); check `group.large_predator` exists in shipped species tags, else fix the tag in the catalogue and report to Feature 1 |
| 5 | Change set: start-of-Run snapshot of state and biome, end-of-Run compare | AC13 | Not Started | sonnet | RED then GREEN; include a flip-and-return cell |
| 6 | Recolonization: pending records, `FinalizeRecolonizations` | AC14 | Not Started | sonnet | Uses a hand-built grid where one founding is wiped by a later step; real lifeboat call site wires in task 8 |
| 7 | Cluster detection: mask, hex flood fill, anchor, min size, `max_clusters`, band gating | AC5 to AC12, AC20 | Not Started | sonnet | RED then GREEN; AC12 uses the Feature 2/4 test executors (`SerialExecutor`, 1, 3, 17 ranges); AC20 adds a fourth data-only entry |
| 8 | Wire into `EcologySimulation`: `GetLastEvents`, catalogue member, `DetectEvents` at end of Run, `Clear` at Run start, `Commit` swap; call `AddRecolonization` from the lifeboat passes | AC2, AC3, AC21; Step vs Capture/Run/Commit identity on the container | Not Started | sonnet | Blocked until Feature 4 (scheduler and lifeboat pass); edits Feature 2/4 files minimally; Feature 5 and 11 call sites for `AddSuccessionTriggered` / `AddSeasonal` are theirs |
| 9 | Perf ballpark: three shipped entries at Large, Release, serial | AC17 | Not Started | sonnet | Quick and dirty: median of 10; report the number; if over 1 ms apply Open Design Question 2 (resolve leaf readers at load) only after asking |
| 10 | Exhaustive test pass: gap audit against the spec's ACs and `A1_EdgeCaseMatrix` §1; edge tests (empty map, map with one row, all cells masked, cluster touching all four edges, 6,656-cell worst case, anchor on a odd-q column boundary, two entries on the same cells) | Added tests green | Not Started | sonnet | Each gap ends fix now, promote, or drop (CLAUDE.md Gaps and Loose Ends); say which |
| 11 | Observation scan (logs, traces, profiling, metrics, health) over files touched; implement High findings | Scoped build and tests green | Not Started | sonnet | Expected: `DIA_PROFILE_SCOPE` around `DetectEvents`; Warning logs for dropped clusters and disabled entries; event counts per Run as a Low metric note for Feature 7 |
| 12 | Scoped verification | `dia run googletest --layer draoi --filter="EcologyEvents*:EventCatalogue*:ClusterDetection*" --shards 2` and `--layer cow --filter="WorldAssetKinds*"`, quoted pass/fail | Not Started | haiku | Report pass/fail and failing names only |

## Follow-on (owned by later features, not tasks here)

- **Feature 7:** publishes `EcologyCellChanged`, `EcologyThresholdCrossed`, `EcologyRecolonized`, the four seasonal messages and `EcologySuccessionTriggered` from `GetLastEvents()` once each; adapter test that each record becomes exactly one message.
- **Feature 9:** DiaCellHistory event entries, `find_events`, the `ecology.clusters` overlay, `records {action: reload}` covering `event_catalogue.json`, card line for disabled entries.
- **Feature 8:** nothing to save (events are transient); a round-trip test asserts events are empty after load.
