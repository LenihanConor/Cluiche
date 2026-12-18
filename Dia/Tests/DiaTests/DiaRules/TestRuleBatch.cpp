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
