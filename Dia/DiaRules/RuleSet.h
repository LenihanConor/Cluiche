#pragma once

#include <DiaRules/RuleActionRegistry.h>
#include <DiaRules/RuleDef.h>
#include <DiaRules/RuleBatch.h>
#include <DiaCondition/IConditionContext.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaCore/Json/external/json/json.h>

namespace Dia
{
    namespace Rules
    {
        //-------------------------------------------------------------------------------------------
        // RuleSet
        //
        // JSON-loadable, immutable collection of RuleDef entries.  Evaluates all rules whose guard
        // passes and fires their registered actions (all-matching; no first-match stop).
        //
        // SD-001: All-matching evaluation — every rule whose guard passes fires.
        // SD-002: No priority ordering in v1 — rules fire in definition order.
        // SD-005: Immutable after LoadFromJson().
        // SD-006: Evaluate() takes IConditionContext&, not BlackboardInstance& directly.
        // SD-007: Evaluate() returns count of rules fired (0 = no match).
        // SD-008: Caller owns JSON parsing; LoadFromJson takes Json::Value&.
        // PD-004: No STL in public APIs.
        // AD-003: Dia::Rules:: namespace.
        //-------------------------------------------------------------------------------------------
        class RuleSet
        {
        public:
            RuleSet();
            ~RuleSet();

            // Move-only (internal RuleDef storage holds move-only ConditionExpr)
            RuleSet(RuleSet&&) noexcept;
            RuleSet& operator=(RuleSet&&) noexcept;

            RuleSet(const RuleSet&) = delete;
            RuleSet& operator=(const RuleSet&) = delete;

            // Load from JSON. Caller owns JSON parsing.
            // JSON format:
            // { "rules": [ { "id": "...", "guard": <ConditionExpr>, "actions": ["ActionA", ...] } ] }
            static RuleSet LoadFromJson(const Json::Value& root);

            // As above, and reports load faults (bad counter, bad on_fail, counter without id, empty
            // rule, duplicate id), each naming the rule by index and id. The messages are owned by the
            // returned set: the pointers in outErrors are valid only while that set is alive.
            static RuleSet LoadFromJson(const Json::Value& root,
                                        Dia::Core::Containers::DynamicArrayC<const char*, 32>& outErrors);

            // Validate: non-empty action lists, no duplicate named rule IDs (unnamed rules OK).
            // Returns false + populates outErrors on failure; messages name the rule and are owned by this set.
            bool Validate(Dia::Core::Containers::DynamicArrayC<const char*, 32>& outErrors) const;

            // Evaluate all rules. Fires every action for every rule whose guard passes.
            // actionContext is passed opaquely to each RuleActionFn.
            // Returns count of rules that fired (0 = no match).
            int Evaluate(Dia::Condition::IConditionContext& context,
                         const RuleActionRegistry& registry,
                         void* actionContext) const;

            int GetRuleCount() const;

            // Accessor for test utilities (Testing/RulesTestHelpers.h).
            // Returns pointer to the RuleDef at the given index, or nullptr if out of range.
            const RuleDef* GetRuleAt(int index) const;

            // Definition index of the named rule; -1 if absent or id is unnamed (kZero).
            int FindRuleIndex(Dia::Core::StringCRC id) const;

            // Unrecognised members of the rule at index; null value when none or out of range.
            const Json::Value& GetRuleExtra(int index) const;

            // Unrecognised top-level members (everything but "rules"); null when none.
            const Json::Value& DocumentExtra() const;

            // Counter config for the rule; nullptr for stateless rule or out of range.
            const CounterDef* GetCounter(int index) const;

            // ruleCount * instanceCount.
            uint32_t StateSize(uint32_t instanceCount) const;

            // Evaluate every rule over a range of instances, keeping per-(rule, instance) counters in
            // caller-owned state. Triggers are appended to outTriggers (up to triggerCapacity); a trigger
            // that does not fit is counted in triggerOverflow and not fired. registry may be null.
            // Does not touch GetLastFireReport.
            BatchResult EvaluateBatch(Dia::Condition::IConditionContext& context, IInstanceCursor& cursor,
                                      const BatchState& state, const BatchOptions& options,
                                      RuleTrigger* outTriggers, uint32_t triggerCapacity,
                                      const RuleActionRegistry* registry, void* actionContext) const;

#ifdef DIA_DEBUG
            // -----------------------------------------------------------------------
            // Debug-only fire report (SD-003, SD-001 DiaRulesVisualDebugger)
            //
            // Populated after the most recent Evaluate() call.
            // Returns count of rules that fired; populates outEntries with one
            // RuleFireEntry per fired rule.
            // -----------------------------------------------------------------------
            struct RuleFireEntry
            {
                Dia::Core::StringCRC ruleId;                                              // kZero if rule has no id
                Dia::Core::Containers::DynamicArrayC<Dia::Core::StringCRC, 8> actions;
            };

            int GetLastFireReport(
                Dia::Core::Containers::DynamicArrayC<RuleFireEntry, 16>& outEntries) const;

            // Per-leaf trace of the guard of rule ruleIndex (delegates to ConditionExpr::EvaluateLeaves).
            // Returns the number of leaves written (<= capacity); 0 and nothing written when ruleIndex
            // is negative or >= GetRuleCount(). The caller positions the cursor (SetInstance) first.
            int ExplainRule(int ruleIndex, Dia::Condition::IConditionContext& context,
                            Dia::Condition::LeafResult* out, int capacity) const;
#endif // DIA_DEBUG

        private:
            // Pimpl to keep STL (std::vector<RuleDef>) out of the public header.
            struct Impl;
            Impl* mImpl;
        };

    } // namespace Rules
} // namespace Dia
