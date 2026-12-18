#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <limits>

#include <DiaRules/RuleSet.h>
#include <DiaRules/RuleBatch.h>
#include <DiaRules/RuleActionRegistry.h>
#include <DiaRules/Testing/RulesTestHelpers.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>
#include "DiaPathfinding/GridSearchAllocCounter.h"   // the test binary single counting operator new

using Dia::Core::StringCRC;
using namespace Dia::Rules;
using Dia::Rules::Testing::MockInstanceContext;

namespace
{
    RuleSet LoadBatchRuleSet(const char* json)
    {
        Json::Value root;
        Json::Reader reader;
        reader.parse(json, root);
        return RuleSet::LoadFromJson(root);
    }

    struct ActionLog
    {
        MockInstanceContext* ctx = nullptr;
        uint32_t fireCount = 0;
        uint32_t failCount = 0;
        uint32_t fireInstances[16] = {};
        uint32_t failInstances[16] = {};
    };

    void OnFire(void* p)
    {
        ActionLog* log = static_cast<ActionLog*>(p);
        if (log->fireCount < 16) log->fireInstances[log->fireCount] = log->ctx->currentInstance;
        ++log->fireCount;
    }

    void OnFail(void* p)
    {
        ActionLog* log = static_cast<ActionLog*>(p);
        if (log->failCount < 16) log->failInstances[log->failCount] = log->ctx->currentInstance;
        ++log->failCount;
    }

    void RegisterActions(RuleActionRegistry& reg)
    {
        reg.Register(StringCRC("Fire"), &OnFire);
        reg.Register(StringCRC("Fail"), &OnFail);
    }

    const StringCRC kSlot("s");
    const StringCRC kV("v");
    const StringCRC kW("w");

    const char* kResetRule = R"({"rules":[{"id":"R","guard":{"slot":"s","field":"v","op":">","value":5},
        "actions":["Fire"],"on_fail":["Fail"],
        "counter":{"increment":1.0,"decay":0.5,"threshold":3.0,"on_trigger":"reset"}}]})";
    const char* kHoldRule = R"({"rules":[{"id":"R","guard":{"slot":"s","field":"v","op":">","value":5},
        "actions":["Fire"],
        "counter":{"increment":1.0,"decay":0.5,"threshold":3.0,"on_trigger":"hold"}}]})";
}

// AC11
TEST(DiaRules_Batch, PassBelowThreshold_CounterRisesByIncrement_NoTrigger)
{
    RuleSet rs = LoadBatchRuleSet(kResetRule);
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    float counters[1] = { 0.f };
    BatchState state{ counters, 1 };
    BatchOptions opts;
    RuleTrigger triggers[4];

    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 4, nullptr, nullptr);
    EXPECT_FLOAT_EQ(counters[0], 1.f);
    EXPECT_EQ(r.triggered, 0u);

    r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 4, nullptr, nullptr);
    EXPECT_FLOAT_EQ(counters[0], 2.f);
    EXPECT_EQ(r.triggered, 0u);
}

// AC12
TEST(DiaRules_Batch, ReachingThreshold_Reset_TriggersOnceAndStoresZero)
{
    RuleSet rs = LoadBatchRuleSet(kResetRule);
    RuleActionRegistry reg;
    RegisterActions(reg);
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    ActionLog log;
    log.ctx = &ctx;
    float counters[1] = { 2.f };
    BatchState state{ counters, 1 };
    BatchOptions opts;
    RuleTrigger triggers[4];

    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 4, &reg, &log);
    EXPECT_EQ(r.triggered, 1u);
    EXPECT_EQ(triggers[0].instance, 0u);
    EXPECT_EQ(triggers[0].ruleIndex, 0u);
    EXPECT_FLOAT_EQ(counters[0], 0.f);
    EXPECT_EQ(log.fireCount, 1u);
}

TEST(DiaRules_Batch, ReachingThreshold_Hold_StoresThresholdAndTriggersAgainNextPass)
{
    RuleSet rs = LoadBatchRuleSet(kHoldRule);
    RuleActionRegistry reg;
    RegisterActions(reg);
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    ActionLog log;
    log.ctx = &ctx;
    float counters[1] = { 2.f };
    BatchState state{ counters, 1 };
    BatchOptions opts;
    RuleTrigger triggers[4];

    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 4, &reg, &log);
    EXPECT_EQ(r.triggered, 1u);
    EXPECT_FLOAT_EQ(counters[0], 3.f);

    r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 4, &reg, &log);
    EXPECT_EQ(r.triggered, 1u);
    EXPECT_FLOAT_EQ(counters[0], 3.f);
    EXPECT_EQ(log.fireCount, 2u);
}

// AC13
TEST(DiaRules_Batch, Fail_DecaysCounterNeverBelowZero_FiresOnFail)
{
    RuleSet rs = LoadBatchRuleSet(kResetRule);
    RuleActionRegistry reg;
    RegisterActions(reg);
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 0.f);
    ActionLog log;
    log.ctx = &ctx;
    float counters[1] = { 1.f };
    BatchState state{ counters, 1 };
    BatchOptions opts;
    RuleTrigger triggers[4];

    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 4, &reg, &log);
    EXPECT_FLOAT_EQ(counters[0], 0.5f);
    EXPECT_EQ(r.triggered, 0u);

    rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 4, &reg, &log);
    EXPECT_FLOAT_EQ(counters[0], 0.f);

    rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 4, &reg, &log);
    EXPECT_FLOAT_EQ(counters[0], 0.f);

    EXPECT_EQ(log.failCount, 3u);
    EXPECT_EQ(log.fireCount, 0u);
}

TEST(DiaRules_Batch, Fail_WithoutRegistry_StillDecays)
{
    RuleSet rs = LoadBatchRuleSet(kResetRule);
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 0.f);
    float counters[1] = { 2.f };
    BatchState state{ counters, 1 };
    BatchOptions opts;
    RuleTrigger triggers[1];

    rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
    EXPECT_FLOAT_EQ(counters[0], 1.5f);
}

// AC14
TEST(DiaRules_Batch, StatelessRule_TriggersEveryPass_StateNeverWritten)
{
    RuleSet rs = LoadBatchRuleSet(R"({"rules":[{"id":"S","guard":{"slot":"s","field":"v","op":">","value":5},
        "actions":["Fire"]}]})");
    RuleActionRegistry reg;
    RegisterActions(reg);
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    ctx.SetFloat(kSlot, kV, 1, 10.f);
    ActionLog log;
    log.ctx = &ctx;
    float counters[2] = { 777.f, 777.f };
    float before[2] = { 777.f, 777.f };
    BatchState state{ counters, 2 };
    BatchOptions opts;
    RuleTrigger triggers[8];

    BatchResult r1 = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 8, &reg, &log);
    BatchResult r2 = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 8, &reg, &log);

    EXPECT_EQ(r1.triggered, 2u);
    EXPECT_EQ(r2.triggered, 2u);
    EXPECT_EQ(log.fireCount, 4u);
    EXPECT_EQ(std::memcmp(counters, before, sizeof(counters)), 0);
}

// AC22
TEST(DiaRules_Batch, BatchResult_MatchesHandTally_AndCursorSeesEachInstance)
{
    // Rule 0: counter (inc 1, thresh 2, reset) guard v > 5. Rule 1: stateless guard w > 0.
    RuleSet rs = LoadBatchRuleSet(R"({"rules":[
        {"id":"C","guard":{"slot":"s","field":"v","op":">","value":5},"actions":["Fire"],
         "on_fail":["Fail"],"counter":{"increment":1.0,"decay":1.0,"threshold":2.0}},
        {"id":"S","guard":{"slot":"s","field":"w","op":">","value":0},"actions":["Fire"]}]})");
    RuleActionRegistry reg;
    RegisterActions(reg);
    MockInstanceContext ctx;
    const float v[3] = { 10.f, 0.f, 10.f };
    const float w[3] = { 1.f, 1.f, 0.f };
    for (uint32_t i = 0; i < 3; ++i)
    {
        ctx.SetFloat(kSlot, kV, i, v[i]);
        ctx.SetFloat(kSlot, kW, i, w[i]);
    }
    ActionLog log;
    log.ctx = &ctx;
    float counters[6] = { 0.f, 0.f, 0.f, 777.f, 777.f, 777.f };
    BatchState state{ counters, 3 };
    BatchOptions opts;
    RuleTrigger triggers[8];

    // Pass 1: i0 r0 pass c=1, r1 pass trig; i1 r0 fail c=0, r1 pass trig; i2 r0 pass c=1, r1 fail.
    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 8, &reg, &log);
    EXPECT_EQ(r.evaluated, 6u);
    EXPECT_EQ(r.passed, 4u);
    EXPECT_EQ(r.failed, 2u);
    EXPECT_EQ(r.triggered, 2u);
    EXPECT_EQ(r.triggerOverflow, 0u);
    EXPECT_FLOAT_EQ(counters[0], 1.f);
    EXPECT_FLOAT_EQ(counters[1], 0.f);
    EXPECT_FLOAT_EQ(counters[2], 1.f);
    EXPECT_EQ(triggers[0].instance, 0u); EXPECT_EQ(triggers[0].ruleIndex, 1u);
    EXPECT_EQ(triggers[1].instance, 1u); EXPECT_EQ(triggers[1].ruleIndex, 1u);

    // Guards ran instance-major: 0,0,1,1,2,2
    ASSERT_EQ(ctx.seenCount, 6u);
    const uint32_t expectedSeen[6] = { 0, 0, 1, 1, 2, 2 };
    for (uint32_t i = 0; i < 6; ++i)
        EXPECT_EQ(ctx.seenInstances[i], expectedSeen[i]);

    // Pass 2: i0 r0 pass c=2 trig, r1 trig; i1 r0 fail, r1 trig; i2 r0 pass c=2 trig, r1 fail.
    r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 8, &reg, &log);
    EXPECT_EQ(r.evaluated, 6u);
    EXPECT_EQ(r.passed, 4u);
    EXPECT_EQ(r.failed, 2u);
    EXPECT_EQ(r.triggered, 4u);
    const uint32_t expInst[4] = { 0, 0, 1, 2 };
    const uint32_t expRule[4] = { 0, 1, 1, 0 };
    for (uint32_t i = 0; i < 4; ++i)
    {
        EXPECT_EQ(triggers[i].instance, expInst[i]);
        EXPECT_EQ(triggers[i].ruleIndex, expRule[i]);
    }
    EXPECT_FLOAT_EQ(counters[0], 0.f);
    EXPECT_FLOAT_EQ(counters[1], 0.f);
    EXPECT_FLOAT_EQ(counters[2], 0.f);
    EXPECT_FLOAT_EQ(counters[3], 777.f);
    EXPECT_FLOAT_EQ(counters[4], 777.f);
    EXPECT_FLOAT_EQ(counters[5], 777.f);

    // Actions saw the right instances: pass1 Fire at 0,1; pass2 Fire at 0,0,1,2.
    EXPECT_EQ(log.fireCount, 6u);
    const uint32_t expFire[6] = { 0, 1, 0, 0, 1, 2 };
    for (uint32_t i = 0; i < 6; ++i)
        EXPECT_EQ(log.fireInstances[i], expFire[i]);
    // on_fail of rule 0 fired for instance 1 in both passes.
    EXPECT_EQ(log.failCount, 2u);
    EXPECT_EQ(log.failInstances[0], 1u);
    EXPECT_EQ(log.failInstances[1], 1u);
}

namespace
{
    // Counter rule that never reaches its threshold in these tests: guard v > 5, inc 1, decay 0.5, thresh 100.
    const char* kBigCounterRule = R"({"rules":[{"id":"R","guard":{"slot":"s","field":"v","op":">","value":5},
        "actions":["Fire"],"on_fail":["Fail"],
        "counter":{"increment":1.0,"decay":0.5,"threshold":100.0}}]})";
    // Two such counter rules, guards v > 5 (rule 0) and w > 5 (rule 1).
    const char* kTwoBigCounterRules = R"({"rules":[
        {"id":"A","guard":{"slot":"s","field":"v","op":">","value":5},"actions":["Fire"],"on_fail":["Fail"],
         "counter":{"increment":1.0,"decay":0.5,"threshold":100.0}},
        {"id":"B","guard":{"slot":"s","field":"w","op":">","value":5},"actions":["Fire"],"on_fail":["Fail"],
         "counter":{"increment":1.0,"decay":0.5,"threshold":100.0}}]})";
}

// AC15
TEST(DiaRules_Batch, IncrementScale_MultipliesIncrement)
{
    RuleSet rs = LoadBatchRuleSet(kBigCounterRule);
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    float counters[1] = { 0.f };
    BatchState state{ counters, 1 };
    BatchOptions opts;
    opts.incrementScale = 2.5f;
    RuleTrigger triggers[1];

    rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
    EXPECT_FLOAT_EQ(counters[0], 2.5f);
}

TEST(DiaRules_Batch, InstanceIncrementScale_NullRuleMask_AppliesToAllRules)
{
    RuleSet rs = LoadBatchRuleSet(kTwoBigCounterRules);
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f); ctx.SetFloat(kSlot, kV, 1, 10.f);
    ctx.SetFloat(kSlot, kW, 0, 10.f); ctx.SetFloat(kSlot, kW, 1, 10.f);
    // layout [rule * 2 + instance]
    float counters[4] = { 0.f, 0.f, 0.f, 0.f };
    BatchState state{ counters, 2 };
    const float instScale[2] = { 2.f, 3.f };
    BatchOptions opts;
    opts.incrementScale = 2.f;
    opts.instanceIncrementScale = instScale;
    opts.instanceScaleRuleMask = nullptr;
    RuleTrigger triggers[1];

    rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
    EXPECT_FLOAT_EQ(counters[0], 4.f);  // rule 0, inst 0: 1 * 2 * 2
    EXPECT_FLOAT_EQ(counters[1], 6.f);  // rule 0, inst 1: 1 * 2 * 3
    EXPECT_FLOAT_EQ(counters[2], 4.f);  // rule 1, inst 0
    EXPECT_FLOAT_EQ(counters[3], 6.f);  // rule 1, inst 1
}

TEST(DiaRules_Batch, InstanceIncrementScale_RuleMask_AppliesOnlyToSelectedRules)
{
    RuleSet rs = LoadBatchRuleSet(kTwoBigCounterRules);
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    ctx.SetFloat(kSlot, kW, 0, 10.f);
    float counters[2] = { 0.f, 0.f };   // [rule 0, rule 1], one instance
    BatchState state{ counters, 1 };
    const float instScale[1] = { 3.f };
    const uint8_t scaleMask[2] = { 1, 0 };
    BatchOptions opts;
    opts.incrementScale = 2.f;
    opts.instanceIncrementScale = instScale;
    opts.instanceScaleRuleMask = scaleMask;
    RuleTrigger triggers[1];

    rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
    EXPECT_FLOAT_EQ(counters[0], 6.f);  // 1 * 2 * 3
    EXPECT_FLOAT_EQ(counters[1], 2.f);  // 1 * 2 (not selected)
}

TEST(DiaRules_Batch, ZeroScale_LeavesCounterUnchangedOnPass)
{
    RuleSet rs = LoadBatchRuleSet(kBigCounterRule);
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    ctx.SetFloat(kSlot, kV, 1, 10.f);
    float counters[2] = { 1.5f, 1.5f };
    BatchState state{ counters, 2 };
    const float instScale[2] = { 0.f, 1.f };
    BatchOptions opts;
    opts.instanceIncrementScale = instScale;
    RuleTrigger triggers[1];

    rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
    EXPECT_FLOAT_EQ(counters[0], 1.5f);  // instance scale 0
    EXPECT_FLOAT_EQ(counters[1], 2.5f);  // instance scale 1

    opts.instanceIncrementScale = nullptr;
    opts.incrementScale = 0.f;
    rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
    EXPECT_FLOAT_EQ(counters[0], 1.5f);
    EXPECT_FLOAT_EQ(counters[1], 2.5f);
}

// AC16
TEST(DiaRules_Batch, RuleMaskZero_SkipsRuleEntirely)
{
    RuleSet rs = LoadBatchRuleSet(kTwoBigCounterRules);
    RuleActionRegistry reg;
    RegisterActions(reg);
    MockInstanceContext ctx;   // all guards fail (fields default 0)
    ActionLog log;
    log.ctx = &ctx;
    float counters[4] = { 7.f, 7.f, 7.f, 7.f };   // [rule * 2 + instance]
    BatchState state{ counters, 2 };
    const uint8_t ruleMask[2] = { 0, 1 };
    BatchOptions opts;
    opts.ruleMask = ruleMask;
    RuleTrigger triggers[1];

    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, &reg, &log);
    EXPECT_EQ(r.evaluated, 2u);
    EXPECT_EQ(r.failed, 2u);
    EXPECT_EQ(ctx.seenCount, 2u);          // rule 0's guard never read
    EXPECT_EQ(log.failCount, 2u);          // only rule 1's on_fail ran
    EXPECT_FLOAT_EQ(counters[0], 7.f);
    EXPECT_FLOAT_EQ(counters[1], 7.f);
    EXPECT_FLOAT_EQ(counters[2], 6.5f);
    EXPECT_FLOAT_EQ(counters[3], 6.5f);
}

TEST(DiaRules_Batch, InstanceMaskZero_SkipsInstance)
{
    RuleSet rs = LoadBatchRuleSet(kBigCounterRule);
    MockInstanceContext ctx;
    for (uint32_t i = 0; i < 3; ++i) ctx.SetFloat(kSlot, kV, i, 10.f);
    float counters[3] = { 0.f, 0.f, 0.f };
    BatchState state{ counters, 3 };
    const uint8_t instMask[3] = { 1, 0, 1 };
    BatchOptions opts;
    opts.instanceMask = instMask;
    RuleTrigger triggers[1];

    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
    EXPECT_EQ(r.evaluated, 2u);
    EXPECT_FLOAT_EQ(counters[0], 1.f);
    EXPECT_FLOAT_EQ(counters[1], 0.f);
    EXPECT_FLOAT_EQ(counters[2], 1.f);
    ASSERT_EQ(ctx.seenCount, 2u);
    EXPECT_EQ(ctx.seenInstances[0], 0u);
    EXPECT_EQ(ctx.seenInstances[1], 2u);
}

TEST(DiaRules_Batch, FirstAndEndInstance_LimitRange_OutsideBytesIdentical)
{
    RuleSet rs = LoadBatchRuleSet(kBigCounterRule);
    MockInstanceContext ctx;
    for (uint32_t i = 0; i < 4; ++i) ctx.SetFloat(kSlot, kV, i, 10.f);
    float counters[4] = { 9.f, 9.f, 9.f, 9.f };
    BatchState state{ counters, 4 };
    BatchOptions opts;
    opts.firstInstance = 1;
    opts.endInstance = 3;
    RuleTrigger triggers[1];

    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
    EXPECT_EQ(r.evaluated, 2u);
    const float nine = 9.f;
    EXPECT_EQ(std::memcmp(&counters[0], &nine, sizeof(float)), 0);
    EXPECT_EQ(std::memcmp(&counters[3], &nine, sizeof(float)), 0);
    EXPECT_FLOAT_EQ(counters[1], 10.f);
    EXPECT_FLOAT_EQ(counters[2], 10.f);
}

TEST(DiaRules_Batch, EndInstanceZeroMeansAll_AndBeyondCountClamps)
{
    RuleSet rs = LoadBatchRuleSet(kBigCounterRule);
    MockInstanceContext ctx;
    for (uint32_t i = 0; i < 4; ++i) ctx.SetFloat(kSlot, kV, i, 10.f);
    float counters[4] = { 0.f, 0.f, 0.f, 0.f };
    BatchState state{ counters, 4 };
    BatchOptions opts;
    RuleTrigger triggers[1];

    opts.endInstance = 0;
    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
    EXPECT_EQ(r.evaluated, 4u);

    opts.endInstance = 99;
    r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
    EXPECT_EQ(r.evaluated, 4u);
    for (uint32_t i = 0; i < 4; ++i)
        EXPECT_FLOAT_EQ(counters[i], 2.f);
}

// AC17
TEST(DiaRules_Batch, TriggersAndCallbacks_InInstanceThenRuleOrder_CursorOnRightInstance)
{
    RuleSet rs = LoadBatchRuleSet(R"({"rules":[
        {"id":"A","guard":{"slot":"s","field":"v","op":">","value":5},"actions":["Fire"]},
        {"id":"B","guard":{"slot":"s","field":"w","op":">","value":5},"actions":["Fire"]}]})");
    RuleActionRegistry reg;
    RegisterActions(reg);
    MockInstanceContext ctx;
    for (uint32_t i = 0; i < 3; ++i) ctx.SetFloat(kSlot, kV, i, 10.f);
    ctx.SetFloat(kSlot, kW, 0, 10.f);
    ctx.SetFloat(kSlot, kW, 1, 0.f);
    ctx.SetFloat(kSlot, kW, 2, 10.f);
    ActionLog log;
    log.ctx = &ctx;
    float counters[6] = {};
    BatchState state{ counters, 3 };
    BatchOptions opts;
    RuleTrigger triggers[8];

    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 8, &reg, &log);
    ASSERT_EQ(r.triggered, 5u);
    const uint32_t expInst[5] = { 0, 0, 1, 2, 2 };
    const uint32_t expRule[5] = { 0, 1, 0, 0, 1 };
    for (uint32_t i = 0; i < 5; ++i)
    {
        EXPECT_EQ(triggers[i].instance, expInst[i]);
        EXPECT_EQ(triggers[i].ruleIndex, expRule[i]);
    }
    ASSERT_EQ(ctx.seenCount, 6u);
    const uint32_t expSeen[6] = { 0, 0, 1, 1, 2, 2 };
    for (uint32_t i = 0; i < 6; ++i)
        EXPECT_EQ(ctx.seenInstances[i], expSeen[i]);
    ASSERT_EQ(log.fireCount, 5u);
    for (uint32_t i = 0; i < 5; ++i)
        EXPECT_EQ(log.fireInstances[i], expInst[i]);
}

// AC21
TEST(DiaRules_Batch, NullRegistry_IsSafe_TriggersStillReported)
{
    RuleSet rs = LoadBatchRuleSet(R"({"rules":[{"id":"S","guard":{"slot":"s","field":"v","op":">","value":5},
        "actions":["Fire"],"on_fail":["Fail"]}]})");
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    ctx.SetFloat(kSlot, kV, 1, 0.f);
    ctx.SetFloat(kSlot, kV, 2, 10.f);
    float counters[1] = {};
    BatchState state{ counters, 3 };
    BatchOptions opts;
    RuleTrigger triggers[4];

    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 4, nullptr, nullptr);
    EXPECT_EQ(r.triggered, 2u);
    EXPECT_EQ(r.failed, 1u);
    EXPECT_EQ(triggers[0].instance, 0u);
    EXPECT_EQ(triggers[1].instance, 2u);
}

TEST(DiaRules_Batch, UnregisteredActionId_IsSafe_TriggersStillReported)
{
    RuleSet rs = LoadBatchRuleSet(R"({"rules":[{"id":"S","guard":{"slot":"s","field":"v","op":">","value":5},
        "actions":["Unknown"],"on_fail":["AlsoUnknown"]}]})");
    RuleActionRegistry reg;   // nothing registered
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    ctx.SetFloat(kSlot, kV, 1, 0.f);
    float counters[1] = {};
    BatchState state{ counters, 2 };
    BatchOptions opts;
    RuleTrigger triggers[4];

    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 4, &reg, nullptr);
    EXPECT_EQ(r.triggered, 1u);
    EXPECT_EQ(r.failed, 1u);
    EXPECT_EQ(triggers[0].instance, 0u);
    EXPECT_EQ(triggers[0].ruleIndex, 0u);
}

// AC18
namespace
{
    // Two counter rules (inc 1, decay 0.5, thresh 2, reset); guards v > 5 (rule 0), w > 5 (rule 1).
    const char* kTwoSmallCounterRules = R"({"rules":[
        {"id":"A","guard":{"slot":"s","field":"v","op":">","value":5},"actions":["Fire"],"on_fail":["Fail"],
         "counter":{"increment":1.0,"decay":0.5,"threshold":2.0}},
        {"id":"B","guard":{"slot":"s","field":"w","op":">","value":5},"actions":["Fire"],"on_fail":["Fail"],
         "counter":{"increment":1.0,"decay":0.5,"threshold":2.0}}]})";

    void FillMixedContext(MockInstanceContext& ctx)
    {
        const float v[3] = { 10.f, 0.f, 10.f };
        const float w[3] = { 10.f, 10.f, 0.f };
        for (uint32_t i = 0; i < 3; ++i)
        {
            ctx.SetFloat(kSlot, kV, i, v[i]);
            ctx.SetFloat(kSlot, kW, i, w[i]);
        }
    }
}

TEST(DiaRules_Batch, Determinism_TwoRunsFromEqualInputs_ByteIdentical)
{
    RuleSet rs = LoadBatchRuleSet(kTwoSmallCounterRules);
    MockInstanceContext ctxA, ctxB;
    FillMixedContext(ctxA);
    FillMixedContext(ctxB);
    float cA[6] = { 1.f, 0.f, 1.f, 1.f, 1.5f, 0.f };
    float cB[6] = { 1.f, 0.f, 1.f, 1.f, 1.5f, 0.f };
    BatchState sA{ cA, 3 }, sB{ cB, 3 };
    BatchOptions opts;
    RuleTrigger tA[8], tB[8];

    BatchResult rA = rs.EvaluateBatch(ctxA, ctxA, sA, opts, tA, 8, nullptr, nullptr);
    BatchResult rB = rs.EvaluateBatch(ctxB, ctxB, sB, opts, tB, 8, nullptr, nullptr);

    // Hand tally: r0 i0 c1->2 trig(0), i1 fail 0, i2 c1->2 trig(0); r1 i0 c1->2 trig, i1 c1.5->2.5 trig, i2 fail 0.
    // Instance-major: (0,0) (0,1) (1,1) (2,0).
    ASSERT_EQ(rA.triggered, 4u);
    EXPECT_EQ(rB.triggered, 4u);
    const uint32_t expInst[4] = { 0, 0, 1, 2 };
    const uint32_t expRule[4] = { 0, 1, 1, 0 };
    for (uint32_t i = 0; i < 4; ++i)
    {
        EXPECT_EQ(tA[i].instance, expInst[i]);
        EXPECT_EQ(tA[i].ruleIndex, expRule[i]);
        EXPECT_EQ(tB[i].instance, tA[i].instance);
        EXPECT_EQ(tB[i].ruleIndex, tA[i].ruleIndex);
    }
    EXPECT_EQ(std::memcmp(cA, cB, sizeof(cA)), 0);
    const float expected[6] = { 0.f, 0.f, 0.f, 0.f, 0.f, 0.f };
    EXPECT_EQ(std::memcmp(cA, expected, sizeof(cA)), 0);
}

TEST(DiaRules_Batch, Determinism_DisjointRuleMasks_EqualUnion)
{
    RuleSet rs = LoadBatchRuleSet(kTwoSmallCounterRules);
    MockInstanceContext ctxU, ctxS;
    FillMixedContext(ctxU);
    FillMixedContext(ctxS);
    float cU[6] = { 1.f, 0.f, 1.f, 1.f, 1.5f, 0.f };
    float cS[6] = { 1.f, 0.f, 1.f, 1.f, 1.5f, 0.f };
    BatchState sU{ cU, 3 }, sS{ cS, 3 };
    const uint8_t mask0[2] = { 1, 0 };
    const uint8_t mask1[2] = { 0, 1 };
    const uint8_t maskAll[2] = { 1, 1 };
    RuleTrigger tU[8], t0[8], t1[8];

    BatchOptions all;
    all.ruleMask = maskAll;
    BatchResult rU = rs.EvaluateBatch(ctxU, ctxU, sU, all, tU, 8, nullptr, nullptr);

    BatchOptions o0; o0.ruleMask = mask0;
    BatchOptions o1; o1.ruleMask = mask1;
    BatchResult r0 = rs.EvaluateBatch(ctxS, ctxS, sS, o0, t0, 8, nullptr, nullptr);
    BatchResult r1 = rs.EvaluateBatch(ctxS, ctxS, sS, o1, t1, 8, nullptr, nullptr);

    EXPECT_EQ(std::memcmp(cU, cS, sizeof(cU)), 0);
    EXPECT_EQ(r0.triggered, 2u);   // rule 0 at instances 0 and 2
    EXPECT_EQ(r1.triggered, 2u);   // rule 1 at instances 0 and 1
    EXPECT_EQ(rU.triggered, r0.triggered + r1.triggered);
    EXPECT_EQ(rU.evaluated, r0.evaluated + r1.evaluated);
    EXPECT_EQ(rU.passed, r0.passed + r1.passed);
    EXPECT_EQ(rU.failed, r0.failed + r1.failed);
}

// AC19
TEST(DiaRules_Batch, NonFiniteOrNegativeCounter_ReadAsZero_PassBelowThreshold)
{
    RuleSet rs = LoadBatchRuleSet(kBigCounterRule);
    MockInstanceContext ctx;
    for (uint32_t i = 0; i < 4; ++i) ctx.SetFloat(kSlot, kV, i, 10.f);
    const float inf = std::numeric_limits<float>::infinity();
    float counters[4] = { std::numeric_limits<float>::quiet_NaN(), inf, -5.f, -inf };
    BatchState state{ counters, 4 };
    BatchOptions opts;
    RuleTrigger triggers[1];

    rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
    for (uint32_t i = 0; i < 4; ++i)
        EXPECT_FLOAT_EQ(counters[i], 1.f);   // 0 + increment 1
}

TEST(DiaRules_Batch, NonFiniteOrNegativeCounter_ReadAsZero_PassTriggering)
{
    // thresh 1, hold: 0 + 1 >= 1 triggers, stored value is the threshold 1 (finite, >= 0).
    RuleSet rs = LoadBatchRuleSet(R"({"rules":[{"id":"R","guard":{"slot":"s","field":"v","op":">","value":5},
        "actions":["Fire"],"counter":{"increment":1.0,"decay":0.5,"threshold":1.0,"on_trigger":"hold"}}]})");
    MockInstanceContext ctx;
    for (uint32_t i = 0; i < 3; ++i) ctx.SetFloat(kSlot, kV, i, 10.f);
    float counters[3] = { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -5.f };
    BatchState state{ counters, 3 };
    BatchOptions opts;
    RuleTrigger triggers[4];

    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 4, nullptr, nullptr);
    EXPECT_EQ(r.triggered, 3u);
    for (uint32_t i = 0; i < 3; ++i)
    {
        EXPECT_TRUE(std::isfinite(counters[i]));
        EXPECT_FLOAT_EQ(counters[i], 1.f);
    }
}

TEST(DiaRules_Batch, NonFiniteOrNegativeCounter_ReadAsZero_FailPath)
{
    RuleSet rs = LoadBatchRuleSet(kBigCounterRule);
    MockInstanceContext ctx;   // guards fail
    float counters[3] = { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -5.f };
    BatchState state{ counters, 3 };
    BatchOptions opts;
    RuleTrigger triggers[1];

    rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
    for (uint32_t i = 0; i < 3; ++i)
    {
        EXPECT_TRUE(std::isfinite(counters[i]));
        EXPECT_GE(counters[i], 0.f);
        EXPECT_FLOAT_EQ(counters[i], 0.f);   // 0 - decay clamps to 0
    }
}

// AC20
TEST(DiaRules_Batch, TriggerOverflow_HeldAtThreshold_NoActions_TriggerFirstNextCall_CanaryIntact)
{
    RuleSet rs = LoadBatchRuleSet(kResetRule);   // inc 1, thresh 3, reset
    RuleActionRegistry reg;
    RegisterActions(reg);
    MockInstanceContext ctx;
    for (uint32_t i = 0; i < 3; ++i) ctx.SetFloat(kSlot, kV, i, 10.f);
    ActionLog log;
    log.ctx = &ctx;
    float counters[3] = { 2.f, 2.f, 2.f };
    BatchState state{ counters, 3 };
    BatchOptions opts;

    const uint32_t capacity = 1;
    const uint32_t band = 4;
    RuleTrigger buf[capacity + band];
    for (uint32_t i = 0; i < capacity + band; ++i) { buf[i].instance = 0xDEADBEEFu; buf[i].ruleIndex = 0xCAFEBABEu; }

    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, buf, capacity, &reg, &log);
    EXPECT_EQ(r.triggered, 1u);
    EXPECT_EQ(r.triggerOverflow, 2u);
    EXPECT_EQ(buf[0].instance, 0u);
    EXPECT_EQ(log.fireCount, 1u);                // overflowed pairs fire no actions
    EXPECT_FLOAT_EQ(counters[0], 0.f);           // reset after real trigger
    EXPECT_FLOAT_EQ(counters[1], 3.f);           // held at threshold
    EXPECT_FLOAT_EQ(counters[2], 3.f);
    for (uint32_t i = capacity; i < capacity + band; ++i)
    {
        EXPECT_EQ(buf[i].instance, 0xDEADBEEFu);
        EXPECT_EQ(buf[i].ruleIndex, 0xCAFEBABEu);
    }

    // Next call: instance 0 is at 0 so 0+1 < 3 (no trigger); the held pairs trigger first: 3+1 >= 3.
    r = rs.EvaluateBatch(ctx, ctx, state, opts, buf, 4, &reg, &log);
    EXPECT_EQ(r.triggered, 2u);
    EXPECT_EQ(r.triggerOverflow, 0u);
    EXPECT_EQ(buf[0].instance, 1u);
    EXPECT_EQ(buf[1].instance, 2u);
    EXPECT_EQ(log.fireCount, 3u);
    EXPECT_FLOAT_EQ(counters[0], 1.f);
    EXPECT_FLOAT_EQ(counters[1], 0.f);
    EXPECT_FLOAT_EQ(counters[2], 0.f);
}

TEST(DiaRules_Batch, TriggerOverflow_CapacityZero_AndNullBuffer)
{
    RuleSet rs = LoadBatchRuleSet(kResetRule);
    RuleActionRegistry reg;
    RegisterActions(reg);
    MockInstanceContext ctx;
    for (uint32_t i = 0; i < 2; ++i) ctx.SetFloat(kSlot, kV, i, 10.f);
    ActionLog log;
    log.ctx = &ctx;
    float counters[2] = { 2.f, 2.f };
    BatchState state{ counters, 2 };
    BatchOptions opts;

    RuleTrigger buf[2];
    buf[0].instance = 0xDEADBEEFu; buf[0].ruleIndex = 0xCAFEBABEu;
    buf[1] = buf[0];
    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, buf, 0, &reg, &log);
    EXPECT_EQ(r.triggered, 0u);
    EXPECT_EQ(r.triggerOverflow, 2u);
    EXPECT_EQ(buf[0].instance, 0xDEADBEEFu);
    EXPECT_EQ(buf[1].instance, 0xDEADBEEFu);
    EXPECT_FLOAT_EQ(counters[0], 3.f);
    EXPECT_FLOAT_EQ(counters[1], 3.f);

    // null buffer with a nonzero capacity: still no write, still overflow. Counters held at 3 -> 3+1 triggers again.
    r = rs.EvaluateBatch(ctx, ctx, state, opts, nullptr, 4, &reg, &log);
    EXPECT_EQ(r.triggered, 0u);
    EXPECT_EQ(r.triggerOverflow, 2u);
    EXPECT_EQ(log.fireCount, 0u);
    EXPECT_FLOAT_EQ(counters[0], 3.f);
    EXPECT_FLOAT_EQ(counters[1], 3.f);
}

// AC23
TEST(DiaRules_Batch, EvaluateBatch_MakesNoHeapAllocation)
{
    RuleSet rs = LoadBatchRuleSet(kTwoSmallCounterRules);
    RuleActionRegistry reg;
    RegisterActions(reg);
    MockInstanceContext ctx;
    FillMixedContext(ctx);
    ActionLog log;
    log.ctx = &ctx;
    float counters[6] = { 1.f, 0.f, 1.f, 1.f, 1.5f, 0.f };
    BatchState state{ counters, 3 };
    BatchOptions opts;
    RuleTrigger triggers[8];
    BatchResult r;

    uint64_t allocations = 0;
    {
        GridSearchTest::AllocCounter counter;
        r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 8, &reg, &log);
        allocations = counter.Count();
    }
    EXPECT_EQ(r.triggered, 4u);   // the measured call did real work (triggers + on_fail actions)
    EXPECT_EQ(log.failCount, 2u);
    EXPECT_EQ(allocations, 0u);
}

#ifdef DIA_DEBUG

namespace
{
    // Rule A: v > 5 AND w < 10 (2 leaves). Rule B: w >= 1 (1 leaf).
    const char* kExplainRules = R"({"rules":[
        {"id":"A","guard":{"op":"and","conditions":[
            {"slot":"s","field":"v","op":">","value":5},
            {"slot":"s","field":"w","op":"<","value":10}]},"actions":["Fire"]},
        {"id":"B","guard":{"slot":"s","field":"w","op":">=","value":1},"actions":["Fire"]}]})";
}

// AC26
TEST(DiaRules_Explain, TwoLeafGuard_ReturnsBothLeavesInOrderWithContextValues)
{
    RuleSet rs = LoadBatchRuleSet(kExplainRules);
    ASSERT_EQ(2, rs.GetRuleCount());
    MockInstanceContext ctx;
    ctx.SetConstant(kSlot, kV, 7.f);
    ctx.SetConstant(kSlot, kW, 20.f);
    Dia::Condition::LeafResult out[4];
    ASSERT_EQ(2, rs.ExplainRule(0, ctx, out, 4));
    EXPECT_EQ(kV, out[0].field);
    EXPECT_FLOAT_EQ(7.f, out[0].lhs);
    EXPECT_FLOAT_EQ(5.f, out[0].rhs);
    EXPECT_TRUE(out[0].result);
    EXPECT_EQ(kW, out[1].field);
    EXPECT_FLOAT_EQ(20.f, out[1].lhs);
    EXPECT_FLOAT_EQ(10.f, out[1].rhs);
    EXPECT_FALSE(out[1].result);
}

TEST(DiaRules_Explain, SecondRuleIndex_ReturnsItsOwnLeaves)
{
    RuleSet rs = LoadBatchRuleSet(kExplainRules);
    MockInstanceContext ctx;
    ctx.SetConstant(kSlot, kV, 7.f);
    ctx.SetConstant(kSlot, kW, 3.f);
    Dia::Condition::LeafResult out[4];
    ASSERT_EQ(1, rs.ExplainRule(1, ctx, out, 4));
    EXPECT_EQ(kW, out[0].field);
    EXPECT_FLOAT_EQ(3.f, out[0].lhs);
    EXPECT_FLOAT_EQ(1.f, out[0].rhs);
    EXPECT_TRUE(out[0].result);
}

TEST(DiaRules_Explain, OutOfRangeIndex_ReturnsZeroAndWritesNothing)
{
    RuleSet rs = LoadBatchRuleSet(kExplainRules);
    MockInstanceContext ctx;
    ctx.SetConstant(kSlot, kV, 7.f);
    ctx.SetConstant(kSlot, kW, 3.f);
    const int indices[] = { -1, rs.GetRuleCount(), 999 };
    for (int idx : indices)
    {
        Dia::Condition::LeafResult out[3];
        for (auto& r : out) { r = Dia::Condition::LeafResult(); r.lhs = -777.f; }
        ctx.seenCount = 0;
        EXPECT_EQ(0, rs.ExplainRule(idx, ctx, out, 3)) << idx;
        for (auto& r : out) EXPECT_FLOAT_EQ(-777.f, r.lhs) << idx;
        EXPECT_EQ(0u, ctx.seenCount) << idx;
    }
}

TEST(DiaRules_Explain, CapacitySmallerThanLeaves_TruncatesWithoutOverflow)
{
    RuleSet rs = LoadBatchRuleSet(kExplainRules);
    MockInstanceContext ctx;
    ctx.SetConstant(kSlot, kV, 7.f);
    ctx.SetConstant(kSlot, kW, 3.f);
    Dia::Condition::LeafResult out[3];
    for (auto& r : out) { r = Dia::Condition::LeafResult(); r.lhs = -777.f; }
    ASSERT_EQ(1, rs.ExplainRule(0, ctx, out, 1));
    EXPECT_FLOAT_EQ(7.f, out[0].lhs);
    EXPECT_FLOAT_EQ(-777.f, out[1].lhs);
    EXPECT_FLOAT_EQ(-777.f, out[2].lhs);
}

TEST(DiaRules_Explain, AfterSetInstance_LeavesReflectChosenInstanceValues)
{
    RuleSet rs = LoadBatchRuleSet(kExplainRules);
    MockInstanceContext ctx;
    for (uint32_t i = 0; i < 4; ++i)
    {
        ctx.SetFloat(kSlot, kV, i, 10.f * static_cast<float>(i));
        ctx.SetFloat(kSlot, kW, i, 100.f + static_cast<float>(i));
    }
    ctx.SetInstance(2);
    Dia::Condition::LeafResult out[4];
    ASSERT_EQ(2, rs.ExplainRule(0, ctx, out, 4));
    EXPECT_FLOAT_EQ(20.f, out[0].lhs);
    EXPECT_FLOAT_EQ(102.f, out[1].lhs);
    EXPECT_EQ(2u, ctx.seenInstances[0]);

    ctx.SetInstance(3);
    ASSERT_EQ(2, rs.ExplainRule(0, ctx, out, 4));
    EXPECT_FLOAT_EQ(30.f, out[0].lhs);
    EXPECT_FLOAT_EQ(103.f, out[1].lhs);
}

#endif // DIA_DEBUG

// ---------------------------------------------------------------------------
// Exhaustive-pass edge tests
// ---------------------------------------------------------------------------
namespace
{
    // Two rules in id order Z, A (definition order differs from alphabetical / CRC order).
    // Z: guard v > 5, counter inc 1 thresh 100. A: guard v > 5, inc 1 thresh 2 (triggers on second pass).
    const char* kOutOfIdOrder = R"({"rules":[
        {"id":"Z","guard":{"slot":"s","field":"v","op":">","value":5},"actions":["Fire"],
         "counter":{"increment":1.0,"threshold":100.0}},
        {"id":"A","guard":{"slot":"s","field":"v","op":">","value":5},"actions":["Fire"],
         "counter":{"increment":1.0,"threshold":2.0}}]})";
}

TEST(DiaRules_BatchEdge, ZeroRules_ResultAllZero)
{
    RuleSet rs = LoadBatchRuleSet(R"({"rules":[]})");
    MockInstanceContext ctx;
    BatchState state{ nullptr, 3 };
    BatchOptions opts;
    RuleTrigger triggers[2];
    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 2, nullptr, nullptr);
    EXPECT_EQ(r.evaluated, 0u);
    EXPECT_EQ(r.passed, 0u);
    EXPECT_EQ(r.failed, 0u);
    EXPECT_EQ(r.triggered, 0u);
    EXPECT_EQ(r.triggerOverflow, 0u);
}

TEST(DiaRules_BatchEdge, ZeroInstances_ResultAllZero_NullCounters)
{
    RuleSet rs = LoadBatchRuleSet(kBigCounterRule);
    MockInstanceContext ctx;
    BatchState state{ nullptr, 0 };
    BatchOptions opts;
    RuleTrigger triggers[2];
    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 2, nullptr, nullptr);
    EXPECT_EQ(r.evaluated, 0u);
    EXPECT_EQ(r.triggered, 0u);
    EXPECT_EQ(rs.StateSize(0), 0u);
}

TEST(DiaRules_BatchEdge, FirstInstanceAtOrPastEnd_EvaluatesNothing_CountersUntouched)
{
    RuleSet rs = LoadBatchRuleSet(kBigCounterRule);
    MockInstanceContext ctx;
    for (uint32_t i = 0; i < 4; ++i) ctx.SetFloat(kSlot, kV, i, 10.f);
    RuleTrigger triggers[1];
    const uint32_t firsts[4] = { 4, 3, 10, 2 };
    const uint32_t ends[4]   = { 4, 2, 0, 99 };   // 4 = count; 2 < first; 0 = all (count 4) so first 10 >= 4; 99 clamps to 4 (first 2 evaluates 2)
    const uint32_t expected[4] = { 0, 0, 0, 2 };
    for (int k = 0; k < 4; ++k)
    {
        float counters[4] = { 7.f, 7.f, 7.f, 7.f };
        BatchState state{ counters, 4 };
        BatchOptions opts;
        opts.firstInstance = firsts[k];
        opts.endInstance = ends[k];
        BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
        EXPECT_EQ(r.evaluated, expected[k]) << "case " << k;
        EXPECT_EQ(r.triggered, 0u);
        if (expected[k] == 0)
            for (int i = 0; i < 4; ++i) EXPECT_FLOAT_EQ(counters[i], 7.f);
    }
}

TEST(DiaRules_BatchEdge, AllRulesMaskedOff_NothingEvaluatedNoCallbacksCountersUntouched)
{
    RuleSet rs = LoadBatchRuleSet(kTwoBigCounterRules);
    RuleActionRegistry reg;
    RegisterActions(reg);
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    ctx.SetFloat(kSlot, kW, 0, 0.f);
    ActionLog log;
    log.ctx = &ctx;
    float counters[2] = { 4.f, 5.f };
    BatchState state{ counters, 1 };
    const uint8_t ruleMask[2] = { 0, 0 };
    BatchOptions opts;
    opts.ruleMask = ruleMask;
    RuleTrigger triggers[2];
    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 2, &reg, &log);
    EXPECT_EQ(r.evaluated, 0u);
    EXPECT_EQ(r.failed, 0u);
    EXPECT_EQ(log.fireCount + log.failCount, 0u);
    EXPECT_FLOAT_EQ(counters[0], 4.f);
    EXPECT_FLOAT_EQ(counters[1], 5.f);
}

TEST(DiaRules_BatchEdge, DecayLargerThanCounter_ClampsToZero)
{
    RuleSet rs = LoadBatchRuleSet(kResetRule);   // decay 0.5
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 0.f);
    float counters[1] = { 0.25f };
    BatchState state{ counters, 1 };
    BatchOptions opts;
    RuleTrigger triggers[1];
    rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
    EXPECT_FLOAT_EQ(counters[0], 0.f);
    EXPECT_FALSE(std::signbit(counters[0]));
}

TEST(DiaRules_BatchEdge, BadIncrementScale_TreatedAsZeroIncrement_CounterFiniteNonNegative_NoTrigger)
{
    RuleSet rs = LoadBatchRuleSet(R"({"rules":[{"id":"R","guard":{"slot":"s","field":"v","op":">","value":5},
        "actions":["Fire"],"counter":{"increment":1.0,"threshold":3.0}}]})");
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    const float bad[4] = { std::numeric_limits<float>::quiet_NaN(),
                           std::numeric_limits<float>::infinity(),
                           -std::numeric_limits<float>::infinity(),
                           -2.f };
    for (int k = 0; k < 4; ++k)
    {
        float counters[1] = { 1.f };
        BatchState state{ counters, 1 };
        BatchOptions opts;
        opts.incrementScale = bad[k];
        RuleTrigger triggers[1];
        BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
        EXPECT_EQ(r.triggered, 0u) << "case " << k;
        EXPECT_EQ(r.passed, 1u);
        EXPECT_FLOAT_EQ(counters[0], 1.f) << "case " << k;
    }
}

TEST(DiaRules_BatchEdge, BadInstanceIncrementScaleElement_OnlyThatInstanceStalls)
{
    RuleSet rs = LoadBatchRuleSet(R"({"rules":[{"id":"R","guard":{"slot":"s","field":"v","op":">","value":5},
        "actions":["Fire"],"counter":{"increment":1.0,"threshold":3.0}}]})");
    MockInstanceContext ctx;
    for (uint32_t i = 0; i < 3; ++i) ctx.SetFloat(kSlot, kV, i, 10.f);
    float counters[3] = { 0.f, 0.f, 0.f };
    BatchState state{ counters, 3 };
    const float inst[3] = { std::numeric_limits<float>::quiet_NaN(), 2.f, -1.f };
    BatchOptions opts;
    opts.instanceIncrementScale = inst;
    RuleTrigger triggers[3];
    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 3, nullptr, nullptr);
    EXPECT_EQ(r.triggered, 0u);
    EXPECT_FLOAT_EQ(counters[0], 0.f);
    EXPECT_FLOAT_EQ(counters[1], 2.f);
    EXPECT_FLOAT_EQ(counters[2], 0.f);
}

TEST(DiaRules_BatchEdge, HoldWithFullTriggerBuffer_HeldAtThreshold_ThenTriggersWhenRoom)
{
    RuleSet rs = LoadBatchRuleSet(kHoldRule);   // inc 1, thresh 3, hold
    RuleActionRegistry reg;
    RegisterActions(reg);
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    ActionLog log;
    log.ctx = &ctx;
    float counters[1] = { 2.f };
    BatchState state{ counters, 1 };
    BatchOptions opts;
    RuleTrigger triggers[2];

    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 0, &reg, &log);
    EXPECT_EQ(r.triggered, 0u);
    EXPECT_EQ(r.triggerOverflow, 1u);
    EXPECT_EQ(log.fireCount, 0u);
    EXPECT_FLOAT_EQ(counters[0], 3.f);

    r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 2, &reg, &log);
    EXPECT_EQ(r.triggered, 1u);
    EXPECT_EQ(r.triggerOverflow, 0u);
    EXPECT_EQ(log.fireCount, 1u);
    EXPECT_FLOAT_EQ(counters[0], 3.f);
}

TEST(DiaRules_BatchEdge, StatelessRuleAmongCounterRules_OnlyCounterSlotsWritten)
{
    // Rule 0 stateless, rule 1 counter (inc 1, thresh 100). State layout [rule * 2 + instance].
    RuleSet rs = LoadBatchRuleSet(R"({"rules":[
        {"id":"S","guard":{"slot":"s","field":"v","op":">","value":5},"actions":["Fire"]},
        {"id":"C","guard":{"slot":"s","field":"v","op":">","value":5},"actions":["Fire"],
         "counter":{"increment":1.0,"threshold":100.0}}]})");
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    ctx.SetFloat(kSlot, kV, 1, 10.f);
    float counters[4] = { 777.f, 777.f, 5.f, 6.f };
    BatchState state{ counters, 2 };
    BatchOptions opts;
    RuleTrigger triggers[4];
    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 4, nullptr, nullptr);
    EXPECT_EQ(r.evaluated, 4u);
    EXPECT_EQ(r.triggered, 2u);               // only the stateless rule, once per instance
    EXPECT_EQ(triggers[0].ruleIndex, 0u);
    EXPECT_EQ(triggers[1].ruleIndex, 0u);
    EXPECT_FLOAT_EQ(counters[0], 777.f);
    EXPECT_FLOAT_EQ(counters[1], 777.f);
    EXPECT_FLOAT_EQ(counters[2], 6.f);
    EXPECT_FLOAT_EQ(counters[3], 7.f);
}

TEST(DiaRules_BatchEdge, RuleOrderDiffersFromIdOrder_FindRuleIndexAgreesWithBatchRuleIndex)
{
    RuleSet rs = LoadBatchRuleSet(kOutOfIdOrder);
    const int z = rs.FindRuleIndex(StringCRC("Z"));
    const int a = rs.FindRuleIndex(StringCRC("A"));
    EXPECT_EQ(z, 0);
    EXPECT_EQ(a, 1);

    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    float counters[2] = { 0.f, 1.f };   // [rule * 1 + instance]: Z slot 0, A slot 1
    BatchState state{ counters, 1 };
    BatchOptions opts;
    RuleTrigger triggers[2];
    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 2, nullptr, nullptr);
    EXPECT_EQ(r.triggered, 1u);
    EXPECT_EQ(triggers[0].ruleIndex, static_cast<uint32_t>(a));
    EXPECT_FLOAT_EQ(counters[static_cast<uint32_t>(z)], 1.f);
    EXPECT_FLOAT_EQ(counters[static_cast<uint32_t>(a)], 0.f);
}

TEST(DiaRules_BatchEdge, LoadedThresholdEqualsIncrement_TriggersOnFirstPass)
{
    RuleSet rs = LoadBatchRuleSet(R"({"rules":[{"id":"R","guard":{"slot":"s","field":"v","op":">","value":5},
        "actions":["Fire"],"counter":{"increment":2.5,"threshold":2.5}}]})");
    MockInstanceContext ctx;
    ctx.SetFloat(kSlot, kV, 0, 10.f);
    float counters[1] = { 0.f };
    BatchState state{ counters, 1 };
    BatchOptions opts;
    RuleTrigger triggers[1];
    BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers, 1, nullptr, nullptr);
    EXPECT_EQ(r.triggered, 1u);
    EXPECT_FLOAT_EQ(counters[0], 0.f);
}
