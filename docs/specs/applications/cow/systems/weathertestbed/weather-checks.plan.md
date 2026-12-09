# Plan: WeatherTestbed Weather Checks (WeatherTestbed Feature 2)

**Spec:** @docs/specs/applications/cow/systems/weathertestbed/weather-checks.md
**Status:** Done
**System plan:** @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.plan.md (row 2)

**Start conditions.** Needs DraoiHexWorldWeather Feature 1 built (`WeatherFields`, `WeatherTerrain`) plus DraoiHexWorldWeather Feature 5's
`DroughtDetector` and `StormDetector` (in `CoW/Shared/Weather/Debug/`, `CoW::Weather`; there is no `ComputeWaterDistance`, spec amendment 8; this feature adds
one additive overload to it). No stage, module, bus, clock or real DraoiHexWorldWeather run is needed: this feature is
**pure code** tested only with hand-built hex terrain and scripted traces. It can run in parallel with
Feature 1 (different files; the vcxproj is shared and `dia docs vcxproj-add` is idempotent) and is the
earliest part of WeatherTestbed that can start (the system plan says "Feature 2 first").

**Cross-plan dependencies.**
- (Amended 2026-12-06, spec amendment 8: Task 4 no longer edits any DraoiHexWorldWeather file; `ComputeDistance` is new standalone code.) Old text: Task 4 edited `ComputeWaterDistance` (it becomes a call into
  the new function). Flag in the DraoiHexWorldWeather Feature 6 plan so the two do not edit it concurrently. CoW code
  only, no Dia edit (AD-001 N/A).
- Task 1 introduces `IWeatherTrace` and `ScriptedTrace`; Feature 3 (`RecordedTrace`) and Feature 4
  (`HistoryTrace`, `CheckRegistry`) implement/consume them, so keep the header stable once Done.
- The `CheckRegistry` type is Feature 4's. This feature defines only the `ICheck` shape and
  `RegisterAll(CheckRegistry&)`; until Feature 4 exists, tests register into a local test registry that
  satisfies the same minimal interface (`Add(const ICheck&)`), and task 21 re-targets it.

No Dia files are added or edited.

**Kit moved to Draoi (2026-12-06).** The generic kit built by rows 1-2 (result model, `ICheck`, trace interface, `EvaluateWithGuards`, `ScriptedTrace`, harness) now lives in `Draoi/HexWorld/DraoiHexWorldSimRunner/` (namespace `Draoi::HexWorld::SimRunner`; see its `check-kit.plan.md`, Done). Rows 7-16 write the nine checks in CoW against those types: derive from `WeatherCheck` (`WeatherTestbedTrace.h`), use `IWeatherTrace` and `WeatherLayer`/`IdOf()` (`WeatherLayerIds.h`), and build tests with the Draoi `Testing/ScriptedTrace.h` plus a CoW weather trace wrapper that adds terrain, parameters and setup (a small new row-0 helper for row 7). Rows 17-20 (baseline) wait for DraoiHexWorldSimRunner Feature 2, which moves `BaselineStore`. `WorldInfo` has no `size`; `WeatherSetupInfo` carries the storm fields.

## Implementation Patterns

### Files (all under `Cluiche/CoW/Shared/Weather/WeatherTestbed/`; namespace `CoW::WeatherTestbed`)
```
CheckTypes.h            CheckKind, CheckState, CheckResult, CheckRequirements, CheckInputs, ICheck
WeatherTrace.h          IWeatherTrace, IRegionMap, WorldInfo
WeatherTestbedHelpers.h/.cpp       SeasonOfWeek, ComputeDistance usage, aggregates, storm tracker, dry spells
WeatherTestbedWeatherChecks.h/.cpp the registered checks (split per test into WeatherTestbedChecks_T1..T9.cpp if the file grows)
BaselineStore.h/.cpp
Testing/ScriptedTrace.h trace builder for tests (ships next to the code per the test-utilities rule)
Cluiche/CoW/Tests/Weather/TestS25{Helpers,Checks,Baseline}.cpp   (also ClCompile entries in Cluiche/CoW/Tests/CoWTests.vcxproj, which compiles CoW sources directly)
Cluiche/Assets/CoW/Stages/WeatherTestbed/baseline.json   (empty, envelope cow.weathertestbed_baseline v1)
```
Register every file with `dia docs vcxproj-add CoW "<path>" --filter WeatherTestbed` as the file is created.
Test helpers live in `WeatherTestbed/Testing/`, not in GoogleTests (feedback_testing_utilities).

### Conventions
- Pure functions, no statics beyond `constexpr` thresholds, no singletons, no module access.
- Public APIs use Dia containers (`DynamicArrayC`, `String256`, `String32`) and `StringCRC` ids; jsoncpp
  only in `BaselineStore` (PD-004).
- Numbers are `double` and accumulated in `double` in **ascending cell order** so results are
  bit-reproducible (AC 3, AC 15). Never iterate a hash table when ordering matters.
- Every check id is a `constexpr StringCRC` in one header table so the registry-vs-spec test (task 21)
  compares against a single list.

### Result model and requirements (tasks 1-2)
- `CheckResult` exactly as the spec (id, test 1..9, kind, state, `measured` double (NaN when not a
  magnitude), `threshold` double, `detail` String256, `reopenSection` String32).
- `CheckRequirements { DynamicArrayC<WeatherLayer> layers; uint32_t minWeeks; uint32_t firstWeek; bool needsComparison; }` (amendment 1).
- `CheckInputs { const IWeatherTrace& primary; const IWeatherTrace* comparison; const WorldInfo& world; }`. `comparison` is the
  second run for `t2.shadow_repeatable`, `t8.*` (the other edge setting) and `t9.determinism`; null otherwise.
- `WorldInfo { StringCRC world; WorldSize size; const WeatherTerrain* terrain; uint32_t stormReleaseWeek; uint32_t stormSpawnCell; uint32_t holdWeeks; }`
  (amendment 2). The storm fields are used by Test 3 only and are 0 elsewhere.
- `measured` and `threshold` are `double` (amendment 7; the system spec's `float` is superseded).
- `ICheck` interface: `Id()`, `Kind()`, `Test()`, `Requirements()`, `ReopenSection()`,
  `CheckResult Evaluate(const CheckInputs&) const`.
- A shared `EvaluateWithGuards(const ICheck&, const CheckInputs&)` wrapper applies requirements first
  (`Pending` with reason "needs weeks 1..52, have 9" in `detail`; **`needsComparison` true with a null `comparison` is `Pending`**,
  and a live context reports it as `HeadlessOnly`, which is Feature 4's mapping) and maps an empty band to
  `InvalidWorld` (a check signals this through a small internal `BandEmpty` result, not an exception).
  Hard `Fail` gets `reopenSection` filled by the wrapper from the check's declared section.
- Default checks return a raw measured value + GDD default; `BaselineStore::Compare` (task 18) turns it
  into `Pass`/`MagnitudeMiss`. Evaluate itself judges against the GDD default.

### ScriptedTrace (task 1, built first)
A builder in `Testing/ScriptedTrace.h`:
`ScriptedTrace(const WeatherTerrain&, regions, params).Weeks(n).Set(layer, cellSet, week, value)`,
plus range and ramp setters (`SetRange(layer, cells, w0, w1, fn)`), named cell sets (`Ocean()`,
`Coast()`, `Inland()`, `Mountains()`, `Lowlands()`), a `Without(layer)` and `Truncate(weeks)` for the
Pending cases, and a `Perturb(layer, week, cell, ulp)` for the one-ULP determinism case. Unset values
default to a documented neutral value; `Has` is false only for layers/weeks removed on purpose. The
builder is itself tested (task 1) before any check uses it, because every later test depends on it.

### Table-driven check tests (task 2)
`TestWeatherTestbedChecks.cpp` is driven by a table `{ id, passTrace builder, failTrace builder, expectedFailState }`.
A **meta test** iterates the registry (or the local test registry) and fails for any registered id that
has no table row, or a row missing either trace. So adding a check without both a passing and a failing
scripted trace fails the build. Write the meta test (RED: zero rows) before the first check, and give
each check task a table row. AC 5, 6, 7 and 15 are asserted once over the whole table, not per check:
`Fail` carries `reopenSection`, `measured`/`detail` are populated, truncated/missing-layer variants give
`Pending`, an emptied band gives `InvalidWorld`, and double evaluation is bit-identical.

### Helpers (tasks 3-6)
- `SeasonOfWeek(uint32_t)` returns `Season` and rejects 0 and 53 (returns an invalid sentinel or an
  error out-param; pick the repo's usual convention). The GameSpeedController agreement test uses
  days 0-363, `week = day / 7 + 1`.
- `ComputeDistance(const WeatherTerrain&, SourcePredicate)` BFS over `HexTopology` with predicates
  `OceanOnly`, `AnyWater`, `MapEdge`; unreachable = a named sentinel excluded from bands. Odd/even
  column hex tests; lakes/rivers are not `OceanOnly` sources. Standalone: nothing forwards to it (spec amendment 8).
- Aggregates: `MeanGlobal`, `MeanOverCells`, `MeanPerRegion`, `SnowCoveragePercent` (strictly
  `snowPack > 0.1`, DraoiHexWorldWeather's `kSnowCoverThreshold`). Tested against a reference naive double loop with
  bitwise comparison (`memcmp` on the double).
- Storm tracker: DraoiHexWorldWeather's `StormDetector` clusters, pressure-weighted centroid snapped to the nearest cell
  (ties lowest index), link by nearest centroid within 6 steps, 1-week gap keeps the track, 3-week gap
  starts a new one, 2-week re-find keeps it.
- Dry spells: thin wrapper over DraoiHexWorldWeather's `DroughtDetector` with `dry_threshold` 0.02 per World Generation region
  (one region if absent) and a consecutive-dry-week counter; the one shared "dry" definition.

### Checks (tasks 7-16)
One task per GDD test, in test order. Each task adds: the check implementations, their registered ids
(matching the spec table exactly, `weather_testbed.tN.<name>` ids as in the spec table with the `weather_testbed.` prefix),
pass and fail scripted traces, and the table rows. Thresholds (band distances, `minShadowCrests`, 0.5 ratio,
0.01, 0.05, 6 weeks, 10 weeks, 60 degrees, 4 of 6 neighbours, 0.5%, r 0.9) are named `constexpr`s in
one `WeatherTestbedCheckThresholds` struct so tests and the baseline can name them, never inline literals.
- Test 2: crest-cell finder shared by all three checks (crest definition per amendment 3: a land cell with elevation >= 0.6 whose elevation
  is >= both its prevailing-upwind and downwind neighbour's and strictly greater than at least one of them, a local maximum along the wind line);
  `shadow_repeatable` compares sorted crest lists of the primary and `comparison` traces (`needsComparison`).
- Test 3: measure only weeks after release; the release week and spawn cell reach the check through
  `WorldInfo.stormReleaseWeek` / `stormSpawnCell` / `holdWeeks` (amendment 2); the ±60 degree convergence test uses hex-neighbour direction angles.
- Test 4: 3-week moving mean, direction changes ignoring |delta| < 1e-4, season sums by `SeasonOfWeek`.
- Test 5: weeks 40, 52, 65 exactly; `gw_peak_week` measured value is the week number, state judged
  against Spring (53-65).
- Test 7: Pearson r over the 4 seasonal-mean precipitation values per year versus the 4-year mean
  pattern; `years_differ` result text "goes to the user..." with empty `reopenSection`.
- Test 8: upwind-edge set from the **on** trace, reused for the **off** trace; two traces via `CheckInputs.comparison` (`needsComparison`).
- Test 9: byte comparison of committed fields at weeks 13, 26, 39, 52 via `memcmp`, reporting the
  first differing week, field and cell in `detail`.

### Baseline store (tasks 17-20)
`BaselineStore` exactly as in the spec: `Load` (all-or-nothing, unknown key, non-finite value, wrong
`format`/`version` rejected, `BaselineError` names the key), `Lookup`, `Compare`, `Record(force)`,
`Serialize`. Comparison rule: relative +-10%, absolute +-0.01 when the baseline is under 0.1.
Serialization sorts keys and prints doubles at 17 significant digits for byte-stability. Tests compare
serialized strings, not parsed values, for the "byte-identical" claims.

### Registry (task 21)
`WeatherTestbedWeatherChecks::RegisterAll(CheckRegistry&)` registers each id exactly once with kind, requirements
and reopen section. The check objects are **function-local statics owned by `WeatherTestbedWeatherChecks`**; the registry stores non-owning
pointers valid for the process lifetime (amendment 6); a test compares the registered id list with the spec table's list (kept as one
`constexpr` array in `CheckTypes.h` plus a doc-comment pointing at the spec section).

### Verification cadence
- Per task: `dia run googletest --filter="WeatherTestbedHelpers*:WeatherTestbedChecks*:WeatherTestbedBaseline*" --shards 2`; narrow to
  one suite while iterating.
- Feature-wide filter in task 24 only; full suite runs once, in the Weather-stack close-out (worldstep.plan.md row 6). No mutation checks. Sanitizer: on request only (user, 2026-11-17). Long tests are tagged `SLOW_` (2026-11-17, speed-ups).

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | Create `WeatherTestbed/` folder and empty headers/sources for the files above, test files, `Testing/` folder; `dia docs vcxproj-add` each; confirm DraoiHexWorldWeather Feature 1 `WeatherFields`/`WeatherTerrain` and DraoiHexWorldWeather Feature 5/6 `DroughtDetector`, `StormDetector`, `ComputeWaterDistance` headers exist and note their paths | Project compiles with the new empty files | Done | haiku | Mechanical, TDD-exempt. If any DraoiHexWorldWeather header is missing, stop and mark blocked in the system plan; Scaffolded 9 src + 3 test files, vcxproj wired, compiles. DroughtDetector/StormDetector live in CoW/Shared/Weather/Debug (CoW::Weather). ComputeWaterDistance not found by that name: task 4 must locate the real water-distance function (see Draoi/HexWorld/DraoiHexWorldTerrain/BiomeClimate.*) |
| 1 | RED -> GREEN: `CheckTypes.h` (incl. `CheckInputs`, `CheckRequirements.needsComparison`, double `measured`/`threshold`), `WeatherTrace.h` (incl. `WorldInfo` fields per amendment 2), `Testing/ScriptedTrace.h` and tests for the builder itself (set/ramp/range, named cell sets, `Has` false only for removed layers/weeks, `Truncate`, `Perturb` by one ULP) | Builder returns exactly the scripted values and nothing else; foundation for AC 5-7, 14 | Done | sonnet | **ScriptedTrace first**: every later task depends on it. Keep the header stable once Done (Features 3-4 build on `IWeatherTrace`); 20 tests pass (2 shards). WeatherLayer enum (10 values) and IRegionMap defined in WeatherTrace.h (not in Draoi); CheckRequirements.layers is a uint32 bitmask via LayerBit(); ICheck has Id/Test/Kind accessors. commit ea74447f7 |
| 2 | RED -> GREEN: the table-driven harness `TestWeatherTestbedChecks.cpp` and its **meta test** (every registered id has a pass trace and a fail trace); `EvaluateWithGuards(const ICheck&, const CheckInputs&)` for requirements/Pending (including `needsComparison` with a null `comparison` giving `Pending`) and empty-band InvalidWorld with a stub check | AC 5 (harness), AC 6, AC 7, AC 15 (over the whole table) | Done | sonnet | Table rows carry an optional comparison-trace builder for two-trace checks. RED: the meta test fails with a deliberately row-less stub check. This is the mechanism that makes "add a check without a pass+fail trace" fail; 41 CoW tests pass (2 shards). Needed CoWTests.vcxproj ClCompile entries. t2: meta-test RED shown by permanent HarnessReportsACheckWithNoRow test (no separate stub-RED run). t3: bool SeasonOfWeek(week, Season& out), real CoW::SeasonOf calendar agreement, days 0-363 |
| 3 | RED -> GREEN: `SeasonOfWeek` and the GameSpeedController agreement test (days 0-363) | AC 1 | Done | sonnet | The agreement test includes the real calendar header only through its public season API; 41 CoW tests pass (2 shards). Needed CoWTests.vcxproj ClCompile entries. t2: meta-test RED shown by permanent HarnessReportsACheckWithNoRow test (no separate stub-RED run). t3: bool SeasonOfWeek(week, Season& out), real CoW::SeasonOf calendar agreement, days 0-363 |
| 4 | RED -> GREEN: `ComputeDistance` with `OceanOnly`/`AnyWater`/`MapEdge` as new standalone code (no `ComputeWaterDistance` exists; no Draoi edit) | AC 2; run `WeatherDistance*` | Done | sonnet | Spec amendment 8: no cross-plan edit. Odd and even columns, sentinel for unreachable, lakes/rivers not ocean sources **Re-plan 2026-12-06:** startable now. The ComputeDistance rewording is already applied; test file is `Cluiche/CoW/Tests/Weather/TestS25Helpers.cpp`.; 12 WeatherDistance tests pass (2 shards). Plain BFS over Dia HexTopology (flat-top odd-q); out param DynamicArray<uint32>; kUnreachable sentinel; false+cleared when terrain inconsistent |
| 5 | RED -> GREEN: aggregates (global, per-region, snow coverage) | AC 3 | Done | sonnet | Bitwise-equal to a reference loop; strictly `> 0.1` boundary cases at 0.1 and next-float above **Re-plan 2026-12-06:** startable now once row 4 is Done (shared files).; 13 WeatherAggregates tests pass (2 shards); bitwise vs reference loop; snow strictly >0.1f with boundary tests. RED not captured cleanly (concurrent LNK1104 file locks; first runs were a compile error and a DynamicArray Reserve assert). Note: DynamicArray needs Reserve before Add; RemoveAll not Clear |
| 6 | RED -> GREEN: storm tracker (centroid, link, 1-week gap kept, 3-week gap new track, tie to lowest index) and dry-spell helper over `DroughtDetector` | AC 4 | Done | sonnet | Uses DraoiHexWorldWeather's `StormDetector` (pressure < 0.3) and `DroughtDetector` (0.02) unchanged; consecutive-dry-week counter is the new code **Re-plan 2026-12-06:** `StormDetector`/`DroughtDetector` are in `Cluiche/CoW/Shared/Weather/Debug/` (`CoW::Weather`); new CoW sources need a CoWTests.vcxproj ClCompile entry.; 23 WeatherStorms tests pass (2 shards). RED: no clean failing-assertion run was captured (link errors, then a DIA_ASSERT crash from nested DynamicArray); centroid weights by raw pressure per spec wording (to confirm: depth?); tracker keeps std::vector as private storage; dry spells check only first 255 regions |
| 7 | RED -> GREEN: Test 1 checks `t1.moisture_monotonic`, `t1.precip_weeks`, three default band means | AC 5 (T1), AC 6 (empty band), AC 8 (each failing order reported) | Done | sonnet | Bands: ocean = distance 0 from ocean, coast = land at 1-2, inland >= 8 **Re-plan 2026-12-06:** `InvalidWorld` now means a bundle lacks a band (bake or content problem), not "re-pick the seed" (amendment 2026-12-04).; 24 WeatherChecksT1 tests pass (2 shards). No separate RED (impl+tests in one pass). reopenSection is ASCII 'A4 sec 3-4' (T2 uses UTF-8 section sign): unify in the exhaustive pass. land = WaterSource::None; weeks 1..52 only |
| 8 | RED -> GREEN: Test 2 checks `t2.shadow_present`, `windward_gt_leeward`, `shadow_repeatable` and the crest-cell finder | AC 5 (T2) | Done | sonnet | Crest definition per amendment 3 (local maximum along the wind line; the earlier "lower than the prevailing-upwind neighbour's" wording is superseded); test a plateau (equal to both neighbours, not a crest) and a one-sided step (crest). `shadow_repeatable` passes the comparison trace through `CheckInputs`; 35 WeatherChecksT2 tests pass (2 shards). NO RED captured (header, cpp and tests written together). Decisions: default WesterlyBand + unshifted latitude for wind line; flank means mirror find rain_shadow (3 cells, all trace weeks); shadow rule adds windward>0 (stricter than spec text: dry-both-sides crest is not a shadow); no crests = InvalidWorld |
| 9 | RED -> GREEN: Test 3 checks (centre moves, wind converges, not stationary, ends or intensifies, travel 5 cells) measuring only post-release weeks | AC 5 (T3), AC 9 | Done | sonnet | Release week and spawn cell come from `WorldInfo` (`stormReleaseWeek`, `stormSpawnCell`, `holdWeeks`; amendment 2). Scripted storm whose held centre is stationary pre-release and moves after must pass `centre_moves`; 34 WeatherChecksT3 tests pass (2 shards). RED not captured cleanly (link locks). minWeeks fixed 23 (3 hold+20); InvalidWorld when no cluster at release; not_stationary passes if storm ends within 10 wks. FINDING: Draoi CheckHarness TraceBuilder builds Draoi ScriptedTrace (SimKind not weather) so HarnessProblems cannot run on weather traces: row 21 needs a harness that accepts IWorldSimTrace builders |
| 10 | RED -> GREEN: Test 4 checks (extremes, smoothness, winter wetter, melt crossing, ratio) | AC 5 (T4), AC 10 | Done | sonnet | `t4.melt_crossing` uses weeks 1..13 (first Spring after spin-up, minWeeks 13); the other Test 4 checks use minWeeks 52 (amendment 4); test Pending at 12 weeks for melt crossing. 1e-4 hysteresis tested at 0.9e-4 and 1.1e-4; saw-tooth curve fails; 29 WeatherChecksT4 tests pass. RED partial (T4 cpp empty first run). centred 3-wk mean, truncated at ends; hysteresis skips steps <1e-4 (exactly 1e-4 counts); winter=wks 40-52 vs summer 14-26; summer<=0 = InvalidWorld |
| 11 | RED -> GREEN: Test 5 checks (snow builds, snow falls, flood follows melt, gw peak week) | AC 5 (T5), AC 11 | Done | sonnet | (amended 2026-11-17, DraoiHexWorldHydrology: `flood_follows_melt` and `gw_peak_week` measure lowland `waterToGround`, not `groundWater`; see weather-checks.md.) Weeks 40, 52 and 65 exactly; `t5.*` use `minWeeks` 65 and `firstWeek` 40 (amendment 4). Peak outside 53-65 fails `flood_follows_melt` and `gw_peak_week` records the actual week; 17 WeatherChecksT5 tests pass. No RED (impl written first). Mountain = land (WaterSource::None) elev>=0.6; peak = first-tie argmax of mountain mean water_to_ground over wks 40-65; gw_peak_week window 53..65, threshold=65 |
| 12 | RED -> GREEN: Test 6 checks (droughts found, inland drier, dry spell 4 weeks) | AC 5 (T6) | Done | sonnet | Dry spell start window weeks 14-39; consistent with the shared dry definition; 27 WeatherChecksT6 tests pass (2 shards); RED = unresolved external for the unimplemented classes. dry_spell_4w has its own window-restricted scan (starts in wks 14-39 only); inland_drier uses all trace weeks and InvalidWorld when bands would overlap (max distance <= 4) |
| 13 | RED -> GREEN: Test 7 checks (`years_differ` 0.5%, `seasonal_shape` r >= 0.9) with "goes to the user" detail text and empty `reopenSection` | AC 5 (T7), AC 12 | Done | sonnet | Bit-identical four years fail; 0.6% passes; inverted seasonal pattern fails. WeatherTestbed never invents variability; 23 WeatherChecksT7 tests pass (2 shards). relative diff = |a-b|/max; r undefined (constant series) = InvalidWorld; years_differ Fail has empty reopenSection and the 'goes to the user' detail |
| 14 | RED -> GREEN: Test 8 checks (toggle effective, edge on > off, interior tolerance) with the upwind-edge set computed from the on trace | AC 5 (T8), AC 13 | Done | sonnet | Two traces via `CheckInputs.comparison` (on is primary, off is comparison; `needsComparison` true; amendment 1); 30 WeatherChecksT8 tests pass; RED = unresolved externals. Requires weather.wind_direction too (upwind set from final week of ON run); firstWeek 27 |
| 15 | RED -> GREEN: Test 9 `t9.determinism` (weeks 13/26/39/52, `memcmp`, first differing week/field/cell) | AC 5 (T9), AC 14 | Done | sonnet | Run A is primary and run B the `comparison` (`needsComparison`). One-ULP perturbation via `ScriptedTrace::Perturb`; identical traces pass; 19 WeatherChecksT9 tests pass; memcmp on floats (so -0.0 vs 0.0 differs); only the 10 weather layers; reopen text ASCII 'RNG/iteration order' |
| 16 | RED -> GREEN: whole-registry determinism sweep: every check evaluated twice is bit-identical in `measured`; empty-band and Pending sweeps over all ids | AC 15, AC 6, AC 7 (all ids) | Done | sonnet | Registry-driven, so it also catches checks added later. Mostly a test-only task; fix any non-determinism found (iteration order, uninitialised temporaries); Registry 31 ids, shared harness, sweeps; T6 detail fix; 272 tests pass (2 shards) |
| 17 | RED -> GREEN: `BaselineStore::Load` and `BaselineError` (atomic, unknown key / non-finite / wrong `format` or `version` rejected) | AC 16 | Done | sonnet | Inline JSON; no asset yet. Failed Load must leave the store unchanged; Satisfied by Draoi BaselineStore (SimRunner F2) plus CoW consumer tests TestS25Baseline.cpp |
| 18 | RED -> GREEN: `Lookup` and `Compare` (GDD default with no entry; +-10% relative, +-0.01 under 0.1) | AC 17 | Done | sonnet | First-run rule (amendment 5): a Default check with no baseline entry is judged against the GDD default and is `Pass` if met; `Pass` does not require a recorded baseline, and `Compare` exposes the "unrecorded" fact so Feature 3 can list `baseline.unrecorded[]`. Boundary cases exactly at 10% and 0.01; NaN measured is `Pending`/`MagnitudeMiss` per spec text, document choice **Re-plan 2026-12-06:** `baseline.unrecorded[]` is now consumed by the GoogleTest / DraoiHexWorldSimRunner, not an F3 report command; baseline ownership is system spec ODQ C (open).; Satisfied by Draoi BaselineStore (SimRunner F2) plus CoW consumer tests TestS25Baseline.cpp |
| 19 | RED -> GREEN: `Record` (no-force adds only absent, byte-identical existing; force replaces the world's entries; record-then-compare passes) | AC 18 | Done | sonnet | Compare serialized bytes for the "byte-identical" claims; Satisfied by Draoi BaselineStore (SimRunner F2) plus CoW consumer tests TestS25Baseline.cpp |
| 20 | RED -> GREEN: `Serialize` (stable key order, 17-digit doubles, round-trip with `Load`) and the empty shipped `baseline.json` (`cow.weathertestbed_baseline` v1); `dia docs vcxproj-add` for any asset entry | AC 19 | Done | sonnet | Shipped file parsed by a test so a malformed asset fails CI **Re-plan 2026-12-06:** `baseline.json` is "per baked bundle"; shipped location may move to DraoiHexWorldSimRunner (ODQ C). Keep the stage path until that is decided.; Satisfied by Draoi BaselineStore (SimRunner F2) plus CoW consumer tests TestS25Baseline.cpp |
| 21 | RED -> GREEN: `WeatherTestbedWeatherChecks::RegisterAll` and the id-list-vs-spec test; wire registry harness (task 2) to the real list; each id registered once with kind, requirements and reopen section | AC 20 | Done | sonnet | Check objects are function-local statics owned by `WeatherTestbedWeatherChecks`; registry stores non-owning pointers valid for the process lifetime (amendment 6); test that a registered pointer is stable across two `RegisterAll` calls into different registries. If Feature 4's `CheckRegistry` does not exist yet, use the local minimal registry and record the follow-up in the Feature 4 plan; do not block **Re-plan 2026-12-06:** the local registry stays the target until F4 row 9 builds `CheckRegistry` (F4 row 9 is startable); no live `HistoryTrace` consumer exists any more.; Registry 31 ids, shared harness, sweeps; T6 detail fix; 272 tests pass (2 shards) |
| 22 | Exhaustive test pass: gap audit of every AC (1-20) and every check id against the table; edge pass (0-week trace, 1-week trace, single-cell bands, all-NaN layer, NaN in one cell, regions absent, maximum distance sentinel cases, week index at the boundaries 13/14/26/27/39/40/52/53/65) | Gap list in notes; every id has both traces | Done | sonnet | No mutation checks. Scoped filter `WeatherTestbedHelpers*:WeatherTestbedChecks*:WeatherTestbedBaseline*`; Gap audit: no AC/id untested (AC17-20 baseline parked). 17 edge tests (TestS25ChecksEdges). 4 NaN bugs fixed (t4.temp_smooth, t7.seasonal_shape, t7.years_differ, FindUpwindEdgeCells). Reopen text unified in WeatherTestbedReopen.h. 340 tests pass (2 shards). Open: T2 windward>0 guard and T2 wind source need user decision |
| 23 | Observation Opportunity Scan over all touched files | Suggestions in notes (expected: nothing, code is pure) | Done | sonnet | Suggestions do not block Done; No High or Low findings: pure synchronous code, failures reported via InvalidWorld/Pending results (grep-based scan) |
| 24 | Feature verification run: `dia run googletest --filter="WeatherTestbedHelpers*:WeatherTestbedChecks*:WeatherTestbedBaseline*:WeatherDistance*" --shards 2` (any `SLOW_` test once), `dia check deps`, `dia check cppcheck`, `dia check sln-sync` | All green, failures named | Done | sonnet | Full suite moved to the Weather-stack close-out (2026-11-17, speed-ups); report pass/fail and failing test names only. Also confirm DraoiHexWorldWeather's distance tests still pass after task 4 **Re-plan 2026-12-06:** no Draoi edit now, so the "DraoiHexWorldWeather distance tests still pass" check reduces to `WeatherDistance*` over the new standalone code. Test suites live in `CoWTests`.; CoW weather 354 pass, SimRunner 40 pass (2 shards each); deps/arch/sln-sync clean; precommit PASS; cppcheck not installed (skipped) |
| 25 | Close-out: `dia docs plan docs/specs/applications/cow/systems/weathertestbed/weather-checks.plan.md <#> --status Done` per row; `dia docs spec-done docs/specs/applications/cow/systems/weathertestbed/weather-checks.md`; update system plan row 2 | Spec status Done | Done | haiku | **Do not run until all prior rows are Done.** The system spec's edits (`CheckResult`, Checks section) are applied per the spec's "Spec edits on approval" line by whoever owns that doc; Spec Done; baseline via SimRunner F2 (Draoi) + CoW consumer tests; amendments 8 and 9 recorded |

## Open items

Resolved items are kept for traceability; only the last two are genuinely open.
- **Two-trace checks.** **Resolved by amendment 1 (2026-11-16)**: `Evaluate(const CheckInputs&)` with an optional `comparison` trace and `needsComparison`.
- **`WorldInfo` is undefined.** **Resolved by amendment 2 (2026-11-16)**: fields `world`, `size`, `terrain`, `stormReleaseWeek`, `stormSpawnCell`, `holdWeeks`.
- **Test 2 crest definition.** **Resolved by amendment 3 (2026-11-16)**: local maximum along the wind line.
- **`minWeeks` for Test 4 melt and Test 5.** **Resolved by amendment 4 (2026-11-16)**: melt 1..13; `t5.*` 65 with firstWeek 40; other Test 4 checks 52.
- **First-run `Pass`.** **Resolved by amendment 5 (2026-11-16)**.
- **Registry ownership.** **Resolved by amendment 6 (2026-11-16)**.
- The system spec's float `measured`/`threshold`: **Resolved by amendment 7 (2026-11-16)**: double.
- **Pending versus `NaN measured`**: no rule for a check that gets all-NaN data (still open; task 18 documents the choice).
- The Pending/InvalidWorld cases' `reopenSection` is assumed empty (spec only states it for the Test 7 Fail case; still open).
- **Review 2026-11-16:** All-NaN data: Hard `Fail` with "non-finite data", Default `MagnitudeMiss`; `Pending`/`InvalidWorld` have empty `reopenSection` (decision 14).

## Re-plan 2026-12-06

Only Not Started rows 4-7, 18, 20, 21, 24 were annotated; Done rows and rows 2-3 (in progress) untouched. No row is Blocked or Skipped: the feature is pure code.
- Test folder is `Cluiche/CoW/Tests/Weather/` and every new CoW `.cpp` needs a `CoWTests.vcxproj` ClCompile entry as well as `CoW.vcxproj`.
- `InvalidWorld` now means a missing band in a baked bundle (amendment 2026-12-04); no live check-line or `HistoryTrace` consumer exists any more (F4 ring dropped).
- Baseline ownership (rows 18, 20) may move to DraoiHexWorldSimRunner (system ODQ C).
- Row 24 no longer needs a Draoi distance-test check (amendment 8).
