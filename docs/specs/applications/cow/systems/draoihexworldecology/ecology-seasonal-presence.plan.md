# Plan: Seasonal Presence (DraoiHexWorldEcology Feature 11)

**Spec:** @docs/specs/applications/cow/systems/draoihexworldecology/ecology-seasonal-presence.md
**Status:** Not Started
**System plan:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.plan.md (row 11)

**Start conditions.** Needs these ecology features Done: Feature 1 (roster, `SeasonalSpec`, graph, parameters, `CompositeCellFields`), Feature 2 (`EcologyFields`, geography incl. `river_mouth` / `upstream_order` / `edge_distance`, reservoir init, the `ecology` stream, test helpers), Feature 3 (equations; steps 5 to 7 run every Season, audit U5, so no seasonal-specific hook is needed), Feature 4 (scheduler S1 slot after `Reproduction`, step 8, hooks, saved-field list), Feature 6 (`EcologyEvents`), Feature 10 (`nutrient.run_import`, books). Tasks marked **Blocked** wait on a named change in Feature 4 and stay on fakes until it lands. Every Blocked mark is a start condition, not a defect.

**Layer placement.**
- Package code: `Draoi/HexWorld/DraoiHexWorldEcology/` (`Draoi::HexWorld::Ecology`). Tests: `Draoi/Tests/DraoiTests/Ecology/`, `--layer draoi`.
- Shipped data and sidecar keys: `Cluiche/Assets/CoW/Global/Ecology/` plus the package test copy under `Draoi/HexWorld/DraoiHexWorldEcology/Testing/Data/`.
- Draoi edits pre-approved by the user 2026-12-18 (U4). No Dia edits.
- Not here (Follow-on in the spec): messages (Feature 7), save (Feature 8), `seasonal` command, `ecology.runs` overlay, card (Feature 9), presets (Feature 12).

## Implementation Patterns

Check each task against these before marking it Done.

- **State machine, not threads.** `SeasonalPresence` is serial and scheduler-agnostic: state in, state out, like Hydrology's `HydrologyPipeline` passes without the `ParallelFor`. It never names SimPU, the bus or a file.
- **Capture/Run/Commit.** Presence state (rings, `SeasonalSpeciesState`, accumulators) is part of the working copy that `Capture` takes and `Commit` publishes, like `HydrologySimulation` (`Draoi/HexWorld/DraoiHexWorldHydrology/HydrologySimulation.h`). Reads for events and overlay use the committed copy.
- **Determinism.** Species in node order, cells in index order, children in `upstream_order`, jitter draws one per candidate in index order from the `ecology` stream (not `RandomStreamModule`, A10). No hash-map iteration, no `<random>`.
- **Ledger.** Every array write is paired with a ledger row in the same block: `seasonal.run_spawn`, `seasonal.straggler_death`, `nutrient.run_import` (the id Feature 10 registered). Arrival and departure of mass from off-map are booked as `seasonal.arrival` and `seasonal.departure`.
- **Conditions.** `spawn.conditions` is a `Dia::Condition::ConditionExpr` evaluated through the working-field `CompositeCellFields` (U1), cursor set per cell; unregistered slot disables with one Warning.
- **No literals.** Species, node and edge ids, durations and rates come from the roster and `EcologyParameters`. Nothing names salmon or waterfowl in code.
- **Scratch** arrays (`cur`, `next`, `held`, `passage`, drift destinations) are allocated once at `Initialise` and reused.
- **Tests.** Hand-built strips, a straight river, a fork, lake and ocean mouths (`Testing/SeasonalTestGrids.h`), `OwnedEcologyWeekInput` for null and fake weekly inputs, a fake `IEcologyBandHooks`. RED then GREEN with quoted output (`.claude/skills/tdd.md`). Dispatch per `.claude/skills/dispatch.md`.

### Verification cadence

Per task: `dia run googletest --layer draoi --filter="<Suite>*" --shards 2` for the suite the task touches. The feature-wide filter (`SeasonalReservoir*:SeasonalVisitors*:SeasonalRuns*:SeasonalIntegration*`) runs only in the verification task. No full suite, no sanitizer, no mutation checks. Perf is a ballpark; cell data is compared from data, never screenshots.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | Inventory (read-only): confirm Feature 1 to 10 symbols (`SeasonalSpec` fields parsed, reservoir init, `edge_distance`, `river_mouth`, `upstream_order` direction, that Season steps 5 to 7 hit seasonal species as ordinary consumers, step 8 bias seam, the saved-field list `kSavedFixedCellFields`, weekly accumulate hook, `EcologyEvents::AddSeasonal`); read the shipped roster, graph and tags (predators, scavengers, a `carcass` detritus tag); read `Passability`/`lowFlowWeeks` in `HydrologyTypes.h` | Written inventory; list what is Blocked | Not Started | haiku | Blocked rows: task 5 (needs the step 8 bias seam), task 11 (needs the Feature 4 scheduler slots); record each missing seam as a request to Feature 4. Feature 3 needs no change (no kernel, no exemption) |
| 1 | Scaffold: add the new `.h/.cpp` files, `SeasonalTestGrids.h` and four test files to `DraoiHexWorldEcology` and `DraoiTests` | Both projects compile | Not Started | haiku | `dia docs vcxproj-add ...`; mechanical |
| 2 | Reconcile `SeasonalSpec` with Feature 1: add `mass_scale`, `run_reach`, `young_fraction`, `carcass`; validation list from the spec (including the run-species breeding-window rule); `seasonal.*` sidecar keys in both schema copies | Validation tests (one per fault), defaults, `mass_scale` default from `HabitatCapacity` | Not Started | sonnet | RED then GREEN; edits Feature 1 files minimally; covers the load part of AC1, AC36 prerequisites and AC38 (a run species with a breeding window or `birthRate` above 0 fails load) |
| 3 | Reservoir ring, ready/young returns, S2 order (`RunSeason(yearBoundary)` calls S2 first), debug `SetReservoirReady`, `GetReservoir` | AC1 to AC6 | Not Started | sonnet | RED then GREEN; n = 0, 1, 3 cases; AC5 uses a minimal S1 stub that only reads `r[0]` |
| 4 | Visitor arrival: arrive rules (season, temperature once per year), candidate cells per edge, weights with food score and jitter, per-cell cap, unplaced return, tokenised hook, `Arrival` record | AC7 to AC10, AC15 (arrival half) | Not Started | sonnet | RED then GREEN; fixed draw count test for AC10; fake hooks |
| 5 | Visitor migration bias: `MigrationBias`, inland and homeward windows, tokenised skip | AC11 | Not Started | sonnet | Blocked until Feature 4's step 8 bias seam exists; build `MigrationBias` as a pure function and test it directly meanwhile, wire it when the seam lands |
| 6 | Visitor departure: edge emptying, returns to `r[0]`/`r[n]`, stragglers `die`/`stay`, tokenised hook, `Departure` record | AC12 to AC16 | Not Started | sonnet | RED then GREEN; no births booked at departure (AC13); AC16 is a multi-year test on the strip grid with `cohort_years` 1 driven through Feature 3's real Season steps (a no-food year gives no juveniles) |
| 7 | Run accumulators and arrival: `AccumulateWeek` (frozen weeks, low-flow max), reset after S1, blocked predicate, mouth selection by `entry.water`, flow-ratio split, `Arrival` record | AC17, AC21, AC28 | Not Started | sonnet | RED then GREEN; null inputs accumulate nothing |
| 8 | Run climb: `upstream_order` rounds, fork split by `flow_ratio`, blocked share held, `RunBlocked` records, `passage`, per-cell cap excess to `r[0]` | AC18 to AC20 | Not Started | sonnet | RED then GREEN; compare whole arrays to hand-computed expected values |
| 9 | Spawn, die-off, drift, window-end departure, `die_after: false` path, `RunSpawned` record, `nutrient.run_import` ledger | AC22 to AC27 | Not Started | sonnet | RED then GREEN; AC23 runs Feature 10's run closure check; AC27 is the blocked-season reservoir loss |
| 10 | Ordinary-consumer integration (audit U5): a present visitor breeds in its window through step 7, a present species starves without food, a predator's step 5 lowers present run mass, an Away species is untouched, a `stay` straggler runs the steps; add no seasonal code path to steps 5 to 7 | AC29, AC30 | Not Started | sonnet | RED then GREEN against Feature 3's real steps on the strip and river grids. Nothing to add to Feature 3; grep the package for `feast`, `exempt` and a predation filter at close-out |
| 11 | Wire `RunSeason` (S1 slot, row 12, after `Reproduction`, calling S2 first when the due set holds Year) and `AccumulateWeek` into the scheduler; Year-band S2 entry as documented no-op; add `frozenWeeks` and `lowFlowMax` to the Draoi saved-field list (R11); events appended in Feature 6 order; `Capture`/`Run`/`Commit` copies; `ForceArrival`/`ForceDeparture`; executor bit-identity over 40 years | AC31, AC32, AC34, AC37 | Not Started | sonnet | Blocked until Feature 4 (scheduler slots); edits Feature 2/4 files minimally |
| 12 | Shipped data: one visitor and one run species in `species.json`, their `seasonal` blocks, graph nodes and edges (including `eats` edges from the shipped predators and scavengers to the run species), reservoir defaults; 10-year Small-map check | AC35, AC36, AC33 | Not Started | sonnet | Species ids follow Feature 1's convention (task 0 records it); choose the predator and scavenger nodes from the shipped graph, write the choice in Notes; a failing AC33 points at Feature 3 or 10, report it, do not patch silently |
| 13 | Exhaustive test pass: gap audit against every AC and `A1_EdgeCaseMatrix` §1; edge tests (zero-density cell, no entry cells on a listed edge, all edge cells water, ready cohort 0, cap 0 rejected, run with no mouths, mouth into Lake, fork with one blocked branch, headwater at the first cell, `cohort_years` 0 and 6, save-shaped state copy, two seasonal species at once) | Added tests green | Not Started | sonnet | Each gap ends fix now, promote or drop (CLAUDE.md Gaps and Loose Ends); say which |
| 14 | Observation scan (logs, traces, profiling, metrics, health) over files touched; implement High findings | Scoped build and tests green | Not Started | sonnet | Expected High: Info log per arrival and departure, Warning on a disabled spawn condition and on unplaced mass, `DIA_PROFILE_SCOPE` around `RunSeason`. Low: per-species presence metrics for Feature 7 |
| 15 | Scoped verification | `dia run googletest --layer draoi --filter="SeasonalReservoir*:SeasonalVisitors*:SeasonalRuns*:SeasonalIntegration*" --shards 2`, quoted pass/fail | Not Started | haiku | Report pass/fail and failing names only |

## Follow-on (owned by later features; listed there too, not tasks here)

| ID | Owner | Work |
|---|---|---|
| FO1 | Feature 7 | Publish the four seasonal messages from `GetLastEvents()` |
| FO2 | Feature 8 | Save rings and `SeasonalSpeciesState`; `frozenWeeks` and `lowFlowMax` come with the saved-field list this feature extends; mid-Season and mid-run round trip |
| FO3 | Feature 9 | `seasonal` command, `ecology.runs` overlay, card reservoir lines |
| FO4 | Feature 12 | Blocked-run and reservoir-crash presets; `SLOW_` multi-year arrival check |
| FO5 | Feature 4 | S2 slot as no-op, bias seam, weekly accumulate hook |

Those features add a task citing AC2 and AC3 (ring), AC20 (blocking) and AC27 (reservoir loss) as oracles.

**AC coverage.** AC1 to AC6: tasks 2, 3. AC7 to AC10, AC15: task 4. AC11: task 5. AC12 to AC16: task 6. AC17, AC21, AC28: task 7. AC18 to AC20: task 8. AC22 to AC27: task 9. AC29, AC30: task 10. AC31, AC32, AC34, AC37: task 11. AC33, AC35, AC36: task 12. AC38: task 2.
