// TestToonOverlay.cpp - Colour and Surface Task 2 (AC 3, AC 7 for toonOverlay) against the CPU reference of
// toon/overlay.sh, plus the OverlayParams convention (sidecar defaults == struct defaults, Pack layout, range clamp).

#include <gtest/gtest.h>

#include <DiaToonShading/OverlayParams.h>
#include <DiaToonShading/Testing/OverlayReference.h>

#include <DiaCore/Json/external/json/json.h>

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
    std::string ReadSidecar()
    {
        const char* rel = "Dia/DiaToonShading/Testing/Data/overlay_params.schema.json";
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

    const std::string& SidecarText() { static const std::string t = ReadSidecar(); return t; }

    const ToonVec3 kBase = { 0.3f, 0.5f, 0.7f };
    const ToonVec3 kColour = { 0.9f, 0.2f, 0.1f };
    constexpr float kEps = 1e-5f;

    OverlayParams Make(float mode, float threshold, float falloff, float strength = 1.0f, float wA = 0.0f, float wB = 0.0f)
    {
        OverlayParams p;
        p.mode = mode; p.threshold = threshold; p.falloff = falloff; p.strength = strength; p.weightA = wA; p.weightB = wB;
        return p;
    }

    void ExpectColour(ToonVec3 c, ToonVec3 e, float eps)
    {
        EXPECT_NEAR(c.x, e.x, eps); EXPECT_NEAR(c.y, e.y, eps); EXPECT_NEAR(c.z, e.z, eps);
    }
}

TEST(ToonOverlay, BelowThresholdLeavesBaseUnchangedInEveryMode)   // AC 3
{
    for (float mode : { 0.0f, 1.0f, 2.0f })
    {
        const OverlayParams p = Make(mode, 0.5f, 0.2f);
        for (float m : { -1.0f, 0.0f, 0.2f, 0.4999f, 0.5f })
        {
            ExpectColour(ToonOverlay(kBase, m, 0.0f, 0.0f, kColour, p), kBase, kEps);
        }
    }
}

TEST(ToonOverlay, ReplaceGivesTheColourExactlyAboveThresholdPlusFalloff)   // AC 3
{
    const OverlayParams p = Make(0.0f, 0.5f, 0.2f);
    for (float m : { 0.7f, 0.75f, 1.0f, 3.0f })
    {
        ExpectColour(ToonOverlay(kBase, m, 0.0f, 0.0f, kColour, p), kColour, 1e-6f);
    }
    // Midway through the falloff is a blend, neither base nor colour.
    const ToonVec3 mid = ToonOverlay(kBase, 0.6f, 0.0f, 0.0f, kColour, p);
    EXPECT_GT(mid.x, kBase.x + 0.05f);
    EXPECT_LT(mid.x, kColour.x - 0.05f);
}

TEST(ToonOverlay, FalloffZeroIsAHardStep)
{
    const OverlayParams p = Make(0.0f, 0.5f, 0.0f);
    ExpectColour(ToonOverlay(kBase, 0.4999f, 0, 0, kColour, p), kBase, kEps);
    ExpectColour(ToonOverlay(kBase, 0.5f, 0, 0, kColour, p), kColour, 1e-6f);
    ExpectColour(ToonOverlay(kBase, 0.5001f, 0, 0, kColour, p), kColour, 1e-6f);
}

TEST(ToonOverlay, CoverageIsMonotonicInMaskAndInEachBiasInput)   // AC 3
{
    const OverlayParams p = Make(0.0f, 0.5f, 0.3f, 1.0f, 0.8f, 0.6f);
    float prevM = -1.0f, prevA = -1.0f, prevB = -1.0f;
    for (int i = 0; i <= 200; ++i)
    {
        const float t = -0.5f + static_cast<float>(i) * 0.01f * 2.0f;   // -0.5 .. 1.5
        const float cm = ToonOverlayCoverage(t, 0.2f, 0.3f, p);
        const float ca = ToonOverlayCoverage(0.1f, t, 0.3f, p);
        const float cb = ToonOverlayCoverage(0.1f, 0.2f, t, p);
        EXPECT_GE(cm, prevM - 1e-6f) << t; EXPECT_GE(ca, prevA - 1e-6f) << t; EXPECT_GE(cb, prevB - 1e-6f) << t;
        EXPECT_GE(cm, 0.0f); EXPECT_LE(cm, 1.0f);
        prevM = cm; prevA = ca; prevB = cb;
    }
    // Each sweep spans the full range, so the monotonic check is not vacuous.
    EXPECT_NEAR(ToonOverlayCoverage(-0.5f, 0.2f, 0.3f, p), 0.0f, 1e-6f);
    EXPECT_NEAR(ToonOverlayCoverage(1.5f, 0.2f, 0.3f, p), 1.0f, 1e-6f);
    EXPECT_NEAR(ToonOverlayCoverage(0.1f, 1.5f, 0.3f, p), 1.0f, 1e-6f);
    EXPECT_NEAR(ToonOverlayCoverage(0.1f, 0.2f, 1.5f, p), 1.0f, 1e-6f);
}

TEST(ToonOverlay, BiasInputsShiftTheMaskByTheirWeights)
{
    // mask 0.3 is below threshold 0.5; biasA 0.5 * weight 0.5 = +0.25 pushes it over.
    const OverlayParams p = Make(0.0f, 0.5f, 0.0f, 1.0f, 0.5f, 0.0f);
    ExpectColour(ToonOverlay(kBase, 0.3f, 0.0f, 0.0f, kColour, p), kBase, kEps);
    ExpectColour(ToonOverlay(kBase, 0.3f, 0.5f, 0.0f, kColour, p), kColour, 1e-6f);
    // biasB has weight 0 here, so it is inert.
    ExpectColour(ToonOverlay(kBase, 0.3f, 0.0f, 9.0f, kColour, p), kBase, kEps);
}

TEST(ToonOverlay, EmissiveNeverDarkens)   // AC 3
{
    const ToonVec3 bases[] = { { 0, 0, 0 }, { 0.02f, 0.01f, 0.0f }, { 0.3f, 0.5f, 0.7f }, { 1, 1, 1 } };
    const ToonVec3 colours[] = { { 0.9f, 0.2f, 0.1f }, { 0, 0, 0 }, { -0.5f, 0.4f, -2.0f } };   // incl. negative colours
    for (const ToonVec3& b : bases)
    {
        for (const ToonVec3& c : colours)
        {
            for (int i = 0; i <= 40; ++i)
            {
                const float m = static_cast<float>(i) * 0.05f;
                const ToonVec3 o = ToonOverlay(b, m, 0.0f, 0.0f, c, Make(2.0f, 0.5f, 0.3f, 0.8f));
                EXPECT_GE(o.x, b.x - 1e-7f); EXPECT_GE(o.y, b.y - 1e-7f); EXPECT_GE(o.z, b.z - 1e-7f);
            }
        }
    }
    // Fully covered at strength 1 it adds the colour.
    ExpectColour(ToonOverlay(kBase, 1.0f, 0, 0, kColour, Make(2.0f, 0.5f, 0.2f)), { 1.2f, 0.7f, 0.8f }, 1e-6f);
}

TEST(ToonOverlay, TintMultipliesTowardTheColourAndIsBaseWhereUncovered)
{
    const OverlayParams p = Make(1.0f, 0.5f, 0.2f);
    ExpectColour(ToonOverlay(kBase, 0.9f, 0, 0, kColour, p), { 0.27f, 0.1f, 0.07f }, 1e-6f);   // base * colour
    ExpectColour(ToonOverlay(kBase, 0.0f, 0, 0, kColour, p), kBase, kEps);
    // White colour tints nothing.
    ExpectColour(ToonOverlay(kBase, 0.9f, 0, 0, { 1, 1, 1 }, p), kBase, 1e-6f);
    // Half strength sits halfway between base and base * colour.
    ExpectColour(ToonOverlay(kBase, 0.9f, 0, 0, kColour, Make(1.0f, 0.5f, 0.2f, 0.5f)), { 0.285f, 0.3f, 0.385f }, 1e-6f);
}

TEST(ToonOverlay, StrengthScalesTheOverlayAndUnknownModeIsBase)
{
    ExpectColour(ToonOverlay(kBase, 1.0f, 0, 0, kColour, Make(0.0f, 0.5f, 0.1f, 0.0f)), kBase, kEps);
    ExpectColour(ToonOverlay(kBase, 1.0f, 0, 0, kColour, Make(0.0f, 0.5f, 0.1f, 0.5f)), { 0.6f, 0.35f, 0.4f }, 1e-6f);
    ExpectColour(ToonOverlay(kBase, 1.0f, 0, 0, kColour, Make(7.0f, 0.5f, 0.1f)), kBase, kEps);
}

TEST(ToonOverlay, DefaultParametersReturnBase)   // AC 7
{
    const OverlayParams d;
    for (int i = 0; i < 400; ++i)
    {
        const float m = static_cast<float>(i % 20) * 0.1f - 0.5f, a = static_cast<float>(i / 20) * 0.2f - 1.0f;
        const ToonVec3 c = ToonOverlay({ 0.2f, 0.4f, 0.6f }, m, a, -a, { 0.9f, 0.1f, 0.3f }, d);
        EXPECT_NEAR(c.x, 0.2f, 1.0f / 255.0f);
        EXPECT_NEAR(c.y, 0.4f, 1.0f / 255.0f);
        EXPECT_NEAR(c.z, 0.6f, 1.0f / 255.0f);
    }
}

namespace
{
    struct OverlayFixture
    {
        ToonParamBlock<OverlayParams> block;
        ParamError err;
        bool ok = false;
        OverlayFixture() { ok = block.Load(SidecarText().c_str(), "overlay_params", err); }
    };
}

TEST(ToonOverlayParams, SidecarLoadsAndBindingCoversEveryField)
{
    OverlayFixture f;
    ASSERT_TRUE(f.ok) << f.err.reason.AsCStr();
    EXPECT_TRUE(f.block.Report().IsClean());
    EXPECT_EQ(f.block.Binding().BindingCount(), 6u);
    EXPECT_EQ(f.block.File().Schema().GetAttributeCount(), 6u);
}

TEST(ToonOverlayParams, SidecarDefaultsEqualStructDefaults)
{
    OverlayFixture f;
    ASSERT_TRUE(f.ok);
    const OverlayParams& s = f.block.Snapshot();
    const OverlayParams d;
    EXPECT_FLOAT_EQ(s.mode, d.mode);
    EXPECT_FLOAT_EQ(s.threshold, d.threshold);
    EXPECT_FLOAT_EQ(s.falloff, d.falloff);
    EXPECT_FLOAT_EQ(s.strength, d.strength);
    EXPECT_FLOAT_EQ(s.weightA, d.weightA);
    EXPECT_FLOAT_EQ(s.weightB, d.weightB);
}

TEST(ToonOverlayParams, EveryFieldHasSidecarRangeAndDefault)
{
    Json::Value doc;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(SidecarText());
    ASSERT_TRUE(Json::parseFromStream(b, in, &doc, &errs)) << errs;
    ASSERT_EQ(doc["entries"].size(), 6u);
    for (const Json::Value& e : doc["entries"])
    {
        const std::string key = e["key"].asString();
        EXPECT_EQ(key.rfind("overlay.", 0), 0u) << key;
        ASSERT_TRUE(e.isMember("min") && e.isMember("max") && e.isMember("default")) << key;
        EXPECT_LT(e["min"].asDouble(), e["max"].asDouble()) << key;
        EXPECT_GE(e["default"].asDouble(), e["min"].asDouble()) << key;
        EXPECT_LE(e["default"].asDouble(), e["max"].asDouble()) << key;
    }
}

TEST(ToonOverlayParams, PackHasTheDocumentedLayoutAndTracksLiveTweaks)
{
    OverlayFixture f;
    ASSERT_TRUE(f.ok);
    auto p = f.block.Pack();
    ASSERT_EQ(p.size(), 8u);
    EXPECT_FLOAT_EQ(p[0], 0.0f);
    EXPECT_FLOAT_EQ(p[1], 0.5f);
    EXPECT_FLOAT_EQ(p[2], 0.1f);
    EXPECT_FLOAT_EQ(p[3], 0.0f);
    EXPECT_FLOAT_EQ(p[4], 0.0f);
    EXPECT_FLOAT_EQ(p[5], 0.0f);

    f.block.Attributes().SetBaseValue(StringCRC("overlay.mode"), 2.0f);
    f.block.Attributes().SetBaseValue(StringCRC("overlay.threshold"), 0.7f);
    f.block.Attributes().SetBaseValue(StringCRC("overlay.falloff"), 0.25f);
    f.block.Attributes().SetBaseValue(StringCRC("overlay.strength"), 0.8f);
    f.block.Attributes().SetBaseValue(StringCRC("overlay.weightA"), 1.5f);
    f.block.Attributes().SetBaseValue(StringCRC("overlay.weightB"), -0.5f);
    p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[0], 2.0f);
    EXPECT_FLOAT_EQ(p[1], 0.7f);
    EXPECT_FLOAT_EQ(p[2], 0.25f);
    EXPECT_FLOAT_EQ(p[3], 0.8f);
    EXPECT_FLOAT_EQ(p[4], 1.5f);
    EXPECT_FLOAT_EQ(p[5], -0.5f);
}

TEST(ToonOverlayParams, OutOfRangeTweakClampsToSchemaRange)
{
    OverlayFixture f;
    ASSERT_TRUE(f.ok);
    f.block.Attributes().SetBaseValue(StringCRC("overlay.strength"), 5.0f);
    f.block.Attributes().SetBaseValue(StringCRC("overlay.falloff"), -1.0f);
    f.block.Attributes().SetBaseValue(StringCRC("overlay.weightA"), 99.0f);
    const auto p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[3], 1.0f);
    EXPECT_FLOAT_EQ(p[2], 0.0f);
    EXPECT_FLOAT_EQ(p[4], 4.0f);
}
