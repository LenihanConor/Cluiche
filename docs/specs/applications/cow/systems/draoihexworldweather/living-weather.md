# Feature Spec: DraoiHexWorldWeather Living Weather

**Parent:** @docs/specs/applications/cow/systems/draoihexworldweather/draoihexworldweather.md (Feature 10)
**Status:** Done
**Design source:** GDD `A4_TechnicalSpec.md` §2-§5, §10, §18 and `A4_TuningParameters.md` (DesignDocs repo). This feature **changes locked GDD behaviour**: the fold-back text in "GDD fold-back" goes to the GDD session before the build, and A4 needs the user's re-lock.
**Evidence:** showcase run 2026-12-11 (`Cluiche/out/CoW/weather_showcase/run.json`, coast_range, 2,772 cells), analysed in the WeatherTestbed session.
**GDD:** CHANGE-059 / DECISION-151 (applied 2026-12-11; A4 re-locked 2026-12-11 per the GDD session, covering CHANGE-058 follow-up and CHANGE-059). Values for `WIND_ANOMALY_PULL`, `FRONTS_WAVELENGTH_CELLS`, `FRONTS_PERIOD_DAYS`, `STORM_MIN_TEMPERATURE`, `STORM_MIN_MOISTURE`, `STORM_PEAK_DAY`, `STORM_EQUATOR_LATITUDE` and the final preset numbers are owed to the GDD session after tuning (plan row 10).
**Depends on:** Feature 2 (CA pipeline passes 2, 3, 5c, 8), Feature 7 (influence book and kind catalogue), Feature 8 (climate cycles, day of year), the 2026-12-11 storm amendment (advection, deep-low rain gate).

## Summary

The weather is correct but static. The showcase data shows four temperature plateaus a year (inside a season only 150-500 of 2,772 cells move more than 0.02 a week; at each season boundary about 2,700 jump), a wind speed of exactly 0.600 in every cell every week, no storm that the sim starts itself, and a map that settles to a fixed point inside each season. Living Weather adds four deterministic sources of change so that the world visibly moves week to week:

1. **Seasonal curve.** The seasonal baseline blends smoothly across the year instead of stepping once per season.
2. **Storm genesis.** The sim starts its own storms where and when conditions allow, placed by a deterministic hash of (world seed, step day, cell).
3. **Storm body.** Storms are wider and live longer, and their low pulls the wind in.
4. **Travelling fronts.** Slow pressure waves drift with the prevailing wind, varying wind speed and sweeping rain bands across the map.

Every number is a sidecar parameter. The Draoi default is **Lively**. Games choose their own feel with a weather pack; WeatherTestbed ships a **Wild** pack.

## Goals

1. Temperature changes every week, not four times a year.
2. Storms happen without debug commands, more in the stormy half of the year than the calm half.
3. A storm is visible for 4-6 weeks over roughly radius 4 and pulls wind towards its centre.
4. Wind speed varies across the map and over time; rain bands move.
5. Determinism, save bit-identity, serial-vs-parallel identity and the 14 profile entries are unchanged.
6. Per-game feel through data only (sidecar defaults plus packs).

## Non-Goals

- Runtime random state. The only variety source is a pure hash of saved inputs.
- Weather narrative events (D4) and player-facing visuals (StrategicMapTestbed).
- New saved fields. Genesis storms live in the influence book, which is already saved; fronts are a pure function of (cell, day).
- Hurricanes, tornadoes, named storms, forecasting.
- Changing the climate cycles (Feature 8) or Ecology's baseline (it is blended, not replaced).

## Design

### 1. Seasonal curve (pass 1, solar)

Today `mCaptured.seasonBaseline[c]` is the current season's value (`WeatherSimulation.cpp:295`). It becomes a blend of the two nearest season-centre values by day of year:

- Season centres sit at the middle of each 13-week season (day-of-year 45.5, 136.5, 227.5, 318.5 on the 364-day year).
- `u` is the position between the previous and next centre, and the blend is `smoothstep(u)` (C1 at the centres, so no kink mid-season). The table value is exact at each season centre.
- This applies to both baseline sources: the biome table fallback and Ecology's `IBiomeSeasonalBaseline` (query both adjacent seasons, blend). The blend happens once per step at Capture (SimPU), so the passes are unchanged.
- Parameter `season.curve` (enum `step | smooth`, default `smooth`). `step` reproduces today exactly, for regression goldens that need it.

### 2. Storm genesis (Capture, SimPU)

Storms start through the existing influence path (Feature 7), so the card, the preview, saves, caps and advection all work unchanged.

- At Capture, before the influence snapshot is latched, `StormGenesis::Evaluate` reads the **committed** fields and adds 0..N `storm` influences to the book with `source.system = "weather"` (debug storms keep their own source).
- **Eligible cells:** ocean cells at least `storm.edge_margin` (default 6) steps from the edge, with `temperature >= storm.min_temperature` and `moisture >= storm.min_moisture`, and no active storm within `storm.min_spacing` (default 10) steps.
- **Rate:** expected new storms per week = `storm.rate_calm` .. `storm.rate_stormy`, following a seasonal weight (the same day-of-year curve as section 1, peaking at `storm.peak_day`). Hard cap `storm.max_active`.
- **Hemispheres (user, 2026-12-11):** `storm.hemisphere_mode` (enum `flat | split`, default **`flat`**). `flat`: one global stormy season for the whole map. `split`: the peak is shifted half a year for cells south of `storm.equator_latitude`, so each hemisphere gets its own stormy half. Games opt into `split` with a pack.
- **Placement and timing:** each eligible cell gets a score `hash(worldSeed, stepDay, cell) -> [0, 1)`. The genesis draws `k = floor(expected + frac)` storms, where `frac` is itself a hash of (worldSeed, stepDay), taking the `k` lowest-scoring eligible cells that respect spacing. The hash is a fixed 64-bit integer mix (SplitMix64 or equivalent) specified in code and tested with golden values, so results do not depend on platform or iteration order.
- **Seed shape:** strength from `storm.strength` (default 1.0), radius `storm.radius` (default 4), lifetime 1 week (an impulse; the carried anomaly does the rest), smooth falloff. These are the kind row's numbers; the genesis only picks where and when.
- `worldSeed` comes from World Generation into `WeatherTerrain` (new field, set by the CoW adapter; saved worlds already carry it). With no seed, the terrain hash is used.

Genesis does not run during spin-up (the spin-up job does not call `CaptureSim`), so a run starts calm. No-re-fire after reload: a step skips genesis when the book already holds a `weather`-source influence with that step's `addedDay`.

### 3. Storm body (passes 3, 5c)

- **Longer life:** `influence.pressure_anomaly_decay` default 0.7 -> 0.85. A -0.3 seed then stays below the -0.15 storm line for about 4 weeks and is visible for about 6.
- **Wider seed:** genesis storms use `storm.radius` 4 (about 61 cells) instead of the debug default.
- **Wind pull:** pass 3 adds a second gradient term from the anomaly alone: `v += grad(pressureAnomaly) * wind.anomaly_pull` (default sized so at least 4 of 6 neighbours of a fresh storm point at its centre). The existing pressure term and prevailing term are unchanged. This is meant to fix `t3.wind_converges`.

### 4. Travelling fronts (pass 2, pressure)

- A front term `F(c, day)` is added to the working pressure in pass 2: a sum of `fronts.count` (default 2) plane waves moving along the cell's prevailing direction, each with wavelength `fronts.wavelength_cells`, period `fronts.period_days`, amplitude `fronts.amplitude`, and a phase from `hash(worldSeed, wave index)`. It is a pure function of (cell position, latitude band, step day): nothing is stored or saved.
- Through the existing pressure gradient, fronts vary wind speed and direction. Target for the Lively default: land wind speed roughly 0.3-0.9 over a year, instead of the constant 0.600.
- **Rain bands (user, 2026-12-11: direct share):** the rain rule's depth uses `anomaly + fronts.rain_share * F` (only the low side counts), so a front's trough rains like a weak storm and the band moves with the wave. Default `fronts.rain_share = 1.0` (range 0 to 4; at the earlier 0.5 front rain never fired, at 2.0 `t7.seasonal_shape` fails). With `fronts.rain_share = 0` fronts move wind only. If the bands read as fake at the eyeball gate, the fallback is fronts driving moisture convergence instead (a spec amendment, not a silent change).
- `fronts.enabled` (default true) switches the term off for regression goldens.

### Feel presets (data only)

| Parameter group | Calm | Lively (Draoi default) | Wild (WeatherTestbed pack) |
|---|---|---|---|
| Active storms in the stormy half | 0-1 | 2-4 | 3-6 |
| `storm.rate_stormy` / `storm.rate_calm` (per week) | 0.15 / 0.02 | 0.5 / 0.05 | 1.0 / 0.05 |
| `storm.max_active` | 1 | 3 | 6 |
| `fronts.amplitude` | 0.05 | 0.10 | 0.15 |

Calm ships as a documented example pack only. Row 10 tuning (measured from cell data, 2026-12-11): `wind.anomaly_pull` 12; Lively measured 4.0 active lows in the stormy half against the 1-3 target (0.3/0.02 gave 2.7 but failed `t7.seasonal_shape`, r=0.86, so 0.5/0.05 stays: user decision 2026-12-11, Lively target is now 2-4 active, `t7.seasonal_shape` is not loosened); Wild measured 6.3 against 3-6 at 1.0/0.05 with max 6.

### Parameters (all in `weather_parameters.schema.json`, both copies)

`season.curve`; `storm.genesis_enabled`, `storm.rate_calm`, `storm.rate_stormy`, `storm.peak_day`, `storm.hemisphere_mode`, `storm.equator_latitude`, `storm.max_active`, `storm.min_spacing`, `storm.edge_margin`, `storm.min_temperature`, `storm.min_moisture`, `storm.strength`, `storm.radius`; `wind.anomaly_pull`; `fronts.enabled`, `fronts.count`, `fronts.amplitude`, `fronts.wavelength_cells`, `fronts.period_days`, `fronts.rain_share`. Changed default: `influence.pressure_anomaly_decay` 0.85. Each has a range, default and description; cross-field rules (for example `rate_calm <= rate_stormy`) are sidecar `constraints`.

## Acceptance Criteria

1. **Seasonal curve:** over one year on coast_range, mean land temperature changes every week, and no single week's change exceeds 2x the median weekly change (no plateaus or jumps). With `season.curve = step` the result is bit-identical to today.
2. **Table values exact at centres:** at each season-centre day the blended baseline equals the season's table (and Ecology) value.
3. **Genesis happens:** with the Lively default and no debug commands, a two-year run starts at least one storm in every stormy half (Lively averages 2-4 active in the stormy half) and more in the stormy half than the calm half. With the Wild pack, 3-6 storms are active on average in the stormy half.
4. **Genesis respects rules:** every genesis storm is on an eligible ocean cell, at least `edge_margin` from the edge and `min_spacing` from other active storms; `max_active` is never exceeded.
5. **Determinism:** same world, seed and parameters give bit-identical fields and influence books; serial and parallel runs are identical; a save mid-run and a reload continue bit-identically (genesis does not re-fire for an already-processed step day). Hash golden values are tested.
6. **Different seeds differ:** two seeds on the same terrain produce different storm days and cells.
7. **Storm body:** a genesis storm keeps an anomaly below -0.15 for at least 3 weeks, touches at least 40 cells in its first week, and drifts downwind.
8. **Wind pull:** one week after a fresh storm, at least 4 of the 6 neighbours of the low's centre have wind pointing within 60 degrees of it (`SLOW_WeatherTestbedVerdict` `t3.wind_converges` passes).
9. **Fronts move wind:** over a year, the spread of land wind speed across cells and weeks covers at least 0.3-0.8 (Lively), and the week-to-week change in wind speed is non-zero in most cells.
10. **Rain bands:** with fronts on and no storms, the cell holding the maximum front-trough rain moves downwind week to week; with `fronts.rain_share = 0` precipitation equals the fronts-off run.
11. **Rain shadow survives:** the showcase rain-shadow check still passes (windward rain > lee rain) with Lively and with Wild.
12. **Card and view:** genesis storms appear in the weather card's storm list with source `weather`; the view needs no change.
13. **Showcase:** a new "living" beat (one year, Wild) records weekly temperature change, storm count by week, and wind-speed spread, with comparative checks for AC 1, 3 and 9. Existing beats keep passing (re-baselined where the plan records it).
14. **Performance:** step CPU stays within the weather budget (`debug.step_budget_ms`); genesis and fronts add no per-cell allocation.

## Binding Decisions

- **Determinism and no RNG (parent Goal 2, GDD A4):** complies. The hash is a pure function of saved inputs (world seed, step day, cell), not runtime random state; the GDD gets a clarifying line (see fold-back). User decision 2026-12-11.
- **Everything tweakable (standing rule):** complies. Every number is a sidecar parameter; feel presets are packs.
- **Draoi placement, no modules (PD-012):** complies. Genesis, the curve and fronts are plain functions in `Draoi/HexWorld/DraoiHexWorldWeather`; the CoW adapter only supplies `worldSeed`.
- **Influence path is the only way to add storms (Feature 7):** complies. Genesis adds `storm` influences; it does not write the anomaly directly.
- **Parameters via sidecar + packs (world-sim review 1, 2):** complies.

## GDD fold-back

To send to the GDD session after approval (A4 §2-§5, §10, §18, TuningParameters):

> A4 Living Weather (user, 2026-12-11), Feature 10 of DraoiHexWorldWeather:
> 1. §3 Solar: the seasonal baseline blends between season-centre values by day of year (smoothstep); table values are exact at season centres. `SEASON_CURVE` step|smooth, default smooth.
> 2. §18 Influences: the sim starts its own storms (source `weather`) at Capture through the influence book. Eligible: ocean, warm, moist, away from edges and other storms. Rate follows a seasonal weight between `STORM_RATE_CALM` and `STORM_RATE_STORMY`, capped by `STORM_MAX_ACTIVE`. Placement and timing use a deterministic integer hash of (world seed, step day, cell). Clarify "no RNG": no runtime random state; a pure hash of saved inputs is allowed.
> 3. §4.1: `PRESSURE_ANOMALY_DECAY` default 0.85 (was 0.7); genesis storm radius 4.
> 4. §5 Wind: an extra anomaly-gradient term `WIND_ANOMALY_PULL` so storms pull the wind in.
> 5. §4 Pressure: travelling fronts, `FRONTS_COUNT` plane waves along the prevailing direction (`FRONTS_AMPLITUDE`, `FRONTS_WAVELENGTH_CELLS`, `FRONTS_PERIOD_DAYS`), not saved; `FRONTS_RAIN_SHARE` of a trough's depth feeds the §10 storm-rain depth.
> 6. Feel presets: Lively is the default; Calm and Wild are packs.
> 7. `STORM_HEMISPHERE_MODE` flat|split, default flat (one global stormy season); split shifts the peak half a year south of `STORM_EQUATOR_LATITUDE`.
> 8. `FRONTS_RAIN_SHARE` default 0.5.

## Open Design Questions

Resolved 2026-12-11 (user):

1. **Stormy half by hemisphere:** configurable, default flat (one global stormy season); see `storm.hemisphere_mode`.
2. **Fronts feeding rain:** direct share (`fronts.rain_share` 0.5); moisture convergence is the fallback if the bands read as fake.
3. **Re-baselining:** done **after the build**, as its own close-out task. The decay change and fronts shift existing showcase and Verdict numbers and some regression goldens; the close-out decides per golden whether it keeps the old behaviour through the switches (`season.curve = step`, `fronts.enabled = false`, `storm.genesis_enabled = false`) or takes a new baseline.

Still open:

4. **Tuning the feel numbers.** The Calm / Lively / Wild table is a starting point. Tuning is measured from cell data (storm count by week, wind-speed spread, weekly temperature change); the user's eyeball of a Wild run is the final judge.

## Status

**Status:** `Approved` (2026-12-11, user). Plan: [living-weather.plan.md](living-weather.plan.md). Interview: user, 2026-12-11 (seeded hash allowed; Lively default, Wild for WeatherTestbed via a pack; storms 4-6 weeks at radius 4; clear fronts).

## GDD hand-off: tuned values (2026-12-11, not yet sent: the GDD session had closed)

Paste to a GDD session; fold into A4 TuningParameters and its JSON under CHANGE-059 / DECISION-151. Measured in the WeatherTestbed showcase (22/22 checks pass).

**The seven owed values:** `WIND_ANOMALY_PULL` 12 (at 6 a storm does not pull the wind in); `FRONTS_WAVELENGTH_CELLS` 20; `FRONTS_PERIOD_DAYS` 70; `STORM_MIN_TEMPERATURE` 0.35; `STORM_MIN_MOISTURE` 0.6; `STORM_PEAK_DAY` 273; `STORM_EQUATOR_LATITUDE` 0.5 (a fraction of map height, 0 north edge to 1 south edge, because terrain latitude has no hemisphere sign; only used in `split` mode). The last five were not retuned.

**Changes versus the first fold-back:**
- `FRONTS_RAIN_SHARE` default 1.0 (was 0.5), range 0-4. At 0.5 a trough (two fronts at 0.10 reach about -0.2) never reaches the -0.15 threshold; at 2.0 the seasonal-shape check fails.
- New `TRANSPORT_ANOMALY_TRANSPORT_RATE` 0.9 (range 0.1-1.0): the share of a storm's pressure anomaly blown downwind each week at full wind, separate from the moisture rate. At the shared rate storms moved about 1 cell in 5 weeks.
- Lively target is now 2-4 active storms in the stormy half (measured 4.0; lowering the rate to hit 1-3 broke the seasonal-shape check). User decision.

**Presets** (stormy / calm rate per week, max active, front amplitude): Lively (Draoi default) 0.5 / 0.05, 3, 0.10, about 4.0 active lows in the stormy half; Wild (WeatherTestbed pack) 1.0 / 0.05, 6, 0.15, about 6.3 active (1.2 saturated the cap); Calm (example pack) 0.15 / 0.02, 1, 0.05.

**Measured:** land wind speed varies week to week in 99.5% of land cells; mean land temperature changes every week (week 1 is a one-off hand-off from the frozen 52-week spin-up, skipped in the check); storms travel about 2 cells in 5 weeks (a warn against a 5-cell bar), so they drift rather than race. S-2.5 baselines (4 plateaus no longer exist) are re-baselined on our side.

**A4 AuthoringDebug spring-melt scenario (re-expressed for the smooth curve, user decision 2026-12-11).** On the smooth seasonal curve week 13 of Spring is the Spring-Summer midpoint, so the stepped-season bars no longer fit (measured: low snow at week 10 0.1345 against the old bar of below 0.10, alpine at week 13 0.6045 against above 0.70). The scenario's intent is unchanged (spring melt clears low snow while alpine snow persists), now written as ordering and dates: snow below the mountain line (elevation below 0.6) is under 0.10 of its winter total by week 13 and clears before alpine snow does; alpine snow still holds more than 0.5 at week 13 and is under 0.10 by week 20. Measured on the smooth default: low snow clears about week 12, alpine at week 20 is 0.0913. The rain-shadow scenario keeps its bar (windward over leeward above 2.0, measured 2.146) after a 13-week previous-season warm-up in the harness.
