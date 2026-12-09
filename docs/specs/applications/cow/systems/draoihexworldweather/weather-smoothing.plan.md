# Plan: DraoiHexWorldWeather Smoothing (DraoiHexWorldWeather Feature 9)

**Spec:** @docs/specs/applications/cow/systems/draoihexworldweather/weather-smoothing.md
**Status:** Done (re-planned 2026-12-04 against Draoi paths)
**System plan:** @docs/specs/applications/cow/systems/draoihexworldweather/draoihexworldweather.plan.md (row 6c)

Rebuilt 2026-11-18 against the world-sim review amendment. Two changes only reach this plan:
- **The preview reads the influence kind catalogue** (`weather-influence.plan.md`), so a new kind previews with **no
  code change**. The hard-coded storm, wetter, drier, warmer and cooler look table and the `InfluenceKind` enum in the
  preview are **deleted**; each kind's visual deltas are catalogue columns (open item 9).
- **`preview_fade_days` is a row of DraoiHexWorldWeather's parameter sidecar**, read from the per-step `WeatherParameters` snapshot
  (`ParamBinding`), not a descriptor-table row. The smoothing never alters the world-blackboard summaries, which carry
  committed-week values only.
Everything else (the blend maths, the three-buffer rotation, `SmoothedWeather`, determinism and isolation) is
unchanged and kept.

**Needs these plans Done:**
- `weather-data.plan.md` (DraoiHexWorldWeather Feature 1): `WeatherFields`, the sidecar `influence.preview_fade_days` row and
  `ParamBinding` (for `fadeInDays`).
- `weather-influence.plan.md` (DraoiHexWorldWeather Feature 7): the kind catalogue, `InfluenceId` and `kNotLanded`, and the book (for the
  preview source). The pure blend and the rotation tasks do not need it.
- `weather-module.plan.md`, `ca-pipeline.plan.md` and `weather-save.plan.md` for the tasks marked Blocked below.
`parameter-files.plan.md` is transitive. `grid-search-helpers.plan.md`, `worldsim-kit.plan.md`,
`biome-registry.plan.md` and `blackboard-scopes.plan.md` are not needed here.

**Startable earlier on fakes.** The blend helpers, `SmoothedWeather::BindFields`, `SampleRange` and the preview
strength curve (Tasks 2 to 7) are pure logic on hand-built `WeatherFields` pairs and need only DraoiHexWorldWeather Feature 1's types.
The preview looks and storage (Task 7) run on a fake preview source and a fixture catalogue. Tasks 12 to 16
need pieces of the pipeline, module, save and debug plans and are marked **Blocked until <named capability> from
<plan>**. Every Blocked mark is a start condition, not a defect.

**Division of work with the sibling plans (no duplication).** This plan owns the pure blend maths, `SmoothedWeather`,
`InfluencePreview` and the interface they read. Not repeated here:
- the module's `GetSmoothed()` and preview-source wiring is part of the module-owned book and climate task in
  `weather-module.plan.md`; this plan's Task 13 adds the Feature 9 behaviour tests on top of it;
- `weather-influence.plan.md` builds the book-side implementation of the interface (`InfluenceBookPreviewSource`) and
  stamps `landedDay` in `InfluenceBook::Age`; this plan only defines the interface (Task 7);
- panel rows (`commitDay`, `t`, preview count) and the raw-or-smoothed wind toggle are the card in
  `weather-debug.plan.md`; this plan exposes the stats struct (Task 16) and flags that plan's card text does not
  name those rows (open item 6);
- nothing here touches saves, except that `RestoreCommitted` in `weather-save.plan.md` must set `previous` equal to
  `committed`; Task 12 adds the member and a test and notes the edit in that plan's restore task.

**Order:** Task 12 changes the pipeline's `Commit` from a swap into a three-buffer rotation. Do it after the
pipeline's lifecycle and determinism tests exist, because they are the regression net (Task 12 re-runs
`WeatherLifecycle*`).

**Layer placement (re-planned 2026-12-04).** `SmoothedWeather`, `InfluencePreview`, the preview interface and the
three-buffer rotation are pure sim logic, so they live in **Draoi** (`Draoi/HexWorld/DraoiHexWorldWeather/`, namespace
`Draoi::HexWorld::Weather`), next to `WeatherSimulation`, the influence book and the kind catalogue. Draoi packages are
plain libraries with no modules, so no AD-001 sign-off is needed. Only module wiring stays in CoW (`WeatherModule`,
`WeatherStage`, `WorldStepModule`, debug domain). Tests go in `Cluiche/Tests/GoogleTests/Draoi/` (where the other
`TestWeatherInfluence*` files live). No Dia files are touched. Where a task could need more than sonnet it says "ask
before escalating" (feedback_confirm_opus).

## Pre-flight findings (2026-12-04, grep-verified)

- Nothing in this feature is built: `SmoothedWeather`, `InfluencePreview`, `kSnowCoverThreshold` and `GetPreviousSnapshot`
  do not exist. `WeatherSnapshot` exists only as a plain struct in `Cluiche/CoW/Shared/Weather/WeatherStage.h:83`.
- `WeatherSimulation::Commit()` takes no argument and `mBuffers[2]` has no previous buffer. `Capture` copies committed
  into working (`WeatherSimulation.cpp:270`), so the rotation hazard in Task 12 is cleared.
- F7 pieces exist: `InfluenceId`, `kNotLanded`, `landedDay` stamped in `Age`; `influence.preview_fade_days` is built.
  `influence_kinds.json` (`Cluiche/Assets/CoW/Global/Weather/`) has no `preview.*` columns (Task 6 adds them).
- Task 12 changes `Commit()` across about 40 call sites (tests, `WeatherStage`, `WorldStepModule`).
- Startable now: rows 0, 2, 6 (data edit), 7a (pure parts of the preview); 7b follows 7a; 12 is unblocked. 13, 16, 17 depend
  on 12 and module wiring. Row 7c is unblocked (open item 1 decided 2026-12-04: per-frame `Update` with `dayFraction`).

## Open item 1 (DECIDED 2026-12-04, user: Option A)

`Update` gains `dayFraction`: `Update(source, day, dayFraction, t)` runs per frame, the pending fade is smooth, and the
touched-cell recompute runs every frame while any preview is active (cost proportional to touched cells, none with no
preview). Row 7c builds the per-frame form; spec amended (Storage paragraph, the `Update` signature, AC 22 wording per
day to per frame). Option B (once per day, a 1-day fade as a single jump) was rejected.
Rows affected: 7c only (the `Update` signature, the pending fade formula test, the per-frame cost test and
`SetFadeInDays`). Rows 0, 2, 6, 7a, 7b, 12 do not depend on the choice.

## Implementation Patterns

### Files (Task 0)
All under `Draoi/HexWorld/DraoiHexWorldWeather/`:
- `SmoothedWeather.h/.cpp`: `SmoothedSample`, `kCalmSpeed`, `kPrecipEpsilon`, `kSnowCoverThreshold` (the
  0.1 constant, shared with `WeatherSnapshot`: reuse its definition if it exists, else define once here and have the
  snapshot include it; it does not exist yet, so define it here), the free helpers, `SmoothedWeather`.
- `InfluencePreview.h/.cpp`: `PreviewWeight`, `InfluencePreviewInfo`, `IInfluencePreviewSource`,
  `InfluencePreview`.
- `Testing/SmoothingTestStates.h`: hand-built `WeatherFields` pairs, a `FakeInfluenceSource`
  implementing `IInfluencePreviewSource` (tests ship with libraries).
- Tests: `Cluiche/Tests/GoogleTests/Draoi/TestSmoothedWeather.cpp`, `TestInfluencePreview.cpp`. Suite prefixes `Smooth*`
  and `InfluencePreview*` (the spec's scoped filter is `*Smooth*:*InfluencePreview*`).

### Blend helpers (Task 2)
- `float WeekFraction(uint64_t day, float dayFraction, uint64_t commitDay)`: `clamp(((day - commitDay) + dayFraction) / 7, 0, 1)`
  with the subtraction done in **signed** 64-bit so a day before the commit clamps to 0 instead of wrapping. `7` is
  `kDaysPerWeek` from `GameSpeedController.h`, never a literal.
- `float BlendAngle(prev, curr, t)`: angles in [0, 2pi). `delta = curr - prev` wrapped into (-pi, pi]; at exactly
  `|delta| == pi` the arc is positive (counter-clockwise). Result `prev + t*delta` wrapped back into [0, 2pi). Wrap uses
  `fmodf`-free arithmetic (add or subtract `2pi` once or twice) so it stays bit-stable and shader-reproducible. Tests give
  a `1e-6` tolerance for angle outputs but exact equality for the endpoints `t = 0` and `t = 1`.
- Calm rule is in the **sample**, not in `BlendAngle`: if either end's speed is below `kCalmSpeed`, the sample uses the
  other end's direction for every `t`; if **both** are calm, use `curr` (decision recorded in the test; the spec leaves
  the both-calm case open, see open item 4).
- `PrecipitationType BlendPrecipType(prevType, prevIntensity, currType, currIntensity, t)`: the four rules in the spec in
  order; the smoothed-intensity-below-epsilon rule is applied by the caller (`Sample`) after the lerp because the helper
  does not see the lerped value. The helper never returns a value outside `None, Rain, Snow`.

### SmoothedWeather (Tasks 2, 13)
- Holds two `const WeatherFields*` and a `commitDay`; owns no field data. Two bind forms:
  `BindFields(const WeatherFields& previous, const WeatherFields& current, float snowThreshold, uint64_t commitDay)`
  (pure, used by tests and available now) and `Bind(const WeatherSnapshot&, const WeatherSnapshot&, uint64_t commitDay)`
  (a thin wrapper over `GetFields()`, added in task 13 against the CoW `WeatherSnapshot` in `WeatherStage.h`). `prev == curr` is valid.
- `Sample(cell, t)`: seven `lerp(prev, curr, t)` scalars (temperature, cloud cover, precipitation intensity, snow pack,
  `waterToGround`, wind speed, and wind direction through `BlendAngle` with the calm rule), the type through
  `BlendPrecipType` (type of each end derived the same way `WeatherSnapshot::GetPrecipitationType` does: none at zero
  intensity, else snow below `snow_threshold`, rain otherwise; Task 2 reads the snapshot's rule in `WeatherStage.h` and shares the helper),
  `SnowCover()` from the **smoothed** snow pack against `kSnowCoverThreshold`. `moisture`, `pressure` and
  `pressureAnomaly` are never read.
- `lerp(a, b, t)` is written `a + t * (b - a)` with `t = 0` returning `a` exactly and `t = 1` returning `b` exactly (the
  endpoint tests compare bit for bit, so the form `a*(1-t) + b*t` is **not** used).
- `Sample` and `SampleRange` are `const`, leaf functions, with no allocation, no lock, no logging and no profile scope.
  Structural checks stand in for an allocation hook (task 2, open item 2).

### Buffer rotation (Task 12)
- `WeatherSimulation` holds three `WeatherFields` (previous, committed, working) and `commitDay`. `Commit(uint64_t
  commitDay)` rotates by index (`std::swap` of three indices or pointers, no `WeatherFields` copy): `previous <- committed`,
  `committed <- working`, `working <- old previous`. `GetPreviousSnapshot()` is const and valid until the next `Commit`.
- The pipeline's old `Commit()` becomes `Commit(commitDay)`; `Step(...)` takes the day it commits at (the headless
  runner passes its own clock). **Call-site sweep (explicit step, about 40 sites):** grep `Commit(` across
  `Draoi/HexWorld/DraoiHexWorldWeather`, `Cluiche/CoW` (`WeatherStage`, `WorldStepModule`) and `Cluiche/Tests/GoogleTests`, update
  every caller in the same commit, and confirm no zero-argument call remains. Then `WeatherLifecycle*` and `WeatherDeterminism*` are re-run to prove no value changed (open item 3).
- At `Initialise`, at the first commit and after any `RestoreCommitted`/`RestoreCompleted`, `previous` is a **copy** of
  `committed` (the only copies this feature makes). `previous` is never saved.
- **Hazard cleared by the pre-flight:** the rotation leaves `working` holding the *older* previous state, but `Capture`
  copies committed into working before `Run` (`WeatherSimulation.cpp:270`), so results do not change.

### InfluencePreview (Task 7)
- `struct PreviewWeight { uint32_t cell; float weight; }`.
  `struct InfluencePreviewInfo { StringCRC kindId; InfluenceId id; uint32_t requestDay; uint32_t landedDay; DynamicArrayC<PreviewWeight> weights; }`
  (`kindId` is the catalogue id; `id` is added to the spec's field list, decided 2026-12-04, implementation detail). `IInfluencePreviewSource {
  GetCount(); Get(index); }` as in the spec. `InfluenceId` and `kNotLanded` come from `WeatherInfluence.h` (Feature 7);
  there is no `InfluenceKind` enum.
- Strength `s` (a pure function `PreviewStrength(const InfluencePreviewInfo&, uint64_t day, float fadeInDays)`):
  pending: `clamp((day - requestDay) / fadeInDays, 0, 1)`; landed: `1 - clamp((day - landedDay) / 7, 0, 1)` (zero from
  seven days after landing). The `Update` cadence and `dayFraction` are open item 1, **Blocked on the user** (row 7c); row 7a builds
  `PreviewStrength` for the landed half and a pure form taking an already-computed fractional day.
- **Looks come from the kind catalogue** (amendment 1). Each kind row carries visual-only columns `preview.cloud_add`,
  `preview.precip_add`, `preview.cloud_scale` (a strength of the multiplicative dimming, 0 for none) and
  `preview.temp_add`; the preview reads them through the catalogue row, never by kind name. The shipped rows hold
  today's provisional values: storm cloud `+0.5`, precipitation `+0.3`; wetter `+0.25`, `+0.1`; drier cloud scale
  `1 - 0.5*s*w`; warmer temperature `+0.05`; cooler `-0.05`. A fixture catalogue with an extra kind proves a new kind
  previews with no code change. Storage is four arrays sized N at `Reset(cellCount)` (`cloudAdd`, `precipAdd`,
  `tempAdd`, `cloudScale` initialised to 1; the spec says three arrays, drier needs a multiplier; decided 2026-12-04, implementation detail). Read:
  `cloud = clamp(smoothedCloud * cloudScale + cloudAdd, 0, 1)`, precipitation and temperature `clamp(x + add, 0, 1)`.
- **`Update(source, day, t)` and its cadence are Blocked on open item 1 (row 7c).** Row 7a builds the work `Update` does as a cadence-free `Rebuild` (below); the rest of this bullet describes that work. As the spec is written it runs at most once per game day (remembers `mLastUpdateDay`). With a zero live count it does no
  work. Otherwise it rebuilds the sparse list per influence id **only when the id is new**, clears the previously
  touched cells in the four arrays (cells listed in `mTouchedCells`, never a full-grid fill), recomputes the deltas for
  the touched cells and rebuilds `mTouchedCells` (sorted, de-duplicated). A test-visible counter
  `GetLastUpdateWorkCount()` returns the number of cell updates, used by AC 22 and 30.
- `fadeInDays` is the sidecar row `influence.preview_fade_days`, read from the latched `WeatherParameters` snapshot
  and passed in through `InfluencePreview::SetFadeInDays(float)` by the module (open item 1; the call site waits on row 7c).
- The class includes only `SmoothedWeather.h`, `WeatherTypes.h` and the interface header; it never includes
  `WeatherSimulation.h`, so the isolation checks in Task 17 are a header-include check plus `dia check deps`.

### Testing
- Hand-built state pairs: `MakePair(...)` helpers that fill the seven smoothed arrays with chosen values. Known answers are
  written as literals in the tests, not computed by calling the helper under test.
- Randomised range check (AC 7) uses a fixed-seed `std::mt19937` **inside the test only** (production code has no RNG).
- Determinism and isolation tests (Task 17) use the pipeline's `SerialExecutor` and `FixedRangeExecutor`, never a second set.

### Verification cadence
- Per task: narrow `dia run googletest --filter="*Smooth*:*InfluencePreview*" --shards 2` (always `--shards 2`); add `WeatherLifecycle*` for task 12. Do not build while another build is running.
- **No full-suite run in this plan** (it is `worldstep.plan.md` Weather-stack close-out). No mutation checks. Sanitizer: on request only (user, 2026-11-17). The feature-wide filter runs only in the scoped-verification task; the full suite and the single Release build run once in worldstep.plan.md, Weather-stack close-out. No `SLOW_` suites (longest run is 104 weeks). (2026-11-17, speed-ups)
- One commit per task, with the plan row updated in the same commit through `dia docs plan`.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | **Merged old rows 0 and 1.** Scaffold, mechanical: create empty `SmoothedWeather.h/.cpp`, `InfluencePreview.h/.cpp` and `Testing/SmoothingTestStates.h` under `Draoi/HexWorld/DraoiHexWorldWeather/`, and `TestSmoothedWeather.cpp`, `TestInfluencePreview.cpp` under `Cluiche/Tests/GoogleTests/Draoi/`; register each with `dia docs vcxproj-add DraoiHexWorldWeather ...` and `dia docs vcxproj-add GoogleTests ...` (literal paths, one call per file, PowerShell) | TDD-exempt (mechanical scaffold). Solution builds with the empty files | Done | haiku | Mechanical, TDD-exempt. Idempotent. Later tasks edit in place and do not touch the vcxproj again. The old read-only prerequisite check was done by the 2026-12-04 pre-flight (see Pre-flight findings), so it is no longer a row.; Scaffold built, vcxproj registered |
| 2 | **[old 2]** RED then GREEN: `WeekFraction` **[old 3]** RED then GREEN: `BlendAngle` **[old 4]** RED then GREEN: `BlendPrecipType` **[old 5]** RED then GREEN: `SmoothedWeather::BindFields` and `Sample` **[old 6]** RED then GREEN: `SampleRange` and the cost and isolation structure | [old 2] AC 1: 0 at the commit day; `3.5/7` at day +3 with fraction 0.5; clamps to 1 at day +7 and beyond; clamps to 0 before the commit (a day before it, and day 0 with a later commit, no unsigned wrap); [old 3] AC 10, 11, 13 (helper half): 350 deg to 10 deg at `t = 0.5` gives 0 deg, not 180; an exact reversal goes counter-clockwise and gives the same bits on every call (tested at several `t`); results stay in [0, 2pi) including across the wrap; `t = 0` returns `prev` and `t = 1` returns `curr` exactly; [old 4] AC 15, 16, 17 (helper half), 18: neither end precipitating gives `None`; one end precipitating gives that end's type at every `t`; both with different types give `prev`'s type below `t = 0.5` and `curr`'s from 0.5; intensities at or below `kPrecipEpsilon` count as none; the output is always one of the three values over an exhaustive table of type pairs and `t` samples; [old 5] AC 4 (sample half: `prev == curr` gives the committed value at any `t`), 5 (`t = 0` equals previous, `t = 1` equals committed, bit for bit, for all seven smoothed fields), 6 (`t = 0.25` is exactly the lerp), 7 (no value leaves its field range over randomised in-range pairs), 8 (no jump at the commit: the sample at `t = 1` of one pair equals the sample at `t = 0` of the next pair built from it), 9 (no extrapolation: a field rising across three commits never exceeds the larger end at any `t`), 12 (calm rule at sample level: either end's speed below `kCalmSpeed` gives the other end's direction for every `t`), 13 (sample direction in [0, 2pi)), 14 (speed is the lerp of the two speeds whatever the directions), 17 and 19 (smoothed intensity at or below epsilon gives `None`; `SnowCover()` follows the **smoothed** snow pack against 0.1); [old 6] AC 20: `SampleRange(first, count, t, out)` equals a loop of `Sample` bit for bit; both are `const`; a guard-byte buffer around `out` shows nothing outside `[first, first + count)` is written; `SmoothedWeather` has no container or lock member (a `static_assert` on `sizeof` equal to two pointers plus the day plus the threshold, and a grep recorded in notes for `new`, `DynamicArrayC`, `mutex` in `SmoothedWeather.cpp`) | Done | sonnet | [old 2] Prove RED with quoted output. Uses `kDaysPerWeek` from `GameSpeedController.h` [old 3] Pure. Test the tie window as exactly pi and pi plus one ULP [old 4] Pure. The exhaustive table is one loop, not 27 hand-written cases. [old 5] Uses `BindFields`, so no `WeatherSnapshot` is needed. `moisture`, `pressure`, `pressureAnomaly` are never read: a test fills them with NaN and confirms the sample is unchanged. Record the both-calm decision (use `curr`) [old 6] No global `operator new` hook is added (same decision as ca-pipeline amendment 5); open item 2 asks if the user wants a real counting hook for this one test. **Merged from old rows 2, 3, 4, 5, 6 (speed-up pass 2026-11-24): one dispatch, one scoped build, one commit and one `dia docs plan` update for the merged row; write the RED tests for every merged part first, then GREEN. The `[old N]` labels name the original row so its text stays traceable.**; 36 SmoothedWeather tests pass (RED 26 of 36 vs stubs). Grep of SmoothedWeather.cpp for new, DynamicArrayC, mutex is empty. Both-calm uses the committed direction. kDaysPerWeek is CoW-only, so Draoi defines kSmoothWeekDays 7. PrecipitationType enum defined here (did not exist). A calm end breaks AC 5 and 8 direction identity by design, tests use non-calm winds |
| 6 | Data edit, additive: add `preview.cloud_add`, `preview.precip_add`, `preview.cloud_scale` and `preview.temp_add` to each row of `Cluiche/Assets/CoW/Global/Weather/influence_kinds.json` and to its schema `influence_kinds.schema.json` (with ranges), holding today's provisional values: storm cloud +0.5 and precipitation +0.3; wetter +0.25 and +0.1; drier cloud scale 0.5; warmer temperature +0.05; cooler -0.05; absent columns default to 0 (scale 0). Extend `InfluenceKindCatalogue` loading only if it rejects unknown columns | Existing kind catalogue tests still pass; a catalogue test reads the new columns and the defaults for a row without them | Done | sonnet | Additive, decided 2026-12-04 (item 9). Sonnet since it touches loader and schema. Must land before row 7a uses the columns. Scoped filter on the kind catalogue tests only; Four preview columns added to the shipped kinds file and sidecar (ranges -1..1, cloud_scale 0..4), loader reads them as optional columns so hand-built sidecars in other tests are unchanged; 3 new catalogue tests, 277 tests pass |
| 7a | **Old row 7 minus the cadence-dependent parts.** RED then GREEN: **[old 7]** `PreviewWeight`, `InfluencePreviewInfo` (catalogue-id kind plus `id`), `IInfluencePreviewSource`, `PreviewStrength` (landed half and a form taking an already-computed fractional day) **[old 8]** preview looks and clamps in `SampleWithPreview`, driven by the kind catalogue, with the four arrays including `cloudScale` **[old 9, no cadence]** storage, touched cells, sparse list per new `id`, no-work paths **[old 10]** expiry, `Clear`, restart after load | [old 7] AC 25 (landed: `1 - t`, full at `t = 0`, exactly 0 at `t = 1`; continuous across the commit with a hand-built pair) and a fake source compiles; [old 8] AC 26, 27 as in the old row, including the sixth fixture kind previewing with no code change and one Warning for an unknown kind; [old 9] AC 30 (no active influence: `SampleWithPreview` equals `Sample` bit for bit), the no-work path with no active preview, a removed influence's cells cleared without a full-grid fill (work count equals touched cells, `GetLastUpdateWorkCount()`); [old 10] AC 28, 29 | Done | sonnet | Needs row 0 (scaffold) and row 6 (catalogue columns); needs `InfluenceId` and `kNotLanded` from `WeatherInfluence.h` (built). Uses `FakeInfluenceSource`, the fixture catalogue and `BindFields` states. Log behind a small `IPreviewLog` seam; real `WTH` channel in row 16. Merged from old rows 7 to 10 (speed-up pass 2026-11-24): write the RED tests first, then GREEN.; InfluencePreview core built; 25 tests; Rebuild(source, catalogue, fractionalDay, t, fadeInDays) left for row 7c to wrap; Get copies the weight list every call so 7c may want a cheaper id-only probe |
| 7c | **Cadence-dependent part of old rows 7, 9 and 11.** The `Update` signature and cadence, the pending-fade formula, `InfluencePreview::SetFadeInDays` from the latched `influence.preview_fade_days` snapshot value, and the per-frame or per-day cost test | AC 24 (pending strength rises 0 to 1 over `fadeInDays`, tested at 0.25, 1 and 3, then holds; default 1 and range ends from the snapshot member; the divisor is clamped above 0), AC 22 (counting hook: no work with no active preview and no read; `Update` twice in one cadence unit does the work once or per call depending on the option) | Done | sonnet | Blocked: needs the user's decision on open item 1 (add `dayFraction` to `Update`, per-frame cost, versus a 1-day fade as a single jump). Needs row 7a first. See Open item 1 options.; Unblocked 2026-12-04: user decided open item 1, Update(source, day, dayFraction, t) per frame; spec amended; InfluencePreview Update with dayFraction, SetFadeInDays (clamped above 0, default 1), SetCatalogue (Update has no catalogue arg in the spec, so it is set once); AC 22 and 24 proved; 9 new tests |
| 7b | **Moved here from weather-influence.plan.md Task 18 (2026-11-25).** Book-side implementation of Task 7's interface: `InfluenceBookPreviewSource` (pure adaptor over `const InfluenceBook&` and the grid dimensions, builds the sparse per-cell weight list once per influence id using the built `InfluenceEntryWeight`/`InfluenceWeight`) and `WeatherModule::GetInfluencePreviewSource()`. The book already stamps `landedDay` in `Age` (kNotLanded until the first commit, not saved). RED then GREEN | weather-influence.md AC 51a: lists each influence's kind (catalogue id), `addedDay` (as `requestDay`), `landedDay` and per-cell weight; `landedDay` is `kNotLanded` until the Commit that first includes the influence and equals that commit's day afterwards; a save round trip drops it; also carry `InfluenceId` per entry (decided 2026-12-04) | Done | sonnet | Needs Task 7a (interface header) first. Types to use: `Draoi::HexWorld::Weather::InfluenceBook::List`, `InfluenceInfo` (WeatherInfluence.h), module forwarders in `WeatherModule.h`; InfluenceBookPreviewSource plus WeatherModule::GetInfluencePreviewSource built; IInfluencePreviewSource gains GetHeader (default forwards to Get) so Rebuild reads the weight list once per new id; 10 new tests, 139 in filter pass |
| 12 | RED then GREEN: three-buffer rotation, `commitDay`, `GetPreviousSnapshot` | AC 2 (after two commits `previous` holds the first committed state and `committed` the second, bit for bit; the data pointers show a swap of ownership, no field copy), 3 (the previous and committed views stay unchanged until the next `Commit`), 4 (buffer half: at `Initialise`, the first commit and after `RestoreCommitted` `previous` equals `committed`), and a re-run of the pipeline's lifecycle and determinism tests to show no value changed | Done | sonnet | Startable now (unblocked by the pre-flight; the lifecycle and determinism suites exist). Own row on purpose: `Commit` gains `commitDay` and the **call-site sweep covers about 40 sites** (tests, `WeatherStage`, `WorldStepModule`); do the sweep as an explicit step and re-run `WeatherLifecycle*` and `WeatherDeterminism*`. Edits `Draoi/HexWorld/DraoiHexWorldWeather/WeatherSimulation.h/.cpp`. The `RestoreCommitted` edit lands in `weather-save.plan.md`'s simulation-surface task: if that is already Done, change it here, else leave a one-line note there. Ask before escalating; Three-buffer rotation by index, Commit(commitDay), GetPreviousSnapshot, GetCommittedDay; Step commits at climateEvalDay. Sweep: 15 sites (1 WeatherStage CommitSim with stepDay, 14 Draoi tests with day 0; WeatherStage and WorldStepModule Commit are other types). RestoreCommitted and Reseed set previous equal committed here (weather-save Task 3 was Done). 6 new WeatherLifecycle tests; 2 old tests and the Purity Blocks helper updated for three buffers. Scoped 76 pass, wide 1597 pass, goldens unchanged |
| 13 | RED then GREEN: `Bind(WeatherSnapshot, WeatherSnapshot, commitDay)` and module behaviour | AC 3 (module level: both snapshot views valid until the next `Commit`), 29 (module level: previews cleared on load and on a world change), the module binds in its commit hook and returns `GetSmoothed()` with `IsBound()` false before the first world | Done | sonnet | **Blocked until the commit hook and the module-owned book wiring from `weather-module.plan.md`, and Task 12.** `WeatherSnapshot` is the plain struct in `WeatherStage.h:83` (CoW). The module plan only wires; this task proves the Feature 9 behaviours. Calls `SetFadeInDays` from the latched parameters (after row 7c); WeatherModule owns SmoothedWeather and InfluencePreview, binds in the commit observer and re-binds in DoUpdate after a load, preset, state replace or new sim; GetSmoothed (IsBound false before first world, after failure, stop), GetPreview, UpdatePreview; SetCatalogue and SetFadeInDays from the latched snapshot; previews cleared on load (stage LoadCount) and world change; SimPU only, no cross-PU read; stage gains LoadCount and SnapshotParameters; 5 new tests, 151 in filter pass |
| 16 | RED then GREEN: instrumentation and stats | TDD-exempt (wiring/instrumentation: tests written with the code, no separate RED proof). Gauge `cow.weather.preview_active` registered with `MetricInfo` and written once per applied step on SimPU; Warning once when `t` had to be clamped by more than a day (a late commit); Info when a preview is dropped because its influence expired while pending (the real `WTH` channel behind the Task 7 seam); a `SmoothingStats { commitDay, t, previewCount }` accessor for the panel | Done | sonnet | **Blocked until health and logs from `weather-module.plan.md` and the metric registration and card from `weather-debug.plan.md`.** No per-read telemetry (SD-PERF-7). The panel rows and the raw-or-smoothed wind toggle are that plan's card (open item 6); Gauge cow.weather.preview_active in WeatherMetrics (RecordPreview, once per applied step from the commit observer); WeatherModule::PreviewLog implements IPreviewLog on the WTH channel (unknown kind Warning, pending-dropped Info); one late-commit Warning per commit when t clamped by more than a day; GetSmoothingStats commitDay t previewCount; no per-read telemetry; 4 new tests, 1187 in Weather wide pass; panel rows and wind toggle left to weather-debug |
| 17 | **[old 17]** Exhaustive test pass: gap audit of AC 1 to 31 against test names, then edge cases **[old 14]** RED then GREEN: isolation from the simulation **[old 15]** RED then GREEN: nothing smoothed is saved | [old 17] Gap list in notes. Edge cases: `t` exactly 0, 1, 0.5; `t` out of range passed by a caller (clamped or rejected, recorded); a 1-cell world; a world where every cell has speed under `kCalmSpeed`; both ends calm; reversal at exactly pi on both ends; precipitation type flipping at exactly `t = 0.5`; intensity exactly `kPrecipEpsilon`; a preview weight of 0 or 1; 64 live previews on one cell; an influence added and removed within one day; `Update` called with a day earlier than the last; `SampleRange` with count 0 and with the last cell; [old 14] AC 21 (committed fields after 104 weeks are bit-identical with a reader sampling every day, with no reader, and with `previous` never read), 31 (removing the preview changes no simulation output; `InfluencePreview.h` has no include of `WeatherSimulation.h` and takes only const references, shown by `dia check deps` and a compile-time signature test); the world-blackboard summaries written by the module carry committed-week values with and without a reader; [old 15] AC 23: a `WeatherSaveParticipant` round trip is byte-identical with previews active and with none | Done | sonnet | [old 17] Also covers AC 22 and 24 once row 7c is done. No mutation check. Add only tests the audit shows missing [old 14] **Blocked until Task 12 and the module's summary write from `weather-module.plan.md`.** Run the 104-week cases once at the end of the task [old 15] **Blocked until the participant `Serialize` and restore tasks from `weather-save.plan.md`.** Real JSON text compare, no mocks **Merged from old rows 17, 14, 15 (speed-up pass 2026-11-24): one dispatch, one scoped build, one commit and one `dia docs plan` update for the merged row; write the RED tests for every merged part first, then GREEN. The `[old N]` labels name the original row so its text stays traceable.**; Gap audit AC to tests. AC1 SmoothedWeatherWeekFraction. AC2-4 WeatherLifecycle rotation tests and WeatherModuleSmoothing. AC5-9 SmoothedWeatherSample. AC10-13 BlendAngle and Sample calm tests plus new SmoothedWeatherEdges. AC14 SpeedIsTheLerp. AC15-19 BlendPrecip and Sample. AC20 static_asserts and SmoothedWeatherRange (no allocation-counting hook, none added per open item 2). AC21 WeatherSmoothingIsolation 104 weeks, reader vs none vs committed-only (new). AC22 InfluencePreviewCost.NoActivePreviewDoesNoWork. AC23 WeatherSaveSmoothing byte-identical record (new). AC24 InfluencePreviewStrength and InfluencePreviewFade. AC25-30 InfluencePreviewStrength Looks Storage Expiry. AC31 InfluencePreviewIsolation signature and header-text tests (new) plus dia check deps OK and 104-week bit identity with preview. UNPROVEN: the world-blackboard summaries carry committed-week values, because WeatherModule writes no summaries yet (grep empty); blocked on the module summary write. t out of range is clamped (inf, -inf, -0 tested); NaN t propagates NaN, not tested. 11 new tests, 243 pass in scoped run |
| 18 | Observation Opportunity Scan over every file touched across the five DiaObservation pillars (logs, traces, profiling, metrics, health) | TDD-exempt (verification/close-out). Suggestions in notes | Done | haiku | Non-blocking. Expected finds: `Update` duration, a reads-per-frame counter (rejected by SD-PERF-7, note only), a late-commit counter; Close-out 2026-12-04; Scan 2026-12-04: one High implemented (DIA_PROFILE_SCOPE on InfluencePreview::Rebuild, commit b273ac36c). Two scan findings rejected on reading the code: catalogue-miss silent only when mLog is null (tests only; module wires it), and the SampleWithPreview bounds check already exists at InfluencePreview.cpp:158. Low: no traces in pure Draoi logic, reads-per-frame counter rejected by SD-PERF-7. |
| 19 | **[old 19]** Scoped verification: `dia run googletest --filter="*Smooth*:*InfluencePreview*" --shards 2`; `dia check deps`; `dia docs precommit` **[old 20]** Close-out: `dia docs plan` rows to Done with notes, then `dia docs spec-done docs/specs/applications/cow/systems/draoihexworldweather/weather-smoothing.md` | TDD-exempt (verification/close-out). [old 19] Pass/fail and failing names only; AC 1 to 31 listed with the task that proved each, blocked ACs named; [old 20] Spec status Done, plan header updated | Done | haiku | [old 19] **No full-suite run here** (it is the Weather-stack close-out in worldstep.plan.md). ACs still Blocked are reported as Blocked, not failed [old 20] **Do not run until all rows above are Done.** **Merged from old rows 19, 20 (speed-up pass 2026-11-24): one dispatch, one scoped build, one commit and one `dia docs plan` update for the merged row; write the RED tests for every merged part first, then GREEN. The `[old N]` labels name the original row so its text stays traceable.**; Close-out 2026-12-04; Verified 2026-12-04: SmoothedWeather/InfluencePreview/InfluenceBookPreviewSource 125 pass, deps OK (167 modules), precommit PASS, validate schema 0 FAIL. AC 1-31 proved by rows 2, 7a, 7c, 12, 13, 16, 17. AC 20 structural checks accepted (no allocation hook, ca-pipeline precedent). The world-blackboard summaries item from row 17 (committed-week values, not smoothed) is proved by amendment 5, row 17 in weather-module.plan.md. NaN t dropped: t comes from clamped WeekFraction. |

**AC coverage (was 21 rows, 0-20; now 10 rows after the 2026-11-24 merges: old 3 to 6 into 2, 8 to 11 into 7, 14 and 15 into 17, 20 into 19; row numbers are kept, so some numbers are absent).** AC 1: Task 2. AC 10, 11, 13 (helper), 12 and 13 (sample): Task 2. AC 15 to 18: Task 2. AC 4 (sample), 5 to 9, 14, 17, 19: Task 2. AC 20: Task 2. AC 25, 26, 27, 28, 29, 30: Task 7a. AC 22, 24: Task 7c (Blocked on open item 1). AC 2, 3, 4 (buffer): Task 12. AC 3, 29 (module): Task 13. AC 21, 31: Task 17. AC 23: Task 17. Deleted: the hard-coded kind look table and `InfluenceKind` use; the fade-in as a descriptor-table row.

## Open items

1. **Update cadence versus the fade. RESOLVED 2026-12-04 (user): add `dayFraction`, per-frame `Update`; row 7c is unblocked.** Original question: the spec said `Update(source, day, t)` runs at most once per game day, but the
   pending fade is 0.25 to 3 days (default 1) and uses `dayFraction`; `Update` has no `dayFraction`, and `t` is the week
   position. With a once-per-day update the default 1-day fade is a single jump from 0 to 1 at the next day. This plan
   builds the per-day form exactly as written and records the gap; if the user wants a smooth sub-day fade, `Update`
   gains a `dayFraction` argument (and the touched-cell recompute runs per frame). Needs a decision before row 7c.
2. **AC 20 "allocation-counting test".** The spec asks for one; ca-pipeline decided (amendment 5) to add no global
   `operator new` hook. Task 2 uses structural checks instead (const signature, no container member, guard bytes, a
   grep). Confirm that is acceptable or say a real counting hook is wanted for this one test.
3. **`Commit` signature change.** The spec says the module passes the apply day to `Commit`; the pipeline plan's lifecycle task builds
   `Commit()` with no argument and `Step` without a day. Task 12 changes both and updates callers. If Features 2 and 3
   are built by then, that is a visible edit across their files and tests; the plan keeps it to one commit with the
   lifecycle and determinism suites re-run. Still open (low risk, wide touch).
4. **Both ends calm.** The spec gives a rule when one end is calm only. Task 2 uses the committed end when both are
   calm and records it in the test name. Confirm, or name another rule.
5. **Preview data model gaps in the spec.** (a) `InfluencePreviewInfo` has no `id`, but the preview must tell a new
   influence from one it already holds; this plan adds `InfluenceId id`. **Resolved 2026-12-04:** both are implementation details, adopted, no AC change. (b) Drier scales cloud cover, which a pure
   additive delta array cannot hold; this plan adds a fourth array (`cloudScale`) beside the spec's three. Both are
   implementation details the user may veto; neither changes an acceptance criterion. (Resolved 2026-12-04.)
6. **Panel rows are not in the debug plan's card task.** `weather-debug.plan.md` builds the card but its text does not
   mention the `commitDay`, `t` and preview-count rows or the raw-or-smoothed wind toggle that this spec assigns to
   Feature 5. Task 16 provides the stats struct; the rows need a one-line addition to that task (docs edit, user
   agreement first).
7. **`WeatherSnapshot` ownership.** No plan row names the class explicitly (see task 0). It gates tasks 13 and 17 only;
   the pure tasks do not depend on it.
8. **Reader off SimPU (spec Open Design Questions 1 to 3).** Transport of the two states to StrategicMapTestbed, shortest-arc versus
   vector blend for reversals and honesty of the preview strengths all stay open by design and are decided against the
   first StrategicMapTestbed render. Nothing in this plan pre-empts them.
9. **Where the preview's visual deltas live.** Amendment 1 says the preview "reads the influence kind catalogue" so a new kind previews with no code change, but the spec's catalogue columns (pressure, moisture, temperature, falloff, lifetime, strength cap) have no cloud, precipitation or tint look. This plan assumes `preview.*` columns on the kind row (an addition to `weather-influence.plan.md`'s catalogue); the alternative, deriving looks from the moisture and temperature columns, would change today's provisional values. **Resolved 2026-12-04:** add `preview.*` columns to `influence_kinds.json` and its schema as an additive edit (row 6, before row 7a).
10. **Unknown kind in the preview.** After a catalogue reload a live influence may name a removed kind; the plan skips it with one Warning. The spec does not say.
11. **`preview_fade_days` source.** The amendment says it is a sidecar row; it is read from the per-step snapshot at `Capture`, which means a `set` mid-week changes the preview fade at the next step, not at once. Spec silent.
