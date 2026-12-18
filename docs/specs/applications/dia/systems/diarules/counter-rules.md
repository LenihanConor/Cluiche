# Feature Spec: DiaRules Counter Rules

**Parent:** @docs/specs/applications/dia/systems/diarules/diarules.md (new feature; the system spec's feature table gets a row on approval)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** @docs/specs/applications/cow/systems/draoihexworldecology/ecology-readiness-audit.md (U6, R2, R5); GDD `A3_BiomeSuccession` (counter model: rule passes, counter += increment; fails, counter decays; trigger at 1.0)
**Depends on:** built `Dia/DiaRules/` (`RuleDef.h`, `RuleSet.h/.cpp`, `RuleActionRegistry.h`, `RuleSetComponent`, `Testing/RulesTestHelpers.h`), built `Dia/DiaCondition/` (`ConditionExpr`, `IConditionContext`)

## Summary

DiaRules is stateless: a rule fires on the frames its guard passes. Succession in DraoiHexWorldEcology needs more. A rule must build up over many evaluations ("the cell has been dry for a while"), ease off when its guard fails, and trigger only when a counter reaches a threshold. It must do this for thousands of instances (map cells) at once.

This feature adds three things to DiaRules, all generic (no ecology words):

- **`on_fail` actions** on every rule: fired when the guard fails.
- **Per-instance rule state**: an optional `counter` block (increment, decay, threshold) on a rule. The counter values live in a caller-owned flat array, one float per rule per instance. DiaRules never owns them (state in, state out).
- **`RuleSet::EvaluateBatch`**: evaluates a rule subset over an instance range, moving an `IInstanceCursor` so one `IConditionContext` reads each instance in turn. It returns a deterministic list of `(instance, rule)` triggers.

It also keeps any JSON members DiaRules does not know (per-rule and document-level) as an opaque `Json::Value`, so a consumer can add its own fields to the same rule file.

Existing users of `RuleSet::Evaluate` see no change.

## Goals

1. Rules gain `on_fail` actions and an optional `counter` block, loaded from the existing JSON format.
2. Batch evaluation over N instances with caller-owned SoA counter state, deterministic in instance order, no allocation in the hot path.
3. Extra consumer fields are preserved on load and readable by rule index.
4. Existing `Evaluate`, `Validate`, `GetLastFireReport`, `RuleSetComponent`, `RulesVisualDebugger` and the other users of `RuleSet` behave exactly as before.
5. Debug builds can explain one rule on one instance leaf by leaf (OQ1 confirms).

## Non-Goals

- Multi-threaded evaluation. Serial; the caller shards by instance range if it ever needs to.
- Saving state. The caller owns the counter array and saves it (ecology saves it as `succession_pressure[rule x cell]`).
- Rule priorities, cooldowns, per-rule schedules (DiaUtilityAI). Choosing which rules are due this band is the caller's job (`ruleMask`).
- Any ecology vocabulary: bands, biomes, `from`/`to`. Those are consumer fields in `extra`.
- Changing `ConditionExpr` short-circuit behaviour for normal evaluation.
- Per-leaf trace in release builds.

## Design

### JSON format (additive)

```json
{
  "rules": [
    {
      "id": "forest_drought",
      "guard": { "slot": "ecology", "field": "drought_years", "op": ">", "value": 6 },
      "counter": { "increment": 0.05, "decay": 0.02, "threshold": 1.0, "on_trigger": "reset" },
      "actions": ["MarkTriggered"],
      "on_fail": ["NoteRelief"],
      "from": "Biome.Forest", "to": "Biome.Grassland"
    }
  ],
  "version": 3
}
```

| Member | Rule | Default |
|---|---|---|
| `on_fail` | array of action id strings, same rules as `actions` (empty strings skipped, capacity 8) | empty |
| `counter.increment` | float, > 0 and finite | required if `counter` present |
| `counter.decay` | float, >= 0 and finite | 0 |
| `counter.threshold` | float, > 0 and finite | 1.0 |
| `counter.on_trigger` | `"reset"` (counter to 0) or `"hold"` (counter stays at the threshold, so the rule triggers every pass) | `"reset"` |
| any other rule member | preserved in `RuleDef::extra` | none |
| any other top-level member (not `rules`) | preserved in the set's `DocumentExtra()` | none |

A rule without `counter` is **stateless**: in batch mode a pass counts as an immediate trigger and the state array entry for it is never written.

### Types

```cpp
namespace Dia::Rules {
    struct CounterDef { float increment = 0.f; float decay = 0.f; float threshold = 1.f; bool holdOnTrigger = false; };

    struct RuleDef {                            // existing members unchanged; added:
        Dia::Core::Containers::DynamicArrayC<Dia::Core::StringCRC, 8> onFail;
        bool       hasCounter = false;
        CounterDef counter;
        Json::Value extra;                      // object of every unrecognised member; null if none
    };

    // The cursor moves the consumer's IConditionContext to one instance. Kept separate from the
    // context so DiaCondition is untouched; one class may implement both.
    class IInstanceCursor { public: virtual ~IInstanceCursor() = default; virtual void SetInstance(uint32_t instance) = 0; };

    struct RuleTrigger { uint32_t instance; uint32_t ruleIndex; };

    struct BatchState {
        float*   counters;                      // [ruleIndex * instanceCount + instance]; size ruleCount * instanceCount
        uint32_t instanceCount;
    };

    struct BatchOptions {
        uint32_t        firstInstance = 0;      // evaluate [firstInstance, endInstance)
        uint32_t        endInstance   = 0;      // 0 means instanceCount
        const uint8_t*  ruleMask      = nullptr;     // per rule; 0 skips the rule (counter untouched). Null = all rules
        const uint8_t*  instanceMask  = nullptr;     // per instance; 0 skips the instance. Null = all
        float           incrementScale = 1.f;        // multiplies every increment this call
        const float*    instanceIncrementScale = nullptr;  // optional per-instance multiplier
        const uint8_t*  instanceScaleRuleMask  = nullptr;  // per rule; the per-instance multiplier applies only to rules with a non-zero entry (null = all rules)
    };

    struct BatchResult { uint32_t evaluated, passed, failed, triggered, triggerOverflow; };
}
```

New header `Dia/DiaRules/RuleBatch.h` holds `CounterDef`-independent batch types (`IInstanceCursor`, `RuleTrigger`, `BatchState`, `BatchOptions`, `BatchResult`). `RuleDef.h` gains `onFail`, `hasCounter`, `counter`, `extra`.

### Batch semantics

```
for instance in [first, end), ascending:        // instance order
    skip if instanceMask[instance] == 0
    cursor.SetInstance(instance)
    for rule in 0..ruleCount-1, ascending:      // definition order
        skip if ruleMask && ruleMask[rule] == 0
        pass = rule.guard.Evaluate(context)
        if pass:
            if rule has counter:
                c = counters[rule, instance]    (non-finite or negative reads as 0)
                c += increment * incrementScale * (instanceScaleRuleMask[rule] ? instanceIncrementScale[instance] : 1)
                if c >= threshold:
                    trigger (see below)
                else: store c
            else: trigger
        else:
            if rule has counter: counters[...] = max(0, c - decay)
            fire onFail actions (if registry given)
```

- **Trigger:** append `{instance, rule}` to the caller's buffer, fire `actions` through the registry (if given, with the caller's `actionContext`; the cursor is already on the instance so the callback reads its own context), then store `0` (`reset`) or `threshold` (`hold`). If the buffer is full the pair is **not** triggered: the counter is stored as `threshold`, no actions fire, and `triggerOverflow` counts it. The next call triggers it first. Output is deterministic either way.
- **Order:** triggers and callbacks happen in (instance ascending, rule ascending). Results do not depend on the hash order of anything.
- **Independence:** each (rule, instance) pair reads and writes only its own counter. Two calls with disjoint `ruleMask`s give the same counters as one call with the union.
- **No allocation, no STL, no hash lookups** in the loop beyond what `ConditionExpr::Evaluate` already does.
- **Debug fire report:** `EvaluateBatch` does not touch `GetLastFireReport` (it would be enormous). `Evaluate` keeps filling it.
- **Single instance `Evaluate`:** unchanged for a rule with no new members. With `on_fail` it fires them on a fail. A `counter` block is ignored (stateless), and `Evaluate` still returns the count of passing rules.

```cpp
class RuleSet {
public:
    static RuleSet LoadFromJson(const Json::Value& root);                                  // unchanged
    static RuleSet LoadFromJson(const Json::Value& root, Dia::Core::Containers::DynamicArrayC<const char*, 32>& outErrors);

    BatchResult EvaluateBatch(Dia::Condition::IConditionContext& context, IInstanceCursor& cursor,
                              const BatchState& state, const BatchOptions& options,
                              RuleTrigger* outTriggers, uint32_t triggerCapacity,
                              const RuleActionRegistry* registry, void* actionContext) const;

    int  FindRuleIndex(Dia::Core::StringCRC id) const;     // -1 if absent or unnamed
    const Json::Value& GetRuleExtra(int index) const;      // null value when none
    const Json::Value& DocumentExtra() const;
    const CounterDef*  GetCounter(int index) const;        // null for a stateless rule
    uint32_t StateSize(uint32_t instanceCount) const;      // ruleCount * instanceCount
};
```

### Extra payload fields: decision

Recommended and specified: **an opaque `Json::Value extra` per rule** (all members other than `id`, `guard`, `actions`, `on_fail`, `counter`), plus `DocumentExtra()` for top-level members. The consumer reads it once at load into its own table indexed by rule index.

Alternative rejected: the consumer re-parses the same file into a side table keyed by rule id. It parses twice, can disagree on rule order or ids, and loses the single load report. DiaRules still never interprets `extra`, so it stays generic. Validation of `extra` members is the consumer's job (ecology has its own validators and `LoadReport`).

### Validation and loading faults

`LoadFromJson` (with `outErrors`) and `Validate` report:

| Fault | Result |
|---|---|
| `counter` not an object, or a missing/non-positive/non-finite `increment` | error naming the rule index and id |
| negative or non-finite `decay`; non-positive `threshold`; `on_trigger` not `reset`/`hold` | error |
| `on_fail` not an array of strings | error |
| a rule with `counter` and no `id` | error (state is debugged by id) |
| a rule with no `actions`, no `on_fail` and no `counter` | error (the existing "empty actions" fault, widened only by those two) |
| duplicate named ids | error (existing) |

The old one-argument `LoadFromJson` stays and silently skips what it cannot parse, as today.

### Per-leaf trace (debug builds)

For a debug row "why did rule R not trigger on cell C" the consumer needs each leaf's value. DiaCondition today only returns a bool and short-circuits.

```cpp
// Dia/DiaCondition/ConditionExpr.h, DIA_DEBUG only
struct LeafResult { Dia::Core::StringCRC slot, field; ConditionOp op; float lhs, rhs; bool result; };
int ConditionExpr::EvaluateLeaves(IConditionContext&, LeafResult* out, int capacity) const;  // every leaf, no short circuit, tree order

// Dia/DiaRules/RuleSet.h, DIA_DEBUG only
int RuleSet::ExplainRule(int ruleIndex, IConditionContext&, LeafResult* out, int capacity) const;
```

Bool leaves report 0/1 in `lhs`/`rhs`. The consumer calls `cursor.SetInstance(cell)` first. Open Design Question 1 asks whether to include it.

### Performance

`ConditionExpr::Evaluate` costs a few `GetFloat` virtual calls and CRC lookups per leaf, so the guard dominates; the counter update is a few flops. Target (Release, quick ballpark, no rig): 6,656 instances x 4 rules (one band's worth) well under 1 ms; all 18 rules in one call under 4 ms. The consumer keeps cost down with `ruleMask` (only rules whose band is due) and `instanceMask`. See Open Design Question 2.

## Public API

As above. Namespace `Dia::Rules`. New: `RuleBatch.h`. Changed: `RuleDef.h`, `RuleSet.h/.cpp`. `RuleActionRegistry` is unchanged (actions stay `void(*)(void*)`).

## Acceptance Criteria

### Loading
1. A rule with `on_fail` loads the ids in order; a rule without it has an empty `onFail`.
2. A `counter` block loads `increment`, `decay` (default 0), `threshold` (default 1.0) and `on_trigger` (default `reset`); `GetCounter(i)` returns them and returns null for a stateless rule.
3. Every fault in the validation table is reported by `LoadFromJson(root, outErrors)` and `Validate`, naming the rule; none of them crash.
4. Unrecognised rule members are preserved in `GetRuleExtra(i)` (value equal to the input, including nested objects and arrays); known members are not in it; a rule with none returns a null value. Unrecognised top-level members (not `rules`) are in `DocumentExtra()`.
5. `FindRuleIndex` returns the definition index of a named rule and -1 for an unknown id.
6. The old one-argument `LoadFromJson` accepts every existing document and gives the same rule count, ids, actions and guards as before.

### Single-instance evaluation (compatibility)
7. All existing `DiaRules_*` tests pass unchanged (`TestRuleSet`, `TestRuleSetComponent`, `TestRuleActionRegistry`, `TestRulesTestHelpers`), and `TestRulesVisualDebugger` and `TestRuleActionBridge` still pass.
8. `Evaluate` fires `on_fail` actions for every rule whose guard fails, in definition order, and its return value still counts only passing rules.
9. `Evaluate` ignores `counter` blocks: a counter rule behaves as a stateless rule.
10. `GetLastFireReport` lists only passing rules, as before.

### Batch evaluation
11. Pass below threshold: the counter rises by `increment` per call and nothing triggers.
12. Reaching the threshold: the call that brings the counter to `>= threshold` appends one trigger and stores 0 (`reset`) or the threshold (`hold`, which then triggers again on the next pass).
13. Fail: the counter drops by `decay`, never below 0; `on_fail` actions fire.
14. A stateless rule triggers on every pass and its state entry is never written.
15. `incrementScale` multiplies every increment; `instanceIncrementScale` multiplies the increment of the rules selected by `instanceScaleRuleMask` only (all rules when the mask is null); a scale of 0 leaves the counter unchanged on a pass.
16. `ruleMask` 0 skips the rule entirely (counter bytes unchanged, no callbacks); `instanceMask` 0 skips the instance; `firstInstance`/`endInstance` limit the range and entries outside it are byte-identical afterwards.
17. Order: triggers and callbacks come in (instance ascending, rule ascending), and the cursor is on the right instance when each guard and each action callback runs.
18. Determinism: two runs from equal inputs give byte-identical counters and equal trigger lists; two calls with disjoint rule masks give the same counters as one call with the union.
19. A non-finite or negative counter read from the state is treated as 0; the stored value afterwards is finite and >= 0.
20. Buffer overflow: with capacity smaller than the triggers, the extra pairs are counted in `triggerOverflow`, stored at `threshold`, fire no actions, and trigger on the next call; no write past the buffer.
21. A null registry or an unregistered action id is safe (no crash; triggers still reported).
22. `BatchResult` counts (`evaluated`, `passed`, `failed`, `triggered`) equal an independent tally over the same inputs.
23. The batch loop makes no heap allocation (counting `operator new` hook).

### Performance
24. Quick ballpark, logged and gated loosely: 6,656 instances x 4 unmasked rules with a 2-leaf guard completes in under 1 ms in Release, and x 18 rules in under 4 ms. Debug builds log the time without a gate.

### Debug trace
25. (DIA_DEBUG) `EvaluateLeaves` returns every leaf of an `and`/`or`/`not` tree in tree order without short-circuiting, with the values read and each leaf's result; the combined bool equals `Evaluate`.
26. (DIA_DEBUG) `ExplainRule` returns the leaves of the named rule's guard; an out-of-range index returns 0.

### Integration
27. `dia check deps` and `dia check arch` show no new findings. The module doc `dia.diarules.architecture.module.md` lists the new header and responsibilities.

## Files Touched

| File | Layer | Change |
|---|---|---|
| `Dia/DiaRules/RuleBatch.h` | Dia | **New**: batch types |
| `Dia/DiaRules/RuleDef.h` | Dia | `onFail`, `hasCounter`, `counter`, `extra` |
| `Dia/DiaRules/RuleSet.h`, `RuleSet.cpp` | Dia | Loader, `Validate`, `Evaluate` on-fail, `EvaluateBatch`, accessors, `ExplainRule` |
| `Dia/DiaCondition/ConditionExpr.h`, `ConditionExpr.cpp` | Dia | `LeafResult`, `EvaluateLeaves` (DIA_DEBUG only; OQ1) |
| `Dia/DiaRules/Testing/RulesTestHelpers.h` | Dia | `MockInstanceContext` (table-backed context plus cursor), `RunBatch` helper |
| `Dia/DiaRules/Docs/dia.diarules.architecture.module.md` | Dia | New header, responsibilities |
| `docs/specs/applications/dia/systems/diarules/diarules.md` | Docs | Feature table row (on approval) |
| `Dia/Tests/DiaTests/DiaRules/TestRuleCounterLoad.cpp`, `TestRuleBatch.cpp`, `TestRuleBatchPerf.cpp`, `Dia/Tests/DiaTests/DiaCondition/TestConditionLeafTrace.cpp` | Tests | **New** |
| `DiaRules.vcxproj`, `DiaTests.vcxproj` (+ filters) | Dia | Via `dia docs vcxproj-add` |

No Draoi or CoW file. `RulesVisualDebugger`, `RuleSetComponent`, `RuleActionBridge` are read for the compatibility check and not edited.

## Binding Decisions

| ID | Decision | How this feature complies |
|---|---|---|
| SD-001, SD-002 | All-matching, definition order | Batch evaluates every enabled rule in definition order per instance |
| SD-005 | `RuleSet` immutable after load | `EvaluateBatch` is `const`; state is caller-owned |
| SD-004 | `void*` action context | Unchanged action signature; cursor is already on the instance during the callback |
| PD-004 / AD-002 | No STL in public APIs | Raw caller-owned arrays plus counts; `Json::Value` is already in DiaRules headers |
| PD-001 | StringCRC ids | Rule and action ids stay `StringCRC` |
| AD-003 | `Dia::Rules::` | All new types there; trace types in `Dia::Condition::` |
| AD-001 (CoW) / escalation rule | Dia edits need approval | The user decided U6 on 2026-12-18 (extend DiaRules); this spec's approval is the approval for the Files Touched list. Anything else stops and asks |
| U6 (audit) | Succession counters through DiaRules | This feature is that extension; generic, no ecology vocabulary |

## Test Plan

TDD per `.claude/skills/tdd.md`. All in `--layer dia`.

| Test file | Suite | Covers |
|---|---|---|
| `TestRuleCounterLoad.cpp` | `DiaRules_CounterLoad*` | AC 1-6, 27 |
| existing `TestRuleSet*.cpp`, plus `TestRuleOnFail` cases added to `TestRuleSet.cpp` | `DiaRules_*` | AC 7-10 |
| `TestRuleBatch.cpp` | `DiaRules_Batch*` | AC 11-23 |
| `TestRuleBatchPerf.cpp` | `DiaRules_BatchPerf*` | AC 24 |
| `TestConditionLeafTrace.cpp` | `ConditionLeafTrace*` | AC 25-26 |

Iterate with `dia run googletest --layer dia --filter="DiaRules*" --shards 2`; one verification run at the end adds `ConditionLeafTrace*`, `DiaRulesVisualDebugger*`, `DiaHTN*`.

## Open Design Questions

1. **Per-leaf trace in DiaCondition: decided.** The user approved the DIA_DEBUG-only `ConditionExpr::EvaluateLeaves` (audit U9, 2026-12-18); ACs 25-26 and the last task stay in scope.
2. **Performance target: decided.** The user accepted 1 ms for one band's rules and 4 ms for all 18 at Large in Release (audit U11, 2026-12-18). If measurement misses, the follow-up is guard pre-resolution (slot/field to an index), a larger DiaCondition change with its own spec.
3. **Per-instance increment scale.** Ecology's recovery multiplier differs per cell and applies to recovery rules only, which is why the scale has a rule mask. If the consumer ends up not needing it, the array and mask are deleted before building.

## Status

`Approved` (2026-12-18, user, batch approval U12). Plan: @docs/specs/applications/dia/systems/diarules/counter-rules.plan.md. The parent system spec's header says Done; adding this feature means its feature table gets a row and its Status line needs a note (not edited by this draft).
