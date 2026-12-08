# Plan: DraoiHexWorldSimRunner Weather Adapter and SLOW_ Hook (Feature 4)

**Spec:** @docs/specs/applications/draoi/systems/draoihexworldsimrunner/weather-adapter.md
**Status:** In Progress

Adds to `Draoi/DraoiHexWorldSimRunner/`: `Adapters/Weather/WeatherLayerIds.h`, `WeatherSetup.h/.cpp`, `WeatherWorldView.h`, `WeatherAdapter.h/.cpp`, `Testing/WeatherStubWorldSource.h`, `Testing/SlowVerdictHelper.h/.cpp`. Rows run in order (shared vcxproj and `DraoiTests` wiring). Nothing is committed by this session; the user commits. WeatherTestbed Feature 3 (the `SLOW_WeatherTestbedVerdict` CoW test, check and plan wiring) is NOT built here.

## Implementation Patterns

- Namespace `Draoi::HexWorld::SimRunner::Weather`. Inside it always qualify the sim package as `::Draoi::HexWorld::Weather::` (the two namespaces share a leaf name). No RTTI in this project: no `dynamic_cast`; a world view hands out sim data through `IWorldView::SimData(kind)`.
- Setup travels as Feature 3's `SetupList` (`SetupCommand{week, name, args}`); `WeatherSetupStep` builders in `WeatherSetup.h` produce the commands, the adapter validates them first (validate first, mutate after).
- Errors as `AdapterError`, no exceptions, no logging (plain Draoi library; `DIA_LOG_*` only where the spec expects a rejected setup list, see row 9).
- Tests in `Draoi/Tests/DraoiTests/`, suite prefix `SimRunnerWeather*` / `SimRunnerSlowVerdict`. Verify scoped: `dia run googletest --layer draoi --filter="SimRunner*" --shards 2`; CoW: `--layer cow --filter="SimRunnerWeather*"`.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | Package wiring: reference DraoiHexWorldWeather and DiaParallelExecutor, module.md deps, `Adapters/Weather/` folder, `dia check deps` / `arch` | `dia check deps`, `dia check arch` clean | Done | haiku | Weather and DiaParallelExecutor and DiaObservation project refs; module.md now requires draoi.hexworldweather (forbidden list emptied), dia.parallelexecutor, dia.observation; dia check deps OK (170 modules), arch 0 violations |
| 2 | Layer table (`WeatherLayerIds.h`) and schema test; CoW table-match test | RED-GREEN: AC 1, AC 2 | Done | sonnet | Layer table and 3 table tests in Draoi (SimRunnerWeatherLayers); schema check lives in CoW (SimRunnerWeatherAdapterTables, 5 tests) because dia check arch forbids a Cluiche/ path in Draoi tests; table written before its test (constant data), no RED captured |
| 3 | Setup model and validator (`WeatherSetupStep` builders, `WeatherSetupInfo`, validate-before-mutate) | RED-GREEN: AC 9 (list level), AC 5 (unknown key) | Done | sonnet | WeatherSetup builders and validator; 16 SimRunnerWeatherSetup tests; implementation drafted before tests, so no RED captured (deviation); SetupList carries steps as SetupCommands, pre-start steps need week 0 |
| 4 | `WeatherWorldView` and `WeatherAdapter` Start/StepWeek/CommittedLayers/GetLastProfile; spin-up not recorded, preset offset, edge_inflow, storm hold and release | RED-GREEN: AC 3, 4, 5, 6, 9, 10 | Done | sonnet | WeatherAdapter, WeatherWorldView, IWorldView::SimData seam (no RTTI); tests TestSimRunnerWeatherAdapter.cpp pass (AC 3-6, 9, 10); no RED captured (impl first) |
| 5 | Determinism and executor-agreement tests (one real-weather fixture) | AC 7, 8 | Done | sonnet | AC 7 (reuse and fresh) and AC 8 (weeks 13/26/39/52, Capped 4-range vs ReverseOrder7) on one shared fixture; plus executor comparison through SimRunner::Run |
| 6 | Weather stub world source and `SlowVerdictHelper` with the failure-capturing seam | RED-GREEN: AC 11, 12, 13 | Done | sonnet | WeatherStubWorldSource and SlowVerdictHelper (RunPlanForSlowTest, DecideSlowVerdict, ExpectSlowVerdict); 19 SimRunnerSlowVerdict tests incl gtest-spi proof; helper takes the adapter in options and returns the outcome by out-param (RunReport is not copyable) |
| 7 | CoW side: equivalence of adapter storm setup against `DirectSink`; consumer-boundary grep gate (AC 14). The `SLOW_WeatherTestbedVerdict` test, check/plan wiring and F2/F3 spec/plan updates belong to WeatherTestbed Feature 3 and are not built here | AC 14 grep gate; equivalence test | Done | sonnet | AC 14 grep gate clean (only CoW include under Adapters/ is the public layer-id header; no CoW run/verdict/baseline/report code; no Cluiche include in package). DirectSink equivalence NOT built: DirectSink has no storm path (ForceStorm returns 'not a mutation command'), see report. SLOW_ test and F2/F3 updates left to WeatherTestbed F3 |
| 8 | Gap audit of AC 1-16 and edge tests (no mutation checks) | Edge tests pass | Done | sonnet | Edge tests added (storm longer than run, storm at week 3, rejected list leaves base params, zero-week run, no spin-up calendar, profile bounds, second Start reset, runner integration, unknown world/bad setup in runner); no mutation checks |
| 9 | Observation Opportunity Scan, implement High findings only | Scan result | Done | sonnet | High findings implemented: DIA_LOG_WARNING on a rejected run (Start), StepWeek before Start, storm refusal, and unknown world id in the stub source. Low: no metrics or IHealthReporter (adapter is a pure library class); no per-run timing log |
| 10 | Scoped verification: `dia run googletest --layer draoi --filter="SimRunner*" --shards 2`, cow filter, `dia check deps`, `dia check arch`, `dia docs precommit` | All clean | Done | haiku | SimRunner* draoi 313 ran 313 passed (2 shards 157+156); cow SimRunnerWeather* 5 ran 5 passed (3+2); dia check deps OK, arch 0 violations, precommit PASS |
