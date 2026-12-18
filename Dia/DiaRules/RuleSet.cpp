#include <DiaRules/RuleSet.h>
#include <DiaRules/RuleDef.h>

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaCore/Json/external/json/json.h>

#include <cmath>
#include <cstdint>
#include <vector>
#include <unordered_set>
#include <deque>
#include <string>

namespace Dia
{
    namespace Rules
    {
        // -----------------------------------------------------------------------
        // Pimpl struct
        // -----------------------------------------------------------------------
        struct RuleSet::Impl
        {
            std::vector<RuleDef> rules;
            Json::Value documentExtra;
            // Faults found at load, each naming the rule. deque: push_back keeps element addresses stable,
            // so const char* handed out stays valid for the life of the set.
            std::deque<std::string> faults;

#ifdef DIA_DEBUG
            mutable std::vector<RuleFireEntry> lastFireReport;
#endif // DIA_DEBUG
        };

        // -----------------------------------------------------------------------
        // Constructor / Destructor
        // -----------------------------------------------------------------------
        RuleSet::RuleSet()
            : mImpl(new Impl())
        {
        }

        RuleSet::~RuleSet()
        {
            delete mImpl;
        }

        RuleSet::RuleSet(RuleSet&& other) noexcept
            : mImpl(other.mImpl)
        {
            other.mImpl = nullptr;
        }

        RuleSet& RuleSet::operator=(RuleSet&& other) noexcept
        {
            if (this != &other)
            {
                delete mImpl;
                mImpl = other.mImpl;
                other.mImpl = nullptr;
            }
            return *this;
        }

        // -----------------------------------------------------------------------
        // LoadFromJson
        // -----------------------------------------------------------------------
        namespace
        {
            void LoadActionList(const Json::Value& node,
                                Dia::Core::Containers::DynamicArrayC<Dia::Core::StringCRC, 8>& out)
            {
                if (!node.isArray())
                    return;
                for (Json::ArrayIndex j = 0; j < node.size() && !out.IsFull(); ++j)
                {
                    if (node[j].isString())
                    {
                        const std::string& s = node[j].asString();
                        if (!s.empty())
                            out.Add(Dia::Core::StringCRC(s.c_str()));
                    }
                }
            }

            bool IsFiniteNumber(const Json::Value& v)
            {
                return v.isNumeric() && std::isfinite(v.asDouble());
            }

            // Returns nullptr when valid, else a static reason string (invalid counters are skipped).
            const char* LoadCounter(const Json::Value& node, CounterDef& out)
            {
                if (!node.isObject())
                    return "counter must be an object";
                CounterDef c;
                if (!node.isMember("increment") || !IsFiniteNumber(node["increment"]))
                    return "counter increment missing or not a finite number";
                c.increment = node["increment"].asFloat();
                if (!(c.increment > 0.f))
                    return "counter increment must be positive";
                if (node.isMember("decay"))
                {
                    if (!IsFiniteNumber(node["decay"]))
                        return "counter decay must be a finite number";
                    c.decay = node["decay"].asFloat();
                    if (c.decay < 0.f)
                        return "counter decay must not be negative";
                }
                if (node.isMember("threshold"))
                {
                    if (!IsFiniteNumber(node["threshold"]))
                        return "counter threshold must be a finite number";
                    c.threshold = node["threshold"].asFloat();
                    if (!(c.threshold > 0.f))
                        return "counter threshold must be positive";
                }
                if (node.isMember("on_trigger"))
                {
                    if (!node["on_trigger"].isString())
                        return "counter on_trigger must be \"reset\" or \"hold\"";
                    const std::string& t = node["on_trigger"].asString();
                    if (t == "hold")
                        c.holdOnTrigger = true;
                    else if (t != "reset")
                        return "counter on_trigger must be \"reset\" or \"hold\"";
                }
                out = c;
                return nullptr;
            }

            bool IsStringArray(const Json::Value& node)
            {
                if (!node.isArray())
                    return false;
                for (Json::ArrayIndex j = 0; j < node.size(); ++j)
                {
                    if (!node[j].isString())
                        return false;
                }
                return true;
            }

            std::string RuleLabel(Json::ArrayIndex index, const Json::Value& ruleNode)
            {
                std::string label = "rule " + std::to_string(index);
                if (ruleNode.isObject() && ruleNode.isMember("id") && ruleNode["id"].isString() &&
                    !ruleNode["id"].asString().empty())
                    label += " (id '" + ruleNode["id"].asString() + "')";
                else
                    label += " (unnamed)";
                return label;
            }
        }

        RuleSet RuleSet::LoadFromJson(const Json::Value& root)
        {
            RuleSet rs;

            if (root.isObject())
            {
                for (const std::string& name : root.getMemberNames())
                {
                    if (name != "rules")
                        rs.mImpl->documentExtra[name] = root[name];
                }
            }

            const Json::Value& rulesArray = root["rules"];
            if (!rulesArray.isArray())
                return rs;

            for (Json::ArrayIndex i = 0; i < rulesArray.size(); ++i)
            {
                const Json::Value& ruleNode = rulesArray[i];

                RuleDef def;

                // Non-object entries (e.g. numbers, strings) produce an empty RuleDef
                if (!ruleNode.isObject())
                {
                    rs.mImpl->faults.push_back(RuleLabel(i, ruleNode) + ": RuleDef has empty actions list");
                    rs.mImpl->rules.push_back(std::move(def));
                    continue;
                }

                // Optional id
                if (ruleNode.isMember("id") && ruleNode["id"].isString())
                {
                    const std::string& idStr = ruleNode["id"].asString();
                    if (!idStr.empty())
                        def.id = Dia::Core::StringCRC(idStr.c_str());
                }

                // Guard — use ConditionExpr::LoadFromJson
                if (ruleNode.isMember("guard"))
                {
                    Dia::Core::Containers::DynamicArrayC<const char*, 32> loadErrors;
                    def.guard = Dia::Condition::ConditionExpr::LoadFromJson(ruleNode["guard"], loadErrors);
                }

                // Actions array
                if (ruleNode.isMember("actions"))
                    LoadActionList(ruleNode["actions"], def.actions);

                const std::string label = RuleLabel(i, ruleNode);

                if (ruleNode.isMember("on_fail"))
                {
                    LoadActionList(ruleNode["on_fail"], def.onFail);
                    if (!IsStringArray(ruleNode["on_fail"]))
                        rs.mImpl->faults.push_back(label + ": on_fail must be an array of strings");
                }

                if (ruleNode.isMember("counter"))
                {
                    const char* reason = LoadCounter(ruleNode["counter"], def.counter);
                    def.hasCounter = (reason == nullptr);
                    if (reason)
                        rs.mImpl->faults.push_back(label + ": " + reason);
                    if (def.id.Value() == Dia::Core::StringCRC::kZero.Value())
                        rs.mImpl->faults.push_back(label + ": counter rule requires an id");
                }

                if (def.actions.Size() == 0 && def.onFail.Size() == 0 && !def.hasCounter)
                    rs.mImpl->faults.push_back(label + ": RuleDef has empty actions list");

                for (const std::string& name : ruleNode.getMemberNames())
                {
                    if (name == "id" || name == "guard" || name == "actions" ||
                        name == "on_fail" || name == "counter")
                        continue;
                    def.extra[name] = ruleNode[name];
                }

                rs.mImpl->rules.push_back(std::move(def));
            }

            // Duplicate named ids (unnamed rules use kZero and may repeat)
            std::unordered_set<unsigned int> seen;
            for (Json::ArrayIndex i = 0; i < rulesArray.size(); ++i)
            {
                const RuleDef& r = rs.mImpl->rules[i];
                if (r.id.Value() == Dia::Core::StringCRC::kZero.Value())
                    continue;
                if (!seen.insert(r.id.Value()).second)
                    rs.mImpl->faults.push_back(RuleLabel(i, rulesArray[i]) + ": RuleSet has duplicate rule ID");
            }

            return rs;
        }

        RuleSet RuleSet::LoadFromJson(const Json::Value& root,
                                      Dia::Core::Containers::DynamicArrayC<const char*, 32>& outErrors)
        {
            RuleSet rs = LoadFromJson(root);
            // Messages live in the set's Impl; pointers stay valid while the returned set lives.
            for (const std::string& f : rs.mImpl->faults)
            {
                if (outErrors.IsFull())
                    break;
                outErrors.Add(f.c_str());
            }
            return rs;
        }

        // -----------------------------------------------------------------------
        // Validate
        // -----------------------------------------------------------------------
        bool RuleSet::Validate(Dia::Core::Containers::DynamicArrayC<const char*, 32>& outErrors) const
        {
            if (!mImpl) return true;  // moved-from / empty — treat as valid

            // Faults (each naming its rule) were gathered at load. Pointers stay valid while the set lives.
            bool valid = mImpl->faults.empty();
            for (const std::string& f : mImpl->faults)
            {
                if (!outErrors.IsFull())
                    outErrors.Add(f.c_str());
            }

            return valid;
        }

        // -----------------------------------------------------------------------
        // Evaluate
        // -----------------------------------------------------------------------
        int RuleSet::Evaluate(Dia::Condition::IConditionContext& context,
                              const RuleActionRegistry& registry,
                              void* actionContext) const
        {
            if (!mImpl) return 0;

            int fired = 0;

#ifdef DIA_DEBUG
            mImpl->lastFireReport.clear();
#endif // DIA_DEBUG

            for (const RuleDef& rule : mImpl->rules)
            {
                if (rule.guard.Evaluate(context))
                {
                    // Fire all actions in this rule
                    for (unsigned int i = 0; i < rule.actions.Size(); ++i)
                    {
                        RuleActionFn fn = registry.Find(rule.actions[i]);
                        if (fn != nullptr)
                            fn(actionContext);
                    }

#ifdef DIA_DEBUG
                    RuleFireEntry entry;
                    entry.ruleId = rule.id;
                    for (unsigned int i = 0; i < rule.actions.Size() && !entry.actions.IsFull(); ++i)
                        entry.actions.Add(rule.actions[i]);
                    mImpl->lastFireReport.push_back(std::move(entry));
#endif // DIA_DEBUG

                    ++fired;
                }
                else
                {
                    // Guard failed: fire on_fail actions (not counted, not in the fire report).
                    for (unsigned int i = 0; i < rule.onFail.Size(); ++i)
                    {
                        RuleActionFn fn = registry.Find(rule.onFail[i]);
                        if (fn != nullptr)
                            fn(actionContext);
                    }
                }
            }

            return fired;
        }

        // -----------------------------------------------------------------------
        // EvaluateBatch
        // -----------------------------------------------------------------------
        BatchResult RuleSet::EvaluateBatch(Dia::Condition::IConditionContext& context, IInstanceCursor& cursor,
                                           const BatchState& state, const BatchOptions& options,
                                           RuleTrigger* outTriggers, uint32_t triggerCapacity,
                                           const RuleActionRegistry* registry, void* actionContext) const
        {
            BatchResult result;
            if (!mImpl) return result;

            const uint32_t ruleCount = static_cast<uint32_t>(mImpl->rules.size());
            const uint32_t instanceCount = state.instanceCount;
            const uint32_t end = (options.endInstance == 0 || options.endInstance > instanceCount)
                                     ? instanceCount : options.endInstance;

            for (uint32_t instance = options.firstInstance; instance < end; ++instance)
            {
                if (options.instanceMask && options.instanceMask[instance] == 0)
                    continue;

                cursor.SetInstance(instance);

                for (uint32_t ruleIndex = 0; ruleIndex < ruleCount; ++ruleIndex)
                {
                    if (options.ruleMask && options.ruleMask[ruleIndex] == 0)
                        continue;

                    const RuleDef& rule = mImpl->rules[ruleIndex];
                    const bool pass = rule.guard.Evaluate(context);
                    ++result.evaluated;

                    float* slot = nullptr;
                    float c = 0.f;
                    if (rule.hasCounter)
                    {
                        slot = &state.counters[static_cast<std::size_t>(ruleIndex) * instanceCount + instance];
                        c = *slot;
                        if (!std::isfinite(c) || c < 0.f)
                            c = 0.f;
                    }

                    if (!pass)
                    {
                        ++result.failed;
                        if (slot)
                        {
                            c -= rule.counter.decay;
                            *slot = c > 0.f ? c : 0.f;
                        }
                        if (registry)
                        {
                            for (unsigned int i = 0; i < rule.onFail.Size(); ++i)
                            {
                                RuleActionFn fn = registry->Find(rule.onFail[i]);
                                if (fn != nullptr)
                                    fn(actionContext);
                            }
                        }
                        continue;
                    }

                    ++result.passed;

                    if (slot)
                    {
                        float scale = options.incrementScale;
                        if (options.instanceIncrementScale
                            && (!options.instanceScaleRuleMask || options.instanceScaleRuleMask[ruleIndex] != 0))
                            scale *= options.instanceIncrementScale[instance];
                        float add = rule.counter.increment * scale;
                        if (!std::isfinite(add) || add < 0.f)
                            add = 0.f;   // a bad scale must not poison or lower the counter (AC19)
                        c += add;
                        if (c < rule.counter.threshold)
                        {
                            *slot = c;
                            continue;
                        }
                    }

                    // Trigger (stateless rules always; counter rules at threshold).
                    if (result.triggered >= triggerCapacity || !outTriggers)
                    {
                        ++result.triggerOverflow;
                        if (slot)
                            *slot = rule.counter.threshold;
                        continue;
                    }

                    outTriggers[result.triggered].instance = instance;
                    outTriggers[result.triggered].ruleIndex = ruleIndex;
                    ++result.triggered;

                    if (registry)
                    {
                        for (unsigned int i = 0; i < rule.actions.Size(); ++i)
                        {
                            RuleActionFn fn = registry->Find(rule.actions[i]);
                            if (fn != nullptr)
                                fn(actionContext);
                        }
                    }

                    if (slot)
                        *slot = rule.counter.holdOnTrigger ? rule.counter.threshold : 0.f;
                }
            }

            return result;
        }

        // -----------------------------------------------------------------------
        // GetRuleCount
        // -----------------------------------------------------------------------
        int RuleSet::GetRuleCount() const
        {
            if (!mImpl) return 0;
            return static_cast<int>(mImpl->rules.size());
        }

        // -----------------------------------------------------------------------
        // GetRuleAt
        // -----------------------------------------------------------------------
        const RuleDef* RuleSet::GetRuleAt(int index) const
        {
            if (!mImpl || index < 0 || index >= static_cast<int>(mImpl->rules.size()))
                return nullptr;
            return &mImpl->rules[static_cast<std::size_t>(index)];
        }

        int RuleSet::FindRuleIndex(Dia::Core::StringCRC id) const
        {
            if (!mImpl || id.Value() == Dia::Core::StringCRC::kZero.Value())
                return -1;
            for (std::size_t i = 0; i < mImpl->rules.size(); ++i)
            {
                if (mImpl->rules[i].id.Value() == id.Value())
                    return static_cast<int>(i);
            }
            return -1;
        }

        const Json::Value& RuleSet::GetRuleExtra(int index) const
        {
            const RuleDef* def = GetRuleAt(index);
            return def ? def->extra : Json::Value::null;
        }

        const Json::Value& RuleSet::DocumentExtra() const
        {
            return mImpl ? mImpl->documentExtra : Json::Value::null;
        }

        const CounterDef* RuleSet::GetCounter(int index) const
        {
            const RuleDef* def = GetRuleAt(index);
            return (def && def->hasCounter) ? &def->counter : nullptr;
        }

        uint32_t RuleSet::StateSize(uint32_t instanceCount) const
        {
            return static_cast<uint32_t>(GetRuleCount()) * instanceCount;
        }

#ifdef DIA_DEBUG
        // -----------------------------------------------------------------------
        // GetLastFireReport
        // -----------------------------------------------------------------------
        int RuleSet::GetLastFireReport(
            Dia::Core::Containers::DynamicArrayC<RuleFireEntry, 16>& outEntries) const
        {
            if (!mImpl) return 0;

            int count = 0;
            for (const RuleFireEntry& entry : mImpl->lastFireReport)
            {
                if (!outEntries.IsFull())
                    outEntries.Add(entry);
                ++count;
            }
            return count;
        }

        // -----------------------------------------------------------------------
        // ExplainRule
        // -----------------------------------------------------------------------
        int RuleSet::ExplainRule(int ruleIndex, Dia::Condition::IConditionContext& context,
                                 Dia::Condition::LeafResult* out, int capacity) const
        {
            const RuleDef* def = GetRuleAt(ruleIndex);
            if (!def) return 0;
            return def->guard.EvaluateLeaves(context, out, capacity);
        }
#endif // DIA_DEBUG

    } // namespace Rules
} // namespace Dia
