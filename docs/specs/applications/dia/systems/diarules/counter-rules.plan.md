# Plan: DiaRules Counter Rules (DiaRules feature)

**Spec:** @docs/specs/applications/dia/systems/diarules/counter-rules.md
**Status:** Not Started
**System plan:** @docs/specs/applications/dia/systems/diarules/diarules.plan.md (add a row on approval)

**Start conditions:**
- The spec is `Approved` by the user. **Dia edits are not pre-approved** (U4 does not cover Dia): the spec's approval is the approval, and its Files Touched table is the whole list. Anything outside it stops and asks.
- Built and used as is: `RuleDef`, `RuleSet`, `RuleActionRegistry`, `RuleSetComponent`, `Testing/RulesTestHelpers.h`, `ConditionExpr`, `IConditionContext`.
- Open Design Question 1 (per-leaf trace in DiaCondition) is answered by the approval. If rejected, mark tasks 9 and 10 Dropped and remove AC 25-26.
- Downstream: DraoiHexWorldEcology Feature 5 (Ecology State and Succession) needs this feature **Done** before its rule-evaluation tasks.

**Layer placement.** Dia only.
- `Dia/DiaRules/` (namespace `Dia::Rules`), `Dia/DiaCondition/` (`Dia::Condition`, trace only).
- Tests: `Dia/Tests/DiaTests/DiaRules/`, `Dia/Tests/DiaTests/DiaCondition/` (`--layer dia`).
- No Draoi or CoW edit.

## Implementation Patterns

### RuleDef and loader (tasks 2, 3)
- `RuleDef.h` stays move-only. Add `onFail` (`DynamicArrayC<StringCRC, 8>`), `hasCounter`, `CounterDef counter`, `Json::Value extra`. `CounterDef` is a plain struct in `RuleDef.h`.
- `RuleSet.cpp` `LoadFromJson`: copy the `actions` branch for `on_fail`. Add a private `ParseRule(const Json::Value&, uint32_t index, RuleDef&, errors*)` used by both overloads (one code path; the one-argument overload passes null errors and keeps today's silent-skip behaviour). Known keys `id`, `guard`, `actions`, `on_fail`, `counter` are removed from `extra`; copy the remaining members with `getMemberNames()`.
- `DocumentExtra()` copies every top-level member except `rules`. Keep both in `Impl` (pimpl stays; no STL in the public header).
- Error strings: `outErrors` holds `const char*`, so use static literals (the `ConditionExpr` loader does the same); the rule index is not in the literal, so add the id through the debug log (`DIA_LOG_*`) only.
- `Validate`: keep the two existing checks; the empty-actions fault becomes "no actions, no on_fail and no counter"; add the counter checks.

### Evaluate (task 4)
- Existing `Evaluate` loop gains an `else` branch firing `onFail` through `registry.Find`. Do not touch the `DIA_DEBUG` fire report branch.

### Batch (tasks 5 to 7)
- `RuleBatch.h` (new) holds the batch types only. `EvaluateBatch` lives in `RuleSet.cpp`; instance-outer, rule-inner loops; one `cursor.SetInstance` per instance (skipped instances never call it).
- The counter read is `c = (std::isfinite(v) && v > 0.f) ? v : 0.f`. Float order per pair is fixed: `c + increment * incrementScale * instanceScale`, compared with `>=`.
- Trigger buffer check happens before the actions fire and before the counter is reset (overflow path in the spec).
- No `std::vector` or `new` in the loop; `ConditionExpr::Evaluate` is called exactly as `Evaluate` does.
- `Testing/RulesTestHelpers.h`: `MockInstanceContext` holds a table `float values[field][instance]` keyed by `(slot, field)` and implements both `IConditionContext` and `IInstanceCursor`; keep it header-only (SD-009 pattern already in the file).

### Perf (task 8)
- Copy the allocation-hook pattern from an existing DiaAttribute test (`TestDiaAttributeParamBinding.cpp`) for AC 23. The ballpark test uses `std::chrono::steady_clock` around the call, logs ms, asserts the loose gate only in Release (`#ifdef NDEBUG`).

### Trace (tasks 9, 10)
- `ConditionExpr.cpp` has a private `EvaluateNode` recursion; add a sibling `CollectLeaves(node, ctx, out, cap, count)` with no short-circuit, in `#ifdef DIA_DEBUG`. `RuleSet::ExplainRule` forwards to the rule's guard.

### Verification cadence
- Per task: `dia run googletest --layer dia --filter="<Suite>*" --shards 2`. The feature-wide filter (`DiaRules*:ConditionLeafTrace*:DiaRulesVisualDebugger*:DiaHTN*`) runs only in the verification task. No full suite, no sanitizer, no mutation checks. Perf is a quick ballpark in Release only.

## Tasks

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 0 | Read-only inventory. Confirm and record: `RuleDef`/`RuleSet` members and the `Impl` layout; every user of `RuleSet`/`RuleDef` outside DiaRules (`RulesVisualDebugger`, `RuleActionBridge` in DiaHTN, UtilityAI tests, CluicheTest stages, `RulesPropagationPolicy.h` mention); the existing DiaRules suite names and counts; `ConditionExpr::Node` shape for the trace; the test project names and folders for `dia docs vcxproj-add`; run `dia check deps` and `dia check arch` and record the baseline for AC 27 | Report only | Done | haiku | Ignore `.claude/worktrees/` copies. If an edit is needed outside the spec's Files Touched, mark Blocked and stop; Baseline: deps 174 modules OK, arch 0 violations. Existing suites: RuleSet 48, Component 13, ActionRegistry 20, TestHelpers 13, VisualDebugger 20, HTN bridge 7 |
| 1 | Scaffold: create `Dia/DiaRules/RuleBatch.h`; tests `Dia/Tests/DiaTests/DiaRules/TestRuleCounterLoad.cpp`, `TestRuleBatch.cpp`, `TestRuleBatchPerf.cpp`, `Dia/Tests/DiaTests/DiaCondition/TestConditionLeafTrace.cpp`; register with `dia docs vcxproj-add DiaRules` and `DiaTests` (+ filters) | Project compiles (build only) | Done | haiku | Mechanical. No empty or `FAIL()` stub tests (hollow); leave test files with includes only until the TDD tasks; Build compiled 0 errors; test files include-only |
| 2 | RED then GREEN: `onFail`, `CounterDef` and `extra` loading, `FindRuleIndex`, `GetRuleExtra`, `DocumentExtra`, `GetCounter`; old overload unchanged | AC 1, 2, 4, 5, 6 | Done | sonnet | Suite `DiaRules_CounterLoad*`; existing `DiaRules_RuleSet*` must stay green. Prove RED with the quoted compile failure; 23 DiaRules_CounterLoad tests; 117/117 across 5 DiaRules suites. Validate() empty-actions fault widened by on_fail/counter |
| 3 | RED then GREEN: the `outErrors` overload and `Validate` faults | AC 3 | Done | sonnet | One test per row of the spec's validation table, plus "no crash on a non-object `counter`". Commit separately from task 2; 13 DiaRules_CounterValidate tests; DiaRules* 130/130. Fault strings owned by RuleSet (deque), valid while set lives |
| 4 | RED then GREEN: `Evaluate` fires `on_fail`; counter blocks ignored; fire report unchanged; compatibility run | AC 7, 8, 9, 10 | Done | sonnet | `--filter="DiaRules*:DiaRulesVisualDebugger*:DiaHTN*"`. Add the on-fail cases to existing `TestRuleSet.cpp` (no near-duplicate file); 6 on-fail tests in TestRuleSet.cpp; DiaRules*/VisualDebugger/HTN green. Evaluate takes registry by ref, so empty-registry test instead of null |
| 5 | RED then GREEN: `MockInstanceContext` helper and `EvaluateBatch` core: pass/fail counter maths, trigger, reset/hold, stateless rule, `BatchResult` | AC 11, 12, 13, 14, 22 | Done | sonnet | Suite `DiaRules_Batch*`. Hand-computed expected counters in the tests, not recomputed by the same formula; 7 DiaRules_Batch tests; DiaRules* 143/143. Impl also covers masks/scales/overflow (tested in 6-7); MockInstanceContext limits 8 fields x 32 instances |
| 6 | RED then GREEN: options and masks: `incrementScale`, `instanceIncrementScale`, `ruleMask`, `instanceMask`, range; ordering and cursor position; null registry and unknown action | AC 15, 16, 17, 21 | Done | sonnet | Cursor test: the mock records the instance seen by each guard and each action callback; 11 tests; fixed null instanceScaleRuleMask => all rules (AC15). DiaRules* 154/154. RED for the fix not run (fixed before first run) |
| 7 | RED then GREEN: determinism, bad counter reads, buffer overflow, no-allocation hook | AC 18, 19, 20, 23 | Done | sonnet | Overflow test checks the next call triggers the held pairs first, and a guard band canary after the trigger buffer detects a write past the end; 8 tests (AC18-20, 23); DiaRules* 162/162. Reuses DiaPathfinding GridSearchAllocCounter hook |
| 8 | Performance ballpark test (Release gate, Debug log) | AC 24 | Done | sonnet | If Release misses 1 ms / 4 ms, record the numbers in Notes and ask the user (Open Question 2); do not add pre-resolution here; Release 0.766 ms (4 rules, gate 1) / 3.744 ms (18 rules, gate 4: thin margin, may flake on loaded machine); Debug 5.7/25.9 ms log only. OQ2 not triggered |
| 9 | RED then GREEN: `ConditionExpr::EvaluateLeaves` (DIA_DEBUG) | AC 25 | Done | sonnet | `--filter="ConditionLeafTrace*"`. Test and/or/not nesting and bool leaves. Dropped if Open Question 1 is rejected; 9 ConditionLeafTrace tests. DiaCondition.vcxproj Debug gained DIA_DEBUG (same as DiaRules.vcxproj) so the guarded lib code links; no layout change. Release compile not yet run (do in task 14) |
| 10 | RED then GREEN: `RuleSet::ExplainRule` | AC 26 | Done | sonnet | Dropped with task 9; 5 DiaRules_Explain tests; DiaRules*+ConditionLeafTrace* green |
| 11 | Docs: module doc `dia.diarules.architecture.module.md`, system spec feature-table row, system plan row; run `dia docs registry` if the module metadata changed | AC 27 (deps/arch compared with task 0 baseline) | Done | haiku | Use `dia docs` commands where one exists; Module docs (DiaRules, DiaCondition) + system plan row; deps 174 OK, arch 0 violations (= baseline) |
| 12 | Exhaustive test pass: gap audit of every AC against the tests, then edge tests (zero rules, zero instances, `endInstance` past the count, all rules masked, decay larger than the counter, increment scale NaN, rule with `hold` and a full buffer) | Gap list in Notes; new edge tests green | Done | sonnet | Use `/gen-tests` audit style. Each gap ends as fixed, promoted or dropped; 10 BatchEdge tests; fixed NaN/Inf/negative scaled increment (stored counter now finite and >=0, AC19) + size_t slot index. +Inf scale treated as 0. All AC1-26 mapped; StateSize uint32 limit dropped (16 GB). DiaRules*+ConditionLeafTrace* 189/189 summed over shards |
| 13 | Observation scan: 5 pillars (logs for load faults and overflow, traces, profiling scope around `EvaluateBatch`, metrics for triggers per call, health: none expected). Implement High findings | Build plus `DiaRules*` green | Blocked | sonnet | Commit separately: `chore(DiaRules): observation instrumentation`. Low findings go to Notes. A `DIA_PROFILE_SCOPE` per call, never per pair; Needs user decision: High findings (DIA_PROFILE_SCOPE once per EvaluateBatch call; one log after the loop when triggerOverflow>0; logs on load faults) need a NEW dependency dia.observation in DiaRules (module doc + includes); precedent DiaBlackboard, DiaPathfinding. Load faults and overflow are already returned to the caller (outErrors, BatchResult.triggerOverflow). Low: trigger-count metric, debug-only traces; health none |
| 14 | Scoped verification: `dia run googletest --layer dia --filter="DiaRules*:ConditionLeafTrace*:DiaRulesVisualDebugger*:DiaHTN*" --shards 2`; run `dia check deps` and `dia check arch` | All green; AC 1-27 each mapped to a passing test (cite names) | Done | haiku | Report pass/fail and failing names only. Mark spec Done with `dia docs spec-done` after the user's review; Debug scoped 315/315 (DiaRules, ConditionLeafTrace, VisualDebugger, HTN); Release DiaRules+LeafTrace 165/165, perf 0.78 ms / 3.39 ms; deps 174 OK, arch 0 violations. Spec-done left for user review |
