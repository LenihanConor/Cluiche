#include <gtest/gtest.h>

#include <DiaMaths/Core/ResponseCurve.h>

#include <cmath>

using Dia::Maths::CurveShape;
using Dia::Maths::ResponseCurve;

static_assert(static_cast<int>(CurveShape::kLinear) == 0, "ordinal");
static_assert(static_cast<int>(CurveShape::kQuadratic) == 1, "ordinal");
static_assert(static_cast<int>(CurveShape::kExponential) == 2, "ordinal");
static_assert(static_cast<int>(CurveShape::kLogistic) == 3, "ordinal");
static_assert(static_cast<int>(CurveShape::kSine) == 4, "ordinal");
static_assert(static_cast<int>(CurveShape::kStep) == 5, "ordinal");
static_assert(static_cast<int>(CurveShape::kBell) == 6, "ordinal");

namespace
{
    constexpr float kOneSigma = 0.60653066f;
}

TEST(ResponseCurveBell, PeakAtCentre)
{
    const ResponseCurve c = ResponseCurve::FromParts(CurveShape::kBell, 0.4f, 0.1f, false);
    EXPECT_NEAR(c.Evaluate(0.4f), 1.0f, 1e-6f);
}

TEST(ResponseCurveBell, Symmetric)
{
    const ResponseCurve c = ResponseCurve::FromParts(CurveShape::kBell, 0.5f, 0.2f, false);
    EXPECT_NEAR(c.Evaluate(0.5f - 0.15f), c.Evaluate(0.5f + 0.15f), 1e-5f);
}

TEST(ResponseCurveBell, OneWidthFromCentre)
{
    const ResponseCurve c = ResponseCurve::FromParts(CurveShape::kBell, 0.5f, 0.2f, false);
    EXPECT_NEAR(c.Evaluate(0.3f), kOneSigma, 1e-4f);
    EXPECT_NEAR(c.Evaluate(0.7f), kOneSigma, 1e-4f);
}

TEST(ResponseCurveBell, InputClamped)
{
    const ResponseCurve c = ResponseCurve::FromParts(CurveShape::kBell, 0.5f, 0.3f, false);
    EXPECT_FLOAT_EQ(c.Evaluate(-5.0f), c.Evaluate(0.0f));
    EXPECT_FLOAT_EQ(c.Evaluate(7.0f), c.Evaluate(1.0f));
}

TEST(ResponseCurveBell, OutputInUnitRange)
{
    for (int inv = 0; inv < 2; ++inv)
    {
        const ResponseCurve c = ResponseCurve::FromParts(CurveShape::kBell, 0.3f, 0.15f, inv == 1);
        for (int i = -10; i <= 110; ++i)
        {
            const float v = c.Evaluate(static_cast<float>(i) / 100.0f);
            EXPECT_GE(v, 0.0f);
            EXPECT_LE(v, 1.0f);
        }
    }
}

TEST(ResponseCurveBell, InvertGivesOneMinus)
{
    const ResponseCurve a = ResponseCurve::FromParts(CurveShape::kBell, 0.5f, 0.2f, false);
    const ResponseCurve b = ResponseCurve::FromParts(CurveShape::kBell, 0.5f, 0.2f, true);
    for (float x : { 0.0f, 0.2f, 0.5f, 0.8f, 1.0f })
    {
        EXPECT_NEAR(b.Evaluate(x), 1.0f - a.Evaluate(x), 1e-6f);
    }
}

TEST(ResponseCurveBell, WidthFloorClamped)
{
    const ResponseCurve floorCurve = ResponseCurve::FromParts(CurveShape::kBell, 0.5f, 0.001f, false);
    const ResponseCurve zero = ResponseCurve::FromParts(CurveShape::kBell, 0.5f, 0.0f, false);
    const ResponseCurve tiny = ResponseCurve::FromParts(CurveShape::kBell, 0.5f, 1e-9f, false);
    const ResponseCurve neg = ResponseCurve::FromParts(CurveShape::kBell, 0.5f, -1.0f, false);

    EXPECT_FLOAT_EQ(zero.GetWidth(), 0.001f);
    EXPECT_FLOAT_EQ(tiny.GetWidth(), 0.001f);
    EXPECT_FLOAT_EQ(neg.GetWidth(), 0.001f);
    EXPECT_FLOAT_EQ(floorCurve.GetWidth(), 0.001f);
    EXPECT_NEAR(zero.Evaluate(0.5f), 1.0f, 1e-6f);
    EXPECT_NEAR(zero.Evaluate(0.501f), kOneSigma, 1e-3f);
    EXPECT_NEAR(zero.Evaluate(0.6f), 0.0f, 1e-6f);
}

TEST(ResponseCurveBell, CentreAtEnds)
{
    const ResponseCurve lo = ResponseCurve::FromParts(CurveShape::kBell, 0.0f, 0.2f, false);
    const ResponseCurve hi = ResponseCurve::FromParts(CurveShape::kBell, 1.0f, 0.2f, false);
    EXPECT_NEAR(lo.Evaluate(0.0f), 1.0f, 1e-6f);
    EXPECT_NEAR(hi.Evaluate(1.0f), 1.0f, 1e-6f);
    EXPECT_NEAR(lo.Evaluate(0.2f), kOneSigma, 1e-4f);
    EXPECT_NEAR(hi.Evaluate(0.8f), kOneSigma, 1e-4f);
}

TEST(ResponseCurveBell, GettersReadBack)
{
    const ResponseCurve c = ResponseCurve::FromParts(CurveShape::kBell, 0.35f, 0.12f, true);
    EXPECT_EQ(c.GetShape(), CurveShape::kBell);
    EXPECT_FLOAT_EQ(c.GetParam(), 0.35f);
    EXPECT_FLOAT_EQ(c.GetWidth(), 0.12f);
    EXPECT_TRUE(c.GetInvert());
}

TEST(ResponseCurveBell, FromPartsZeroesUnusedMembers)
{
    const ResponseCurve lin = ResponseCurve::FromParts(CurveShape::kLinear, 3.0f, 4.0f, false);
    EXPECT_FLOAT_EQ(lin.GetParam(), 0.0f);
    EXPECT_FLOAT_EQ(lin.GetWidth(), 0.0f);
    const ResponseCurve sine = ResponseCurve::FromParts(CurveShape::kSine, 3.0f, 4.0f, false);
    EXPECT_FLOAT_EQ(sine.GetParam(), 0.0f);
    EXPECT_FLOAT_EQ(sine.GetWidth(), 0.0f);

    const CurveShape withParam[] = { CurveShape::kQuadratic, CurveShape::kExponential,
                                     CurveShape::kLogistic, CurveShape::kStep };
    for (CurveShape s : withParam)
    {
        const ResponseCurve c = ResponseCurve::FromParts(s, 2.5f, 9.0f, false);
        EXPECT_FLOAT_EQ(c.GetParam(), 2.5f);
        EXPECT_FLOAT_EQ(c.GetWidth(), 0.0f);
    }
}

TEST(ResponseCurveBell, FromPartsMatchesJsonCurves)
{
    Json::Value q;
    q["shape"] = "quadratic";
    q["exponent"] = 3.0;
    const ResponseCurve jq = ResponseCurve::LoadFromJson(q);
    const ResponseCurve pq = ResponseCurve::FromParts(CurveShape::kQuadratic, 3.0f, 0.0f, false);

    Json::Value st;
    st["shape"] = "step";
    st["threshold"] = 0.4;
    st["invert"] = true;
    const ResponseCurve js = ResponseCurve::LoadFromJson(st);
    const ResponseCurve ps = ResponseCurve::FromParts(CurveShape::kStep, 0.4f, 0.0f, true);

    Json::Value sn;
    sn["shape"] = "sine";
    const ResponseCurve jn = ResponseCurve::LoadFromJson(sn);
    const ResponseCurve pn = ResponseCurve::FromParts(CurveShape::kSine, 0.0f, 0.0f, false);

    for (int i = 0; i <= 20; ++i)
    {
        const float x = static_cast<float>(i) / 20.0f;
        EXPECT_FLOAT_EQ(jq.Evaluate(x), pq.Evaluate(x));
        EXPECT_FLOAT_EQ(js.Evaluate(x), ps.Evaluate(x));
        EXPECT_FLOAT_EQ(jn.Evaluate(x), pn.Evaluate(x));
    }
}

// ---- JSON loading and FromParts parity ----

namespace
{
    Json::Value MakeJson(const char* shape)
    {
        Json::Value v;
        v["shape"] = shape;
        return v;
    }

    const float kInputs[] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
}

TEST(ResponseCurveBellJson, BellDefaultsAreCentreHalfWidthQuarter)
{
    const ResponseCurve c = ResponseCurve::LoadFromJson(MakeJson("bell"));
    EXPECT_EQ(c.GetShape(), CurveShape::kBell);
    EXPECT_FLOAT_EQ(c.GetParam(), 0.5f);
    EXPECT_FLOAT_EQ(c.GetWidth(), 0.25f);
    EXPECT_FALSE(c.GetInvert());
}

TEST(ResponseCurveBellJson, BellReadsCentreWidthInvert)
{
    Json::Value v = MakeJson("bell");
    v["centre"] = 0.3;
    v["width"] = 0.1;
    v["invert"] = true;
    const ResponseCurve c = ResponseCurve::LoadFromJson(v);
    EXPECT_EQ(c.GetShape(), CurveShape::kBell);
    EXPECT_FLOAT_EQ(c.GetParam(), 0.3f);
    EXPECT_FLOAT_EQ(c.GetWidth(), 0.1f);
    EXPECT_TRUE(c.GetInvert());
}

TEST(ResponseCurveBellJson, BellNonNumericMembersTakeDefaults)
{
    Json::Value v = MakeJson("bell");
    v["centre"] = "abc";
    v["width"] = true;
    const ResponseCurve c = ResponseCurve::LoadFromJson(v);
    EXPECT_EQ(c.GetShape(), CurveShape::kBell);
    EXPECT_FLOAT_EQ(c.GetParam(), 0.5f);
    EXPECT_FLOAT_EQ(c.GetWidth(), 0.25f);
}

TEST(ResponseCurveBellJson, BellWidthBelowFloorClamped)
{
    for (double w : { 0.0, -2.0, 1e-9, 0.0005 })
    {
        Json::Value v = MakeJson("bell");
        v["width"] = w;
        const ResponseCurve c = ResponseCurve::LoadFromJson(v);
        EXPECT_FLOAT_EQ(c.GetWidth(), 0.001f);
        const float r = c.Evaluate(0.5f);
        EXPECT_TRUE(std::isfinite(r));
        EXPECT_NEAR(r, 1.0f, 1e-6f);
    }
}

TEST(ResponseCurveBellJson, UnknownOrMissingShapeIsLinear)
{
    const ResponseCurve unknown = ResponseCurve::LoadFromJson(MakeJson("wobble"));
    EXPECT_EQ(unknown.GetShape(), CurveShape::kLinear);

    Json::Value none;
    const ResponseCurve missing = ResponseCurve::LoadFromJson(none);
    EXPECT_EQ(missing.GetShape(), CurveShape::kLinear);

    Json::Value nonString;
    nonString["shape"] = 3;
    const ResponseCurve ns = ResponseCurve::LoadFromJson(nonString);
    EXPECT_EQ(ns.GetShape(), CurveShape::kLinear);

    for (float x : kInputs)
    {
        EXPECT_EQ(unknown.Evaluate(x), x);
        EXPECT_EQ(missing.Evaluate(x), x);
        EXPECT_EQ(ns.Evaluate(x), x);
    }

    Json::Value inv = MakeJson("wobble");
    inv["invert"] = true;
    EXPECT_TRUE(ResponseCurve::LoadFromJson(inv).GetInvert());
}

TEST(ResponseCurveBellJson, FromPartsMatchesLoadFromJsonForAllShapes)
{
    struct Row
    {
        CurveShape shape;
        const char* name;
        const char* member; // null when the shape has no params
        float p;
        float w;
    };
    const Row rows[] = {
        { CurveShape::kLinear,      "linear",      nullptr,       0.0f,  0.0f  },
        { CurveShape::kQuadratic,   "quadratic",   "exponent",    2.0f,  0.0f  },
        { CurveShape::kQuadratic,   "quadratic",   "exponent",    3.5f,  0.0f  },
        { CurveShape::kExponential, "exponential", "k",           4.0f,  0.0f  },
        { CurveShape::kExponential, "exponential", "k",           1.5f,  0.0f  },
        { CurveShape::kLogistic,    "logistic",    "steepness",   10.0f, 0.0f  },
        { CurveShape::kLogistic,    "logistic",    "steepness",   6.0f,  0.0f  },
        { CurveShape::kSine,        "sine",        nullptr,       0.0f,  0.0f  },
        { CurveShape::kStep,        "step",        "threshold",   0.5f,  0.0f  },
        { CurveShape::kStep,        "step",        "threshold",   0.25f, 0.0f  },
        { CurveShape::kBell,        "bell",        "centre",      0.5f,  0.25f },
        { CurveShape::kBell,        "bell",        "centre",      0.3f,  0.1f  },
        { CurveShape::kBell,        "bell",        "centre",      0.8f,  0.0f  },
    };

    for (const Row& row : rows)
    {
        for (int inv = 0; inv < 2; ++inv)
        {
            Json::Value v = MakeJson(row.name);
            if (row.member)
            {
                v[row.member] = static_cast<double>(row.p);
            }
            if (row.shape == CurveShape::kBell)
            {
                v["width"] = static_cast<double>(row.w);
            }
            v["invert"] = (inv == 1);

            const ResponseCurve fromJson = ResponseCurve::LoadFromJson(v);
            const ResponseCurve fromParts = ResponseCurve::FromParts(row.shape, row.p, row.w, inv == 1);

            EXPECT_EQ(fromJson.GetShape(), fromParts.GetShape()) << row.name;
            for (float x : kInputs)
            {
                const float a = fromJson.Evaluate(x);
                const float b = fromParts.Evaluate(x);
                EXPECT_EQ(a, b) << row.name << " p=" << row.p << " w=" << row.w
                                << " invert=" << inv << " x=" << x;
            }
        }
    }
}

TEST(ResponseCurveBell, WidthOneIsWideAndCentreOneEdgeValuesAreExact)
{
    const ResponseCurve wide = ResponseCurve::FromParts(CurveShape::kBell, 0.5f, 1.0f, false);
    EXPECT_FLOAT_EQ(wide.GetWidth(), 1.0f);
    EXPECT_NEAR(wide.Evaluate(0.5f), 1.0f, 1e-6f);
    EXPECT_NEAR(wide.Evaluate(0.0f), std::exp(-0.125f), 1e-5f);   // 0.5 away, sigma 1
    EXPECT_NEAR(wide.Evaluate(1.0f), std::exp(-0.125f), 1e-5f);

    const ResponseCurve edge = ResponseCurve::FromParts(CurveShape::kBell, 1.0f, 1.0f, false);
    EXPECT_NEAR(edge.Evaluate(0.0f), kOneSigma, 1e-5f);   // one sigma away
    EXPECT_NEAR(edge.Evaluate(1.0f), 1.0f, 1e-6f);

    const ResponseCurve zero = ResponseCurve::FromParts(CurveShape::kBell, 0.0f, 1.0f, true);
    EXPECT_NEAR(zero.Evaluate(0.0f), 0.0f, 1e-6f);        // inverted peak
    EXPECT_NEAR(zero.Evaluate(1.0f), 1.0f - kOneSigma, 1e-5f);
}

TEST(ResponseCurveBell, ExactFloorWidthMatchesJsonAtTheFloor)
{
    const ResponseCurve fromParts = ResponseCurve::FromParts(CurveShape::kBell, 0.0f, 0.001f, false);
    EXPECT_FLOAT_EQ(fromParts.GetWidth(), 0.001f);
    EXPECT_NEAR(fromParts.Evaluate(0.0f), 1.0f, 1e-6f);
    EXPECT_NEAR(fromParts.Evaluate(0.001f), kOneSigma, 1e-3f);
    EXPECT_FLOAT_EQ(fromParts.Evaluate(0.5f), 0.0f);   // far tail underflows to exactly 0, no NaN
}
