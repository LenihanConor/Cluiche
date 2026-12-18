// Suite: DiaAttributeCurveKind
// DiaAttribute curve kind (curve-kind tasks 9): schema expansion of `curve` entries into four columns,
// ParameterFile::Load of the defaults, constraint operands.

#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <DiaAttribute/AttributeSchema.h>
#include <DiaAttribute/CurveShapeTable.h>
#include <DiaAttribute/IAttributeObserver.h>
#include <DiaAttribute/ParameterFile.h>
#include <DiaAttribute/Testing/AttributeTestHelpers.h>
#include <DiaMaths/Core/ResponseCurve.h>
#include <DiaSaveGame/LoadContext.h>
#include <DiaSaveGame/SaveContext.h>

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

    Json::Value Obj(const char* text)
    {
        Json::Value v;
        Json::Reader r;
        EXPECT_TRUE(r.parse(text, v)) << text;
        return v;
    }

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

    EXPECT_FALSE(pf.Set(StringCRC("c"), Obj(R"({"shape":"bell","centre":0.9})"), err));
    EXPECT_STREQ(err.key.AsCStr(), "c.p");
    EXPECT_FLOAT_EQ(pf.Values().GetBaseValue(StringCRC("c.p")), 0.5f);
    EXPECT_TRUE(pf.Set(StringCRC("c"), Obj(R"({"shape":"bell","centre":0.7})"), err));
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
    EXPECT_FALSE(pf.Set(StringCRC("c"), Obj(R"({"shape":"bell","width":0.75})"), err));
    EXPECT_TRUE(pf.Set(StringCRC("c"), Obj(R"({"shape":"bell","width":0.125})"), err));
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

// ---------------------------------------------------------------------------------------------------------------
// ApplyPack / Set / CheckSet / Reload of curve keys (curve-kind task 10)
// ---------------------------------------------------------------------------------------------------------------
namespace
{
    std::string FitSidecar(const char* defaultJson = R"({"shape":"quadratic","exponent":3.0})")
    {
        return MakeSidecarText({ SidecarCurve("fit.water", defaultJson), SidecarFloat("other", 0, 10, 1) }, nullptr);
    }

    void LoadOrFail(ParameterFile& pf, const std::string& text)
    {
        ParamError err;
        ASSERT_TRUE(pf.Load(text.c_str(), "t.json", nullptr, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();
    }

    Json::Value PackOf(const char* body)
    {
        return Obj((std::string(R"({"format":"test.params","version":1,)") + body + "}").c_str());
    }

    std::vector<float> AllBase(const ParameterFile& pf)
    {
        std::vector<float> v;
        for (uint32_t i = 0; i < pf.Values().GetAttributeCount(); ++i) v.push_back(pf.Values().GetBaseValueByIndex(i));
        return v;
    }

    bool SameAll(const std::vector<float>& a, const std::vector<float>& b)
    {
        return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
    }

    float B(const ParameterFile& pf, const char* key) { return pf.Values().GetBaseValue(StringCRC(key)); }

    unsigned CountKey(const ParamWarnings& w, const char* key)
    {
        unsigned n = 0;
        for (unsigned i = 0; i < w.items.Size(); ++i) if (std::strcmp(w.items[i].key.AsCStr(), key) == 0) ++n;
        return n;
    }

    struct ChangeCounter : IAttributeObserver
    {
        std::vector<StringCRC> names;
        void OnAttributeChanged(const AttributeChangedEvent& e) override { names.push_back(e.attribute_name); }
    };

    void ExpectCurve(const ParameterFile& pf, float shape, float p, float w, float invert)
    {
        EXPECT_TRUE(Bits(B(pf, "fit.water.shape"), shape));
        EXPECT_TRUE(Bits(B(pf, "fit.water.p"), p)) << B(pf, "fit.water.p");
        EXPECT_TRUE(Bits(B(pf, "fit.water.w"), w)) << B(pf, "fit.water.w");
        EXPECT_TRUE(Bits(B(pf, "fit.water.invert"), invert));
    }
}

TEST(DiaAttributeCurveKind, PackReplacesWholeCurveWithShapeDefaultsForMissingMembers)
{
    ParameterFile pf; LoadOrFail(pf, FitSidecar());   // base: quadratic exponent 3
    ParamWarnings warn; ParamError err;
    ASSERT_TRUE(pf.ApplyPack(PackOf(R"("fit.water":{"shape":"quadratic"})"), warn, err));
    ExpectCurve(pf, 1.0f, 2.0f, 0.0f, 0.0f);   // exponent back to the shape default 2, not the base 3

    ASSERT_TRUE(pf.ApplyPack(PackOf(R"("fit.water":{"shape":"bell","width":0.125})"), warn, err));
    ExpectCurve(pf, 6.0f, 0.5f, 0.125f, 0.0f);   // centre default 0.5
    ASSERT_TRUE(pf.ApplyPack(PackOf(R"("fit.water":{"shape":"linear","invert":true})"), warn, err));
    ExpectCurve(pf, 0.0f, 0.0f, 0.0f, 1.0f);
}

TEST(DiaAttributeCurveKind, PackShapeChangeLeavesNoStaleP)
{
    ParameterFile pf; LoadOrFail(pf, FitSidecar(R"({"shape":"quadratic","exponent":9.0})"));
    ParamWarnings warn; ParamError err;
    ASSERT_TRUE(pf.ApplyPack(PackOf(R"("fit.water":{"shape":"sine"})"), warn, err));
    ExpectCurve(pf, 4.0f, 0.0f, 0.0f, 0.0f);
    ASSERT_TRUE(pf.ApplyPack(PackOf(R"("fit.water":{"shape":"bell"})"), warn, err));
    ExpectCurve(pf, 6.0f, 0.5f, 0.25f, 0.0f);
    ASSERT_TRUE(pf.ApplyPack(PackOf(R"("fit.water":{"shape":"step"})"), warn, err));
    ExpectCurve(pf, 5.0f, 0.5f, 0.0f, 0.0f);   // width of the bell does not leak
}

TEST(DiaAttributeCurveKind, PackStructuralFaultsDropEntryWithOneWarningAndOtherKeysApply)
{
    const char* faults[] = {
        R"("fit.water":5)",
        R"("fit.water":[1,2])",
        R"("fit.water":{"exponent":2.0})",
        R"("fit.water":{"shape":3})",
        R"("fit.water":{"shape":"wobble"})",
        R"("fit.water":{"shape":"bell","exponent":2.0})",
        R"("fit.water":{"shape":"linear","p":1.0})",
        R"("fit.water":{"shape":"quadratic","exponent":"big"})",
        R"("fit.water":{"shape":"quadratic","exponent":true})",
        R"("fit.water":{"shape":"quadratic","invert":1})",
        R"("fit.water":{"shape":"quadratic","bogus":1})",
    };
    for (const char* f : faults)
    {
        SCOPED_TRACE(f);
        ParameterFile pf; LoadOrFail(pf, FitSidecar());
        ParamWarnings warn; ParamError err;
        const std::string body = std::string(f) + R"(,"other":7)";
        ASSERT_TRUE(pf.ApplyPack(PackOf(body.c_str()), warn, err)) << err.reason.AsCStr();
        ExpectCurve(pf, 1.0f, 3.0f, 0.0f, 0.0f);   // curve untouched
        EXPECT_FLOAT_EQ(B(pf, "other"), 7.0f);
        EXPECT_EQ(CountKey(warn, "fit.water"), 1u);
    }
}

TEST(DiaAttributeCurveKind, PackRangeViolationClampsWithWarning)
{
    struct Case { const char* json; float shape, p, w; };
    const Case cases[] = {
        { R"({"shape":"quadratic","exponent":99})",            1, 16.0f,  0.0f },
        { R"({"shape":"quadratic","exponent":0})",             1, 0.001f, 0.0f },
        { R"({"shape":"quadratic","exponent":-4})",            1, 0.001f, 0.0f },
        { R"({"shape":"exponential","k":-50})",                2, -20.0f, 0.0f },
        { R"({"shape":"logistic","steepness":500})",           3, 100.0f, 0.0f },
        { R"({"shape":"step","threshold":1.5})",               5, 1.0f,   0.0f },
        { R"({"shape":"bell","centre":-1,"width":0})",         6, 0.0f,   0.001f },
        { R"({"shape":"bell","centre":0.5,"width":3})",        6, 0.5f,   1.0f },
    };
    for (const Case& c : cases)
    {
        SCOPED_TRACE(c.json);
        ParameterFile pf; LoadOrFail(pf, FitSidecar());
        ParamWarnings warn; ParamError err;
        const std::string body = std::string(R"("fit.water":)") + c.json;
        ASSERT_TRUE(pf.ApplyPack(PackOf(body.c_str()), warn, err));
        ExpectCurve(pf, c.shape, c.p, c.w, 0.0f);
        EXPECT_GE(CountKey(warn, "fit.water"), 1u);
    }
}

TEST(DiaAttributeCurveKind, PackNamingColumnKeyIsRefusedWithWarning)
{
    const char* cols[] = { "fit.water.shape", "fit.water.p", "fit.water.w", "fit.water.invert" };
    for (const char* col : cols)
    {
        SCOPED_TRACE(col);
        ParameterFile pf; LoadOrFail(pf, FitSidecar());
        ParamWarnings warn; ParamError err;
        const std::string body = std::string("\"") + col + R"(":1,"other":4)";
        ASSERT_TRUE(pf.ApplyPack(PackOf(body.c_str()), warn, err));
        ExpectCurve(pf, 1.0f, 3.0f, 0.0f, 0.0f);
        EXPECT_FLOAT_EQ(B(pf, "other"), 4.0f);
        ASSERT_EQ(CountKey(warn, col), 1u);
        bool named = false;
        for (unsigned i = 0; i < warn.items.Size(); ++i)
            if (std::strstr(warn.items[i].reason.AsCStr(), "set the curve key") != nullptr && std::strstr(warn.items[i].reason.AsCStr(), "fit.water") != nullptr) named = true;
        EXPECT_TRUE(named);
    }
}

TEST(DiaAttributeCurveKind, RejectedPackLeavesBaseValuesByteIdentical)
{
    const std::string text = MakeSidecarText({ SidecarCurve("fit.water", R"({"shape":"bell"})"), SidecarFloat("lim", 0, 1, 0.8) },
                                             R"([{"a":"fit.water.p","op":"<=","b":"lim"}])");
    ParameterFile pf; LoadOrFail(pf, text);
    const std::vector<float> before = AllBase(pf);
    ParamWarnings warn; ParamError err;
    // other key would apply, the curve breaks the constraint centre 0.9 > lim 0.8 -> whole pack rejected
    EXPECT_FALSE(pf.ApplyPack(PackOf(R"("lim":0.8,"fit.water":{"shape":"bell","centre":0.9})"), warn, err));
    EXPECT_STREQ(err.key.AsCStr(), "fit.water.p");
    EXPECT_TRUE(SameAll(before, AllBase(pf)));
}

TEST(DiaAttributeCurveKind, SetValidChangeFiresOncePerChangedColumn)
{
    ParameterFile pf; LoadOrFail(pf, FitSidecar());   // quadratic exponent 3
    ChangeCounter obs;
    pf.Values().GetObserverSubject().Subscribe(&obs);
    ParamError err;

    // only p changes
    ASSERT_TRUE(pf.Set(StringCRC("fit.water"), Obj(R"({"shape":"quadratic","exponent":5})"), err)) << err.reason.AsCStr();
    ASSERT_EQ(obs.names.size(), 1u);
    EXPECT_TRUE(obs.names[0] == StringCRC("fit.water.p"));
    ExpectCurve(pf, 1.0f, 5.0f, 0.0f, 0.0f);

    // shape, p, w, invert all change (quadratic 5 -> bell 0.5/0.25 inverted)
    obs.names.clear();
    ASSERT_TRUE(pf.Set(StringCRC("fit.water"), Obj(R"({"shape":"bell","invert":true})"), err)) << err.reason.AsCStr();
    EXPECT_EQ(obs.names.size(), 4u);
    ExpectCurve(pf, 6.0f, 0.5f, 0.25f, 1.0f);

    // unchanged (same canonical columns, spelled differently) fires nothing
    obs.names.clear();
    ASSERT_TRUE(pf.Set(StringCRC("fit.water"), Obj(R"({"shape":"bell","centre":0.5,"width":0.25,"invert":true})"), err));
    EXPECT_TRUE(obs.names.empty());
    pf.Values().GetObserverSubject().Unsubscribe(&obs);
}

TEST(DiaAttributeCurveKind, SetAndCheckSetRejectFaultsAlikeAndChangeNothing)
{
    struct Case { const char* key; const char* json; const char* named; };
    const Case cases[] = {
        { "fit.water",       "5",                                          "fit.water" },
        { "fit.water",       R"({"exponent":2})",                          "fit.water" },
        { "fit.water",       R"({"shape":"wobble"})",                      "fit.water" },
        { "fit.water",       R"({"shape":"bell","exponent":2})",           "fit.water" },
        { "fit.water",       R"({"shape":"quadratic","exponent":"x"})",    "fit.water" },
        { "fit.water",       R"({"shape":"quadratic","invert":1})",        "fit.water" },
        { "fit.water",       R"({"shape":"quadratic","exponent":99})",     "fit.water" },
        { "fit.water",       R"({"shape":"quadratic","exponent":0})",      "fit.water" },
        { "fit.water",       R"({"shape":"bell","width":0})",              "fit.water" },
        { "fit.water.p",     R"({"shape":"quadratic"})",                   "fit.water" },
        { "fit.water.p",     "2",                                          "fit.water" },
        { "fit.water.invert","true",                                       "fit.water" },
        { "nope",            R"({"shape":"quadratic"})",                   "nope" },
        { "other",           R"({"shape":"quadratic"})",                   "other" },
    };
    for (const Case& c : cases)
    {
        SCOPED_TRACE(std::string(c.key) + " = " + c.json);
        ParameterFile pf; LoadOrFail(pf, FitSidecar());
        ChangeCounter obs;
        pf.Values().GetObserverSubject().Subscribe(&obs);
        const std::vector<float> before = AllBase(pf);
        const Json::Value val = Obj(c.json);
        ParamError checkErr, setErr;
        EXPECT_FALSE(pf.CheckSet(StringCRC(c.key), val, checkErr));
        EXPECT_FALSE(pf.Set(StringCRC(c.key), val, setErr));
        EXPECT_TRUE(SameAll(before, AllBase(pf)));
        EXPECT_TRUE(obs.names.empty());
        EXPECT_NE(std::strstr(setErr.reason.AsCStr(), c.named) != nullptr ? c.named : std::strstr(setErr.key.AsCStr(), c.named), nullptr);
        EXPECT_STREQ(setErr.key.AsCStr(), checkErr.key.AsCStr());
        EXPECT_STREQ(setErr.reason.AsCStr(), checkErr.reason.AsCStr());
        pf.Values().GetObserverSubject().Unsubscribe(&obs);
    }
}

TEST(DiaAttributeCurveKind, CheckSetVerdictEqualsSetVerdictForValidInputsAndAppliesNothing)
{
    const char* goods[] = {
        R"({"shape":"linear"})", R"({"shape":"bell","centre":0.3,"width":0.5,"invert":true})",
        R"({"shape":"quadratic","exponent":16})", R"({"shape":"exponential","k":-20})" };
    for (const char* g : goods)
    {
        SCOPED_TRACE(g);
        ParameterFile pf; LoadOrFail(pf, FitSidecar());
        const std::vector<float> before = AllBase(pf);
        ParamError e1, e2;
        const Json::Value v = Obj(g);
        EXPECT_TRUE(pf.CheckSet(StringCRC("fit.water"), v, e1));
        EXPECT_TRUE(SameAll(before, AllBase(pf)));
        EXPECT_TRUE(pf.Set(StringCRC("fit.water"), v, e2));
        EXPECT_FALSE(SameAll(before, AllBase(pf)));
    }
    ParameterFile unloaded; ParamError e;
    EXPECT_FALSE(unloaded.CheckSet(StringCRC("fit.water"), Obj(R"({"shape":"linear"})"), e));
}

TEST(DiaAttributeCurveKind, SetCurveHonoursConstraintsAndNamesColumn)
{
    const std::string text = MakeSidecarText({ SidecarCurve("c", R"({"shape":"bell"})"), SidecarFloat("lim", 0, 1, 0.8) },
                                             R"([{"a":"c.p","op":"<=","b":"lim"}])");
    ParameterFile pf; LoadOrFail(pf, text);
    ParamError err;
    EXPECT_FALSE(pf.CheckSet(StringCRC("c"), Obj(R"({"shape":"bell","centre":0.95})"), err));
    EXPECT_STREQ(err.key.AsCStr(), "c.p");
    EXPECT_STREQ(err.otherKey.AsCStr(), "lim");
}

TEST(DiaAttributeCurveKind, ReloadEqualsFreshLoadPlusPacksSetDiscardedModifierKept)
{
    const std::string text = FitSidecar();
    const Json::Value pack = PackOf(R"("fit.water":{"shape":"bell","centre":0.25},"other":3)");
    const Json::Value* packs[] = { &pack };

    ParameterFile pf; LoadOrFail(pf, text);
    ParamError err; ParamWarnings warn;
    ASSERT_TRUE(pf.Set(StringCRC("fit.water"), Obj(R"({"shape":"sine"})"), err));
    AttributeModifier mod{};
    mod.modifier_name = StringCRC("boost");
    mod.attribute_name = StringCRC("fit.water.p");
    mod.operation = ModifierOperation::Add;
    mod.value = 0.125f;
    ASSERT_TRUE(pf.Values().AddModifier(mod).IsValid());

    ASSERT_TRUE(pf.Reload(text.c_str(), packs, 1, warn, err)) << err.reason.AsCStr();

    ParameterFile fresh; LoadOrFail(fresh, text);
    ParamWarnings w2;
    ASSERT_TRUE(fresh.ApplyPack(pack, w2, err));
    EXPECT_TRUE(SameAll(AllBase(fresh), AllBase(pf)));
    ExpectCurve(pf, 6.0f, 0.25f, 0.25f, 0.0f);
    EXPECT_EQ(pf.Values().GetModifierCountForAttribute(StringCRC("fit.water.p")), 1u);
    EXPECT_FLOAT_EQ(pf.Values().GetValue(StringCRC("fit.water.p")), 0.375f);
}

// ---------------------------------------------------------------------------------------------------------------
// Output side (curve-kind task 11): GetCurve, CurveToJson, ToJson, Hash, SchemaHash, save round trip (AC 14-16)
// ---------------------------------------------------------------------------------------------------------------
namespace
{
    std::string ThreeSidecar(const char* waterDefault = R"({"shape":"bell"})", const char* label = "l", const char* desc = "d")
    {
        std::string curve = SidecarCurve("fit.water", waterDefault);
        auto rep = [&](const char* from, const char* to)
        {
            for (size_t at = curve.find(from); at != std::string::npos; at = curve.find(from, at + strlen(to)))
                curve.replace(at, strlen(from), to);
        };
        rep("\"label\":\"l\"", (std::string("\"label\":\"") + label + "\"").c_str());
        rep("\"description\":\"d\"", (std::string("\"description\":\"") + desc + "\"").c_str());
        return MakeSidecarText({ curve, SidecarCurve("fit.heat", R"({"shape":"quadratic","exponent":3.0,"invert":true})"),
                                 SidecarFloat("other", 0, 10, 1) }, nullptr);
    }

    const char* kSevenShapes[7] =
    {
        R"({"shape":"linear","invert":true})",
        R"({"shape":"quadratic","exponent":5.5})",
        R"({"shape":"exponential","k":-7.25})",
        R"({"shape":"logistic","steepness":33.5})",
        R"({"shape":"sine"})",
        R"({"shape":"step","threshold":0.125,"invert":true})",
        R"({"shape":"bell","centre":0.75,"width":0.0625})",
    };
}

TEST(DiaAttributeCurveKind, GetCurveBuildsFromBaseValuesAndRefusesNonCurves)
{
    ParameterFile pf; LoadOrFail(pf, ThreeSidecar());
    Dia::Maths::ResponseCurve c;
    ASSERT_TRUE(pf.GetCurve(StringCRC("fit.water"), c));
    EXPECT_EQ(c.GetShape(), Dia::Maths::CurveShape::kBell);
    EXPECT_FLOAT_EQ(c.GetParam(), 0.5f);
    EXPECT_FLOAT_EQ(c.GetWidth(), 0.25f);
    EXPECT_FALSE(c.GetInvert());

    // Modifiers are excluded: a modifier on .p does not change GetCurve.
    AttributeModifier mod{};
    mod.modifier_name = StringCRC("boost"); mod.attribute_name = StringCRC("fit.water.p");
    mod.operation = ModifierOperation::Add; mod.value = 0.25f;
    ASSERT_TRUE(pf.Values().AddModifier(mod).IsValid());
    ASSERT_TRUE(pf.GetCurve(StringCRC("fit.water"), c));
    EXPECT_FLOAT_EQ(c.GetParam(), 0.5f);

    ASSERT_TRUE(pf.GetCurve(StringCRC("fit.heat"), c));
    EXPECT_EQ(c.GetShape(), Dia::Maths::CurveShape::kQuadratic);
    EXPECT_TRUE(c.GetInvert());

    EXPECT_FALSE(pf.GetCurve(StringCRC("other"), c));
    EXPECT_FALSE(pf.GetCurve(StringCRC("nope"), c));
    EXPECT_FALSE(pf.GetCurve(StringCRC("fit.water.p"), c));
}

TEST(DiaAttributeCurveKind, CurveToJsonUsesShapeMemberNamesAndAlwaysWritesInvert)
{
    using Dia::Maths::ResponseCurve; using Dia::Maths::CurveShape;
    const Json::Value lin = ParameterFile::CurveToJson(ResponseCurve::FromParts(CurveShape::kLinear, 0, 0, false));
    EXPECT_EQ(lin, Obj(R"({"shape":"linear","invert":false})"));
    const Json::Value bell = ParameterFile::CurveToJson(ResponseCurve::FromParts(CurveShape::kBell, 0.25f, 0.125f, true));
    EXPECT_EQ(bell, Obj(R"({"shape":"bell","centre":0.25,"width":0.125,"invert":true})"));
    const Json::Value ex = ParameterFile::CurveToJson(ResponseCurve::FromParts(CurveShape::kExponential, -6.5f, 0, false));
    EXPECT_EQ(ex, Obj(R"({"shape":"exponential","k":-6.5,"invert":false})"));
    // Usable on an unloaded instance too.
    ParameterFile unloaded;
    EXPECT_EQ(unloaded.CurveToJson(ResponseCurve::FromParts(CurveShape::kStep, 0.75f, 0, false)),
              Obj(R"({"shape":"step","threshold":0.75,"invert":false})"));
}

TEST(DiaAttributeCurveKind, ToJsonFullEmitsOneObjectPerCurveAndNoColumnKeys)
{
    ParameterFile pf; LoadOrFail(pf, ThreeSidecar());
    const Json::Value full = pf.ToJson(JsonShape::Full);
    EXPECT_EQ(full["fit.water"], Obj(R"({"shape":"bell","centre":0.5,"width":0.25,"invert":false})"));
    EXPECT_EQ(full["fit.heat"], Obj(R"({"shape":"quadratic","exponent":3.0,"invert":true})"));
    EXPECT_FALSE(full.isMember("fit.water.shape"));
    EXPECT_FALSE(full.isMember("fit.water.p"));
    EXPECT_FALSE(full.isMember("fit.water.w"));
    EXPECT_FALSE(full.isMember("fit.water.invert"));
    EXPECT_FALSE(full.isMember("fit.heat.p"));
    EXPECT_TRUE(full.isMember("other"));
    // Full applied to a fresh load is the identity.
    ParameterFile fresh; LoadOrFail(fresh, ThreeSidecar());
    ParamWarnings w; ParamError err;
    ASSERT_TRUE(fresh.ApplyPack(full, w, err));
    EXPECT_EQ(w.items.Size(), 0u);
    EXPECT_TRUE(SameAll(AllBase(pf), AllBase(fresh)));
}

TEST(DiaAttributeCurveKind, ToJsonDiffOmitsUnchangedCurvesAndEmitsWholeObjectOnAnyColumnChange)
{
    ParameterFile pf; LoadOrFail(pf, ThreeSidecar());
    const Json::Value none = pf.ToJson(JsonShape::Diff);
    EXPECT_FALSE(none.isMember("fit.water"));
    EXPECT_FALSE(none.isMember("fit.heat"));

    ParamError err;
    ASSERT_TRUE(pf.Set(StringCRC("fit.water"), Obj(R"({"shape":"bell","centre":0.5,"width":0.25,"invert":true})"), err));   // invert only
    const Json::Value d = pf.ToJson(JsonShape::Diff);
    EXPECT_EQ(d["fit.water"], Obj(R"({"shape":"bell","centre":0.5,"width":0.25,"invert":true})"));
    EXPECT_FALSE(d.isMember("fit.heat"));
    EXPECT_FALSE(d.isMember("other"));
}

TEST(DiaAttributeCurveKind, DiffOutputIsAPackReproducingBaseValuesBitForBitForAllSevenShapes)
{
    for (int s = 0; s < 7; ++s)
    {
        const std::string text = ThreeSidecar();
        ParameterFile pf; LoadOrFail(pf, text);
        ParamError err;
        ASSERT_TRUE(pf.Set(StringCRC("fit.water"), Obj(kSevenShapes[s]), err)) << s << " " << err.reason.AsCStr();
        ASSERT_TRUE(pf.Set(StringCRC("other"), Json::Value(2.5), err));
        if (s % 2 == 0) ASSERT_TRUE(pf.Set(StringCRC("fit.heat"), Obj(kSevenShapes[6 - s]), err));

        const Json::Value diff = pf.ToJson(JsonShape::Diff);
        // Through text as well: the committed form of a pack.
        Json::Value reread; Json::Reader rd;
        ASSERT_TRUE(rd.parse(Json::FastWriter().write(diff), reread));

        ParameterFile fresh; LoadOrFail(fresh, text);
        ParamWarnings w;
        ASSERT_TRUE(fresh.ApplyPack(reread, w, err)) << err.reason.AsCStr();
        EXPECT_EQ(w.items.Size(), 0u) << s;
        EXPECT_TRUE(SameAll(AllBase(pf), AllBase(fresh))) << "shape index " << s;
    }
}

TEST(DiaAttributeCurveKind, HashChangesWithAnyColumnIsStableAndPinned)
{
    ParameterFile a, b; LoadOrFail(a, ThreeSidecar()); LoadOrFail(b, ThreeSidecar());
    EXPECT_EQ(a.Hash(), b.Hash());

    ParamError err;
    const uint64_t h0 = a.Hash();
    ASSERT_TRUE(a.Set(StringCRC("fit.water"), Obj(R"({"shape":"bell","centre":0.4,"width":0.25})"), err));
    const uint64_t hp = a.Hash(); EXPECT_NE(hp, h0);
    ASSERT_TRUE(a.Set(StringCRC("fit.water"), Obj(R"({"shape":"bell","centre":0.4,"width":0.5})"), err));
    const uint64_t hw = a.Hash(); EXPECT_NE(hw, hp);
    ASSERT_TRUE(a.Set(StringCRC("fit.water"), Obj(R"({"shape":"bell","centre":0.4,"width":0.5,"invert":true})"), err));
    const uint64_t hi = a.Hash(); EXPECT_NE(hi, hw);

    // A shape change with an equal p: step threshold 0.5 vs bell centre 0.5 (w differs too), so use two shapes sharing p and w=0.
    ParameterFile c; LoadOrFail(c, ThreeSidecar());
    ASSERT_TRUE(c.Set(StringCRC("fit.water"), Obj(R"({"shape":"step","threshold":0.5})"), err));
    ParameterFile d; LoadOrFail(d, ThreeSidecar());
    ASSERT_TRUE(d.Set(StringCRC("fit.water"), Obj(R"({"shape":"logistic","steepness":0.5})"), err));
    EXPECT_NE(c.Hash(), d.Hash());

    // Cross-process pin for the fixed curve file (defaults).
    // Pinned: FNV-1a 64 over the float32 LE bytes of the 12 base values (fit.water bell 0.5/0.25, fit.heat quadratic 3, other 1).
    EXPECT_EQ(b.Hash(), 0x412f5e236adbe22bull);
}

TEST(DiaAttributeCurveKind, SchemaHashTracksCurveDefaultAndShapeButNotPresentation)
{
    ParameterFile base, relabel, newDefault, newShape, sameShapeNewMember;
    LoadOrFail(base, ThreeSidecar());
    LoadOrFail(relabel, ThreeSidecar(R"({"shape":"bell"})", "Another label", "Another description"));
    LoadOrFail(newDefault, ThreeSidecar(R"({"shape":"bell","centre":0.6})"));
    LoadOrFail(newShape, ThreeSidecar(R"({"shape":"step","threshold":0.5})"));
    LoadOrFail(sameShapeNewMember, ThreeSidecar(R"({"shape":"bell","width":0.5})"));
    EXPECT_EQ(base.SchemaHash(), relabel.SchemaHash());
    EXPECT_NE(base.SchemaHash(), newDefault.SchemaHash());
    EXPECT_NE(base.SchemaHash(), newShape.SchemaHash());
    EXPECT_NE(base.SchemaHash(), sameShapeNewMember.SchemaHash());
    ParameterFile inv; LoadOrFail(inv, ThreeSidecar(R"({"shape":"bell","invert":true})"));
    EXPECT_NE(base.SchemaHash(), inv.SchemaHash());

    // Pinned: layout in ParameterFile.cpp (curve entries add tag 'c', shape ordinal, p, w, invert).
    EXPECT_EQ(base.SchemaHash(), 0xbef546b01addbc25ull);
}

TEST(DiaAttributeCurveKind, SaveRoundTripRestoresColumnsModifiersAndHash)
{
    const std::string text = ThreeSidecar();
    ParameterFile src; LoadOrFail(src, text);
    ParamError err;
    ASSERT_TRUE(src.Set(StringCRC("fit.water"), Obj(R"({"shape":"logistic","steepness":33.5,"invert":true})"), err));
    AttributeModifier add{};
    add.modifier_name = StringCRC("boost"); add.attribute_name = StringCRC("fit.water.p");
    add.operation = ModifierOperation::Add; add.value = 2.0f; add.when_condition[0] = '\0';
    ASSERT_TRUE(src.Values().AddModifier(add).IsValid());

    Dia::SaveGame::SaveContext save;
    src.Values().Serialize(save);
    static char buf[Dia::SaveGame::SaveContext::kBufferSize];
    ASSERT_TRUE(save.Flush(buf, sizeof(buf)));
    Json::Value root; Json::Reader reader;
    ASSERT_TRUE(reader.parse(buf, root));

    ParameterFile dst; LoadOrFail(dst, text);
    ASSERT_NE(dst.Hash(), src.Hash());
    Dia::SaveGame::LoadContext load(root);
    dst.Values().Deserialize(load);

    EXPECT_TRUE(SameAll(AllBase(src), AllBase(dst)));
    EXPECT_EQ(dst.Hash(), src.Hash());
    ExpectCurve(dst, 3.0f, 33.5f, 0.0f, 1.0f);
    EXPECT_EQ(dst.Values().GetModifierCountForAttribute(StringCRC("fit.water.p")), 1u);
    EXPECT_FLOAT_EQ(dst.Values().GetValue(StringCRC("fit.water.p")), 35.5f);
    Dia::Maths::ResponseCurve c;
    ASSERT_TRUE(dst.GetCurve(StringCRC("fit.water"), c));
    EXPECT_EQ(c.GetShape(), Dia::Maths::CurveShape::kLogistic);
}

TEST(DiaAttributeCurveKind, DiffOfCurveFileMatchesPinnedPackText)
{
    // Inline pin of the same pack text as Conformance/data/curve-pack-to-json-diff.case.json (checked by the CLI).
    ParameterFile pf; LoadOrFail(pf, ThreeSidecar());
    ParamError err;
    ASSERT_TRUE(pf.Set(StringCRC("fit.water"), Obj(R"({"shape":"logistic","steepness":25.5})"), err));
    ASSERT_TRUE(pf.Set(StringCRC("other"), Json::Value(2.5), err));
    const Json::Value diff = pf.ToJson(JsonShape::Diff);
    const Json::Value expected = Obj(R"({"format":"test.params","version":1,"basedOn":"bef546b01addbc25",
        "fit.water":{"shape":"logistic","steepness":25.5,"invert":false},"other":2.5})");
    EXPECT_EQ(diff, expected) << "actual: " << Json::FastWriter().write(diff);

    ParameterFile fresh; LoadOrFail(fresh, ThreeSidecar());
    ParamWarnings w;
    ASSERT_TRUE(fresh.ApplyPack(expected, w, err));
    EXPECT_EQ(w.items.Size(), 0u);
    EXPECT_TRUE(SameAll(AllBase(pf), AllBase(fresh)));
}

// ---------------------------------------------------------------------------------------------------------------
// Exhaustive pass: edge cases around bounds, non-finite members, canonical zero, independence and schema change
// ---------------------------------------------------------------------------------------------------------------
namespace
{
    Json::Value CurveWithMember(const char* shape, const char* member, double v)
    {
        Json::Value o(Json::objectValue);
        o["shape"] = shape;
        o[member] = v;
        return o;
    }

    std::string TwoCurveSidecar()
    {
        return MakeSidecarText({ SidecarCurve("c1", R"({"shape":"bell","centre":0.25,"width":0.125})"),
                                 SidecarCurve("c2", R"({"shape":"quadratic","exponent":3.0,"invert":true})") }, nullptr);
    }
}

TEST(DiaAttributeCurveKind, BellBoundsAreAcceptedExactlyWithNoWarning)
{
    const char* ok[] = {
        R"({"shape":"bell","centre":0,"width":0.001})",
        R"({"shape":"bell","centre":1,"width":1})",
        R"({"shape":"bell","centre":0,"width":1})",
        R"({"shape":"bell","centre":1,"width":0.001})",
    };
    for (const char* j : ok)
    {
        SCOPED_TRACE(j);
        ParameterFile pf; LoadOrFail(pf, FitSidecar());
        ParamError err; ParamWarnings warn;
        const Json::Value v = Obj(j);
        EXPECT_TRUE(pf.CheckSet(StringCRC("fit.water"), v, err)) << err.reason.AsCStr();
        EXPECT_TRUE(pf.Set(StringCRC("fit.water"), v, err)) << err.reason.AsCStr();
        Dia::Maths::ResponseCurve c;
        ASSERT_TRUE(pf.GetCurve(StringCRC("fit.water"), c));
        EXPECT_FLOAT_EQ(c.GetParam(), static_cast<float>(v["centre"].asDouble()));
        EXPECT_FLOAT_EQ(c.GetWidth(), static_cast<float>(v["width"].asDouble()));

        ParameterFile pk; LoadOrFail(pk, FitSidecar());
        const std::string body = std::string(R"("fit.water":)") + j;
        ASSERT_TRUE(pk.ApplyPack(PackOf(body.c_str()), warn, err));
        EXPECT_EQ(CountKey(warn, "fit.water"), 0u);   // (the missing-basedOn staleness warning is keyed 'basedOn')
    }
}

TEST(DiaAttributeCurveKind, SetJustOutsideBellBoundsIsRefused)
{
    const char* bad[] = {
        R"({"shape":"bell","centre":-0.0001})", R"({"shape":"bell","centre":1.0001})",
        R"({"shape":"bell","width":0.0009})",   R"({"shape":"bell","width":1.0001})",
    };
    for (const char* j : bad)
    {
        SCOPED_TRACE(j);
        ParameterFile pf; LoadOrFail(pf, FitSidecar());
        const std::vector<float> before = AllBase(pf);
        ParamError err;
        EXPECT_FALSE(pf.Set(StringCRC("fit.water"), Obj(j), err));
        EXPECT_TRUE(SameAll(before, AllBase(pf)));
    }
}

TEST(DiaAttributeCurveKind, NonFiniteMemberInSetIsRefusedAndChangesNothing)
{
    const double nonFinite[] = { std::nan(""), std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity() };
    for (double nf : nonFinite)
    {
        SCOPED_TRACE(nf);
        ParameterFile pf; LoadOrFail(pf, FitSidecar());
        ChangeCounter obs;
        pf.Values().GetObserverSubject().Subscribe(&obs);
        const std::vector<float> before = AllBase(pf);
        ParamError e1, e2;
        const Json::Value v = CurveWithMember("quadratic", "exponent", nf);
        EXPECT_FALSE(pf.CheckSet(StringCRC("fit.water"), v, e1));
        EXPECT_FALSE(pf.Set(StringCRC("fit.water"), v, e2));
        EXPECT_STREQ(e2.key.AsCStr(), "fit.water");
        EXPECT_TRUE(SameAll(before, AllBase(pf)));
        EXPECT_TRUE(obs.names.empty());
        pf.Values().GetObserverSubject().Unsubscribe(&obs);
    }
}

TEST(DiaAttributeCurveKind, NanMemberInPackDropsTheEntryWithOneWarningAndOtherKeysApply)
{
    ParameterFile pf; LoadOrFail(pf, FitSidecar());
    Json::Value pack = PackOf(R"("other":7)");
    pack["fit.water"] = CurveWithMember("bell", "centre", std::nan(""));
    ParamWarnings warn; ParamError err;
    ASSERT_TRUE(pf.ApplyPack(pack, warn, err)) << err.reason.AsCStr();
    ExpectCurve(pf, 1.0f, 3.0f, 0.0f, 0.0f);   // untouched
    EXPECT_FLOAT_EQ(B(pf, "other"), 7.0f);
    EXPECT_EQ(CountKey(warn, "fit.water"), 1u);
}

TEST(DiaAttributeCurveKind, InfiniteMemberInPackIsARangeViolationAndClampsWithOneWarning)
{
    // Documented behaviour: only NaN is structural; +-inf is out of range, which clamps in a lenient pack.
    ParameterFile pos; LoadOrFail(pos, FitSidecar());
    ParameterFile neg; LoadOrFail(neg, FitSidecar());
    ParamWarnings w1, w2; ParamError err;
    Json::Value p1 = PackOf(R"("other":1)"); p1["fit.water"] = CurveWithMember("bell", "centre", std::numeric_limits<double>::infinity());
    Json::Value p2 = PackOf(R"("other":1)"); p2["fit.water"] = CurveWithMember("bell", "centre", -std::numeric_limits<double>::infinity());
    ASSERT_TRUE(pos.ApplyPack(p1, w1, err));
    ASSERT_TRUE(neg.ApplyPack(p2, w2, err));
    ExpectCurve(pos, 6.0f, 1.0f, 0.25f, 0.0f);
    ExpectCurve(neg, 6.0f, 0.0f, 0.25f, 0.0f);
    EXPECT_EQ(CountKey(w1, "fit.water"), 1u);
    EXPECT_EQ(CountKey(w2, "fit.water"), 1u);
}

TEST(DiaAttributeCurveKind, NegativeZeroMemberIsStoredAsPositiveZeroAndHashesEqual)
{
    struct Case { const char* shape; const char* member; };
    const Case cases[] = { { "step", "threshold" }, { "bell", "centre" }, { "exponential", "k" }, { "logistic", "steepness" } };
    for (const Case& c : cases)
    {
        SCOPED_TRACE(c.shape);
        ParameterFile neg; LoadOrFail(neg, FitSidecar());
        ParameterFile pos; LoadOrFail(pos, FitSidecar());
        ParameterFile viaPack; LoadOrFail(viaPack, FitSidecar());
        ParamError err; ParamWarnings warn;
        ASSERT_TRUE(neg.Set(StringCRC("fit.water"), CurveWithMember(c.shape, c.member, -0.0), err)) << err.reason.AsCStr();
        ASSERT_TRUE(pos.Set(StringCRC("fit.water"), CurveWithMember(c.shape, c.member, 0.0), err));
        Json::Value pack = PackOf(R"("other":1)");
        pack["fit.water"] = CurveWithMember(c.shape, c.member, -0.0);
        ASSERT_TRUE(viaPack.ApplyPack(pack, warn, err));

        EXPECT_TRUE(Bits(B(neg, "fit.water.p"), 0.0f)) << "p bits must be +0.0";
        EXPECT_FALSE(std::signbit(B(neg, "fit.water.p")));
        EXPECT_FALSE(std::signbit(B(viaPack, "fit.water.p")));
        EXPECT_EQ(neg.Hash(), pos.Hash());
        EXPECT_EQ(viaPack.Hash(), pos.Hash());
    }
}

TEST(DiaAttributeCurveKind, InvertGivenAsNumberIsRefusedInSetAndDroppedInPack)
{
    for (const char* j : { R"({"shape":"linear","invert":0})", R"({"shape":"linear","invert":1})", R"({"shape":"linear","invert":1.0})" })
    {
        SCOPED_TRACE(j);
        ParameterFile pf; LoadOrFail(pf, FitSidecar());
        ParamError err; ParamWarnings warn;
        EXPECT_FALSE(pf.Set(StringCRC("fit.water"), Obj(j), err));
        EXPECT_STREQ(err.key.AsCStr(), "fit.water");
        const std::string body = std::string(R"("fit.water":)") + j;
        ASSERT_TRUE(pf.ApplyPack(PackOf(body.c_str()), warn, err));
        EXPECT_EQ(CountKey(warn, "fit.water"), 1u);
        ExpectCurve(pf, 1.0f, 3.0f, 0.0f, 0.0f);
    }
}

TEST(DiaAttributeCurveKind, ScalarOrStringForCurveKeyIsDroppedWithOneWarningNamingTheKey)
{
    for (const char* v : { "0.5", "\"bell\"", "true", "null" })
    {
        SCOPED_TRACE(v);
        ParameterFile pf; LoadOrFail(pf, FitSidecar());
        const std::vector<float> beforeCurve = AllBase(pf);
        ParamWarnings warn; ParamError err;
        const std::string body = std::string(R"("fit.water":)") + v + R"(,"other":2)";
        ASSERT_TRUE(pf.ApplyPack(PackOf(body.c_str()), warn, err));
        ExpectCurve(pf, 1.0f, 3.0f, 0.0f, 0.0f);
        EXPECT_FLOAT_EQ(B(pf, "other"), 2.0f);
        EXPECT_EQ(CountKey(warn, "fit.water"), 1u);
    }
}

TEST(DiaAttributeCurveKind, TwoCurvesAreIndependentInSetHashAndDiff)
{
    ParameterFile pf; LoadOrFail(pf, TwoCurveSidecar());
    ParameterFile base; LoadOrFail(base, TwoCurveSidecar());
    ParamError err;
    ChangeCounter obs;
    pf.Values().GetObserverSubject().Subscribe(&obs);

    ASSERT_TRUE(pf.Set(StringCRC("c1"), Obj(R"({"shape":"sine"})"), err));
    // c2 columns untouched
    for (const char* k : { "c2.shape", "c2.p", "c2.w", "c2.invert" })
        EXPECT_TRUE(Bits(B(pf, k), B(base, k))) << k;
    for (const StringCRC& n : obs.names)
        EXPECT_TRUE(n == StringCRC("c1.shape") || n == StringCRC("c1.p") || n == StringCRC("c1.w"));
    const uint64_t afterC1 = pf.Hash();
    EXPECT_NE(afterC1, base.Hash());

    ASSERT_TRUE(pf.Set(StringCRC("c2"), Obj(R"({"shape":"quadratic","exponent":3.0,"invert":false})"), err));
    EXPECT_NE(pf.Hash(), afterC1);
    // c1 columns still the sine set
    EXPECT_TRUE(Bits(B(pf, "c1.shape"), 4.0f));
    EXPECT_TRUE(Bits(B(pf, "c1.p"), 0.0f));

    // Equal edits on distinct curves hash differently (columns sit at different indices).
    ParameterFile a; LoadOrFail(a, TwoCurveSidecar());
    ParameterFile b; LoadOrFail(b, TwoCurveSidecar());
    ASSERT_TRUE(a.Set(StringCRC("c1"), Obj(R"({"shape":"step","threshold":0.9})"), err));
    ASSERT_TRUE(b.Set(StringCRC("c2"), Obj(R"({"shape":"step","threshold":0.9})"), err));
    EXPECT_NE(a.Hash(), b.Hash());

    // Diff names only the changed curve.
    const Json::Value d = a.ToJson(JsonShape::Diff);
    EXPECT_TRUE(d.isMember("c1"));
    EXPECT_FALSE(d.isMember("c2"));
    pf.Values().GetObserverSubject().Unsubscribe(&obs);
}

TEST(DiaAttributeCurveKind, CurveBesideMapEntryKeepsIndicesAndMapColumns)
{
    FixtureMapKeySource keys;
    const std::string text = MakeSidecarText({
        SidecarFloat("a", 0, 1, 0.5),
        SidecarMap("m.temp", 0, 1, R"({"TemperateForest":0.5,"Desert":0.8,"Tundra":0.1})"),
        SidecarCurve("c", R"({"shape":"bell","centre":0.3,"width":0.2})"),
        SidecarFloat("z", 0, 10, 4) }, nullptr);
    ParameterFile pf; ParamError err;
    ASSERT_TRUE(pf.Load(text.c_str(), "t.json", &keys, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();

    // a, 3 map columns, 4 curve columns, z
    ASSERT_EQ(pf.Values().GetAttributeCount(), 9u);
    const AttributeSchema& s = pf.Schema();
    ASSERT_EQ(s.GetCurveCount(), 1u);
    EXPECT_EQ(s.GetCurve(0).firstIndex, 4u);
    EXPECT_EQ(s.GetAttributeByIndex(4).curveRole, 1u);
    EXPECT_EQ(s.GetAttributeByIndex(7).curveRole, 4u);
    for (unsigned i : { 0u, 1u, 2u, 3u, 8u }) EXPECT_EQ(s.GetAttributeByIndex(i).curveRole, 0u) << i;

    // Curve set leaves map and scalars alone; map set leaves curve alone.
    const float aBefore = B(pf, "a"), zBefore = B(pf, "z");
    ASSERT_TRUE(pf.Set(StringCRC("c"), Obj(R"({"shape":"step","threshold":0.9})"), err));
    EXPECT_FLOAT_EQ(B(pf, "a"), aBefore);
    EXPECT_FLOAT_EQ(B(pf, "z"), zBefore);
    EXPECT_FLOAT_EQ(B(pf, "m.temp.Desert"), 0.8f);

    ASSERT_TRUE(pf.Set(StringCRC("m.temp.Desert"), Json::Value(0.25), err)) << err.reason.AsCStr();
    EXPECT_FLOAT_EQ(B(pf, "c.p"), 0.9f);
    EXPECT_FLOAT_EQ(B(pf, "m.temp.Desert"), 0.25f);

    // Diff round trip carries both.
    ParameterFile fresh; ASSERT_TRUE(fresh.Load(text.c_str(), "t.json", &keys, err));
    ParamWarnings w;
    ASSERT_TRUE(fresh.ApplyPack(pf.ToJson(JsonShape::Diff), w, err));
    EXPECT_EQ(w.items.Size(), 0u);
    EXPECT_TRUE(SameAll(AllBase(pf), AllBase(fresh)));
}

TEST(DiaAttributeCurveKind, ReloadThatRemovesACurveWarnsPerOrphanedModifierColumn)
{
    // Reload takes the sidecar text, so a reload can change the schema.
    ParameterFile pf; LoadOrFail(pf, FitSidecar());
    AttributeModifier mod{};
    mod.modifier_name = StringCRC("boost");
    mod.operation = ModifierOperation::Add;
    mod.value = 0.5f;
    mod.attribute_name = StringCRC("fit.water.p");
    ASSERT_TRUE(pf.Values().AddModifier(mod).IsValid());
    mod.modifier_name = StringCRC("boost2");
    mod.attribute_name = StringCRC("fit.water.w");
    ASSERT_TRUE(pf.Values().AddModifier(mod).IsValid());
    mod.modifier_name = StringCRC("boostOther");
    mod.attribute_name = StringCRC("other");
    ASSERT_TRUE(pf.Values().AddModifier(mod).IsValid());

    const std::string noCurve = MakeSidecarText({ SidecarFloat("other", 0, 10, 1) }, nullptr);
    ParamWarnings warn; ParamError err;
    ASSERT_TRUE(pf.Reload(noCurve.c_str(), nullptr, 0, warn, err)) << err.reason.AsCStr();

    EXPECT_EQ(pf.Values().GetAttributeCount(), 1u);
    EXPECT_EQ(pf.Schema().GetCurveCount(), 0u);
    EXPECT_EQ(CountKey(warn, "fit.water.p"), 1u);
    EXPECT_EQ(CountKey(warn, "fit.water.w"), 1u);
    EXPECT_EQ(CountKey(warn, "fit.water.shape"), 0u);   // no modifier there, no warning
    EXPECT_EQ(CountKey(warn, "other"), 0u);
    EXPECT_EQ(pf.Values().GetModifierCountForAttribute(StringCRC("other")), 1u);   // survivor keeps its modifier
    Dia::Maths::ResponseCurve c;
    EXPECT_FALSE(pf.GetCurve(StringCRC("fit.water"), c));
}
