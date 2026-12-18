// Suite: DiaAttributeCurveKind
// DiaAttribute curve kind (curve-kind tasks 9): schema expansion of `curve` entries into four columns,
// ParameterFile::Load of the defaults, constraint operands.

#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <memory>
#include <string>

#include <DiaAttribute/AttributeSchema.h>
#include <DiaAttribute/CurveShapeTable.h>
#include <DiaAttribute/ParameterFile.h>
#include <DiaAttribute/Testing/AttributeTestHelpers.h>
#include <DiaMaths/Core/ResponseCurve.h>

using namespace Dia::Attribute;
using namespace Dia::Attribute::Testing;
using Dia::Core::StringCRC;

namespace
{
    struct Expect { const char* defaultJson; float shape; float p; float w; float invert; };

    // Hand-computed column values: unused columns are exactly 0.
    const Expect kCases[] = {
        { R"({"shape":"linear"})",                                          0, 0.0f,  0.0f,  0 },
        { R"({"shape":"quadratic"})",                                       1, 2.0f,  0.0f,  0 },
        { R"({"shape":"quadratic","exponent":3.0})",                        1, 3.0f,  0.0f,  0 },
        { R"({"shape":"exponential"})",                                     2, 4.0f,  0.0f,  0 },
        { R"({"shape":"exponential","k":-6.5})",                            2, -6.5f, 0.0f,  0 },
        { R"({"shape":"logistic"})",                                        3, 10.0f, 0.0f,  0 },
        { R"({"shape":"logistic","steepness":25.0})",                       3, 25.0f, 0.0f,  0 },
        { R"({"shape":"sine"})",                                            4, 0.0f,  0.0f,  0 },
        { R"({"shape":"step"})",                                            5, 0.5f,  0.0f,  0 },
        { R"({"shape":"step","threshold":0.75})",                           5, 0.75f, 0.0f,  0 },
        { R"({"shape":"bell"})",                                            6, 0.5f,  0.25f, 0 },
        { R"({"shape":"bell","centre":0.25,"width":0.125,"invert":true})",  6, 0.25f, 0.125f, 1 },
        { R"({"shape":"linear","invert":true})",                            0, 0.0f,  0.0f,  1 },
    };

    AttributeSchema SchemaFor(const std::string& text) { return LoadSchemaOrDie(text.c_str()); }

    float Col(const AttributeSchema& s, const char* key)
    {
        const AttributeDefinition* d = s.FindAttribute(StringCRC(key));
        EXPECT_NE(d, nullptr) << key;
        return d != nullptr ? d->default_value : -999.0f;
    }

    bool Bits(float a, float b) { return std::memcmp(&a, &b, sizeof(float)) == 0; }

    constexpr const char* kQuadraticFull = R"({"shape":"quadratic","exponent":2.0,"invert":false})";
}

TEST(DiaAttributeCurveKind, ColumnsExpandInOrderWithKindsAndRoles)
{
    const AttributeSchema s = SchemaFor(MakeCurveSidecarText("fit.water", R"({"shape":"bell"})"));
    ASSERT_EQ(s.GetAttributeCount(), 4u);
    const char* keys[4]  = { "fit.water.shape", "fit.water.p", "fit.water.w", "fit.water.invert" };
    const AttributeKind kinds[4] = { AttributeKind::Enum, AttributeKind::Float, AttributeKind::Float, AttributeKind::Bool };
    for (unsigned int i = 0; i < 4; ++i)
    {
        const AttributeDefinition& d = s.GetAttributeByIndex(i);
        EXPECT_STREQ(d.fullKey.AsCStr(), keys[i]);
        EXPECT_TRUE(d.attribute_name == StringCRC(keys[i])) << keys[i];
        EXPECT_EQ(d.kind, kinds[i]) << keys[i];
        EXPECT_EQ(d.curveRole, i + 1) << keys[i];
    }
    EXPECT_FLOAT_EQ(s.GetAttributeByIndex(1).minimum_value, -20.0f);
    EXPECT_FLOAT_EQ(s.GetAttributeByIndex(1).maximum_value, 100.0f);
    EXPECT_FLOAT_EQ(s.GetAttributeByIndex(2).minimum_value, 0.0f);
    EXPECT_FLOAT_EQ(s.GetAttributeByIndex(2).maximum_value, 1.0f);

    ASSERT_EQ(s.GetCurveCount(), 1u);
    EXPECT_STREQ(s.GetCurve(0).fullKey.AsCStr(), "fit.water");
    EXPECT_TRUE(s.GetCurve(0).key == StringCRC("fit.water"));
    EXPECT_EQ(s.GetCurve(0).firstIndex, 0u);
    ASSERT_NE(s.FindCurve(StringCRC("fit.water")), nullptr);
    EXPECT_EQ(s.FindCurve(StringCRC("fit.water"))->firstIndex, 0u);
}

TEST(DiaAttributeCurveKind, ShapeEnumIdsMatchCurveShapeNamesAndOrder)
{
    const AttributeSchema s = SchemaFor(MakeCurveSidecarText("c", R"({"shape":"linear"})"));
    const AttributeDefinition& shape = s.GetAttributeByIndex(0);
    ASSERT_EQ(shape.enumIdCount, 7u);
    EXPECT_FLOAT_EQ(shape.minimum_value, 0.0f);
    EXPECT_FLOAT_EQ(shape.maximum_value, 6.0f);
    static_assert(static_cast<int>(Dia::Maths::CurveShape::kBell) == 6, "bell is the seventh shape");
    for (unsigned int i = 0; i < 7; ++i)
    {
        EXPECT_STREQ(s.GetEnumId(0, i).AsCStr(), kCurveShapeIds[i]);
        // the id text parses to the shape with the same ordinal
        Json::Value j;
        j["shape"] = kCurveShapeIds[i];
        EXPECT_EQ(static_cast<unsigned int>(Dia::Maths::ResponseCurve::LoadFromJson(j).GetShape()), i) << kCurveShapeIds[i];
    }
}

TEST(DiaAttributeCurveKind, AllShapesColumnDefaultsAreExact)
{
    for (const Expect& c : kCases)
    {
        SCOPED_TRACE(c.defaultJson);
        const AttributeSchema s = SchemaFor(MakeCurveSidecarText("c", c.defaultJson));
        EXPECT_FLOAT_EQ(Col(s, "c.shape"), c.shape);
        EXPECT_FLOAT_EQ(Col(s, "c.p"), c.p);
        EXPECT_FLOAT_EQ(Col(s, "c.w"), c.w);
        EXPECT_FLOAT_EQ(Col(s, "c.invert"), c.invert);
        // unused columns are exactly +0.0
        if (c.p == 0.0f) EXPECT_TRUE(Bits(Col(s, "c.p"), 0.0f));
        if (c.w == 0.0f) EXPECT_TRUE(Bits(Col(s, "c.w"), 0.0f));
    }
}

TEST(DiaAttributeCurveKind, NegativeZeroDefaultIsCanonicalisedToPositiveZero)
{
    // exponential k = -0.0 is in range; the stored column must be +0.0 bit for bit
    const AttributeSchema s = SchemaFor(MakeCurveSidecarText("c", R"({"shape":"exponential","k":-0.0})"));
    EXPECT_TRUE(Bits(Col(s, "c.p"), 0.0f));
    EXPECT_FALSE(std::signbit(Col(s, "c.p")));
}

TEST(DiaAttributeCurveKind, ShortAndFullySpelledFormsGiveIdenticalColumns)
{
    const AttributeSchema a = SchemaFor(MakeCurveSidecarText("c", R"({"shape":"quadratic"})"));
    const AttributeSchema b = SchemaFor(MakeCurveSidecarText("c", kQuadraticFull));
    ASSERT_EQ(a.GetAttributeCount(), b.GetAttributeCount());
    for (unsigned int i = 0; i < a.GetAttributeCount(); ++i)
        EXPECT_TRUE(Bits(a.GetAttributeByIndex(i).default_value, b.GetAttributeByIndex(i).default_value)) << i;
}

TEST(DiaAttributeCurveKind, InterleavedCurvesAndFloatsKeepIndicesAndFirstIndex)
{
    const AttributeSchema s = SchemaFor(MakeSidecarText({
        SidecarFloat("a", 0, 1, 0.5),
        SidecarCurve("c1", R"({"shape":"step"})"),
        SidecarFloat("b", 0, 10, 3),
        SidecarCurve("c2", R"({"shape":"bell","invert":true})"),
        SidecarInt("n", 0, 5, 2) }));
    ASSERT_EQ(s.GetAttributeCount(), 11u);
    const char* order[11] = { "a", "c1.shape", "c1.p", "c1.w", "c1.invert", "b", "c2.shape", "c2.p", "c2.w", "c2.invert", "n" };
    for (unsigned int i = 0; i < 11; ++i) EXPECT_STREQ(s.GetAttributeByIndex(i).fullKey.AsCStr(), order[i]) << i;
    EXPECT_EQ(s.GetAttributeByIndex(0).curveRole, 0u);
    EXPECT_EQ(s.GetAttributeByIndex(5).curveRole, 0u);
    EXPECT_EQ(s.GetAttributeByIndex(10).curveRole, 0u);

    ASSERT_EQ(s.GetCurveCount(), 2u);
    EXPECT_STREQ(s.GetCurve(0).fullKey.AsCStr(), "c1");
    EXPECT_EQ(s.GetCurve(0).firstIndex, 1u);
    EXPECT_STREQ(s.GetCurve(1).fullKey.AsCStr(), "c2");
    EXPECT_EQ(s.GetCurve(1).firstIndex, 6u);
    EXPECT_EQ(s.FindCurve(StringCRC("c2"))->firstIndex, 6u);

    EXPECT_FLOAT_EQ(Col(s, "c1.p"), 0.5f);
    EXPECT_FLOAT_EQ(Col(s, "c2.w"), 0.25f);
    EXPECT_FLOAT_EQ(Col(s, "c2.invert"), 1.0f);
    EXPECT_FLOAT_EQ(Col(s, "b"), 3.0f);
}

TEST(DiaAttributeCurveKind, FindCurveMissReturnsNull)
{
    const AttributeSchema s = SchemaFor(MakeSidecarText({ SidecarFloat("a", 0, 1, 0.5), SidecarCurve("c", R"({"shape":"sine"})") }));
    EXPECT_EQ(s.FindCurve(StringCRC("nope")), nullptr);
    EXPECT_EQ(s.FindCurve(StringCRC("a")), nullptr);          // a plain float is not a curve entry
    EXPECT_EQ(s.FindCurve(StringCRC("c.p")), nullptr);        // a column is not a curve entry
    const AttributeSchema none = SchemaFor(DragonSidecarText());
    EXPECT_EQ(none.GetCurveCount(), 0u);
    EXPECT_EQ(none.FindCurve(StringCRC("c")), nullptr);
}

TEST(DiaAttributeCurveKind, CopyConstructedSchemaKeepsCurvesAfterOriginalDestroyed)
{
    std::unique_ptr<AttributeSchema> original(new AttributeSchema(SchemaFor(MakeSidecarText({
        SidecarFloat("a", 0, 1, 0.5), SidecarCurve("c1", R"({"shape":"logistic"})"), SidecarCurve("c2", R"({"shape":"sine"})") }))));
    const AttributeSchema copy(*original);
    original.reset();
    ASSERT_EQ(copy.GetCurveCount(), 2u);
    EXPECT_STREQ(copy.GetCurve(1).fullKey.AsCStr(), "c2");
    ASSERT_NE(copy.FindCurve(StringCRC("c1")), nullptr);
    EXPECT_EQ(copy.FindCurve(StringCRC("c1"))->firstIndex, 1u);
    EXPECT_EQ(copy.FindCurve(StringCRC("c2"))->firstIndex, 5u);
    EXPECT_EQ(copy.GetAttributeCount(), 9u);
}

TEST(DiaAttributeCurveKind, AssignedSchemaReplacesCurvesAndSurvivesOriginal)
{
    AttributeSchema target = SchemaFor(MakeSidecarText({ SidecarCurve("old", R"({"shape":"sine"})") }));
    {
        const AttributeSchema src = SchemaFor(MakeSidecarText({ SidecarFloat("a", 0, 1, 0.5), SidecarCurve("c1", R"({"shape":"step"})") }));
        target = src;
    }
    ASSERT_EQ(target.GetCurveCount(), 1u);
    EXPECT_EQ(target.FindCurve(StringCRC("old")), nullptr);
    ASSERT_NE(target.FindCurve(StringCRC("c1")), nullptr);
    EXPECT_EQ(target.FindCurve(StringCRC("c1"))->firstIndex, 1u);

    AttributeSchema empty;
    target = empty;
    EXPECT_EQ(target.GetCurveCount(), 0u);
}

TEST(DiaAttributeCurveKind, FromValueSchemaRejectsBadDefaultNamingTheEntry)
{
    // The ValueSchema loader already validates, so build the ValueInfo by hand.
    Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(
        MakeCurveSidecarText("fit.water", R"({"shape":"linear"})").c_str(), "t.json");
    ASSERT_TRUE(r.mOk);
    const char* bad[] = { R"({"shape":"wobble"})", R"({"shape":"quadratic","exponent":0.0})", R"({"shape":"linear","exponent":2.0})",
                          R"({"shape":"bell","width":0.0})", R"({"shape":"step","threshold":"x"})", R"({"shape":"sine","invert":1})",
                          R"("quadratic")" };
    for (const char* b : bad)
    {
        SCOPED_TRACE(b);
        Json::Value v;
        Json::Reader reader;
        ASSERT_TRUE(reader.parse(b, v));
        r.mEntries[0].mDefaultCurve = v;
        AttributeSchema out;
        SchemaError err;
        EXPECT_FALSE(AttributeSchema::FromValueSchema(r, nullptr, out, err));
        EXPECT_STREQ(err.key.AsCStr(), "fit.water");
        EXPECT_EQ(out.GetAttributeCount(), 0u);
    }
}

TEST(DiaAttributeCurveKind, LoadBuildsBaseValuesReadBackThroughGetters)
{
    ParameterFile pf;
    ParamError err;
    const std::string text = MakeSidecarText({
        SidecarFloat("a", 0, 1, 0.5),
        SidecarCurve("c", R"({"shape":"bell","centre":0.25,"width":0.5,"invert":true})") });
    ASSERT_TRUE(pf.Load(text.c_str(), "t.json", nullptr, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();
    EXPECT_FLOAT_EQ(pf.Values().GetBaseValue(StringCRC("a")), 0.5f);
    EXPECT_FLOAT_EQ(pf.Values().GetBaseValue(StringCRC("c.shape")), 6.0f);
    EXPECT_FLOAT_EQ(pf.Values().GetBaseValue(StringCRC("c.p")), 0.25f);
    EXPECT_FLOAT_EQ(pf.Values().GetBaseValue(StringCRC("c.w")), 0.5f);
    EXPECT_FLOAT_EQ(pf.Values().GetBaseValue(StringCRC("c.invert")), 1.0f);
    EXPECT_EQ(pf.Values().GetAttributeCount(), 5u);
}

TEST(DiaAttributeCurveKind, LoadFaultInCurveDefaultNamesTheEntry)
{
    // A curve entry whose shape is unknown never reaches FromValueSchema through the loader; the file still names it.
    ParameterFile pf;
    ParamError err;
    const std::string text = MakeCurveSidecarText("fit.water", R"({"shape":"wobble"})");
    EXPECT_FALSE(pf.Load(text.c_str(), "t.json", nullptr, err));
    EXPECT_STREQ(err.key.AsCStr(), "fit.water");
    EXPECT_FALSE(pf.IsLoaded());
}

TEST(DiaAttributeCurveKind, ConstraintOnParamColumnIsCheckedOnDefaultsAndSet)
{
    const char* constraint = R"([{"a":"c.p","op":"<=","b":"lim"}])";
    ParameterFile pf;
    ParamError err;
    const std::string ok = MakeSidecarText({ SidecarCurve("c", R"({"shape":"bell"})"), SidecarFloat("lim", 0, 1, 0.8) }, constraint);
    ASSERT_TRUE(pf.Load(ok.c_str(), "t.json", nullptr, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();

    EXPECT_FALSE(pf.Set(StringCRC("c.p"), Json::Value(0.9), err));
    EXPECT_STREQ(err.key.AsCStr(), "c.p");
    EXPECT_FLOAT_EQ(pf.Values().GetBaseValue(StringCRC("c.p")), 0.5f);
    EXPECT_TRUE(pf.Set(StringCRC("c.p"), Json::Value(0.7), err));
    EXPECT_FLOAT_EQ(pf.Values().GetBaseValue(StringCRC("c.p")), 0.7f);

    // the default itself violates: bell centre 0.5 <= lim 0.2 fails on load
    ParameterFile bad;
    const std::string violated = MakeSidecarText({ SidecarCurve("c", R"({"shape":"bell"})"), SidecarFloat("lim", 0, 1, 0.2) }, constraint);
    EXPECT_FALSE(bad.Load(violated.c_str(), "t.json", nullptr, err));
}

TEST(DiaAttributeCurveKind, ConstraintOnWidthColumnWorks)
{
    ParameterFile pf;
    ParamError err;
    const std::string text = MakeSidecarText({ SidecarCurve("c", R"({"shape":"bell"})"), SidecarFloat("lim", 0, 1, 0.5) },
                                             R"([{"a":"c.w","op":"<","b":"lim"}])");
    ASSERT_TRUE(pf.Load(text.c_str(), "t.json", nullptr, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();
    EXPECT_FALSE(pf.Set(StringCRC("c.w"), Json::Value(0.75), err));
    EXPECT_TRUE(pf.Set(StringCRC("c.w"), Json::Value(0.125), err));
}

TEST(DiaAttributeCurveKind, ConstraintOnShapeOrInvertColumnIsRefused)
{
    const char* operands[] = { "c.shape", "c.invert" };
    for (const char* col : operands)
    {
        SCOPED_TRACE(col);
        const std::string constraint = std::string(R"([{"a":")") + col + R"(","op":"<=","b":"lim"}])";
        const std::string text = MakeSidecarText({ SidecarCurve("c", R"({"shape":"bell"})"), SidecarFloat("lim", 0, 10, 5) }, constraint.c_str());
        ParameterFile pf;
        ParamError err;
        EXPECT_FALSE(pf.Load(text.c_str(), "t.json", nullptr, err));
        EXPECT_FALSE(pf.IsLoaded());

        // and on the other side of the operator
        const std::string flipped = std::string(R"([{"a":"lim","op":">=","b":")") + col + R"("}])";
        const std::string text2 = MakeSidecarText({ SidecarCurve("c", R"({"shape":"bell"})"), SidecarFloat("lim", 0, 10, 5) }, flipped.c_str());
        ParameterFile pf2;
        EXPECT_FALSE(pf2.Load(text2.c_str(), "t.json", nullptr, err));
    }
}

TEST(DiaAttributeCurveKind, ConstraintOnUnknownCurveColumnIsRefused)
{
    ParameterFile pf;
    ParamError err;
    const std::string text = MakeSidecarText({ SidecarCurve("c", R"({"shape":"bell"})"), SidecarFloat("lim", 0, 10, 5) },
                                             R"([{"a":"c.x","op":"<=","b":"lim"}])");
    EXPECT_FALSE(pf.Load(text.c_str(), "t.json", nullptr, err));
}
