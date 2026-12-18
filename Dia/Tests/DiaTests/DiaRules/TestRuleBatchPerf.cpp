#include <gtest/gtest.h>

#include <chrono>
#include <iostream>
#include <string>
#include <vector>

#include <DiaRules/RuleSet.h>
#include <DiaRules/RuleBatch.h>
#include <DiaCondition/IConditionContext.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

using Dia::Core::StringCRC;
using namespace Dia::Rules;

// AC24: quick ballpark of EvaluateBatch cost. Gated in Release only; Debug logs the time.
namespace
{
    constexpr uint32_t kInstances = 6656;

    // Flat table-backed context: two float fields, one value per instance. No logging, no allocation per call.
    class PerfContext : public Dia::Condition::IConditionContext, public IInstanceCursor
    {
    public:
        explicit PerfContext(uint32_t count) : a(count), b(count)
        {
            for (uint32_t i = 0; i < count; ++i)
            {
                a[i] = static_cast<float>(i % 3);        // a > 1 passes for 1/3
                b[i] = static_cast<float>(i % 10);       // b < 5 passes for 1/2
            }
        }

        void SetInstance(uint32_t instance) override { cur = instance; }

        float GetFloat(StringCRC, StringCRC field) const override
        {
            return field.Value() == fieldA.Value() ? a[cur] : b[cur];
        }

        bool GetBool(StringCRC slot, StringCRC field) const override { return GetFloat(slot, field) != 0.f; }

        std::vector<float> a;
        std::vector<float> b;
        uint32_t cur = 0;
        StringCRC fieldA{ "a" };
    };

    RuleSet BuildRules(uint32_t ruleCount)
    {
        std::string json = "{\"rules\":[";
        for (uint32_t r = 0; r < ruleCount; ++r)
        {
            if (r) json += ",";
            json += "{\"id\":\"R" + std::to_string(r) + "\",\"guard\":{\"op\":\"and\",\"conditions\":["
                    "{\"slot\":\"s\",\"field\":\"a\",\"op\":\">\",\"value\":1},"
                    "{\"slot\":\"s\",\"field\":\"b\",\"op\":\"<\",\"value\":5}]},"
                    "\"actions\":[],"
                    "\"counter\":{\"increment\":1.0,\"decay\":0.5,\"threshold\":3.0,\"on_trigger\":\"reset\"}}";
        }
        json += "]}";
        Json::Value root;
        Json::Reader reader;
        EXPECT_TRUE(reader.parse(json, root));
        return RuleSet::LoadFromJson(root);
    }

    void RunPerf(uint32_t ruleCount, double gateMs)
    {
        RuleSet rs = BuildRules(ruleCount);
        ASSERT_EQ(rs.GetRuleCount(), static_cast<int>(ruleCount));

        PerfContext ctx(kInstances);
        std::vector<float> counters(static_cast<size_t>(kInstances) * ruleCount, 0.f);
        std::vector<RuleTrigger> triggers(static_cast<size_t>(kInstances) * ruleCount);
        BatchState state{ counters.data(), kInstances };
        BatchOptions opts;

        // Warm-up pass, also checks the counter paths are exercised (pass, fail and trigger).
        BatchResult warm = rs.EvaluateBatch(ctx, ctx, state, opts, triggers.data(),
                                            static_cast<uint32_t>(triggers.size()), nullptr, nullptr);
        EXPECT_EQ(warm.evaluated, kInstances * ruleCount);
        EXPECT_GT(warm.passed, 0u);
        EXPECT_GT(warm.failed, 0u);
        EXPECT_EQ(warm.passed + warm.failed, warm.evaluated);
        EXPECT_EQ(warm.triggerOverflow, 0u);

        double best = 1e9;
        uint32_t triggeredTotal = 0;
        for (int run = 0; run < 5; ++run)
        {
            auto t0 = std::chrono::steady_clock::now();
            BatchResult r = rs.EvaluateBatch(ctx, ctx, state, opts, triggers.data(),
                                             static_cast<uint32_t>(triggers.size()), nullptr, nullptr);
            auto t1 = std::chrono::steady_clock::now();
            double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            if (ms < best) best = ms;
            triggeredTotal += r.triggered;
            EXPECT_EQ(r.triggerOverflow, 0u);
        }
        EXPECT_GT(triggeredTotal, 0u);

        std::cout << "[DiaRules_BatchPerf] " << kInstances << " instances x " << ruleCount
                  << " rules: best-of-5 " << best << " ms\n";
        ::testing::Test::RecordProperty("best_ms", std::to_string(best));

#ifdef NDEBUG
        EXPECT_LT(best, gateMs) << ruleCount << " rules took " << best << " ms (gate " << gateMs << " ms)";
#else
        (void)gateMs;   // Debug: log only
#endif
    }
}

TEST(DiaRules_BatchPerf, Instances6656_Rules4_UnderOneMsInRelease)
{
    RunPerf(4, 1.0);
}

TEST(DiaRules_BatchPerf, Instances6656_Rules18_UnderFourMsInRelease)
{
    RunPerf(18, 4.0);
}
