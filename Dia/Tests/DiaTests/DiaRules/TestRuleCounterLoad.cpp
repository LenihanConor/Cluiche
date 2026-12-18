#include <gtest/gtest.h>

#include <DiaRules/RuleSet.h>
#include <DiaRules/RuleDef.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

namespace
{
    using Dia::Core::StringCRC;

    Json::Value ParseCounterJson(const char* src)
    {
        Json::Value root;
        Json::Reader reader;
        reader.parse(src, root);
        return root;
    }

    Dia::Rules::RuleSet LoadCounterRuleSet(const char* json)
    {
        Json::Value root = ParseCounterJson(json);
        return Dia::Rules::RuleSet::LoadFromJson(root);
    }

    const char* kGuard = R"("guard": { "op": ">=", "slot": "hero", "field": "health", "value": 50.0 })";
}

// AC1 on_fail
TEST(DiaRules_CounterLoad, OnFail_LoadsIdsInOrder)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[
        {"id":"A","guard":{"op":">=","slot":"hero","field":"health","value":50.0},
         "actions":["X"],"on_fail":["F1","F2","F3"]}]})");
    ASSERT_EQ(rs.GetRuleCount(), 1);
    const Dia::Rules::RuleDef* def = rs.GetRuleAt(0);
    ASSERT_NE(def, nullptr);
    ASSERT_EQ(def->onFail.Size(), 3u);
    EXPECT_EQ(def->onFail[0], StringCRC("F1"));
    EXPECT_EQ(def->onFail[1], StringCRC("F2"));
    EXPECT_EQ(def->onFail[2], StringCRC("F3"));
}

TEST(DiaRules_CounterLoad, OnFail_AbsentIsEmpty)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"id":"A","actions":["X"]}]})");
    ASSERT_EQ(rs.GetRuleCount(), 1);
    EXPECT_EQ(rs.GetRuleAt(0)->onFail.Size(), 0u);
}

TEST(DiaRules_CounterLoad, OnFail_EmptyStringsSkipped)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"id":"A","actions":["X"],"on_fail":["","F1",""]}]})");
    const Dia::Rules::RuleDef* def = rs.GetRuleAt(0);
    ASSERT_EQ(def->onFail.Size(), 1u);
    EXPECT_EQ(def->onFail[0], StringCRC("F1"));
}

TEST(DiaRules_CounterLoad, OnFail_CapacityEight)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"id":"A","actions":["X"],
        "on_fail":["a","b","c","d","e","f","g","h","i","j"]}]})");
    EXPECT_EQ(rs.GetRuleAt(0)->onFail.Size(), 8u);
}

TEST(DiaRules_CounterLoad, OnFailOnlyRule_IsLoaded)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"id":"A","on_fail":["F1"]}]})");
    ASSERT_EQ(rs.GetRuleCount(), 1);
    EXPECT_EQ(rs.GetRuleAt(0)->actions.Size(), 0u);
    EXPECT_EQ(rs.GetRuleAt(0)->onFail.Size(), 1u);
}

// AC2 counter
TEST(DiaRules_CounterLoad, Counter_AllFieldsLoaded)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"id":"A","actions":["X"],
        "counter":{"increment":2.5,"decay":0.25,"threshold":10.0,"on_trigger":"hold"}}]})");
    const Dia::Rules::CounterDef* c = rs.GetCounter(0);
    ASSERT_NE(c, nullptr);
    EXPECT_FLOAT_EQ(c->increment, 2.5f);
    EXPECT_FLOAT_EQ(c->decay, 0.25f);
    EXPECT_FLOAT_EQ(c->threshold, 10.0f);
    EXPECT_TRUE(c->holdOnTrigger);
    EXPECT_TRUE(rs.GetRuleAt(0)->hasCounter);
}

TEST(DiaRules_CounterLoad, Counter_Defaults)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"id":"A","actions":["X"],"counter":{"increment":1.0}}]})");
    const Dia::Rules::CounterDef* c = rs.GetCounter(0);
    ASSERT_NE(c, nullptr);
    EXPECT_FLOAT_EQ(c->increment, 1.0f);
    EXPECT_FLOAT_EQ(c->decay, 0.0f);
    EXPECT_FLOAT_EQ(c->threshold, 1.0f);
    EXPECT_FALSE(c->holdOnTrigger);
}

TEST(DiaRules_CounterLoad, Counter_OnTriggerReset_IsNotHold)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"id":"A","actions":["X"],
        "counter":{"increment":1.0,"on_trigger":"reset"}}]})");
    ASSERT_NE(rs.GetCounter(0), nullptr);
    EXPECT_FALSE(rs.GetCounter(0)->holdOnTrigger);
}

TEST(DiaRules_CounterLoad, Counter_StatelessRuleReturnsNull)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[
        {"id":"A","actions":["X"]},
        {"id":"B","actions":["Y"],"counter":{"increment":1.0}}]})");
    EXPECT_EQ(rs.GetCounter(0), nullptr);
    EXPECT_NE(rs.GetCounter(1), nullptr);
    EXPECT_FALSE(rs.GetRuleAt(0)->hasCounter);
}

TEST(DiaRules_CounterLoad, Counter_OutOfRangeReturnsNull)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"id":"A","actions":["X"]}]})");
    EXPECT_EQ(rs.GetCounter(-1), nullptr);
    EXPECT_EQ(rs.GetCounter(1), nullptr);
}

TEST(DiaRules_CounterLoad, CounterOnlyRule_IsLoaded)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"id":"A","counter":{"increment":1.0}}]})");
    ASSERT_EQ(rs.GetRuleCount(), 1);
    EXPECT_NE(rs.GetCounter(0), nullptr);
    Dia::Core::Containers::DynamicArrayC<const char*, 32> errors;
    EXPECT_TRUE(rs.Validate(errors));
}

TEST(DiaRules_CounterLoad, Counter_InvalidIncrement_NotLoaded)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[
        {"id":"A","actions":["X"],"counter":{"increment":0.0}},
        {"id":"B","actions":["X"],"counter":{"increment":-1.0}},
        {"id":"C","actions":["X"],"counter":{"decay":1.0}}]})");
    ASSERT_EQ(rs.GetRuleCount(), 3);
    EXPECT_EQ(rs.GetCounter(0), nullptr);
    EXPECT_EQ(rs.GetCounter(1), nullptr);
    EXPECT_EQ(rs.GetCounter(2), nullptr);
}

// AC4 extras
TEST(DiaRules_CounterLoad, RuleExtra_PreservesUnknownMembersIncludingNested)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"id":"A","actions":["X"],
        "weight":3,"meta":{"tags":["a","b"],"deep":{"k":1.5}}}]})");
    const Json::Value& extra = rs.GetRuleExtra(0);
    ASSERT_TRUE(extra.isObject());
    EXPECT_EQ(extra["weight"].asInt(), 3);
    Json::Value expectedMeta = ParseCounterJson(R"({"tags":["a","b"],"deep":{"k":1.5}})");
    EXPECT_EQ(extra["meta"], expectedMeta);
    EXPECT_FALSE(extra.isMember("id"));
    EXPECT_FALSE(extra.isMember("actions"));
    EXPECT_FALSE(extra.isMember("guard"));
    EXPECT_FALSE(extra.isMember("on_fail"));
    EXPECT_FALSE(extra.isMember("counter"));
}

TEST(DiaRules_CounterLoad, RuleExtra_KnownMembersExcluded)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"id":"A",
        "guard":{"op":">=","slot":"hero","field":"health","value":50.0},
        "actions":["X"],"on_fail":["F"],"counter":{"increment":1.0},"note":"hi"}]})");
    const Json::Value& extra = rs.GetRuleExtra(0);
    ASSERT_TRUE(extra.isObject());
    EXPECT_EQ(extra.getMemberNames().size(), 1u);
    EXPECT_EQ(extra["note"].asString(), "hi");
}

TEST(DiaRules_CounterLoad, RuleExtra_NoneIsNull)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"id":"A","actions":["X"]}]})");
    EXPECT_TRUE(rs.GetRuleExtra(0).isNull());
}

TEST(DiaRules_CounterLoad, RuleExtra_OutOfRangeIsNull)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"id":"A","actions":["X"],"z":1}]})");
    EXPECT_TRUE(rs.GetRuleExtra(-1).isNull());
    EXPECT_TRUE(rs.GetRuleExtra(5).isNull());
}

TEST(DiaRules_CounterLoad, DocumentExtra_PreservesTopLevelMembersExceptRules)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"version":2,"layout":{"x":[1,2]},"rules":[{"id":"A","actions":["X"]}]})");
    const Json::Value& doc = rs.DocumentExtra();
    ASSERT_TRUE(doc.isObject());
    EXPECT_EQ(doc["version"].asInt(), 2);
    EXPECT_EQ(doc["layout"], ParseCounterJson(R"({"x":[1,2]})"));
    EXPECT_FALSE(doc.isMember("rules"));
}

TEST(DiaRules_CounterLoad, DocumentExtra_NoneIsNull)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"id":"A","actions":["X"]}]})");
    EXPECT_TRUE(rs.DocumentExtra().isNull());
}

// AC5 FindRuleIndex
TEST(DiaRules_CounterLoad, FindRuleIndex_ReturnsDefinitionIndex)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[
        {"actions":["X"]},{"id":"B","actions":["X"]},{"id":"C","actions":["X"]}]})");
    EXPECT_EQ(rs.FindRuleIndex(StringCRC("B")), 1);
    EXPECT_EQ(rs.FindRuleIndex(StringCRC("C")), 2);
}

TEST(DiaRules_CounterLoad, FindRuleIndex_UnknownOrUnnamedIsMinusOne)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"actions":["X"]},{"id":"B","actions":["X"]}]})");
    EXPECT_EQ(rs.FindRuleIndex(StringCRC("Nope")), -1);
    EXPECT_EQ(rs.FindRuleIndex(StringCRC::kZero), -1);
}

// StateSize
TEST(DiaRules_CounterLoad, StateSize_RuleCountTimesInstances)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[{"actions":["X"]},{"actions":["Y"]},{"actions":["Z"]}]})");
    EXPECT_EQ(rs.StateSize(4), 12u);
    EXPECT_EQ(rs.StateSize(0), 0u);
}

// AC6 old overload compatibility
TEST(DiaRules_CounterLoad, OldDocument_SameCountIdsActionsGuards)
{
    Dia::Rules::RuleSet rs = LoadCounterRuleSet(R"({"rules":[
        {"id":"A","guard":{"op":">=","slot":"hero","field":"health","value":50.0},"actions":["P","Q"]},
        {"guard":{"op":"<","slot":"hero","field":"health","value":10.0},"actions":["R"]},
        7]})");
    ASSERT_EQ(rs.GetRuleCount(), 3);
    EXPECT_EQ(rs.GetRuleAt(0)->id, StringCRC("A"));
    ASSERT_EQ(rs.GetRuleAt(0)->actions.Size(), 2u);
    EXPECT_EQ(rs.GetRuleAt(0)->actions[1], StringCRC("Q"));
    EXPECT_EQ(rs.GetRuleAt(1)->id, StringCRC::kZero);
    EXPECT_EQ(rs.GetRuleAt(1)->actions[0], StringCRC("R"));
    EXPECT_EQ(rs.GetRuleAt(2)->actions.Size(), 0u);
    EXPECT_EQ(rs.GetCounter(0), nullptr);
    EXPECT_EQ(rs.GetRuleAt(0)->onFail.Size(), 0u);
    EXPECT_TRUE(rs.GetRuleExtra(0).isNull());
    EXPECT_TRUE(rs.DocumentExtra().isNull());
    (void)kGuard;
}

TEST(DiaRules_CounterLoad, MovedRuleSet_KeepsExtraAndCounters)
{
    Dia::Rules::RuleSet a = LoadCounterRuleSet(R"({"top":1,"rules":[{"id":"A","actions":["X"],"counter":{"increment":1.0},"e":2}]})");
    Dia::Rules::RuleSet b = std::move(a);
    EXPECT_NE(b.GetCounter(0), nullptr);
    EXPECT_EQ(b.GetRuleExtra(0)["e"].asInt(), 2);
    EXPECT_EQ(b.DocumentExtra()["top"].asInt(), 1);
}
