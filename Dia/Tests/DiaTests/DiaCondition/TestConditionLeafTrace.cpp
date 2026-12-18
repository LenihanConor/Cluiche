#include <gtest/gtest.h>

#include <DiaCondition/ConditionExpr.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaCore/Json/external/json/json.h>

#ifdef DIA_DEBUG

namespace
{
    using Dia::Condition::ConditionExpr;
    using Dia::Condition::ConditionOp;
    using Dia::Condition::LeafResult;
    using Dia::Condition::IConditionContext;
    using Dia::Core::StringCRC;

    // Fixed-value context that counts reads. Slot "s": floats f1/f2/f3, bools b1/b2.
    class CountingContext : public IConditionContext
    {
    public:
        float f1 = 0.0f, f2 = 0.0f, f3 = 0.0f;
        bool  b1 = false, b2 = false;
        mutable int floatReads = 0;
        mutable int boolReads  = 0;

        float GetFloat(StringCRC, StringCRC field) const override
        {
            ++floatReads;
            if (field == StringCRC("f1")) return f1;
            if (field == StringCRC("f2")) return f2;
            return f3;
        }
        bool GetBool(StringCRC, StringCRC field) const override
        {
            ++boolReads;
            return field == StringCRC("b1") ? b1 : b2;
        }
    };

    ConditionExpr Load(const char* src)
    {
        Json::Value root;
        Json::Reader reader;
        reader.parse(src, root);
        Dia::Core::Containers::DynamicArrayC<const char*, 32> errors;
        ConditionExpr e = ConditionExpr::LoadFromJson(root, errors);
        return e;
    }

    const char* FloatLeafJson(const char* op, const char* field, float v, char* buf, size_t n)
    {
        snprintf(buf, n, "{\"op\":\"%s\",\"slot\":\"s\",\"field\":\"%s\",\"value\":%f}", op, field, v);
        return buf;
    }
}

TEST(ConditionLeafTrace, FloatLeaf_EachOp_ReportsValuesAndResult)
{
    struct Case { const char* op; ConditionOp expected; float ctxVal; bool result; };
    const Case cases[] = {
        { "==", ConditionOp::kEq,  5.0f, true  },
        { "!=", ConditionOp::kNeq, 5.0f, false },
        { "<",  ConditionOp::kLt,  3.0f, true  },
        { "<=", ConditionOp::kLte, 6.0f, false },
        { ">",  ConditionOp::kGt,  6.0f, true  },
        { ">=", ConditionOp::kGte, 4.0f, false },
    };
    for (const Case& c : cases)
    {
        char buf[256];
        ConditionExpr e = Load(FloatLeafJson(c.op, "f1", 5.0f, buf, sizeof(buf)));
        ASSERT_TRUE(e.IsValid()) << c.op;
        CountingContext ctx; ctx.f1 = c.ctxVal;
        LeafResult out[4];
        ASSERT_EQ(1, e.EvaluateLeaves(ctx, out, 4)) << c.op;
        EXPECT_EQ(StringCRC("s"), out[0].slot);
        EXPECT_EQ(StringCRC("f1"), out[0].field);
        EXPECT_EQ(c.expected, out[0].op);
        EXPECT_FLOAT_EQ(c.ctxVal, out[0].lhs) << c.op;
        EXPECT_FLOAT_EQ(5.0f, out[0].rhs) << c.op;
        EXPECT_EQ(c.result, out[0].result) << c.op;
        EXPECT_EQ(e.Evaluate(ctx), out[0].result) << c.op;
    }
}

TEST(ConditionLeafTrace, BoolLeaf_ReportsZeroOne)
{
    ConditionExpr e = Load("{\"op\":\"==\",\"slot\":\"s\",\"field\":\"b1\",\"value\":true}");
    ASSERT_TRUE(e.IsValid());
    CountingContext ctx; ctx.b1 = false;
    LeafResult out[2];
    ASSERT_EQ(1, e.EvaluateLeaves(ctx, out, 2));
    EXPECT_FLOAT_EQ(0.0f, out[0].lhs);
    EXPECT_FLOAT_EQ(1.0f, out[0].rhs);
    EXPECT_FALSE(out[0].result);
    EXPECT_EQ(e.Evaluate(ctx), out[0].result);

    ctx.b1 = true;
    ASSERT_EQ(1, e.EvaluateLeaves(ctx, out, 2));
    EXPECT_FLOAT_EQ(1.0f, out[0].lhs);
    EXPECT_TRUE(out[0].result);
}

TEST(ConditionLeafTrace, And_FirstFalse_SecondStillEvaluatedAndReported)
{
    ConditionExpr e = Load(
        "{\"op\":\"and\",\"conditions\":["
        "{\"op\":\">\",\"slot\":\"s\",\"field\":\"f1\",\"value\":10},"
        "{\"op\":\"<\",\"slot\":\"s\",\"field\":\"f2\",\"value\":10}]}");
    ASSERT_TRUE(e.IsValid());
    CountingContext ctx; ctx.f1 = 1.0f; ctx.f2 = 2.0f;

    // Normal Evaluate still short-circuits.
    EXPECT_FALSE(e.Evaluate(ctx));
    EXPECT_EQ(1, ctx.floatReads);

    ctx.floatReads = 0;
    LeafResult out[4];
    ASSERT_EQ(2, e.EvaluateLeaves(ctx, out, 4));
    EXPECT_EQ(2, ctx.floatReads);
    EXPECT_EQ(StringCRC("f1"), out[0].field);
    EXPECT_FALSE(out[0].result);
    EXPECT_EQ(StringCRC("f2"), out[1].field);
    EXPECT_FLOAT_EQ(2.0f, out[1].lhs);
    EXPECT_TRUE(out[1].result);
    EXPECT_EQ(e.Evaluate(ctx), out[0].result && out[1].result);
}

TEST(ConditionLeafTrace, Or_FirstTrue_SecondStillEvaluatedAndReported)
{
    ConditionExpr e = Load(
        "{\"op\":\"or\",\"conditions\":["
        "{\"op\":\"<\",\"slot\":\"s\",\"field\":\"f1\",\"value\":10},"
        "{\"op\":\">\",\"slot\":\"s\",\"field\":\"f2\",\"value\":10}]}");
    ASSERT_TRUE(e.IsValid());
    CountingContext ctx; ctx.f1 = 1.0f; ctx.f2 = 2.0f;
    LeafResult out[4];
    ASSERT_EQ(2, e.EvaluateLeaves(ctx, out, 4));
    EXPECT_EQ(2, ctx.floatReads);
    EXPECT_TRUE(out[0].result);
    EXPECT_FALSE(out[1].result);
    EXPECT_EQ(e.Evaluate(ctx), out[0].result || out[1].result);
}

TEST(ConditionLeafTrace, Not_ReportsChildLeafNotInverted)
{
    ConditionExpr e = Load(
        "{\"op\":\"not\",\"condition\":{\"op\":\">=\",\"slot\":\"s\",\"field\":\"f1\",\"value\":3}}");
    ASSERT_TRUE(e.IsValid());
    CountingContext ctx; ctx.f1 = 5.0f;
    LeafResult out[2];
    ASSERT_EQ(1, e.EvaluateLeaves(ctx, out, 2));
    EXPECT_TRUE(out[0].result);            // leaf itself, not the negation
    EXPECT_EQ(ConditionOp::kGte, out[0].op);
    EXPECT_EQ(e.Evaluate(ctx), !out[0].result);
}

TEST(ConditionLeafTrace, NestedAndOrNot_TreeOrder_CombinationMatchesEvaluate)
{
    // and( or(f1 > 1, f2 > 1), not(b1 == true), f3 < 100 )
    ConditionExpr e = Load(
        "{\"op\":\"and\",\"conditions\":["
        "{\"op\":\"or\",\"conditions\":["
        "{\"op\":\">\",\"slot\":\"s\",\"field\":\"f1\",\"value\":1},"
        "{\"op\":\">\",\"slot\":\"s\",\"field\":\"f2\",\"value\":1}]},"
        "{\"op\":\"not\",\"condition\":{\"op\":\"==\",\"slot\":\"s\",\"field\":\"b1\",\"value\":true}},"
        "{\"op\":\"<\",\"slot\":\"s\",\"field\":\"f3\",\"value\":100}]}");
    ASSERT_TRUE(e.IsValid());

    for (int mask = 0; mask < 32; ++mask)
    {
        CountingContext ctx;
        ctx.f1 = (mask & 1) ? 5.0f : 0.0f;
        ctx.f2 = (mask & 2) ? 5.0f : 0.0f;
        ctx.b1 = (mask & 4) != 0;
        ctx.f3 = (mask & 8) ? 5.0f : 500.0f;
        LeafResult out[8];
        ASSERT_EQ(4, e.EvaluateLeaves(ctx, out, 8));
        EXPECT_EQ(StringCRC("f1"), out[0].field);
        EXPECT_EQ(StringCRC("f2"), out[1].field);
        EXPECT_EQ(StringCRC("b1"), out[2].field);
        EXPECT_EQ(StringCRC("f3"), out[3].field);
        const bool combined = (out[0].result || out[1].result) && !out[2].result && out[3].result;
        EXPECT_EQ(e.Evaluate(ctx), combined) << "mask " << mask;
    }
}

TEST(ConditionLeafTrace, CapacitySmallerThanLeafCount_NoOverflowWrite)
{
    ConditionExpr e = Load(
        "{\"op\":\"and\",\"conditions\":["
        "{\"op\":\">\",\"slot\":\"s\",\"field\":\"f1\",\"value\":1},"
        "{\"op\":\">\",\"slot\":\"s\",\"field\":\"f2\",\"value\":1},"
        "{\"op\":\">\",\"slot\":\"s\",\"field\":\"f3\",\"value\":1}]}");
    ASSERT_TRUE(e.IsValid());
    CountingContext ctx; ctx.f1 = ctx.f2 = ctx.f3 = 5.0f;

    LeafResult out[4];
    for (LeafResult& r : out) { r = LeafResult(); r.lhs = -777.0f; }
    ASSERT_EQ(2, e.EvaluateLeaves(ctx, out, 2));
    EXPECT_FLOAT_EQ(5.0f, out[0].lhs);
    EXPECT_FLOAT_EQ(5.0f, out[1].lhs);
    EXPECT_FLOAT_EQ(-777.0f, out[2].lhs);   // canaries untouched
    EXPECT_FLOAT_EQ(-777.0f, out[3].lhs);
}

TEST(ConditionLeafTrace, NullOutOrZeroCapacity_ReturnsZero)
{
    ConditionExpr e = Load("{\"op\":\">\",\"slot\":\"s\",\"field\":\"f1\",\"value\":1}");
    ASSERT_TRUE(e.IsValid());
    CountingContext ctx;
    LeafResult out[1];
    EXPECT_EQ(0, e.EvaluateLeaves(ctx, nullptr, 4));
    EXPECT_EQ(0, e.EvaluateLeaves(ctx, out, 0));
    EXPECT_EQ(0, e.EvaluateLeaves(ctx, out, -1));
}

TEST(ConditionLeafTrace, InvalidExpr_ReturnsZero)
{
    ConditionExpr e;
    CountingContext ctx;
    LeafResult out[1];
    EXPECT_EQ(0, e.EvaluateLeaves(ctx, out, 1));
}

#endif // DIA_DEBUG
