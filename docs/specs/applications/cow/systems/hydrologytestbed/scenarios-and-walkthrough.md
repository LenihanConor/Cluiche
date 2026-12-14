# Feature Spec: HydrologyTestbed Scenarios & Walkthrough

**Parent:** @docs/specs/applications/cow/systems/hydrologytestbed/hydrologytestbed.md (Feature 4)  
**Status:** Approved (2026-12-14, user; rewritten the same day)  
**Contract it consumes:** @docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md. This is the CoW-Shared `cow.scenario` format, loader, `ScenarioValidator`, vocabulary rule and `cow.scenario.list|run|walk`, all built. **HydrologyTestbed builds none of the shared parts.**  
**Depends on:**
- This system's Feature 1 (stage, the host's scenario host, shared view), Feature 2 (`RegisterChecks`) and Feature 3 (the run table the scenarios must agree with).
- DraoiHexWorldHydrology Features 5 (`cow.hydro.*`, fields, overlays) and 6 (presets).

**Consumed by:** nobody downstream.

**Rewritten 2026-12-14.** This version replaces the 2026-11-24 design and its 2026-12-04 tool-tier amendment. Superseded designs are under Resolved Design Decisions; earlier text is in git history.

## Summary

HydrologyTestbed's guided scenarios: **one per test (ten) plus the four presets as guided setups, fourteen files**. Each scenario has setup command lines, watch text and walkthrough steps that switch layers and overlays on the shared view. Each also has a `checks` list, which is the set the matching SLOW test evaluates. It does not appear in the game.

This feature also owns the vocabulary file and its sync test, a setup-agreement test against Feature 3's run table, and a **mode guard**: a Coupled scenario can't run in a Scripted stage, or the other way round.

## Goals

1. A scenario does nothing the card can't: its setup lines go through the shared command path.
2. All fourteen files validate against the **real** command export with zero rejections, and the vocabulary matches the registered checks, layers and overlays exactly.
3. A scenario's setup means the same as the run it mirrors (a test proves it).
4. A scenario whose mode doesn't match the running stage is refused with a reason that names the preset to relaunch with.
5. The watch and walkthrough text is content with a human reviewer. You review the wording as its own plan task.

## Non-Goals

- The shared format, loader, validator, host and commands (built, CoW-Shared). No validator rule is added here.
- Showing check results in the game (PD-015). The checks, layers and verdict belong to other features.
- A new launch mechanism. The `scenario` launch value moves into the shared host with Feature 1, and HydrologyTestbed adds one `scenario-<id>` preset per scenario, the same as WeatherTestbed (2026-12-14).

## Design

### Placement

- Data: `Cluiche/Assets/CoW/Stages/HydrologyTestbed/scenarios/` (14 `*.scenario.json` files and `vocabulary.json`).
- Code: none of its own. The host's scenario host (Feature 1) loads the folder, registers `cow.scenario.*`, and validates against the real command export, the checks from Feature 2's `RegisterChecks` for both modes, and the view's layer and overlay ids.

### Format use

As WeatherTestbed:
- envelope `{"format":"cow.scenario","version":1}`;
- `id` equals the file name;
- `world` is a bundle id;
- `setup` (command lines), `watch`, `checks`, and an optional `walkthrough`.

HydrologyTestbed also sets the shared optional **`mode`** key (`scripted` or `coupled`; `vocabulary.json` lists both under `modes`). The host's scenario host compares it with the stage's mode before running setup. On a mismatch it refuses with `needs mode coupled: relaunch with preset coast-range-coupled`, and logs a Warning.

```json
{ "format": "cow.scenario", "version": 1,
  "id": "hydrology_testbed_t1_floods_travel", "world": "coast_range", "mode": "scripted",
  "setup":   [ "cow.hydro.preset name=melt_pulse" ],
  "watch":   "A heavy mountain snowpack melts over a few weeks. The flood leaves the head early and reaches the mouth later, smaller and wider.",
  "checks":  [ "hydrologytestbed.t1.flood_not_early", "hydrologytestbed.t1.attenuation", "hydrologytestbed.t1.flood_appears_and_clears", "hydrologytestbed.t1.sea_balance", "hydrologytestbed.t1.lag_weeks" ],
  "walkthrough": [
      { "overlays": ["hydro.river_flow", "hydro.flow_arrows"], "text": "Find the head of the longest river and its mouth." },
      { "overlays": ["hydro.flooded", "hydro.inundation"],     "text": "Step weeks and watch the flood move down the river.", "check": "hydrologytestbed.t1.flood_appears_and_clears" } ] }
```

### The fourteen scenarios

All use `coast_range` and `scripted` unless noted.

| Scenario id | Test | Setup | Checks (prefix `hydrologytestbed.`) |
|---|---|---|---|
| `hydrology_testbed_t1_floods_travel` | 1 | `cow.hydro.preset name=melt_pulse` | `t1.*` |
| `hydrology_testbed_t2_rivers_shrink` | 2 | `cow.hydro.preset name=wet_then_dry` (watch the dry decade) | `t2.dry_year_falls`, `t2.recovers_with_rain`, `t2.flow_survives`, `t2.low_flow_counter_climbs`, `t2.surviving_fraction` |
| `hydrology_testbed_t3_lakes_breathe` (`dry_interior`) | 3 | `cow.hydro.preset name=wet_then_dry` | `t3.*` |
| `hydrology_testbed_t4_ice_age` | 4 | `cow.hydro.preset name=ice_age` | `t4.*` |
| `hydrology_testbed_t5_water_balances` | 5 | `cow.hydro.preset name=melt_pulse`; the walkthrough steps through `cow.hydro.balance` | `t5.*` |
| `hydrology_testbed_t6_nothing_cut_off` (`dry_interior`) | 6 | `cow.hydro.preset name=flash_flood_fords` (the live view of the reach rule; the verdict runs the full reach cycle) | `t6.*` |
| `hydrology_testbed_t7_flash_flood` | 7 | `cow.hydro.preset name=flash_flood_fords` | `t7.*` |
| `hydrology_testbed_t8_weather_drives_water` (`coupled`) | 8 | `cow.weather.load_preset name=spring_melt` | `t8.*` |
| `hydrology_testbed_t9_succession_counters` | 9 | `cow.hydro.preset name=wet_then_dry` | `t9.*` |
| `hydrology_testbed_t10_determinism` | 10 | `cow.hydro.preset name=melt_pulse`; the watch text names `SLOW_HydrologyTestbedVerdict` | `t10.*` |
| `hydrology_testbed_p_melt_pulse`, `_p_wet_then_dry`, `_p_ice_age`, `_p_flash_flood_fords` | presets | `cow.hydro.preset name=<preset>` | the matching test's checks |

Each scenario has a `watch` text of one to three sentences and a walkthrough of one to three steps. A step's `check`, when present, must be one of its scenario's own `checks`.

`vocabulary.json` (`cow.scenario_vocabulary` v1) lists:
- every `hydrologytestbed.*` check from both modes;
- the eight `hydro.*` layers and the three overlays;
- the weather layers a Coupled walkthrough may use;
- the two modes.

### Agreement with the run table

For each scenario with a matching run in Feature 3's table, a test asserts that its setup lines parse to the same typed `HydrologyCommand`s (or weather commands) as that run:
- T1 → H1, T2 → H4, T3 → H4, T4 → H5, T7 → H7, T8 → C1, T9 → H4;
- each preset scenario → its preset run.

T5, T6 and T10 have no exact live counterpart (their runs are 25-year cycles or comparison runs), so their watch text says the verdict is the SLOW test.

### Instrumentation

This uses the shared scenario channel. The module adds:
- an Info log of the scenario count and its mode split at stage start;
- a Warning for each refused mode mismatch.

## Acceptance Criteria

### Loading and vocabulary
1. All fourteen scenarios load with **zero rejections** through the shared loader and validator, against the stage's **real** command export (not a fake catalogue).
2. The vocabulary sync test passes. Every registered check (both modes), layer, overlay and mode is in `vocabulary.json`, and every vocabulary entry is registered.
3. Every walkthrough step's `check` is in its scenario's `checks`, and every overlay or layer id is in the vocabulary.
4. A scenario naming an unregistered check, an unknown preset, an unknown world or an unknown mode is rejected with the file and setup entry, and the others still load.

### Mode guard
5. In a Scripted stage, `cow.scenario.run id=hydrology_testbed_t8_weather_drives_water` is refused with the relaunch reason and changes nothing. In the Coupled stage it runs. A Scripted scenario in the Coupled stage is refused the same way.

### Agreement
6. For each scenario with a matching run, its setup lines parse to the same typed commands as the run's setup.

### Runner and walkthrough (real stage, E2E)
7. `cow.scenario.run id=hydrology_testbed_t7_flash_flood` pauses, reuses or loads the world, applies `flash_flood_fords`, shows the watch text, and runs when resumed.
8. A setup line that errors stops the scenario, naming the line and the error.
9. `cow.scenario.walk next|prev` moves through steps and clamps. Each step switches the shared view to exactly its layers and overlays, and leaving a scenario restores the stage default (`hydro.river_flow`, flow arrows on).
10. `test_hydrology_scenarios.py` runs every Scripted scenario's setup in the Scripted stage, and `t8` in the Coupled stage, with no Error logs.

### Content
11. You review the wording of all fourteen `watch` and walkthrough texts. That's its own plan row, and approval is recorded there and not asked again.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| AD-002 | Four-tier dependency model | Format, validator and host reused; only data is feature-local |
| PD-015 | No verdict in the game | `checks` feed the SLOW tests and are never shown |
| HexWorldEditor VS-004 | One rule set, the shared validator | No rule added; `mode` is an existing optional key |
| Editor-actions rule | Every action is a command | Setup runs through the command path |
| GDD AD-02 | Two modes, one stage | The mode guard refuses a mismatch |

## Test Plan

1. Pure tests first: load and validate all fourteen files against an exported command list, the vocabulary sync, setup agreement, and the mode guard against a fake host.
2. Then the E2E on the real stage, in both presets.

Iterate with scoped filters, with one full run at the end. The gap audit is the last plan task. The wording review is the sign-off gate.

## Open Design Questions

1. **Coupled scenario before Coupled runs exist.** `t8` validates now, but it can only run in the Coupled preset. If Coupled isn't built when this feature ships, keep the file. It's valid, and the guard explains how to run it.

## Resolved Design Decisions

1. **Mode via the shared `mode` key, with a refusal** (2026-12-14). *Replaced:* a `cow.hydrologytestbed.mode mode=coupled` setup line that switched and reloaded the world. *Why:* the mode is now a launch preset with no runtime switch, and the shared format already has the key.
2. **No live checks, no check-line states** (PD-015, 2026-12-04). *Replaced:* live evaluation over the live series, the `Pending`/`CoupledOnly`/"headless only" display, and the live-equals-headless check test.
3. **Forced-year and cold-winter setups dropped from scenarios** (2026-12-14). *Replaced:* `t2_rivers_shrink` built from `cow.hydrologytestbed.forced_year`, plus the separate `t2_dry_decade` and `t2_frozen_weeks` files. *Why:* that command is gone, and those runs are run-table scripts (H2, H6), not presets. Test 2 now has one live scenario on `wet_then_dry`.
4. **Validated against the real command export** (2026-12-14, as WeatherTestbed 2026-12-11). *Replaced:* a HydrologyTestbed command catalogue and `IWorldIds` provider.
5. **No registration code of its own** (2026-12-14). *Replaced:* `HydrologyTestbedScenarioRegistration` and a stage-scoped `ScenarioModule`. The host's scenario host does this.

## Status

**Status:** `Approved` (2026-12-14, user). Rewritten the same day from the 2026-11-24 design. No code. Plan: scenarios-and-walkthrough.plan.md. Next: implement (see the plan for the build order).
