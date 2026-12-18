# Feature Spec: DraoiHexWorldEcology Ecology State & Succession

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (Feature 5)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `C:\GitHub\DesignDocs\COW\Output Docs\GDD\08_SystemsDeepDive\`: `A1_Ecology/A1_TechnicalSpec.md` §9 (succession counter FSM), §15.2 (ecology state), §15.3 (rule table); `A1_Ecology/A1_TuningParameters.md` §14 (health and state constants); `A3_BiomeSuccession/A3_TechnicalSpec.md` §3 (stressed threshold), §4 (forward transition), §6 to §7 (recovery counters), §10a to §10b (rule table, hydrology rules). The resolver itself is DraoiHexWorldEcologySuccession's: @docs/specs/applications/cow/systems/draoihexworldecologysuccession/draoihexworldecologysuccession.md (Resolution, rule table); this feature owns the seam it plugs into.
**Depends on:** DraoiHexWorldEcology Features 1 (parameters, Curve-kind health curves, the rule file loader and `SuccessionRuleTable`, `CompositeCellFields`, the `hydro` slot extension), 2 (`EcologyFields`, `EcologySimulation`, hand-built grids, test inputs), 3 (producer and consumer totals, ledger, the death-to-detritus routine). Feature 4 wires this feature's passes into its schedule; this feature is built first and tested by calling the passes directly. DiaRules Counter Rules (@docs/specs/applications/dia/systems/diarules/counter-rules.md; this feature cannot start its rule tasks before it is Done: `RuleSet::EvaluateBatch`, `BatchState`, `BatchOptions`, `IInstanceCursor`). Built: `Dia::Condition::ConditionExpr` (`Dia/DiaCondition/ConditionExpr.h`), `Dia::Rules::RuleSet` (`Dia/DiaRules/RuleSet.h`), `Draoi::HexWorld::WorldCellFields` (`Draoi/HexWorld/DraoiHexWorld/WorldCellFields.h`), `BiomeRegistry`.

## Summary

Three things that turn cell values into biome change, all pure package logic:

1. **Ecology state.** A health index per cell each Season, a hysteretic tier (Thriving, Stable, Stressed, Collapsed) that moves one tier at a time, and a `recovering` flag.
2. **Succession rules.** At each rule's band, the rule set is evaluated over the cells by DiaRules counter rules: a cell whose biome matches the rule's `from` adds or loses counter by the rule's guard, and a counter at 1.0 raises a trigger. The rule file is data (`succession_rules.json`, Feature 1, a DiaRules `RuleSet` document plus ecology fields); this feature runs it and owns the state around it.
3. **The seam to the resolver.** Triggers go to an optional `ISuccessionResolver` in cell-index order at step 10, the resolver writes ecology only through `ApplyBiomeTransition`, and the transition resets counters and re-initialises a cell whose role changes between land and water.

Without a resolver (DraoiHexWorldEcologySuccession absent) the triggers are only recorded and published. A fake resolver in `Testing/` drives every test here, so nothing waits for the real one.

```
Season:  EcologyState (health, tier, recovering) -> OnSeason -> SuccessionRules(Season) -> triggers -> Resolve (step 10)
Year:    SuccessionRules(Year) -> triggers -> Resolve (step 10) -> OnYear
Decade:  SuccessionRules(Decade, incl. hydrology rules) -> triggers -> Resolve
Century: SuccessionRules(Century) -> triggers -> Resolve
                       resolver --ApplyBiomeTransition(cell, to, legacy)--> ecology
```

## Goals

1. Health and tier follow the GDD constants, with a visible, tested hysteresis (one bad Season changes nothing).
2. Every rule in the file is evaluated by one mechanism (DiaRules counter rules): forward, recovery (decay 0, resolver multiplier), marker-only (`to: none`), the fire rules at Season and the hydrology rules at Decade.
3. Triggers reach the resolver in a fixed order, and every trigger, accepted or not, is recorded for the `EcologySuccessionTriggered` event.
4. `ApplyBiomeTransition` is the one write path for biome change: legacy deltas once, clamped, counters reset, role-change re-initialisation with no random draw.
5. A rule that names a slot nobody registered is disabled, not fatal (U1); a resolver that registers later enables it.
6. The feature is testable alone with a fake resolver and hand-built grids.

## Non-Goals

- **The resolver.** Staging table, legacy table, marker years, visual state, recovery stages, `GetRecoveryMultiplier` values: DraoiHexWorldEcologySuccession Features 1 to 3.
- **The rule schema, loader and shipped file** (Feature 1) **and the counter mechanism** (DiaRules Counter Rules): this feature runs what they provide. The `BiomeRecoveryProgressed` and `BiomeTransitionComplete` events: Succession Feature 4 through `EcologyModule`.
- **The scheduler.** Feature 4 owns `Capture`/`Run`/`Commit`, the pass table, band order and the working/committed split; this feature supplies pass functions over `EcologyFields&` that it calls.
- **Events, save fields, commands.** Features 6, 8, 9.
- **Dragon acceleration, tended ground.** `GetRecoveryMultiplier` is the resolver's; 1.0 until S-4.

## Design

### Health index (`EcologyState` pass)

Each Season, per cell:
```
x_prod  = producers_total(c) / producer_target[biome]            // producers_total: tag sum over all producer nodes (Feature 3)
x_cons  = consumer_total(c)  / consumer_target[biome]            // sum of juvenile + adult over all consumer nodes
x_water = water(c)           / water_optimum[biome]
H = w_prod * curve_prod(x_prod) + w_cons * curve_cons(x_cons) + w_water * curve_water(x_water)      // clamped to [0, 1]
```
- Curves are DiaAttribute **Curve-kind** values (`state.curve_producers`, `.curve_consumers`, `.curve_water`; input clamped at 0, output clamped to [0, 1]); default linear. Weights `state.weight_producers`, `.consumers`, `.water` default **0.4, 0.4, 0.2** (GDD §14; see GDD differences). A target at or below `1e-6` counts as satisfied (`x = 1`), never divides.
- **Water cells** (role Ocean or Lake): the water term is dropped and the two other weights are renormalised to sum to 1. Producers and consumers are the cell's own, so land populations that have not yet left (after a transition) still count until step 8 evicts them, and aquatic-only reads follow automatically from the state.
- The ledger records the three weighted terms per cell (`health.producers`, `health.consumers`, `health.water`).

**Tiers.** `Collapsed 0, Stressed 1, Stable 2, Thriving 3`. Bands: Thriving at `H >= state.band_thriving` (0.75), Stable `>= 0.50`, Stressed `>= 0.25`, else Collapsed (a value exactly on an edge belongs to the higher tier). With `t` the current tier and `tgt` the tier of `H`:
```
tgt < t : streak = (streak <= 0 ? streak - 1 : -1)
tgt > t : streak = (streak >= 0 ? streak + 1 : +1)
tgt == t: streak = 0
streak <= -state.down_seasons (2): t -= 1, streak = 0
streak >= +state.up_seasons   (4): t += 1, streak = 0
```
One tier per move, however far `tgt` is. `state_streak` is the saved signed counter.

**`recovering`.** A hidden counter `recovering_count` (u8, new saved field, see GDD differences): for a cell in Stressed or Collapsed, `+= 1` when `H > H_previous + state.rise_epsilon` (0.001; `H_previous` is the old `health` value, read before overwriting), else reset to 0. `recovering = (tier in {Stressed, Collapsed}) and recovering_count >= state.recovering_seasons` (2). A cell in Stable or Thriving has count 0 and `recovering = false`.

A new cell starts Stable, streak 0, count 0 (Feature 2). The pass is one `ParallelFor` over cells; each range writes only its own cells.

### Rule runtime

Feature 1 loads `SuccessionRuleTable`: a `Dia::Rules::RuleSet` (guard and counter per rule, file order = rule index) plus the ecology fields per rule (`from` selector, `to`, `source`, `direction`, `band`, `enabled`). This feature builds the **runtime** from it, in `SuccessionRuleRuntime`:

| Per rule index | Built from | Use |
|---|---|---|
| `enabled` | Feature 1's `EnabledMask()` (guard slots exist in the composite) | disabled rules are never evaluated |
| `bandMask[band][rule]` | `enabled` and the rule's `band` | the `ruleMask` of one `EvaluateBatch` call |
| `recoveryMask[rule]` | `direction == recovery` | the `instanceScaleRuleMask` (resolver multiplier) |
| `fromMask[rule][biome]` | `from` as a biome id or tag selector, over the registry | the counter-zeroing pre-pass |
| `to` | biome id resolved to `BiomeIndex`, or `kNoBiome` for `to: none` | trigger payload |
| `source`, `ruleId` | rule fields | trigger payload |

Counters: `succession_pressure[rule * N + cell]` (float, [0, 1]), in `EcologyFields`, sized by rule count at `Initialise` and at `ReloadRules`. This is exactly the `BatchState` layout of DiaRules, so the array is passed through with no copy.

**Disabled rules (U1).** Feature 1 disables a rule that names a slot no context registered (`succession` with no resolver, `hydro` with no Hydrology): one Warning per rule, counters stay 0, and `GetRuleStatus(rule)` reports `{enabled: false, reason: AbsentSlot, slot}` for the card. This feature rebuilds the table when the composite changes (`SetSuccessionResolver`), because the slots present change. An unknown field in a registered slot, an unknown biome or any other fault is a load failure (health Failing, R1); the build function returns a `LoadReport` and the caller keeps the previous runtime on failure.

**The composite.** `EcologySimulation` holds two `CompositeCellFields` (Feature 1): a **committed** one (what `RegisterCellFields` hands to other systems) and a **run** one over the working arrays that rule evaluation uses. Chain order, later overriding earlier: `terrain` (world, static), `biome` (WorldGen's), `hydro` (Hydrology's committed contribution: stable while ecology runs, one week behind, accepted like `Inundated()`), `ecology` plus the **live `biome` slot** from `EcologyFields::biome` (so `biome.tag.land` is right after a transition), `succession` when a resolver registered. The run composite's `ecology` and `biome` slots read the working set, so a rule sees this band's results. A small adapter `CompositeCursor : Dia::Rules::IInstanceCursor` forwards `SetInstance(cell)` to `CompositeCellFields::SetCell`. Evaluation is **serial** in cell-index order (one cursor); see Open Design Question 2.

**Resolver registration (S15, U1, R5).** `SetSuccessionResolver(r)` is legal only between steps. It calls `r->RegisterCellFields(composite)` once on the committed composite and once on the run composite (the resolver adds its own `succession` context, which reads the resolver's committed copy), rebuilds the runtime (enabling rules that name `succession`) and returns false, leaving the old resolver and composites in place, if the rebuild fails. `SetSuccessionResolver(nullptr)` clears the slot (rebuilds both composites without it), disables the `succession` rules again and zeroes their counters.

**Reload.** `ReloadRules(table)` (between steps, called by `records {action: reload}`, Feature 9) rebuilds the runtime and keeps counters **by rule id** (`RuleSet::FindRuleIndex`): kept for ids still present, 0 for new ids, dropped for removed ones.

### Rule evaluation (`SuccessionRules` pass)

At each band the scheduler lists as due (Season, Year, Decade, Century; every band is legal, R2), for the rules whose `band` equals the band. A band with no enabled rule evaluates nothing and calls nothing. Otherwise:

```
mask   = bandMask[band]
if any recovery rule in mask and a resolver is set:
    scale[c] = clamp(resolver->GetRecoveryMultiplier(c), 0, succession.recovery_multiplier_cap)   // all cells, c ascending
else scale = null
for each rule r in mask, each cell c with fromMask[r][biome(c)] == 0:  counter[r][c] = 0          // forced zero
result = ruleSet.EvaluateBatch(runComposite, cursor, {succession_pressure, N},
             {ruleMask = mask, instanceIncrementScale = scale, instanceScaleRuleMask = recoveryMask},
             triggerBuffer, capacity, registry = null, actionContext = null)
for each RuleTrigger t (in the order returned: cell ascending, rule ascending):
    triggers.Add({cell = t.instance, ruleId = id[t.ruleIndex], to = to[rule], source = source[rule]})
```
- DiaRules does the counter maths: a passing guard adds `increment` (times the multiplier for recovery rules), a failing guard subtracts `decay` (floor 0), a counter that reaches 1.0 triggers and **holds** at 1.0 (`on_trigger: hold`). The `from` test is the first leaf of each guard (Feature 1's normalised guard), so a cell of another biome fails without reading the rest.
- `Multiplier(c)` is the resolver's value clamped to `[0, succession.recovery_multiplier_cap]` (5.0), 1.0 with no resolver. It scales recovery increments only. Recovery rules carry `decay: 0`, so a failed condition keeps progress; forward rules decay.
- A rejected trigger leaves its counter at 1.0 (the pressure stays) and the rule triggers again at the next pass of its band; a marker-only rule re-triggers every band its guard holds, which is how the dry-riverbed marker is refreshed. `ApplyBiomeTransition` is what resets a cell's counters.
- Hydrology rules (`increment 1.0`, `decay 1.0`, Decade) read `hydro.*` and `terrain.is_protected` through the composite, so they trigger at the first Decade check where the sustained condition holds and clear when it fails.
- The `rule_met` bit per (rule, cell) goes to the ledger's state entries; leaf-level detail for debug rows is Succession Feature 5's, through `RuleSet::ExplainRule` (DiaRules Counter Rules).
- **Trigger buffer.** Sized at `Initialise` for `succession.max_triggers_per_band` (default `N / 4`). DiaRules does not drop on overflow: the surplus pairs stay at 1.0 without triggering and are triggered first by the next pass of that band, with one Warning per overflow. Order is therefore still deterministic.

`TriggerList` is a flat array of `Trigger {cell, ruleId, to, source}` (R5), reused between bands.

### The resolver seam (step 10)

```cpp
struct LegacyDelta {                       // one transition's one-shot deltas; at most 8 entries
    enum class Field : uint8_t { SoilDepth, SeedBank, Ash, WaterGradient, Producer, Pool, Detritus };
    enum class Mode  : uint8_t { Add, Set };
    struct Entry { Field field; Mode mode; NodeIndex node; float value; };   // node used for Producer, Pool, Detritus
    Entry entries[8]; uint8_t count = 0;
};

enum class SuccessionSource : uint8_t { Drought, Fire, Overgraze, Disease, Drying, Cold, Inundation, Recovery, Forced };

struct Trigger { uint32_t cell; Dia::Core::StringCRC ruleId; BiomeIndex to; SuccessionSource source; };   // to == kNoBiome: `to: none`

struct SuccessionOutput {                  // owned by ecology; the resolver appends. Record shapes are the superset the resolver needs.
    DynamicArray<TransitionRecord>       transitions;   // {cell, from, to, ruleId, source, nexusNode, hearthSite}
    DynamicArray<MarkerRecord>           markers;       // {cell, legacyType (u8), years}     marker-only rules and glaciation bookkeeping
    DynamicArray<RejectionRecord>        rejections;    // {cell, from, to, ruleId, source, reason (u8)}
    DynamicArray<RecoveryProgressRecord> recovery;      // {cell, stage (u8)}
};

class ISuccessionResolver {
public:
    virtual ~ISuccessionResolver() = default;
    virtual void  Resolve(const TriggerList& triggers, EcologySimulation& sim, SuccessionOutput& out) = 0;   // step 10
    virtual void  OnYear(const EcologyView& view, SuccessionOutput& out) = 0;
    virtual void  OnSeason() = 0;
    virtual float GetRecoveryMultiplier(uint32_t cell) const = 0;
    virtual void  OnCommit() {}                                            // R5: ecology's Commit, after the committed set is replaced
    virtual void  RegisterCellFields(CompositeCellFields& composite) {}    // R5/S15: add the resolver's `succession` context (called once per composite)
};
```

`Resolve` receives each band's triggers **even when the list is empty** for a band that evaluated rules (so a resolver can reset its per-band state). Order within one `Run`, bands in the scheduler's order (Season, Year, Decade, Century):

| Band | Calls |
|---|---|
| Season | `EcologyState`, then `OnSeason()` once, then the Season rules and `Resolve` (so a transition made now starts its animation countdown at the next Season) |
| Year | rules, `Resolve`, `OnYear(view, out)` once, after `Resolve` |
| Decade, Century | rules, `Resolve` |

- `OnYear` gets an `EcologyView` of the **working** set (post-transition counters and `GetSuccessionProgress`); it is valid for the call only. (`GetView()` stays the committed view for everyone else.)
- `OnCommit()` is called once by `Commit`, after the committed field set is replaced, so the resolver copies its working state to its committed copy at the same moment (no hook on the concrete class needed).
- `SuccessionOutput` accumulates over all due bands of one `Run`, is cleared at `Capture`, and after `Commit` is read through `GetLastSuccessionOutput()` (committed copy, frozen while a step is in flight) for the adapter to publish once.
- **Every trigger is recorded** in `GetLastTriggers()` as `{cell, ruleId, to, source, accepted}`: accepted when the resolver's output holds a transition or marker for that cell and rule after `Resolve`; always false with no resolver. This is the `EcologySuccessionTriggered` payload (Feature 7 publishes it).
- With no resolver: no calls, multiplier 1.0, triggers recorded with `accepted = false`, counters keep their value.
- **`ApplyBiomeTransition` is legal only inside `Resolve` and at `Capture` (the debug `apply_transition` edit path).** Anywhere else it asserts in Debug and returns false in Release.

### `ApplyBiomeTransition(cell, to, legacy)`

Returns false and changes nothing if `cell` is out of range, `to` is `kNoBiome` or not in the registry, or `to` equals the current biome. Otherwise, in this order:

1. Record `from = biome[cell]`; set `biome[cell] = to`.
2. **Role change**, when `biome.tag.water` differs between `from` and `to` (below).
3. Apply `legacy` once: per entry `Add` or `Set`, then clamp the touched field to its range (producers and detritus [0, 1] node maximum, seed bank, soil depth, ash and water gradient [0, 1], pools `>= 0`). Ledger cause `transition` for producers and pools; the delta is applied after the re-initialisation so it is never overwritten. There is no `RemoveLegacy` and nothing is applied twice.
4. Reset **every** succession counter of the cell (all rules, forward and recovery) to 0; other cells keep theirs.
5. `state_streak = 0`, `recovering_count = 0`. `ecology_state`, `health`, nutrients, `soil_depth` and all history fields are kept.
6. Append `{cell, from, to, roleChanged}` to the transition list (`GetLastApplied()`), for Feature 6's change set.

**Role change (parent spec, now concrete).** Uses only compiled-graph data, never ids:
- *Land to water* (`to` has `water`, `from` did not): every land producer (producer node without the `aquatic` habitat) goes to detritus; each aquatic producer is set to `max(current, start(to, node) * transition_seed_fraction)` where `start` is Feature 2's per-biome starting value. Land consumers are left alone; Feature 4's step 8 evicts them at the next move.
- *Water to land*: every aquatic producer and every aquatic consumer (`habitat: aquatic`) goes to detritus; each land producer is set to `max(current, start(to, node) * transition_seed_fraction)` (a bare start); land species return by migration.
- *To detritus* means Feature 3's death-to-detritus routine: the biomass goes to the node's `returns` targets pro rata by `fraction` (normalised to 1), converted at the routine's mass factor, ledger cause `transition`. No node is named in code.
- `succession.transition_seed_fraction` (default 0.1). 0 seeds nothing. The re-initialisation is deterministic and **draws nothing** from any stream.
- Water to water (Lake to Ocean) and land to land are not role changes.

### `GetSuccessionProgress(cell)`

The highest counter among **enabled forward** rules for the cell (`[0, 1]`), 0 when none. O(rules). It feeds Succession's 50 % Stressed visual and the `ecology.succession_progress` layer. `GetSuccessionProgress` on the simulation serves the committed values (frozen while a step is in flight); `EcologyView::SuccessionProgress` serves the view's set.

### Parameters read

Declared in Feature 1's sidecar; defaults from GDD §14 unless marked new.

| Key | Default |
|---|---|
| `state.weight_producers`, `.consumers`, `.water` | 0.4, 0.4, 0.2 |
| `state.curve_producers`, `.curve_consumers`, `.curve_water` (Curve) | linear, clamped |
| `state.band_thriving`, `.band_stable`, `.band_stressed` | 0.75, 0.50, 0.25 |
| `state.down_seasons`, `.up_seasons`, `.recovering_seasons` | 2, 4, 2 |
| `state.rise_epsilon` | 0.001 (new) |
| `succession.transition_seed_fraction` | 0.1 (parent spec) |
| `succession.recovery_multiplier_cap` | 5.0 (new) |
| `succession.max_triggers_per_band` | 0 = `N / 4` (new) |
| per-biome maps `producer_target`, `consumer_target`, `water_optimum` | Feature 1 |

## Public API

```cpp
namespace Draoi::HexWorld::Ecology {

    // Trigger, SuccessionSource, SuccessionOutput, ISuccessionResolver: see the seam section (SuccessionSeam.h)
    class TriggerList { /* DynamicArray<Trigger>; Size(), operator[]; cell-index then rule order */ };
    struct TriggerRecord { uint32_t cell; Dia::Core::StringCRC ruleId; BiomeIndex to; SuccessionSource source; bool accepted; };

    struct RuleStatus { bool enabled; enum class Reason : uint8_t { None, AbsentSlot } reason; Dia::Core::StringCRC slot; };

    // Pass functions over the field set the scheduler gives them (Feature 4 passes the working set):
    void ComputeEcologyState(EcologyFields&, const EcologyParameters&, const EcologyContext&, IParallelExecutor&);
    void EvaluateSuccessionRules(EcologyFields&, SuccessionRuleRuntime&, EcologyBand, const EcologyContext&, TriggerList& out);   // wraps RuleSet::EvaluateBatch

    // Added to EcologySimulation:
    //   bool  SetSuccessionResolver(ISuccessionResolver* resolver);          // between steps; false = rebuild failed, old kept
    //   bool  ReloadRules(const SuccessionRuleTable&, LoadReport&);          // between steps; counters kept by rule id
    //   bool  ApplyBiomeTransition(uint32_t cell, BiomeIndex to, const LegacyDelta& legacy);
    //   float GetSuccessionProgress(uint32_t cell) const;                    // committed view
    //   RuleStatus GetRuleStatus(uint32_t rule) const;
    //   const DynamicArray<TriggerRecord>& GetLastTriggers() const;          // committed view
    //   const SuccessionOutput& GetLastSuccessionOutput() const;             // committed view
    //   const DynamicArray<AppliedTransition>& GetLastApplied() const;       // {cell, from, to, roleChanged}

    namespace Testing {
        class FakeSuccessionResolver : public ISuccessionResolver { /* policy: AcceptAll | AcceptNone | AcceptList; counts OnCommit calls; adds its own `succession` context in RegisterCellFields;
            recorded calls (kind, band, trigger count) and trigger order; settable multiplier per cell; optional
            `succession` slot with one float field; applies ApplyBiomeTransition with a configured LegacyDelta */ };
    }
}
```
`EcologyContext` is the read-only bundle the passes need (compiled graph, registry, composite pointers, resolver pointer); Feature 4 builds it per `Run`.

## Acceptance Criteria

### Health and tier
1. With default weights, linear curves and known targets, `H` equals the hand value `0.4 * min(1, x_prod) + 0.4 * min(1, x_cons) + 0.2 * min(1, x_water)` on land cells, never outside [0, 1], and no NaN or infinity for any non-negative input including a zero target.
2. A custom Curve-kind value (a bell, a steep ramp) for one term and custom weights change `H` exactly as the curve and weights say.
3. A water-role cell drops the water term and renormalises the other two weights; a cell that has just become Lake with land populations still present counts them until they leave.
4. The ledger holds the three weighted terms per cell and they sum to `H` (within `1e-6`).
5. One Season with `H` below the tier's band changes nothing; `state.down_seasons` in a row drops exactly one tier and resets the streak, even when `H` is two tiers below.
6. `state.up_seasons` in a row above the band raises exactly one tier and resets the streak; one tier per move at any distance.
7. A change of direction restarts the streak at one; a value exactly on a band edge counts as the higher tier.
8. `recovering` is set after `state.recovering_seasons` rising Seasons in a row (each rise above `state.rise_epsilon`) in Stressed or Collapsed; a flat or falling Season clears it; moving to Stable clears it and the count; Stable and Thriving cells are never `recovering`.
9. Executor independence: the pass is bit-identical with `SerialExecutor`, 1, 3 and 17 ranges and reversed ranges.

### Rule evaluation
10. A forward rule adds `increment` per band where the guard holds and subtracts `decay` (floor 0) where it fails; a counter never exceeds 1.0. The counters equal a hand-computed table over 6 bands for a 3-cell grid.
11. A recovery rule adds `increment * multiplier` (multiplier from the resolver, clamped to the cap, 1.0 with none); with `decay: 0` a failed guard keeps the counter; the multiplier never affects a forward rule (both kinds in one band, two cells with different multipliers).
12. A counter reaching 1.0 raises a trigger `{cell, ruleId, to, source}`; the list is in cell-index order then rule order; a rule that stays at 1.0 triggers again at each pass of its band and the counter is not reset by the trigger; a trigger buffer smaller than the trigger count defers the surplus (counters stay 1.0, one Warning) and the next pass triggers them first.
13. Rules run only at their own band: a Year rule is evaluated by the Year band and not the Decade band; a Decade rule only at Decade; a Season rule at every Season band; a Season-only step evaluates only Season rules, and a band with no enabled rule calls nothing.
14. `from` as a biome id and as a tag expression match exactly the right cells; a cell whose biome does not match has its counter forced to 0 and never triggers, including after a biome change by paint.
15. A marker-only rule (`to: none`) triggers with `to == kNoBiome`, makes no biome change by itself, and leaves other counters on the cell untouched.
16. With a fake `hydro` slot, the inundation rule triggers at the first Decade where `hydro.inundated_weeks >= 104` and the cell is not `terrain.is_protected`, and clears (counter 0 after one failed check); the exposed-lakebed, dry-riverbed marker, glaciation and glacial-retreat guards read their counters the same way; with the `hydro` slot absent they are disabled and nothing fires.
16a. The three fire rules (band `Season`, increment 1.0) trigger in the same Season band that `fire_intensity` exceeds the threshold and not at the Year band, and the resolver's `Resolve` receives them that Season.
16b. Rule evaluation over the shipped 18 rules produces the same counters and triggers as a straight-line reference implementation of the GDD counter loop in the test (every band of a 20-year scripted run, hand-built grid), except where the spec lists a difference (a trigger needs a passing guard in this band).

17. A rule that names an unregistered slot is disabled, with exactly one Warning per rule, counters 0, reported by `GetRuleStatus`; an unknown field in a registered slot, an unknown biome or a malformed guard makes the build fail with the rule and field named and leaves the previous runtime in place.
18. `SetSuccessionResolver` with a resolver whose `RegisterCellFields` adds a `succession` context with the named fields enables the glaciation and retreat rules; a resolver whose slot lacks a named field returns false and changes nothing; `SetSuccessionResolver(nullptr)` removes the context from both composites, disables them again and zeroes their counters. Both refuse while a step is in flight.
19. `ReloadRules` keeps counters for unchanged rule ids, gives 0 to new ids and drops removed ones, whatever the new order.
20. Conditions read the working set: a value a pass of the same band wrote is seen by the rule, and after `ApplyBiomeTransition` to a water biome `biome.tag.land` is false for that cell in later evaluation (the live `biome` slot).
21. `GetSuccessionProgress` is the highest enabled forward counter, ignoring recovery and disabled rules, 0 with no rules, and serves committed values while a step is in flight.

### The seam
22. `Resolve` is called once per band that evaluated rules (Season when a Season rule is enabled, Year, Decade, Century) with that band's triggers in order, **including an empty list**; `OnSeason` once per Season band, before that band's rules; `OnYear` once per Year band after `Resolve`; the fake's call log equals the expected sequence for Season-only, Year, Decade and Century steps and for a step with no enabled rule.
23. `OnYear` receives the working-set view: counters and `GetSuccessionProgress` after this band's transitions.
24. With no resolver set nothing is called, the multiplier is 1.0, every trigger is recorded with `accepted = false`, and counters keep their values.
25. `GetLastTriggers` holds one record per trigger with `accepted` true when the resolver's output has a transition or marker for that cell and rule; `GetLastSuccessionOutput` accumulates over the bands of one `Run`, is cleared at `Capture`, and is frozen while a step is in flight.
26. `ApplyBiomeTransition` called outside `Resolve` and `Capture` asserts in Debug and returns false in Release; the same call from the edit path at `Capture` applies.
27. The `succession` slot chains after `ecology` and `biome`: a context a fake resolver adds in `RegisterCellFields` is readable by a rule guard in both the committed and the run composite, and a later context overrides an earlier slot of the same name.
27a. `Commit` calls `OnCommit()` exactly once per step after the committed set is replaced (the fake records the committed generation it sees); no call with no resolver; a resolver's committed copy therefore matches the committed ecology set when `OnCommit` runs.

### `ApplyBiomeTransition`
28. A valid call sets the biome and returns true; an invalid cell, `kNoBiome`, an unregistered index or `to` equal to the current biome returns false and changes nothing.
29. Legacy `Add` and `Set` entries apply once, after any re-initialisation, and clamp to their ranges (including a delta that would go negative or past 1); a second call with a different target applies its own deltas once and does not re-apply the first.
30. Every counter of the cell (forward and recovery) is reset to 0 and no other cell's counter changes.
31. `ecology_state`, `health`, nutrients, `soil_depth` and the history fields are unchanged; `state_streak` and `recovering_count` are 0.
32. Land to Lake: every land producer goes to detritus pro rata by `returns` fraction, the detritus gain equals the producer biomass converted (booked `transition`), aquatic producers become `max(current, start * transition_seed_fraction)`, land consumers are untouched.
33. Lake to land: aquatic producers and aquatic consumers go to detritus (booked `transition`), land producers become `max(current, start * transition_seed_fraction)`, land consumers are untouched.
34. Land to land and water to water make no population or producer change beyond the biome and the legacy deltas; `transition_seed_fraction = 0` seeds nothing; the re-initialisation draws nothing (both streams' positions are unchanged).
35. `GetLastApplied` lists each applied transition with `roleChanged` correct.

### Performance
36. The health pass over Large (6,656 cells), a Season rule pass (3 fire rules, the common case), and the Year rule pass over the shipped 18 rules are timed and printed (Debug and Release); report only, with a ballpark of 1 ms for the health pass, 1 ms for the Season rules and 5 ms for the Year rules at Large (the Succession spec's 1 ms covers Resolve and OnYear, not this).

## Files Touched

| File | Layer | Change |
|---|---|---|
| `Draoi/HexWorld/DraoiHexWorldEcology/EcologyState.h/.cpp` | Draoi | New: `ComputeEcologyState` (health, tier, hysteresis, `recovering`) |
| `.../SuccessionRuntime.h/.cpp` | Draoi | New: `SuccessionRuleRuntime`, `RuleStatus`, band and recovery masks, build and reload, composite assembly, `CompositeCursor` |
| `.../SuccessionRules.h/.cpp` | Draoi | New: `EvaluateSuccessionRules` (wraps `RuleSet::EvaluateBatch`), `TriggerList` |
| `.../SuccessionSeam.h` | Draoi | New: `ISuccessionResolver` (with `OnCommit`, `RegisterCellFields(CompositeCellFields&)`), `Trigger`, `SuccessionSource` (incl. `Recovery`, `Forced`), `LegacyDelta`, `SuccessionOutput` and its record types, `TriggerRecord`, `AppliedTransition` |
| `.../BiomeTransition.cpp` | Draoi | New: `ApplyBiomeTransition`, role-change re-initialisation |
| `.../EcologySimulation.h/.cpp` | Draoi | Add the members listed under Public API |
| `.../EcologyFields.h` | Draoi | Add `recovering_count` (u8) if Feature 2 has not (see GDD differences) |
| `.../Testing/FakeSuccessionResolver.h` | Draoi | New test helper shipped with the library |
| `Draoi/Tests/DraoiTests/Ecology/TestEcologyState.cpp`, `TestEcologyRules.cpp`, `TestEcologyRuleRuntime.cpp`, `TestEcologySeam.cpp`, `TestEcologyTransition.cpp` | Draoi tests | New |
| `*.vcxproj` and `.filters` of `DraoiHexWorldEcology` and `DraoiTests` | | Via `dia docs vcxproj-add` |

All Draoi edits are inside the new `DraoiHexWorldEcology` package, **pre-approved by the user 2026-12-18 (U4)**. No Dia file and no CoW file is touched (DiaRules Counter Rules is a separate Dia feature this one depends on).

## Binding Decisions

| ID | Decision | How this feature complies |
|---|---|---|
| PD-001 | StringCRC for ids | Rule ids, slot and field keys, node ids are `StringCRC`; fields store indices |
| PD-004 | No STL containers in public APIs | `DynamicArray` for triggers, records, counters |
| PD-011 to PD-014 | Draoi layer | Pure package; the resolver is a seam, not a dependency; no module or wiring |
| AD-003 | GDD owns mechanics and constants | Weights and bands from GDD §14 |
| C7, C9 (conflicts file) | Counters from a data table; resolver through `ApplyBiomeTransition` only | As specified above |
| U1 (audit) | Composite context; absent slot disables a rule | Runtime build and `SetSuccessionResolver` |
| U6 (audit) | Succession counters through DiaRules | `EvaluateSuccessionRules` is a call to `RuleSet::EvaluateBatch`; counters are the caller-owned `BatchState` |
| R2, R5, R10 (audit) | Season rules legal; seam gains `OnCommit`, `RegisterCellFields(CompositeCellFields&)`, `Trigger{cell, ruleId, to, source}`, sources `RECOVERY` and `FORCED`; optional `SuccessionSites` input to the resolver | Rule evaluation, the seam section; `SuccessionSites` is the resolver's `Initialise` input (Succession Feature 2) and is not ecology's |
| U2 (audit) | Curves are a DiaAttribute kind | Health curves are Curve-kind parameters |
| S6, S10, S15 (audit) | Source `RECOVERY`; absent slot is not fatal; resolver registers `succession` | Rule evaluation, disabled rules, `RegisterCellFields` on the seam (S15 now through the composite, R5) |

## Test Plan

TDD in this order, on hand-built grids (Feature 2's helpers) with the fake resolver: health and tiers, `recovering`, rule runtime (disabled rules, composite, reload), rule evaluation (forward, recovery, marker-only, hydrology), the seam call order and records, `ApplyBiomeTransition` (basic, legacy, counters, role change), then perf. No `SLOW_` suite.

| File | Suites | ACs |
|---|---|---|
| `TestEcologyState.cpp` | `EcologyStateHealth`, `EcologyStateTier` | 1 to 9 |
| `TestEcologyRuleRuntime.cpp` | `EcologyRulesRuntime` | 17 to 19, 27 |
| `TestEcologyRules.cpp` | `EcologyRulesEval`, `EcologyRulesHydrology` | 10 to 16, 16a, 16b, 20, 21 |
| `TestEcologySeam.cpp` | `EcologySeam` | 22 to 26, 27a |
| `TestEcologyTransition.cpp` | `EcologyTransition`, `EcologyTransitionRole`, `EcologyStatePerf` | 28 to 36 |

Run with `dia run googletest --layer draoi --filter="EcologyState*:EcologyRules*:EcologySeam*:EcologyTransition*" --shards 2` (gtest colon-separated patterns). Cell data is compared from data. No mutation checks, no sanitizer.

## GDD differences

| Topic | GDD or system spec | This spec |
|---|---|---|
| `recovering` | A flag only | Needs a counter, so `recovering_count` (u8) is a new saved field (Feature 2 declares, Feature 8 saves); the flag is derived from it |
| Counter clamp | `succession_pressure` "[0.0-1.0+]" | Clamped at 1.0 each band; a rejected trigger stays at 1.0 |
| Trigger needs a pass | A counter at 1.0 triggers whenever it is 1.0 after the update | DiaRules triggers on a passing guard only. A rejected recovery trigger (decay 0) does not re-trigger while its guard fails; it triggers again at the next pass |
| Recovery multiplier read | Asked only for cells whose conditions hold | Read for every cell once per band that has recovery rules, then applied to recovery increments through DiaRules; the resolver's getter must be a pure read |
| Non-matching `from` | Counter reset by a separate rule | Forced to 0 each band in a pre-pass; the `from` test is also the first guard leaf |
| `Resolve` with no triggers | Not stated | Called anyway, so resolvers can reset per-band state |
| Dry riverbed band | A3 §10b (CHANGE-050): Year band; Succession system spec and shipped table: Decade | Each rule runs at its own `band`, so the file decides; Feature 1 and Succession Feature 1 must agree on one value |
| Season rules | Rules ran at Year and above | Any band is legal (R2); the fire rules run at Season and `Resolve` is called at the Season band |
| Where state runs | Parent C4 "after step 4" | Feature 4's schedule runs it after step 9 on the Season band (after migration), so health sees this Season's final populations |
| Health of water-role cells | Parent: "aquatic producers and consumers only" | Same, reached by dropping the water term and by the cell's own state holding only aquatic populations once land species have left |

## Open Design Questions

1. **Are the health constants right?** The GDD's 0.4 / 0.4 / 0.2 weights and 0.75 / 0.50 / 0.25 bands are starting values. Whether Thriving is common or rare on the shipped roster, and whether `down_seasons` 2 and `up_seasons` 4 make states readable, is an EcologyTestbed tuning result. If too many cells flicker between tiers, `rise_epsilon` and the band edges are the first knobs.
2. **Is serial rule evaluation fast enough?** The composite has one cell cursor, so evaluation is one serial `EvaluateBatch` per band (6,656 cells times the band's rules; the `from` leaf first makes non-matching cells cheap). AC 36's ballpark decides and DiaRules counter rules' own perf ballpark (its Open Design Question 2) feeds it. If the Year band's rule pass is a visible share of the Year step, evaluate in ranges with a per-range composite copy (needs `CompositeCellFields` to be cheaply copyable, a Feature 1 requirement to confirm).
3. **Season-band cost.** Season rules (the three fire rules) run every Season, so `Resolve` is called with a usually empty list four times a year. If the resolver's per-call overhead or the Season rule pass shows up against the 16 ms Season budget (AC 36), the fire rules could move to a cheaper hand-written pass, which would break the one-mechanism rule; Feature 4's perf gate decides.

## Status

**Status:** `Approved` (2026-12-18, user, batch approval U12). Plan: [ecology-state-and-succession.plan.md](ecology-state-and-succession.plan.md).
