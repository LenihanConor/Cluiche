# Feature Spec: DraoiHexWorldEcologySuccession Ticks & Recovery

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecologysuccession/draoihexworldecologysuccession.md (Feature 3)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `Output Docs/GDD/08_SystemsDeepDive/A3_BiomeSuccession/`: `A3_BiomeSuccession.md` §2.3 (asymmetry), §3 (visual states); `A3_TechnicalSpec.md` §3 (Stressed FSM), §6 (recovery FSM, preconditions), §8 (dragon acceleration), §9 (visual tick); `A3_TuningParameters.md` §1 to §4; `A3_EdgeCaseMatrix.md` 2.1, 2.2, 6.1, 6.2; `A3_PrototypeTestbed.md` Tests 1, 2, 5. Audit `ecology-readiness-audit.md` (A16: the `OnYear(view, out)` signature wins).
**Depends on:** Succession Feature 1 (`SuccessionParameters`, `SuccessionData`, acceleration table), Feature 2 (`SuccessionFields`, `SuccessionSimulation`, `Resolve`, `SuccessionOutput`, `Commit`, test rig). DraoiHexWorldEcology Feature 5 (`EcologyView` progress accessors, recovery multiplier hook, rule evaluation, `GetSuccessionProgress`), Feature 2 (hand-built grids) and Feature 4 (Year and Season bands, for the integration run).

## Summary

What happens between transitions: the per-cell visual state, the recovery stage signals, the legacy marker countdown, and the dragon acceleration multiplier. This feature owns:

- **`OnYear(view, out)`**: visual state (Normal or Stressed), marker countdown, recovery stages Seeding, Establishing and Complete with `BiomeRecoveryProgressed` records, acceleration lapse.
- **`OnSeason()`**: the transition animation countdown.
- **`GetRecoveryMultiplier(cell)`** and **`SetAcceleration`** with the three GDD bonuses.
- **The asymmetry test**: degradation about 35 years, recovery 200 to 400 years, reported with a band.

All of it is cosmetic or a multiplier. Nothing here changes a biome: counters live in DraoiHexWorldEcology, transitions in Feature 2. Recovery stages are **signals** read from ecology's recovery counters.

## Goals

1. **Readable warning.** A cell shows `Stressed` once its highest forward counter reaches the threshold, and is `Normal` again if the pressure falls.
2. **Staged recovery signals.** `Seeding` at 0.3, `Establishing` at 0.7, each announced once; the transition itself (1.0) is Feature 2.
3. **Markers expire cleanly.** Counting down never changes any ecology value.
4. **Acceleration is a multiplier, not a skip.** It scales the recovery increment through `GetRecoveryMultiplier`, only moves a counter that is already moving, and does not skip stage thresholds.
5. **Recovery is asymmetric in practice**, proved by a deterministic run, not only stated.
6. **Deterministic**, scheduler-agnostic, no allocation in the per-cell loops.

## Non-Goals

- **Rule evaluation, counters, preconditions.** Ecology evaluates the recovery rules' conditions; the counter only moves when they hold (A3 §6: "nothing to accelerate").
- **Dragon behaviour.** B1/B2 call `SetAcceleration` from S-4. Until then it is driven by hand through the debug command (Succession Feature 5).
- **Publishing messages, rendering the states.** Succession Feature 4 and the map view.
- **The seed drift that makes real recovery slow.** The asymmetry test holds conditions; the full 200 to 400 year figure with drift is EcologyTestbed's long-run check.

## Design

### `OnYear(const EcologyView& view, SuccessionOutput& out)`

Called by ecology at the Year band, after step 10 (`Resolve`) of the same band. Operates on the working copy. For each cell in index order, in this order:

1. **Marker countdown.** If `legacyYearsRemaining > 0`: decrement. At 0: `legacyType = None`. The marker never undoes anything (no ecology write). A marker set this band by `Resolve` is decremented by this call too: a marker of N years set at year Y shows N-1 after Y's `OnYear` and expires at the `OnYear` of year Y+N-1. A dry riverbed marker refreshed each Year while the river is dry therefore reads 4 after every `OnYear` and expires 4 years after the river recovers.
2. **Visual state** (skipped while `Transitioning`; only `OnSeason` ends that):
   - `Stressed` if `view.GetSuccessionProgress(cell) >= params.stressedVisualThreshold` (highest forward counter; default 0.5);
   - else `PostTransition` if a marker is still active (`legacyType != None`);
   - else `Normal`.
   Stress wins over `PostTransition`, so a cell whose counter climbs again is never masked by an old scar. A cell leaves `Stressed` when its counter falls below the threshold.
3. **Recovery stage.** `p = view.GetRecoveryProgress(cell)` (highest counter among recovery rules whose `from` is the cell's biome; 0 where none). Stages only move forward: `None` to `Seeding` at `p >= stage1Threshold`, `Seeding` to `Establishing` at `p >= stage2Threshold`; each step appends `RecoveryRecord{cell, stage}`. If one year jumps both thresholds (a high multiplier or a retuned threshold) both records are appended in order. A falling `p` (stalled or retuned) never lowers the stage; only a transition does (Feature 2 resets it to `None`).
   `Complete` (set by Feature 2 at a recovery transition) clears to `None` at the first `OnYear` where the marker is gone, and at the first `OnYear` after the transition when there is no marker (one year of display at least). No record on clear.
4. **Acceleration lapse** (below).

Counter progress between thresholds is not emitted; D4 uses only the two stage signals and the transition (A3 §6 diagram).

If `view.CellCount() != cellCount` the call is a no-op that appends nothing and sets a `mLastTickRejected` flag the module reads for health. No assert in release.

### `OnSeason()`

For each `Transitioning` cell: `transitionSeasonsRemaining--`. At 0: `visualState = PostTransition` if `legacyType != None`, else `Normal`. The seasons come from `params.transitionAnimationSeasons` (1 to 4, default 2). A cell that is not `Transitioning` is untouched. No allocation; one pass. Ecology calls `OnSeason()` **before** that Season band's rules and `Resolve`, so a transition made by a Season-band fire rule is first decremented at the next Season and plays its full `transitionAnimationSeasons`.

### Acceleration

```cpp
void SetAcceleration(uint32_t cell, Dia::Core::StringCRC archetype, BiomeIndex cellBiome, bool active);
float GetRecoveryMultiplier(uint32_t cell) const override;
```

- `active == true`: `bonus = data.AccelerationBonus(archetype, cellBiome)` (Verdant on Scrub 1.8, Verdant on BurnedAshland 1.5, Farmer on Scrub 1.6; anything else 1.0). `acceleration = bonus` (working copy), and an `accelerationRefreshed` flag is set. A bonus of 1.0 is not active.
- `active == false`: `acceleration = 1.0` now, flag cleared (B1/B2 call it when the dragon leaves or dies, EdgeCase 2.2).
- **Lapse.** In `OnYear`: if `acceleration > 1` and `accelerationRefreshed` is false, `acceleration = 1.0`; then clear the flag. So a bonus lasts as long as it is refreshed at least once per year, and a dragon that stops refreshing loses it at the Year tick after the last refresh year (EdgeCase 2.2). The signature gains `cellBiome` (the system spec has three parameters) because the resolver keeps no per-cell biome copy; B1/B2 read the biome from the world.
- **The condition rule** (A3 §6.3, "Verdant cannot green a bone-dry Scrub cell"): ecology's recovery rule adds `increment x GetRecoveryMultiplier(cell)` only in a band where its conditions hold, so a multiplier on a stalled counter adds nothing. The stored `acceleration` value stays visible (debug shows 1.8 while the cell is stalled); the progress does not move. Dragon acceleration **never skips thresholds**: the counter still passes 0.3 and 0.7 and the stage records are emitted at those crossings.
- `GetRecoveryMultiplier(cell)` reads the **working** copy (ecology's rule pass runs in the same `Run`), returns 1.0 for an out-of-range cell, and is always >= 1.0.
- A transition resets `acceleration` to 1.0 (Feature 2).

### The asymmetry test (`SuccessionAsymmetry`)

A deterministic run of ecology's Year-band rule pass on a hand-built grid with the shipped rules, `SuccessionSimulation` registered, and the condition fields pinned each year by the test (held conditions, no seed drift, no weather):

| Phase | Cell setup (pinned) | Expected at default tuning |
|---|---|---|
| Degrade | Grassland, `drought_years` set to the year number, `producer.grass` 0.1, `seed_bank` 0.05 | Grassland to Scrub at year 21, Scrub to DesertifiedPlain at year 34 (0.08 per year from `drought_years > 8`: 13 increments each). Report: **34 years** (GDD "~35") |
| Recover | DesertifiedPlain, `seed_bank` 0.1, `water` 0.5 held, then Scrub, `water` 0.4, `seed_bank` 0.2 held | DesertifiedPlain to Scrub after 200 years (0.005 per year), Scrub to Grassland after 25 more (0.04 per year). Report: about **225 years** (plus or minus 2 for float accumulation) |

Assertions: degrade total in [26, 44] (35 +/- 25%); recover total in [150, 500] (the GDD's 200 to 400 with +/- 25%; held conditions give the optimistic end, real drift adds waiting time); ratio recover / degrade >= 5 (GDD "6 to 10 times"; 225 / 34 = 6.6). The test **prints** the measured years and the ratio. It is **not** `SLOW_`: only the rule pass runs (no population steps), 250 years on a handful of cells. If Task 0 finds no rule-only seam and the run needs the full Year band, the suite is renamed `SLOW_SuccessionAsymmetry` and moves to the verification task's `SLOW_` run. A second variant with Verdant acceleration on the Scrub phase asserts 14 years instead of 25.

## Public API

```cpp
namespace Draoi::HexWorld::Ecology::Succession {
    class SuccessionSimulation final : public Draoi::HexWorld::Ecology::ISuccessionResolver {
    public:
        void  OnYear(const EcologyView& view, SuccessionOutput& out) override;
        void  OnSeason() override;
        float GetRecoveryMultiplier(uint32_t cell) const override;
        void  SetAcceleration(uint32_t cell, Dia::Core::StringCRC archetype, BiomeIndex cellBiome, bool active);
        bool  LastTickRejected() const;
    };
}
// EcologyView (Ecology Feature 5) must provide: GetSuccessionProgress(cell), GetRecoveryProgress(cell), CellCount().
```

## Acceptance Criteria

### Visual state and countdowns
- AC1. **Stressed:** `OnYear` with forward progress 0.49 leaves `Normal`, 0.50 gives `Stressed`; the threshold is the parameter (0.3 and 0.8 tested); a cell whose progress later falls below the threshold returns to `Normal` (or `PostTransition` with an active marker).
- AC2. `OnYear` never changes a `Transitioning` cell. `OnSeason` decrements it; after `transitionAnimationSeasons` seasons (1, 2 and 4 tested) it becomes `PostTransition` with a marker and `Normal` without; a non-transitioning cell is untouched by `OnSeason`.
- AC3. **Marker countdown:** a marker of N years set at year Y reads N-1 after Y's `OnYear`, 0 and type `None` after the `OnYear` of year Y+N-1; the visual state returns `PostTransition` to `Normal` at that point; no ecology value changes on expiry (the whole `EcologyFields` is byte-equal before and after).
- AC4. **Stress over scar:** a cell with an active marker and forward progress >= threshold shows `Stressed`; after the progress falls it shows `PostTransition` until the marker ends.
- AC5. **Held marker (dry riverbed):** with a marker-only trigger each Year, the marker reads 4 after every `OnYear` and never expires; when the triggers stop it expires 4 years later.

### Recovery stages
- AC6. **Seeding and Establishing:** progress 0.29 gives no stage and no record; 0.30 gives `Seeding` with one `RecoveryRecord{Seeding}`; 0.70 gives `Establishing` with one record; repeated `OnYear` calls at the same progress append nothing.
- AC7. A year that jumps from 0.2 to 0.8 appends `Seeding` then `Establishing` in that order; thresholds are the parameters (0.1/0.5 and 0.5/0.9 tested).
- AC8. **Stall keeps stage:** with conditions failing (ecology's counter held, decay 0) the stage and progress stay; with a falling reading the stage never decreases; no `Complete` is emitted by `OnYear`.
- AC9. **Complete display:** after a recovery transition (Feature 2) `recoveryStage` is `Complete`; with no marker it is `None` after the next `OnYear`; with a marker it clears at the `OnYear` where the marker expires; no record is emitted on clear.
- AC10. **EdgeCase 2.1 and Prototype Test 5:** a Scrub cell at `Establishing` (progress 0.7) when drought returns: the counter halts while conditions fail; when `scrub_desert` fires, Feature 2 resets the stage to `None` and ecology the counter; the restarted recovery on DesertifiedPlain emits `Seeding` only when its own counter crosses 0.3 from 0.
- AC11. Records come out in cell-index order within a call, the call appends to (never replaces) `out`, and a second `OnYear` with unchanged inputs appends nothing.

### Acceleration
- AC12. **Bonuses:** `SetAcceleration` active gives 1.8 (Verdant, Scrub), 1.5 (Verdant, BurnedAshland), 1.6 (Farmer, Scrub); every other archetype and biome pair (Verdant on Grassland, Farmer on BurnedAshland, an unknown archetype) gives 1.0 and is not active; values come from the data table (a changed row is honoured).
- AC13. **Multiplier flows into recovery:** with conditions held, a Scrub cell with Verdant acceleration advances `0.04 x 1.8` per year in ecology's counter and recovers in 14 years instead of 25; a Farmer on Scrub advances `0.04 x 1.6`.
- AC14. **Nothing to accelerate (A3 §6.3, Prototype Test 2):** with the recovery conditions failing, a cell with `acceleration 1.8` has unchanged counter and stage after 50 years; the stored multiplier is still 1.8.
- AC15. **No skip:** with acceleration the stage records still appear at the 0.3 and 0.7 crossings, never both in a year unless the increment jumps both.
- AC16. **Lapse (EdgeCase 2.2):** an acceleration set and refreshed every year persists; one set once persists through its own year's `OnYear` and lapses to 1.0 at the next `OnYear`; `SetAcceleration(active=false)` clears at once; the counter's accumulated progress is kept when acceleration ends.
- AC17. `GetRecoveryMultiplier` returns 1.0 for a cell never set, 1.0 for an out-of-range cell, and is never below 1.0; a transition resets it to 1.0.

### Asymmetry, determinism, performance
- AC18. **Asymmetry** (`SuccessionAsymmetry`): degrade total in [26, 44] years, recover total in [150, 500] years, ratio >= 5; the measured years and ratio are printed. Recover with Verdant acceleration on the Scrub phase takes 14 years there instead of 25. Prototype Test 1: no cell skips Scrub (no Grassland to DesertifiedPlain record in the run).
- AC19. **Determinism:** two identical 100-cell, 100-year runs give byte-identical `SuccessionFields` and record lists.
- AC20. **Guards:** `OnYear` with a view of the wrong cell count is a no-op, appends nothing and sets `LastTickRejected`; `OnYear`/`OnSeason` on an uninitialised simulation are no-ops.
- AC21. **Perf (ballpark):** `OnYear` + `OnSeason` on 6,656 cells with 10 percent of cells in each active state; the test prints the time and asserts only a Debug-safe bound (under 20 ms). Target in Release: under 0.5 ms (Resolve plus `OnYear` under 1 ms in total, with Feature 2). No Release rig.

## Files Touched

| Path | Layer | Change |
|---|---|---|
| `Draoi/HexWorld/DraoiHexWorldEcologySuccession/SuccessionTick.cpp` (or inside `SuccessionSimulation.cpp`), `SuccessionSimulation.h` | Draoi | `OnYear`, `OnSeason`, `GetRecoveryMultiplier`, `SetAcceleration` (stubs from Feature 2 become real). Pre-approved by the user 2026-12-18 (U4) |
| `.../Testing/SuccessionTestRig.h` | Draoi | Helpers: pin fields per year, run N years, print asymmetry report |
| `Draoi/Tests/DraoiTests/EcologySuccession/TestSuccessionTicks.cpp`, `TestSuccessionRecovery.cpp`, `TestSuccessionAcceleration.cpp`, `TestSuccessionAsymmetry.cpp` | Tests | New, `--layer draoi` |
| `Draoi/Tests/DraoiTests/DraoiTests.vcxproj` (+ `.filters`) | Tests | Sources |

No Dia, CoW or Ecology file. `EcologyView::GetRecoveryProgress` is Ecology Feature 5's (reported).

## Binding Decisions

| ID | Decision | How it applies |
|---|---|---|
| PD-004 | No STL in public APIs | `DynamicArray` records |
| PD-011 to PD-014 | Draoi layer | Pure sim; time arrives only as the `OnYear`/`OnSeason` calls |
| Succession Resolved Decisions 14, 16 | Marker is presentation only; recovery counters are ecology rules | AC3, AC8, AC13 |
| A16 | `OnYear(view, out)` signature wins | The API above |
| AD-003 | GDD owns design intent | Constants from `A3_TuningParameters.md`; deviations below |

## Test Plan

`dia run googletest --layer draoi --filter="SuccessionTicks*:SuccessionRecovery*:SuccessionAcceleration*:SuccessionAsymmetry*" --shards 2`.

| Test file | ACs |
|---|---|
| `TestSuccessionTicks.cpp` | 1 to 5, 11, 20, 21 |
| `TestSuccessionRecovery.cpp` | 6 to 10 |
| `TestSuccessionAcceleration.cpp` | 12 to 17 |
| `TestSuccessionAsymmetry.cpp` | 18, 19 |

Tests that need real counters (AC8, AC10, AC13 to AC15, AC18) drive ecology's rule pass on a hand-built `EcologySimulation` (Ecology Feature 2 helpers) with fields pinned each year through `SuccessionTestRig`; the others set `EcologyView` readings directly through a fake view.

## GDD differences

1. **Recovery stages are signals read from ecology's counters**, not a recovery counter owned here (CHANGE-039; Succession deviation 2).
2. **`Complete` clears after one year (or at marker expiry)**; the GDD does not say when the stage resets.
3. **Acceleration lapses at the second `OnYear` after the last refresh** unless the caller clears it; the GDD checks dragon presence at the tick. Same intent, one-year granularity; B1/B2 call `SetAcceleration(active=false)` for an immediate clear.
4. **The stored multiplier stays visible while the cell is stalled**; the GDD's "flag clears when preconditions fail" is achieved by ecology adding nothing, not by clearing the flag.
5. **Stress beats `PostTransition`** (the GDD's FSM has no precedence between them).
6. `SetAcceleration` takes the cell's biome.

## Open Design Questions

1. **Is the asymmetry run too optimistic to mean anything?** Held conditions give 225 years for recovery; the GDD's 200 to 400 includes seed drift lag (A1 `seed_drift_rate` 0.01 per decade per healthy neighbour). The real figure only appears in EcologyTestbed's long run. If that run lands outside 150 to 500, retune drift or the 0.005 increment, not this test.
2. **Marker N-1 convention.** A 5 year dry riverbed marker reads 4 while the river stays dry and lasts 4 years after recovery, not the GDD's 5. If designers want exactly 5, `Resolve` sets N+1 for marker-only rules. Cosmetic.
3. **Should `OnYear` emit a `Complete` record?** Today `Complete` rides the transition's `RecoveryRecord` from Feature 2. D4 may prefer one signal path; both are available.

## Status

`Approved` (2026-12-18, user, batch approval U12). Plan: `succession-ticks-and-recovery.plan.md`.
