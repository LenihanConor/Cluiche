// Suite: DiaAttributeCurveBinding
// ParamBinding<T>::BindCurve (curve-kind spec AC17).

#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include <DiaAttribute/CurveShapeTable.h>
#include <DiaAttribute/ParamBinding.h>
#include <DiaAttribute/ParameterFile.h>
#include <DiaAttribute/Testing/AttributeTestHelpers.h>
#include <DiaMaths/Core/ResponseCurve.h>

#include "DiaPathfinding/GridSearchAllocCounter.h"   // the test binary's single counting operator new

using namespace Dia::Attribute;
using namespace Dia::Attribute::Testing;
using Dia::Core::StringCRC;
using Dia::Maths::CurveShape;
using Dia::Maths::ResponseCurve;

namespace {

    static_assert(std::size(kCurveShapeIds) == 7 && static_cast<int>(CurveShape::kBell) == 6,
                  "shape id table must follow the CurveShape order");

    struct Mixed
    {
        float         a  = -1.0f;
        ResponseCurve c0;
        int32_t       n  = -1;
        ResponseCurve c1;
        bool          flag = false;
        ResponseCurve c2;
        float         z  = -1.0f;
    };

    std::string MixedSidecar()
    {
        return MakeSidecarText({
            SidecarFloat("a", 0, 10, 2.5),
            SidecarCurve("c0", R"({"shape":"quadratic","exponent":3.0})"),
            SidecarInt("n", 0, 10, 4),
            SidecarCurve("c1", R"({"shape":"bell","centre":0.25,"width":0.125,"invert":true})"),
            SidecarBool("flag", true),
            SidecarCurve("c2", R"({"shape":"logistic"})"),
            SidecarFloat("z", 0, 10, 7) });
    }

    void BindMixed(ParamBinding<Mixed>& b)
    {
        b.Bind(StringCRC("a"), &Mixed::a);
        b.BindCurve(StringCRC("c0"), &Mixed::c0);
        b.Bind(StringCRC("n"), &Mixed::n);
        b.BindCurve(StringCRC("c1"), &Mixed::c1);
        b.Bind(StringCRC("flag"), &Mixed::flag);
        b.BindCurve(StringCRC("c2"), &Mixed::c2);
        b.Bind(StringCRC("z"), &Mixed::z);
    }

    struct Seven
    {
        ResponseCurve c0, c1, c2, c3, c4, c5, c6;
    };
    ResponseCurve Seven::* const kSevenMembers[7] = { &Seven::c0, &Seven::c1, &Seven::c2, &Seven::c3, &Seven::c4, &Seven::c5, &Seven::c6 };
    const char* const kSevenKeys[7] = { "c0", "c1", "c2", "c3", "c4", "c5", "c6" };

    // One default object per shape, in CurveShape order.
    const char* const kSevenDefaults[7] = {
        R"({"shape":"linear"})",
        R"({"shape":"quadratic","exponent":3.0})",
        R"({"shape":"exponential","k":-6.5})",
        R"({"shape":"logistic","steepness":25.0})",
        R"({"shape":"sine"})",
        R"({"shape":"step","threshold":0.75})",
        R"({"shape":"bell","centre":0.25,"width":0.125})",
    };

    std::string SevenSidecar(bool invert)
    {
        std::string entries[7];
        for (int i = 0; i < 7; ++i)
        {
            std::string d = kSevenDefaults[i];
            if (invert) { d.pop_back(); d += ",\"invert\":true}"; }
            entries[i] = SidecarCurve(kSevenKeys[i], d.c_str());
        }
        return MakeSidecarText({ entries[0], entries[1], entries[2], entries[3], entries[4], entries[5], entries[6] });
    }

    Json::Value Obj(const char* text)
    {
        Json::Value v;
        Json::Reader r;
        EXPECT_TRUE(r.parse(text, v)) << text;
        return v;
    }

    AttributeModifier Mod(const char* name, const char* attr, ModifierOperation op, float v)
    {
        AttributeModifier m{};
        m.modifier_name = StringCRC(name);
        m.attribute_name = StringCRC(attr);
        m.operation = op;
        m.value = v;
        m.when_condition[0] = '\0';
        return m;
    }

    bool Bits(float a, float b) { return std::memcmp(&a, &b, sizeof(float)) == 0; }

    void ExpectSameCurve(const ResponseCurve& got, const ResponseCurve& want, const char* what)
    {
        EXPECT_EQ(got.GetShape(), want.GetShape()) << what;
        EXPECT_TRUE(Bits(got.GetParam(), want.GetParam())) << what;
        EXPECT_TRUE(Bits(got.GetWidth(), want.GetWidth())) << what;
        EXPECT_EQ(got.GetInvert(), want.GetInvert()) << what;
        const float inputs[5] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
        for (float x : inputs) EXPECT_TRUE(Bits(got.Evaluate(x), want.Evaluate(x))) << what << " @ " << x;
    }
}

TEST(DiaAttributeCurveBinding, MixedStructSnapshotsCurvesAndScalarsAtTheirOwnOffsets)
{
    const AttributeSchema schema = LoadSchemaOrDie(MixedSidecar().c_str());
    AttributeSet set;
    set.InitializeFromSchema(schema);

    ParamBinding<Mixed> b;
    BindMixed(b);
    BindingReport report;
    ASSERT_TRUE(b.Resolve(schema, report)) << "unbound=" << report.unboundParameters.Size() << " kind=" << report.kindMismatches.Size();

    Mixed m;
    b.Snapshot(set, m);
    EXPECT_FLOAT_EQ(m.a, 2.5f);
    EXPECT_EQ(m.n, 4);
    EXPECT_TRUE(m.flag);
    EXPECT_FLOAT_EQ(m.z, 7.0f);

    ExpectSameCurve(m.c0, ResponseCurve::LoadFromJson(Obj(R"({"shape":"quadratic","exponent":3.0})")), "c0");
    ExpectSameCurve(m.c1, ResponseCurve::LoadFromJson(Obj(R"({"shape":"bell","centre":0.25,"width":0.125,"invert":true})")), "c1");
    ExpectSameCurve(m.c2, ResponseCurve::LoadFromJson(Obj(R"({"shape":"logistic"})")), "c2");
    EXPECT_EQ(m.c1.GetShape(), CurveShape::kBell);
    EXPECT_TRUE(m.c1.GetInvert());
}

TEST(DiaAttributeCurveBinding, EveryShapeSnapshotsEqualToLoadFromJsonOfItsDefault)
{
    for (int invert = 0; invert < 2; ++invert)
    {
        const AttributeSchema schema = LoadSchemaOrDie(SevenSidecar(invert != 0).c_str());
        AttributeSet set;
        set.InitializeFromSchema(schema);

        ParamBinding<Seven> b;
        for (int i = 0; i < 7; ++i) b.BindCurve(StringCRC(kSevenKeys[i]), kSevenMembers[i]);
        BindingReport report;
        ASSERT_TRUE(b.Resolve(schema, report));

        Seven s;
        b.Snapshot(set, s);
        for (int i = 0; i < 7; ++i)
        {
            std::string d = kSevenDefaults[i];
            if (invert != 0) { d.pop_back(); d += ",\"invert\":true}"; }
            const ResponseCurve want = ResponseCurve::LoadFromJson(Obj(d.c_str()));
            EXPECT_EQ(static_cast<int>((s.*kSevenMembers[i]).GetShape()), i);
            ExpectSameCurve(s.*kSevenMembers[i], want, kSevenKeys[i]);
        }
    }
}

TEST(DiaAttributeCurveBinding, ShapeColumnEnumIdsFollowCurveShapeOrder)
{
    const AttributeSchema schema = LoadSchemaOrDie(MakeCurveSidecarText("c", R"({"shape":"bell"})").c_str());
    const CurveEntry* c = schema.FindCurve(StringCRC("c"));
    ASSERT_NE(c, nullptr);
    const AttributeDefinition& shape = schema.GetAttributeByIndex(c->firstIndex);
    ASSERT_EQ(shape.enumIdCount, 7u);
    for (unsigned i = 0; i < 7; ++i)
        EXPECT_STREQ(schema.GetEnumId(c->firstIndex, i).AsCStr(), kCurveShapeIds[i]) << i;
}

TEST(DiaAttributeCurveBinding, ModifierOnPIsReflectedAndBaseGetCurveIsNot)
{
    ParameterFile pf;
    ParamError err;
    const std::string text = MakeCurveSidecarText("c", R"({"shape":"quadratic","exponent":2.0})");
    ASSERT_TRUE(pf.Load(text.c_str(), "t.json", nullptr, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();

    struct One { ResponseCurve c; };
    ParamBinding<One> b;
    b.BindCurve(StringCRC("c"), &One::c);
    BindingReport report;
    ASSERT_TRUE(b.Resolve(pf.Schema(), report));

    ASSERT_TRUE(pf.Values().AddModifier(Mod("m", "c.p", ModifierOperation::Add, 1.0f)).IsValid());

    One o;
    b.Snapshot(pf.Values(), o);
    EXPECT_EQ(o.c.GetShape(), CurveShape::kQuadratic);
    EXPECT_FLOAT_EQ(o.c.GetParam(), 3.0f);

    ResponseCurve base;
    ASSERT_TRUE(pf.GetCurve(StringCRC("c"), base));
    EXPECT_FLOAT_EQ(base.GetParam(), 2.0f);   // base-only, unmodified
}

TEST(DiaAttributeCurveBinding, SetToDifferentShapeThenSnapshot)
{
    ParameterFile pf;
    ParamError err;
    const std::string text = MakeCurveSidecarText("c", R"({"shape":"quadratic"})");
    ASSERT_TRUE(pf.Load(text.c_str(), "t.json", nullptr, err));

    struct One { ResponseCurve c; };
    ParamBinding<One> b;
    b.BindCurve(StringCRC("c"), &One::c);
    BindingReport report;
    ASSERT_TRUE(b.Resolve(pf.Schema(), report));

    ASSERT_TRUE(pf.Set(StringCRC("c"), Obj(R"({"shape":"bell","centre":0.3,"width":0.5,"invert":true})"), err))
        << err.key.AsCStr() << ": " << err.reason.AsCStr();
    One o;
    b.Snapshot(pf.Values(), o);
    ExpectSameCurve(o.c, ResponseCurve::LoadFromJson(Obj(R"({"shape":"bell","centre":0.3,"width":0.5,"invert":true})")), "set");
}

TEST(DiaAttributeCurveBinding, SnapshotDoesNotAllocate)
{
    const AttributeSchema schema = LoadSchemaOrDie(MixedSidecar().c_str());
    AttributeSet set;
    set.InitializeFromSchema(schema);
    ParamBinding<Mixed> b;
    BindMixed(b);
    BindingReport report;
    ASSERT_TRUE(b.Resolve(schema, report));
    ASSERT_TRUE(set.AddModifier(Mod("m", "c0.p", ModifierOperation::Add, 1.0f)).IsValid());

    Mixed m;
    {
        GridSearchTest::AllocCounter counter;
        // Positive control: the hook really counts, so a zero below is meaningful.
        int* probe = new int(1);
        EXPECT_GE(counter.Count(), 1u);
        delete probe;

        GridSearchTest::AllocCounter scoped;
        for (int i = 0; i < 100; ++i) b.Snapshot(set, m);
        EXPECT_EQ(scoped.Count(), 0u);
    }
    EXPECT_FLOAT_EQ(m.c0.GetParam(), 4.0f);
}

TEST(DiaAttributeCurveBinding, UnboundCurveIsReportedOnceByCurveKey)
{
    const AttributeSchema schema = LoadSchemaOrDie(MixedSidecar().c_str());
    ParamBinding<Mixed> b;
    b.Bind(StringCRC("a"), &Mixed::a);
    b.BindCurve(StringCRC("c0"), &Mixed::c0);
    b.Bind(StringCRC("n"), &Mixed::n);
    b.Bind(StringCRC("flag"), &Mixed::flag);
    b.BindCurve(StringCRC("c2"), &Mixed::c2);
    b.Bind(StringCRC("z"), &Mixed::z);   // c1 left unbound
    BindingReport report;
    EXPECT_FALSE(b.Resolve(schema, report));
    ASSERT_EQ(report.unboundParameters.Size(), 1u);
    EXPECT_STREQ(report.unboundParameters[0].AsCStr(), "c1");
    EXPECT_EQ(report.kindMismatches.Size(), 0u);
    EXPECT_EQ(report.bindingsWithoutEntry.Size(), 0u);
}

TEST(DiaAttributeCurveBinding, BoundCurveCoversAllFourColumns)
{
    const AttributeSchema schema = LoadSchemaOrDie(MakeCurveSidecarText("c", R"({"shape":"bell"})").c_str());
    struct One { ResponseCurve c; };
    ParamBinding<One> b;
    b.BindCurve(StringCRC("c"), &One::c);
    BindingReport report;
    EXPECT_TRUE(b.Resolve(schema, report));
    EXPECT_EQ(report.unboundParameters.Size(), 0u);
}

TEST(DiaAttributeCurveBinding, CurveBindingToNonCurveKeyIsKindMismatch)
{
    const AttributeSchema schema = LoadSchemaOrDie(MixedSidecar().c_str());
    struct Bad { ResponseCurve fromFloat; ResponseCurve fromColumn; };
    ParamBinding<Bad> b;
    b.BindCurve(StringCRC("a"), &Bad::fromFloat);
    b.BindCurve(StringCRC("c0.p"), &Bad::fromColumn);
    BindingReport report;
    EXPECT_FALSE(b.Resolve(schema, report));
    EXPECT_EQ(report.kindMismatches.Size(), 2u);
    EXPECT_EQ(report.bindingsWithoutEntry.Size(), 0u);
}

TEST(DiaAttributeCurveBinding, ScalarBindingOntoCurveKeyIsKindMismatch)
{
    const AttributeSchema schema = LoadSchemaOrDie(MakeCurveSidecarText("c", R"({"shape":"bell"})").c_str());
    struct Bad { float f; int32_t i; };
    ParamBinding<Bad> b;
    b.Bind(StringCRC("c"), &Bad::f);
    BindingReport report;
    EXPECT_FALSE(b.Resolve(schema, report));
    EXPECT_EQ(report.kindMismatches.Size(), 1u);
    EXPECT_EQ(report.bindingsWithoutEntry.Size(), 0u);

    ParamBinding<Bad> b2;
    b2.Bind(StringCRC("c"), &Bad::i);
    EXPECT_FALSE(b2.Resolve(schema, report));
    EXPECT_EQ(report.kindMismatches.Size(), 1u);
}

TEST(DiaAttributeCurveBinding, CurveBindingOfMissingKeyIsBindingWithoutEntry)
{
    const AttributeSchema schema = LoadSchemaOrDie(MakeCurveSidecarText("c", R"({"shape":"bell"})").c_str());
    struct One { ResponseCurve c; ResponseCurve d; };
    ParamBinding<One> b;
    b.BindCurve(StringCRC("c"), &One::c);
    b.BindCurve(StringCRC("missing"), &One::d);
    BindingReport report;
    EXPECT_FALSE(b.Resolve(schema, report));
    ASSERT_EQ(report.bindingsWithoutEntry.Size(), 1u);
    EXPECT_STREQ(report.bindingsWithoutEntry[0].AsCStr(), "missing");
    EXPECT_EQ(report.kindMismatches.Size(), 0u);
}
