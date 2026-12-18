#pragma once

#include <DiaRules/RuleSet.h>
#include <DiaRules/RuleDef.h>
#include <DiaRules/RuleBatch.h>
#include <cstdint>
#include <DiaCondition/IConditionContext.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaCore/CRC/StringCRC.h>

#include <gtest/gtest.h>
#include <initializer_list>

namespace Dia
{
    namespace Rules
    {
        namespace Testing
        {
            //-------------------------------------------------------------------------------------------
            // RulesTestHelpers
            //
            // Utility functions for testing RuleSet behaviour.  Designed for use inside GoogleTests.
            // Header-only (all inline) so consumers opt in by including this header — no gtest
            // dependency is introduced into DiaRules.lib itself.
            //
            // SD-009: Lives in DiaRules/Testing/.
            //-------------------------------------------------------------------------------------------

            // Table-backed context + cursor for batch tests. Named float fields hold one value per
            // instance (SetFloat) or one value for all instances (SetConstant). GetFloat records the
            // instance the cursor was on, so tests can assert which instance each callback saw.
            class MockInstanceContext : public Dia::Condition::IConditionContext, public IInstanceCursor
            {
            public:
                static constexpr uint32_t kMaxFields = 8;
                static constexpr uint32_t kMaxInstances = 32;
                static constexpr uint32_t kMaxLog = 256;

                void SetInstance(uint32_t instance) override { currentInstance = instance; }

                void SetFloat(Dia::Core::StringCRC slot, Dia::Core::StringCRC field, uint32_t instance, float value)
                {
                    Field* f = FindOrAdd(slot, field);
                    if (f && instance < kMaxInstances)
                        f->values[instance] = value;
                }

                void SetConstant(Dia::Core::StringCRC slot, Dia::Core::StringCRC field, float value)
                {
                    Field* f = FindOrAdd(slot, field);
                    if (f)
                    {
                        f->isConstant = true;
                        f->constant = value;
                    }
                }

                float GetFloat(Dia::Core::StringCRC slot, Dia::Core::StringCRC field) const override
                {
                    if (seenCount < kMaxLog)
                        seenInstances[seenCount] = currentInstance;
                    ++seenCount;

                    for (uint32_t i = 0; i < fieldCount; ++i)
                    {
                        const Field& f = fields[i];
                        if (f.slot == slot.Value() && f.field == field.Value())
                        {
                            if (f.isConstant)
                                return f.constant;
                            return currentInstance < kMaxInstances ? f.values[currentInstance] : 0.f;
                        }
                    }
                    return 0.f;
                }

                bool GetBool(Dia::Core::StringCRC slot, Dia::Core::StringCRC field) const override
                {
                    return GetFloat(slot, field) != 0.f;
                }

                uint32_t currentInstance = 0;
                mutable uint32_t seenCount = 0;                  // GetFloat calls so far
                mutable uint32_t seenInstances[kMaxLog] = {};    // instance seen by each call (first kMaxLog)

            private:
                struct Field
                {
                    uint32_t slot = 0;
                    uint32_t field = 0;
                    bool isConstant = false;
                    float constant = 0.f;
                    float values[kMaxInstances] = {};
                };

                Field* FindOrAdd(Dia::Core::StringCRC slot, Dia::Core::StringCRC field)
                {
                    for (uint32_t i = 0; i < fieldCount; ++i)
                    {
                        if (fields[i].slot == slot.Value() && fields[i].field == field.Value())
                            return &fields[i];
                    }
                    if (fieldCount >= kMaxFields)
                        return nullptr;
                    fields[fieldCount].slot = slot.Value();
                    fields[fieldCount].field = field.Value();
                    return &fields[fieldCount++];
                }

                Field fields[kMaxFields];
                uint32_t fieldCount = 0;
            };

            // Evaluate a RuleSet against a context and collect all fired action IDs.
            // Returns count of rules that fired (same as RuleSet::Evaluate semantics).
            inline int FireRuleSet(const RuleSet& ruleSet,
                                   Dia::Condition::IConditionContext& context,
                                   Dia::Core::Containers::DynamicArrayC<Dia::Core::StringCRC, 64>& outFiredActions)
            {
                int fired = 0;

                const int ruleCount = ruleSet.GetRuleCount();
                for (int i = 0; i < ruleCount; ++i)
                {
                    const RuleDef* rule = ruleSet.GetRuleAt(i);
                    if (!rule)
                        continue;

                    if (rule->guard.Evaluate(context))
                    {
                        ++fired;
                        for (unsigned int j = 0; j < rule->actions.Size(); ++j)
                        {
                            if (!outFiredActions.IsFull())
                                outFiredActions.Add(rule->actions[j]);
                        }
                    }
                }

                return fired;
            }

            // Assert that every action in 'expected' is present in 'firedActions' (order-independent).
            // Uses gtest EXPECT_* so failures are non-fatal.
            inline void AssertActionsFired(const Dia::Core::Containers::DynamicArrayC<Dia::Core::StringCRC, 64>& firedActions,
                                           std::initializer_list<Dia::Core::StringCRC> expected)
            {
                for (const Dia::Core::StringCRC& expectedId : expected)
                {
                    bool found = false;
                    for (unsigned int i = 0; i < firedActions.Size(); ++i)
                    {
                        if (firedActions[i].Value() == expectedId.Value())
                        {
                            found = true;
                            break;
                        }
                    }
                    EXPECT_TRUE(found) << "Expected action was not fired: CRC=" << expectedId.Value();
                }
            }

            // Assert that 'actionId' is NOT present in 'firedActions'.
            // Uses gtest EXPECT_* so failure is non-fatal.
            inline void AssertActionNotFired(const Dia::Core::Containers::DynamicArrayC<Dia::Core::StringCRC, 64>& firedActions,
                                             Dia::Core::StringCRC actionId)
            {
                for (unsigned int i = 0; i < firedActions.Size(); ++i)
                {
                    if (firedActions[i].Value() == actionId.Value())
                    {
                        EXPECT_TRUE(false) << "Action was not expected to fire but did: CRC=" << actionId.Value();
                        return;
                    }
                }
            }

        } // namespace Testing
    } // namespace Rules
} // namespace Dia
