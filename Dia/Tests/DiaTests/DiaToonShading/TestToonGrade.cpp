// TestToonGrade.cpp - Colour and Surface Task 3 (AC 4, AC 5, AC 7 for toonBandGrade / toonGradeCrossFade) against the
// CPU reference of toon/grade.sh, plus the BandGradeParams / GradePresetsParams convention (sidecar defaults == struct
// defaults, Pack layout, range clamp).

#include <gtest/gtest.h>

#include <DiaToonShading/BandGradeParams.h>
#include <DiaToonShading/GradePresetsParams.h>
#include <DiaToonShading/Testing/GradeReference.h>

#include <DiaCore/Json/external/json/json.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace Dia::ToonShading;
using namespace Dia::ToonShading::Reference;
using Dia::Attribute::ParamError;
using Dia::Core::StringCRC;

namespace
{
    std::string ReadSidecar(const char* rel)
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / rel;
            if (std::filesystem::is_regular_file(candidate, ec))
            {
                std::ifstream in(candidate, std::ios::binary);
                std::stringstream ss;
                ss << in.rdbuf();
                return ss.str();
            }
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        ADD_FAILURE() << "sidecar not found: " << rel;
        return std::string();
    }

    const std::string& BandText() { static const std::string t = ReadSidecar("Dia/DiaToonShading/Testing/Data/band_grade_params.schema.json"); return t; }
    const std::string& PresetText() { static const std::string t = ReadSidecar("Dia/DiaToonShading/Testing/Data/grade_presets_params.schema.json"); return t; }

    constexpr float k1 = 1.0f / 255.0f;

    // HSL saturation of a colour.
    float Sat(ToonVec3 c)
    {
        const float mx = std::max(c.x, std::max(c.y, c.z)), mn = std::min(c.x, std::min(c.y, c.z));
        const float l = 0.5f * (mx + mn), d = 1.0f - std::fabs(2.0f * l - 1.0f);
        return d <= 1e-6f ? 0.0f : (mx - mn) / d;
    }

    void ExpectColour(ToonVec3 c, ToonVec3 e, float eps)
    {
        EXPECT_NEAR(c.x, e.x, eps); EXPECT_NEAR(c.y, e.y, eps); EXPECT_NEAR(c.z, e.z, eps);
    }

    // Four bands at 0.2/0.4/0.6/0.8 with changes -0.1/-0.2/+0.1/-0.3, transition width 0.04.
    BandGradeParams Bands()
    {
        BandGradeParams p;
        p.threshold0 = 0.2f; p.threshold1 = 0.4f; p.threshold2 = 0.6f; p.threshold3 = 0.8f;
        p.sat0 = -0.1f; p.sat1 = -0.2f; p.sat2 = 0.1f; p.sat3 = -0.3f;
        p.width = 0.04f;
        return p;
    }

    const ToonVec3 kBase = { 0.8f, 0.4f, 0.4f };   // HSL saturation 0.5
    const ToonVec3 kBare = { 0.9f, 0.9f, 0.95f };
}

// ---- Band grade (AC 4) ------------------------------------------------------------------------------------------

TEST(ToonBandGrade, SaturationInsideEachBandMatchesTheBandsChange)   // AC 4
{
    const BandGradeParams p = Bands();
    const float s0 = Sat(kBase);
    EXPECT_NEAR(s0, 0.5f, 1e-5f);
    struct Case { float value; float change; };
    const Case cases[] = { { 0.05f, 0.0f }, { 0.3f, -0.1f }, { 0.5f, -0.2f }, { 0.7f, 0.1f }, { 0.95f, -0.3f } };
    for (const Case& c : cases)
    {
        const ToonVec3 o = ToonBandGrade(kBase, c.value, kBare, p);
        EXPECT_NEAR(Sat(o), s0 + c.change, k1) << c.value;
    }
}

TEST(ToonBandGrade, OutputIsContinuousAcrossEveryThreshold)   // AC 4
{
    const BandGradeParams p = Bands();
    ToonVec3 prev = ToonBandGrade(kBase, 0.0f, kBare, p);
    const float step = 0.0005f;
    for (float v = step; v <= 1.0f; v += step)
    {
        const ToonVec3 o = ToonBandGrade(kBase, v, kBare, p);
        // The biggest band step is 0.3 of saturation spread over a 0.04 wide transition: Lipschitz well under 0.05 per step.
        EXPECT_LT(std::fabs(o.x - prev.x), 0.05f) << v;
        EXPECT_LT(std::fabs(o.y - prev.y), 0.05f) << v;
        EXPECT_LT(std::fabs(o.z - prev.z), 0.05f) << v;
        prev = o;
    }
    // Exactly at a threshold the change is half way between the two adjacent bands.
    EXPECT_NEAR(Sat(ToonBandGrade(kBase, 0.4f, kBare, p)), Sat(kBase) - 0.15f, k1);
}

TEST(ToonBandGrade, WidthZeroIsAHardStepAtTheThreshold)
{
    BandGradeParams p = Bands();
    p.width = 0.0f;
    EXPECT_NEAR(Sat(ToonBandGrade(kBase, 0.3999f, kBare, p)), 0.5f - 0.1f, k1);
    EXPECT_NEAR(Sat(ToonBandGrade(kBase, 0.4f, kBare, p)), 0.5f - 0.2f, k1);
    EXPECT_NEAR(Sat(ToonBandGrade(kBase, 0.1999f, kBare, p)), 0.5f, k1);
    EXPECT_NEAR(Sat(ToonBandGrade(kBase, 0.2f, kBare, p)), 0.4f, k1);
}

TEST(ToonBandGrade, SingleBandOnly)
{
    // Only band 0 has a change; the later bands' changes are 0, so the change returns to 0 from threshold1 up.
    BandGradeParams p;
    p.threshold0 = 0.2f; p.threshold1 = 0.4f; p.sat0 = -0.25f; p.width = 0.0f;
    EXPECT_NEAR(Sat(ToonBandGrade(kBase, 0.1f, kBare, p)), 0.5f, k1);
    EXPECT_NEAR(Sat(ToonBandGrade(kBase, 0.3f, kBare, p)), 0.25f, k1);
    EXPECT_NEAR(Sat(ToonBandGrade(kBase, 0.9f, kBare, p)), 0.5f, k1);
    EXPECT_NEAR(Sat(ToonBandGrade(kBase, -5.0f, kBare, p)), 0.5f, k1);
    // Every band set to the same change makes a single open-ended band.
    p.sat1 = p.sat2 = p.sat3 = -0.25f;
    EXPECT_NEAR(Sat(ToonBandGrade(kBase, 0.9f, kBare, p)), 0.25f, k1);
    EXPECT_NEAR(Sat(ToonBandGrade(kBase, 5.0f, kBare, p)), 0.25f, k1);
}

TEST(ToonBandGrade, SaturationChangeClampsAtTheEnds)
{
    BandGradeParams p;
    p.sat0 = p.sat1 = p.sat2 = p.sat3 = -1.0f; p.threshold0 = 0.0f; p.width = 0.0f;
    const ToonVec3 o = ToonBandGrade(kBase, 0.5f, kBare, p);
    EXPECT_NEAR(Sat(o), 0.0f, k1);
    // Fully desaturated to the HSL lightness (0.6).
    ExpectColour(o, { 0.6f, 0.6f, 0.6f }, k1);
    BandGradeParams q;
    q.sat0 = q.sat1 = q.sat2 = q.sat3 = 1.0f; q.threshold0 = 0.0f; q.width = 0.0f;
    EXPECT_NEAR(Sat(ToonBandGrade(kBase, 0.5f, kBare, q)), 1.0f, k1);
}

TEST(ToonBandGrade, GreyBaseIsUnchangedByAnySaturationChange)
{
    const ToonVec3 grey = { 0.5f, 0.5f, 0.5f };
    ExpectColour(ToonBandGrade(grey, 0.7f, kBare, Bands()), grey, 1e-6f);
}

TEST(ToonBandGrade, BareBlendAtStrengthZeroIsTheIdentity)   // AC 4
{
    BandGradeParams p = Bands();
    p.bareThreshold = 0.5f;
    p.bareStrength = 0.0f;
    BandGradeParams noBare = p;
    for (float v : { 0.0f, 0.3f, 0.5f, 0.9f, 2.0f })
    {
        // Bare strength 0 changes nothing relative to the saturation-only result, whatever the bare colour is.
        ExpectColour(ToonBandGrade(kBase, v, kBare, p), ToonBandGrade(kBase, v, { 0.0f, 1.0f, 0.0f }, noBare), 1e-6f);
    }
    BandGradeParams none;   // all-default
    none.bareThreshold = 0.1f;
    ExpectColour(ToonBandGrade(kBase, 0.9f, kBare, none), kBase, 1e-6f);
}

TEST(ToonBandGrade, BareBlendAtStrengthOneReachesTheBareColourAboveItsThreshold)
{
    BandGradeParams p;
    p.bareThreshold = 0.5f; p.bareStrength = 1.0f; p.width = 0.0f;
    ExpectColour(ToonBandGrade(kBase, 0.4999f, kBare, p), kBase, 1e-6f);
    ExpectColour(ToonBandGrade(kBase, 0.5f, kBare, p), kBare, 1e-6f);
    ExpectColour(ToonBandGrade(kBase, 3.0f, kBare, p), kBare, 1e-6f);
    // Half strength sits half way.
    p.bareStrength = 0.5f;
    ExpectColour(ToonBandGrade(kBase, 3.0f, kBare, p), { 0.85f, 0.65f, 0.675f }, 1e-6f);
}

TEST(ToonBandGrade, BareBlendIsContinuousWithAWidth)
{
    BandGradeParams p;
    p.bareThreshold = 0.5f; p.bareStrength = 1.0f; p.width = 0.1f;
    ToonVec3 prev = ToonBandGrade(kBase, 0.0f, kBare, p);
    for (float v = 0.0005f; v <= 1.0f; v += 0.0005f)
    {
        const ToonVec3 o = ToonBandGrade(kBase, v, kBare, p);
        EXPECT_LT(std::fabs(o.x - prev.x), 0.02f) << v;
        prev = o;
    }
    ExpectColour(ToonBandGrade(kBase, 0.5f, kBare, p), { 0.85f, 0.65f, 0.675f }, 1e-6f);   // half way at the threshold
}

TEST(ToonBandGrade, DefaultParametersReturnBase)   // AC 7
{
    const BandGradeParams d;
    for (int i = 0; i < 200; ++i)
    {
        const float v = static_cast<float>(i) * 0.01f - 0.5f;
        const ToonVec3 c = ToonBandGrade({ 0.2f, 0.4f, 0.6f }, v, { 0.9f, 0.1f, 0.3f }, d);
        ExpectColour(c, { 0.2f, 0.4f, 0.6f }, k1);
    }
}

// ---- Grade cross-fade (AC 5) ------------------------------------------------------------------------------------

namespace
{
    constexpr float kScreen = 0.0f, kMultiply = 1.0f;
    const ToonVec3 kGrey = { 0.5f, 0.5f, 0.5f };

    GradePresetsParams Presets()
    {
        GradePresetsParams p;
        p.preset0Mode = kScreen;   p.preset0R = 0.2f; p.preset0G = 0.4f; p.preset0B = 0.6f; p.preset0Strength = 0.5f;
        p.preset1Mode = kMultiply; p.preset1R = 0.8f; p.preset1G = 0.6f; p.preset1B = 0.4f; p.preset1Strength = 1.0f;
        p.preset2Mode = kScreen;   p.preset2R = 1.0f; p.preset2G = 0.0f; p.preset2B = 0.0f; p.preset2Strength = 0.25f;
        p.preset3Mode = kMultiply; p.preset3R = 0.1f; p.preset3G = 0.2f; p.preset3B = 0.3f; p.preset3Strength = 0.75f;
        return p;
    }

    ToonVec3 ScreenAt(ToonVec3 b, float r, float g, float bl, float s)
    {
        return { b.x + ((1 - (1 - b.x) * (1 - r)) - b.x) * s, b.y + ((1 - (1 - b.y) * (1 - g)) - b.y) * s, b.z + ((1 - (1 - b.z) * (1 - bl)) - b.z) * s };
    }
    ToonVec3 MultiplyAt(ToonVec3 b, float r, float g, float bl, float s)
    {
        return { b.x + (b.x * r - b.x) * s, b.y + (b.y * g - b.y) * s, b.z + (b.z * bl - b.z) * s };
    }
}

TEST(ToonGradeCrossFade, SinglePresetAtWeightOneGivesTheBlendFormulaAtItsStrength)   // AC 5
{
    const GradePresetsParams p = Presets();
    ExpectColour(ToonGradeCrossFade(kGrey, { 1, 0, 0, 0 }, p), ScreenAt(kGrey, 0.2f, 0.4f, 0.6f, 0.5f), k1);
    ExpectColour(ToonGradeCrossFade(kGrey, { 0, 1, 0, 0 }, p), MultiplyAt(kGrey, 0.8f, 0.6f, 0.4f, 1.0f), k1);
    ExpectColour(ToonGradeCrossFade(kGrey, { 0, 0, 1, 0 }, p), ScreenAt(kGrey, 1.0f, 0.0f, 0.0f, 0.25f), k1);
    ExpectColour(ToonGradeCrossFade(kGrey, { 0, 0, 0, 1 }, p), MultiplyAt(kGrey, 0.1f, 0.2f, 0.3f, 0.75f), k1);
    // Spot-check the numbers directly: screen of grey 0.5 with colour 0.2 at strength 0.5 = 0.5 + (0.6 - 0.5) * 0.5.
    EXPECT_NEAR(ToonGradeCrossFade(kGrey, { 1, 0, 0, 0 }, p).x, 0.55f, k1);
    EXPECT_NEAR(ToonGradeCrossFade(kGrey, { 0, 1, 0, 0 }, p).x, 0.4f, k1);
}

TEST(ToonGradeCrossFade, HalfWayBetweenTwoPresetsIsTheAverageOfTheTwo)   // AC 5
{
    const GradePresetsParams p = Presets();
    const ToonVec3 a = ToonGradeCrossFade(kGrey, { 1, 0, 0, 0 }, p);
    const ToonVec3 b = ToonGradeCrossFade(kGrey, { 0, 1, 0, 0 }, p);
    const ToonVec3 m = ToonGradeCrossFade(kGrey, { 0.5f, 0.5f, 0, 0 }, p);
    ExpectColour(m, { (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f }, k1);
}

TEST(ToonGradeCrossFade, WeightsAreUsedAsGivenNotNormalised)
{
    const GradePresetsParams p = Presets();
    const ToonVec3 full = ToonGradeCrossFade(kGrey, { 1, 0, 0, 0 }, p);
    // Weight 0.5 gives half the change.
    const ToonVec3 half = ToonGradeCrossFade(kGrey, { 0.5f, 0, 0, 0 }, p);
    EXPECT_NEAR(half.x - kGrey.x, (full.x - kGrey.x) * 0.5f, 1e-6f);
    // Weight 2 over-applies: twice the change.
    const ToonVec3 over = ToonGradeCrossFade(kGrey, { 2, 0, 0, 0 }, p);
    EXPECT_NEAR(over.x - kGrey.x, (full.x - kGrey.x) * 2.0f, 1e-6f);
    // Weights summing above 1: the changes add.
    const ToonVec3 b = ToonGradeCrossFade(kGrey, { 0, 1, 0, 0 }, p);
    const ToonVec3 both = ToonGradeCrossFade(kGrey, { 1, 1, 0, 0 }, p);
    EXPECT_NEAR(both.x, kGrey.x + (full.x - kGrey.x) + (b.x - kGrey.x), 1e-6f);
}

TEST(ToonGradeCrossFade, WeightsSummingToOneMixTheChanges)
{
    const GradePresetsParams p = Presets();
    const ToonVec3 w = ToonGradeCrossFade(kGrey, { 0.1f, 0.2f, 0.3f, 0.4f }, p);
    const float wt[4] = { 0.1f, 0.2f, 0.3f, 0.4f };
    const ToonVec3 pr[4] = { ScreenAt(kGrey, 0.2f, 0.4f, 0.6f, 0.5f), MultiplyAt(kGrey, 0.8f, 0.6f, 0.4f, 1.0f),
                             ScreenAt(kGrey, 1.0f, 0.0f, 0.0f, 0.25f), MultiplyAt(kGrey, 0.1f, 0.2f, 0.3f, 0.75f) };
    ToonVec3 e = kGrey;
    for (int i = 0; i < 4; ++i) { e.x += (pr[i].x - kGrey.x) * wt[i]; e.y += (pr[i].y - kGrey.y) * wt[i]; e.z += (pr[i].z - kGrey.z) * wt[i]; }
    ExpectColour(w, e, k1);
}

TEST(ToonGradeCrossFade, AllZeroWeightsAreTheIdentity)   // AC 5
{
    ExpectColour(ToonGradeCrossFade({ 0.3f, 0.5f, 0.7f }, { 0, 0, 0, 0 }, Presets()), { 0.3f, 0.5f, 0.7f }, 1e-7f);
}

TEST(ToonGradeCrossFade, AllZeroStrengthsAreTheIdentityWhateverTheWeights)   // AC 5
{
    GradePresetsParams p = Presets();
    p.preset0Strength = p.preset1Strength = p.preset2Strength = p.preset3Strength = 0.0f;
    ExpectColour(ToonGradeCrossFade({ 0.3f, 0.5f, 0.7f }, { 1, 0.5f, 3.0f, 1 }, p), { 0.3f, 0.5f, 0.7f }, 1e-6f);
}

TEST(ToonGradeCrossFade, UnknownModeContributesNothing)
{
    GradePresetsParams p = Presets();
    p.preset0Mode = 7.0f;
    ExpectColour(ToonGradeCrossFade(kGrey, { 1, 0, 0, 0 }, p), kGrey, 1e-7f);
}

TEST(ToonGradeCrossFade, DefaultParametersReturnBase)   // AC 7
{
    const GradePresetsParams d;
    for (int i = 0; i < 100; ++i)
    {
        const float w = static_cast<float>(i) * 0.05f;
        ExpectColour(ToonGradeCrossFade({ 0.2f, 0.4f, 0.6f }, { w, 1.0f - w, 2.0f, 0.5f }, d), { 0.2f, 0.4f, 0.6f }, k1);
    }
}

// ---- Parameter conventions --------------------------------------------------------------------------------------

namespace
{
    template<class P>
    struct Fixture
    {
        ToonParamBlock<P> block;
        ParamError err;
        bool ok = false;
        Fixture(const std::string& text, const char* name) { ok = block.Load(text.c_str(), name, err); }
    };

    void CheckSchemaShape(const std::string& text, size_t count, const char* prefix)
    {
        Json::Value doc;
        Json::CharReaderBuilder b;
        std::string errs;
        std::istringstream in(text);
        ASSERT_TRUE(Json::parseFromStream(b, in, &doc, &errs)) << errs;
        ASSERT_EQ(doc["entries"].size(), count);
        for (const Json::Value& e : doc["entries"])
        {
            const std::string key = e["key"].asString();
            EXPECT_EQ(key.rfind(prefix, 0), 0u) << key;
            ASSERT_TRUE(e.isMember("min") && e.isMember("max") && e.isMember("default")) << key;
            EXPECT_LT(e["min"].asDouble(), e["max"].asDouble()) << key;
            EXPECT_GE(e["default"].asDouble(), e["min"].asDouble()) << key;
            EXPECT_LE(e["default"].asDouble(), e["max"].asDouble()) << key;
        }
    }
}

TEST(ToonBandGradeParams, SidecarLoadsAndBindingCoversEveryField)
{
    Fixture<BandGradeParams> f(BandText(), "band_grade_params");
    ASSERT_TRUE(f.ok) << f.err.reason.AsCStr();
    EXPECT_TRUE(f.block.Report().IsClean());
    EXPECT_EQ(f.block.Binding().BindingCount(), 11u);
    EXPECT_EQ(f.block.File().Schema().GetAttributeCount(), 11u);
}

TEST(ToonBandGradeParams, SidecarDefaultsEqualStructDefaults)
{
    Fixture<BandGradeParams> f(BandText(), "band_grade_params");
    ASSERT_TRUE(f.ok);
    const BandGradeParams& s = f.block.Snapshot();
    const BandGradeParams d;
    EXPECT_FLOAT_EQ(s.threshold0, d.threshold0); EXPECT_FLOAT_EQ(s.threshold1, d.threshold1);
    EXPECT_FLOAT_EQ(s.threshold2, d.threshold2); EXPECT_FLOAT_EQ(s.threshold3, d.threshold3);
    EXPECT_FLOAT_EQ(s.sat0, d.sat0); EXPECT_FLOAT_EQ(s.sat1, d.sat1);
    EXPECT_FLOAT_EQ(s.sat2, d.sat2); EXPECT_FLOAT_EQ(s.sat3, d.sat3);
    EXPECT_FLOAT_EQ(s.width, d.width);
    EXPECT_FLOAT_EQ(s.bareThreshold, d.bareThreshold);
    EXPECT_FLOAT_EQ(s.bareStrength, d.bareStrength);
}

TEST(ToonBandGradeParams, EveryFieldHasSidecarRangeAndDefault)
{
    CheckSchemaShape(BandText(), 11u, "bandGrade.");
}

TEST(ToonBandGradeParams, PackHasTheDocumentedLayoutAndTracksLiveTweaks)
{
    Fixture<BandGradeParams> f(BandText(), "band_grade_params");
    ASSERT_TRUE(f.ok);
    auto p = f.block.Pack();
    ASSERT_EQ(p.size(), 12u);
    const BandGradeParams d;
    EXPECT_FLOAT_EQ(p[0], d.threshold0); EXPECT_FLOAT_EQ(p[1], d.threshold1);
    EXPECT_FLOAT_EQ(p[2], d.threshold2); EXPECT_FLOAT_EQ(p[3], d.threshold3);
    EXPECT_FLOAT_EQ(p[4], 0.0f); EXPECT_FLOAT_EQ(p[5], 0.0f); EXPECT_FLOAT_EQ(p[6], 0.0f); EXPECT_FLOAT_EQ(p[7], 0.0f);
    EXPECT_FLOAT_EQ(p[8], d.width); EXPECT_FLOAT_EQ(p[9], d.bareThreshold); EXPECT_FLOAT_EQ(p[10], 0.0f);

    auto& a = f.block.Attributes();
    a.SetBaseValue(StringCRC("bandGrade.threshold0"), 0.11f);
    a.SetBaseValue(StringCRC("bandGrade.threshold1"), 0.22f);
    a.SetBaseValue(StringCRC("bandGrade.threshold2"), 0.33f);
    a.SetBaseValue(StringCRC("bandGrade.threshold3"), 0.44f);
    a.SetBaseValue(StringCRC("bandGrade.sat0"), -0.1f);
    a.SetBaseValue(StringCRC("bandGrade.sat1"), -0.2f);
    a.SetBaseValue(StringCRC("bandGrade.sat2"), 0.3f);
    a.SetBaseValue(StringCRC("bandGrade.sat3"), 0.4f);
    a.SetBaseValue(StringCRC("bandGrade.width"), 0.05f);
    a.SetBaseValue(StringCRC("bandGrade.bareThreshold"), 0.66f);
    a.SetBaseValue(StringCRC("bandGrade.bareStrength"), 0.77f);
    p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[0], 0.11f); EXPECT_FLOAT_EQ(p[1], 0.22f); EXPECT_FLOAT_EQ(p[2], 0.33f); EXPECT_FLOAT_EQ(p[3], 0.44f);
    EXPECT_FLOAT_EQ(p[4], -0.1f); EXPECT_FLOAT_EQ(p[5], -0.2f); EXPECT_FLOAT_EQ(p[6], 0.3f); EXPECT_FLOAT_EQ(p[7], 0.4f);
    EXPECT_FLOAT_EQ(p[8], 0.05f); EXPECT_FLOAT_EQ(p[9], 0.66f); EXPECT_FLOAT_EQ(p[10], 0.77f);
}

TEST(ToonBandGradeParams, OutOfRangeTweakClampsToSchemaRange)
{
    Fixture<BandGradeParams> f(BandText(), "band_grade_params");
    ASSERT_TRUE(f.ok);
    f.block.Attributes().SetBaseValue(StringCRC("bandGrade.sat0"), 5.0f);
    f.block.Attributes().SetBaseValue(StringCRC("bandGrade.width"), -1.0f);
    f.block.Attributes().SetBaseValue(StringCRC("bandGrade.bareStrength"), 9.0f);
    const auto p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[4], 1.0f);
    EXPECT_FLOAT_EQ(p[8], 0.0f);
    EXPECT_FLOAT_EQ(p[10], 1.0f);
}

TEST(ToonGradePresetsParams, SidecarLoadsAndBindingCoversEveryField)
{
    Fixture<GradePresetsParams> f(PresetText(), "grade_presets_params");
    ASSERT_TRUE(f.ok) << f.err.reason.AsCStr();
    EXPECT_TRUE(f.block.Report().IsClean());
    EXPECT_EQ(f.block.Binding().BindingCount(), 20u);
    EXPECT_EQ(f.block.File().Schema().GetAttributeCount(), 20u);
}

TEST(ToonGradePresetsParams, SidecarDefaultsEqualStructDefaultsAndAreNeutral)
{
    Fixture<GradePresetsParams> f(PresetText(), "grade_presets_params");
    ASSERT_TRUE(f.ok);
    const GradePresetsParams& s = f.block.Snapshot();
    const GradePresetsParams d;
    EXPECT_FLOAT_EQ(s.preset0Mode, d.preset0Mode); EXPECT_FLOAT_EQ(s.preset0R, d.preset0R);
    EXPECT_FLOAT_EQ(s.preset0G, d.preset0G); EXPECT_FLOAT_EQ(s.preset0B, d.preset0B);
    EXPECT_FLOAT_EQ(s.preset1Mode, d.preset1Mode); EXPECT_FLOAT_EQ(s.preset1R, d.preset1R);
    EXPECT_FLOAT_EQ(s.preset2G, d.preset2G); EXPECT_FLOAT_EQ(s.preset3B, d.preset3B);
    EXPECT_FLOAT_EQ(s.preset0Strength, 0.0f); EXPECT_FLOAT_EQ(s.preset1Strength, 0.0f);
    EXPECT_FLOAT_EQ(s.preset2Strength, 0.0f); EXPECT_FLOAT_EQ(s.preset3Strength, 0.0f);
}

TEST(ToonGradePresetsParams, EveryFieldHasSidecarRangeAndDefault)
{
    CheckSchemaShape(PresetText(), 20u, "gradePresets.");
}

TEST(ToonGradePresetsParams, PackHasTheDocumentedLayoutAndTracksLiveTweaks)
{
    Fixture<GradePresetsParams> f(PresetText(), "grade_presets_params");
    ASSERT_TRUE(f.ok);
    auto& a = f.block.Attributes();
    a.SetBaseValue(StringCRC("gradePresets.preset0.r"), 0.1f);
    a.SetBaseValue(StringCRC("gradePresets.preset0.g"), 0.2f);
    a.SetBaseValue(StringCRC("gradePresets.preset0.b"), 0.3f);
    a.SetBaseValue(StringCRC("gradePresets.preset0.strength"), 0.4f);
    a.SetBaseValue(StringCRC("gradePresets.preset2.r"), 0.5f);
    a.SetBaseValue(StringCRC("gradePresets.preset3.strength"), 0.6f);
    a.SetBaseValue(StringCRC("gradePresets.preset1.mode"), 1.0f);
    a.SetBaseValue(StringCRC("gradePresets.preset3.mode"), 1.0f);
    const auto p = f.block.Pack();
    ASSERT_EQ(p.size(), 20u);
    EXPECT_FLOAT_EQ(p[0], 0.1f); EXPECT_FLOAT_EQ(p[1], 0.2f); EXPECT_FLOAT_EQ(p[2], 0.3f); EXPECT_FLOAT_EQ(p[3], 0.4f);
    EXPECT_FLOAT_EQ(p[8], 0.5f);
    EXPECT_FLOAT_EQ(p[15], 0.6f);
    EXPECT_FLOAT_EQ(p[16], 0.0f); EXPECT_FLOAT_EQ(p[17], 1.0f); EXPECT_FLOAT_EQ(p[18], 0.0f); EXPECT_FLOAT_EQ(p[19], 1.0f);
}

TEST(ToonGradePresetsParams, OutOfRangeTweakClampsToSchemaRange)
{
    Fixture<GradePresetsParams> f(PresetText(), "grade_presets_params");
    ASSERT_TRUE(f.ok);
    f.block.Attributes().SetBaseValue(StringCRC("gradePresets.preset0.strength"), 5.0f);
    f.block.Attributes().SetBaseValue(StringCRC("gradePresets.preset1.r"), -3.0f);
    const auto p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[3], 1.0f);
    EXPECT_FLOAT_EQ(p[4], 0.0f);
}
