#include <gtest/gtest.h>

#include <cstring>

#include <DiaRules/RuleSet.h>
#include <DiaRules/RuleBatch.h>
#include <DiaRules/RuleActionRegistry.h>
#include <DiaRules/Testing/RulesTestHelpers.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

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
