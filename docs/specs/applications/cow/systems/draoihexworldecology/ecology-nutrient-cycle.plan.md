# Plan: Nutrient Cycle (DraoiHexWorldEcology Feature 10)

**Spec:** @docs/specs/applications/cow/systems/draoihexworldecology/ecology-nutrient-cycle.md
**Status:** Not Started
**System plan:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.plan.md (row 10)

**Start conditions.** Needs these ecology features Done: Feature 1 (pool records with rates, `CompiledFlowGraph`, parameters), Feature 2 (`EcologyFields`, geography `downstream` / `river_mouth` / `upstream_order`, `river_overlay`, test inputs and grids), Feature 3 (`EcologyLedger`, step 3 uptake booking, `StepCell`), Feature 4 (scheduler N1 slot, Season step 1 means). Feature 6 is not required. Everything here is pure logic on hand-built grids, so no CoW or Weather/Hydrology wiring is needed.

**Layer placement.**
- Package code: `Draoi/HexWorld/DraoiHexWorldEcology/` (`Draoi::HexWorld::Ecology`). Tests: `Draoi/Tests/DraoiTests/Ecology/`, `--layer draoi`.
- Sidecar keys and shipped graph edits live in `Cluiche/Assets/CoW/Global/Ecology/` and the package test copy under `Draoi/HexWorld/DraoiHexWorldEcology/Testing/Data/`.
- Draoi edits pre-approved by the user 2026-12-18 (U4). No Dia edits.

## Implementation Patterns

Check each task against these before marking it Done.

- **Step-outer, gather, stable copy.** Copy the Hydrology cascade discipline (`Draoi/HexWorld/DraoiHexWorldHydrology/HydrologyPipeline.cpp`, `HydrologyRouting.cpp`): each pass reads a copy taken before the pass and writes only its own cell range, through `Dia::ParallelExecutor::IParallelExecutor::ParallelFor(count, minRange, fn)`. Reductions are serial, in range order, in double. No scatter writes, no atomics.
- **Neighbours** through `HexTopology::NeighbourAt(cell, dir)` (`Dia/DiaPathfinding/HexNeighbours.h`), directions 0..5, `kNoCell` skipped.
- **Ledger.** Every write is paired with `ledger.Add(cell, node, cause, delta)` in the same expression block; equations write their terms as they compute (system spec "Change ledger"). Never recompute a delta afterwards.
- **No literals.** Rates come from the compiled pool records (`CompiledFlowGraph`), curves and the fraction from `EcologyParameters`. No pool id, biome id or role appears in code.
- **Scratch.** Stable copies, `out[]`, `demand[]`, `scale[]` are allocated once at `Initialise` and reused; steady state allocates nothing.
- **Tests.** Hand-built grids from Feature 2's `Testing/` helpers, `OwnedEcologyWeekInput` for null inputs, `SerialExecutor` plus a range-count executor like `Draoi/HexWorld/DraoiHexWorldHydrology/Testing/HydrologyTestExecutors.h`. RED then GREEN with quoted output (`.claude/skills/tdd.md`). Dispatch per `.claude/skills/dispatch.md`.

### Verification cadence

Per task: `dia run googletest --layer draoi --filter="<Suite>*" --shards 2` for the suite the task touches. The feature-wide filter (`NutrientLocal*:NutrientTransport*:NutrientFlood*:NutrientBooks*`) runs only in the verification task. No full suite, no sanitizer, no mutation checks. Perf is a ballpark median, no Release bench rig. Values are checked from cell data, never screenshots.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | Inventory (read-only): confirm Feature 1 to 4 symbols (pool records with rates and per-biome `weathering`, `CompiledFlowGraph` pool accessors, `EcologyLedger::Add`/sum-by-cause, `StepCell`, scheduler N1 slot, `flow_ratio` and `flood_weeks` fields, `upstream_order` meaning); check the sidecar already has the four `nutrient.*` keys | Written inventory; list Blocked rows | Not Started | haiku | Confirm `upstream_order` lists every river cell after its downstream neighbour (spec relies on it only for reduction order); record mismatches for Features 1 to 4 before task 3 |
| 1 | Scaffold files; confirm Feature 1's `receives_ash` validation and `CompiledFlowGraph` ash-pool accessor (add only what is missing); add missing sidecar keys (both schema copies) and the `nutrient.*` ledger cause ids | AC23 sidecar part; a graph with zero or two `receives_ash` pools fails compile (Feature 1's test; re-asserted here only if this task had to add it) | Not Started | sonnet | Scaffold with `dia docs vcxproj-add` first (haiku-sized, same row); edits Feature 1/3 files minimally; RED then GREEN for any validation added (audit R1) |
| 2 | Local pass A: decay, ash, weathering, uptake booking, leaching, fused per cell, with ledger rows | AC1 to AC5 | Not Started | sonnet | RED then GREEN; two-pool graph for AC5 built in the test |
| 3 | River transport pass B: stable copy, gather, mouth Ocean/Lake, terminal cells, reduction order | AC6 to AC10 | Not Started | sonnet | RED then GREEN; hand-built straight river, fork, ocean mouth, lake mouth; shuffled `upstream_order` for AC8 |
| 4 | Flood deposition passes C1/C2: donors, scale cap, signed ledger | AC11 to AC14 | Not Started | sonnet | RED then GREEN; the five-neighbour full-rate case is AC12's key test; expect the donor-definition edge cases to need care |
| 5 | Books and conservation: `NutrientBooks`, `Total`, N1 identity, run closure, tolerance, `GetLastNutrientBooks`, Error log on imbalance | AC15, AC17, AC18 | Not Started | sonnet | RED then GREEN; AC17 uses a test-only unbooked write; AC18 injects a `run_import` carcass and its ledger row (Feature 11 supplies the real one) |
| 6 | Wire N1 into the scheduler Season slot (after S1, before step 8) and `StepCell`; `isolate_cell` skips B and C | AC21, AC22 | Not Started | sonnet | Edits Feature 3/4 files; extend Feature 4's call-order test; Blocked until Feature 4 if its scheduler has no N1 slot |
| 7 | Determinism and robustness: executor and range-count bit identity, reversed and shuffled `upstream_order`, 200-parameter property test | AC19, AC20 | Not Started | sonnet | Ranges 1, 3, 17 and `SerialExecutor` as in the system spec's determinism test |
| 8 | Shipped data check and 40-year closed books on the shipped graph (Small map) | AC16, AC23 | Not Started | sonnet | Uses Feature 1's shipped graph and Feature 2's initialiser; a failing balance here points at Feature 3 or 4 equations, not N1: report, do not patch their code silently |
| 9 | Perf ballpark: N1 at Large, Release, serial and capped executor, median of 10 | AC24 | Not Started | sonnet | Quick and dirty; report numbers; over 1.6 ms is a finding for Feature 4's combined gate, not a failure here |
| 10 | Exhaustive test pass: gap audit against every AC and the edge cases (no river, all-water map, pool with all rates 0, single-cell grid, mouth into Lake into Ocean chain, flood on a Lake cell, max-range rates, NaN guard) | Added tests green | Not Started | sonnet | Each gap ends fix now, promote or drop (CLAUDE.md Gaps and Loose Ends); say which |
| 11 | Observation scan (logs, traces, profiling, metrics, health) over files touched; implement High findings | Scoped build and tests green | Not Started | sonnet | Expected High: Error log on unbalanced books; `DIA_PROFILE_SCOPE` per sub-step pass. Low: per-cause nutrient metrics for Feature 7 |
| 12 | Scoped verification | `dia run googletest --layer draoi --filter="NutrientLocal*:NutrientTransport*:NutrientFlood*:NutrientBooks*" --shards 2`, quoted pass/fail | Not Started | haiku | Report pass/fail and failing names only |

## Follow-on (owned by later features; listed there too, not tasks here)

| ID | Owner | Work |
|---|---|---|
| FO1 | Feature 9 | `ecology.nutrient.<pool>` and `ecology.soil_fertility` layers, golden row |
| FO2 | Feature 9 | Card nutrient total and books; imbalance warning |
| FO3 | Feature 8 | Pool arrays saved by node palette; N1 continues identically after load |
| FO4 | Feature 7 | Health Degraded on `balanced == false`; world-summary nutrient total; metric |
| FO5 | Feature 12 | `SLOW_` 100-year closed-books run |

Those features add a task that cites this plan's AC15 to AC18 as the oracle.
