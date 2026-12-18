// TestToonLight.cpp - Light and Hatch Task 1 (AC 1-3) against the CPU reference of toon/light.sh, plus the
// LightParams convention (sidecar defaults == struct defaults, Pack layout, range clamp).

#include <gtest/gtest.h>

#include <DiaToonShading/LightParams.h>
#include <DiaToonShading/Testing/LightReference.h>

#include <DiaCore/Json/external/json/json.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace Dia::ToonShading;
using namespace Dia::ToonShading::Reference;
using Dia::Attribute::ParamError;
using Dia::Core::StringCRC;

namespace
{
    std::string ReadSidecar()
    {
        const char* rel = "Dia/DiaToonShading/Testing/Data/light_params.schema.json";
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

    LightParams Make(int bands, float banding, float slopeMax = 45.0f)
    {
        LightParams p;
        p.bandCount = bands;
        p.banding = banding;
        p.slopeMax = slopeMax;
        return p;
    }

    // Unit hemisphere normals sampled on a grid in the unit disc.
    std::vector<ToonVec3> Hemisphere(int n)
    {
        std::vector<ToonVec3> out;
        for (int j = 0; j < n; ++j)
        {
            for (int i = 0; i < n; ++i)
            {
                const float x = (static_cast<float>(i) + 0.5f) / n * 2.0f - 1.0f;
                const float y = (static_cast<float>(j) + 0.5f) / n * 2.0f - 1.0f;
                const float r2 = x * x + y * y;
                if (r2 < 1.0f) out.push_back({ x, y, std::sqrt(1.0f - r2) });
            }
        }
        return out;
    }

    float Lambert(ToonVec3 n, ToonVec3 l)
    {
        n = ToonLightSafeNormalize(n);
        l = ToonLightSafeNormalize(l);
        return std::max(n.x * l.x + n.y * l.y + n.z * l.z, 0.0f);
    }

    const ToonVec3 kLights[] = { { 0.0f, 0.0f, 1.0f }, { 0.4f, 0.3f, 0.8f }, { -0.5f, 0.2f, 0.6f } };
}

TEST(ToonLight, HardBandingGivesExactlyNFlatBands)   // AC 1
{
    for (int bands : { 1, 2, 3, 4, 5, 8 })
    {
        for (const ToonVec3& l : kLights)
        {
            std::set<float> levels;
            for (const ToonVec3& n : Hemisphere(200))
            {
                levels.insert(ToonRamp(n, l, Make(bands, 1.0f)));
            }
            EXPECT_EQ(levels.size(), static_cast<size_t>(bands)) << "bands " << bands;
            for (float v : levels)
            {
                EXPECT_GE(v, 0.0f);
                EXPECT_LE(v, 1.0f);
            }
        }
    }
}

TEST(ToonLight, BandsAreMonotonicInLambert)
{
    const LightParams p = Make(4, 1.0f);
    float prevLambert = -1.0f, prevShade = -1.0f;
    for (int i = 0; i <= 100; ++i)
    {
        const float z = static_cast<float>(i) / 100.0f;
        const ToonVec3 n = { std::sqrt(1.0f - z * z), 0.0f, z };
        const float s = ToonRamp(n, { 0, 0, 1 }, p);
        EXPECT_GE(Lambert(n, { 0, 0, 1 }), prevLambert);
        EXPECT_GE(s, prevShade - 1e-6f);
        prevLambert = Lambert(n, { 0, 0, 1 });
        prevShade = s;
    }
}

TEST(ToonLight, ZeroBandingEqualsLambertWithin1Over255)   // AC 1
{
    for (int bands : { 1, 3, 7 })
    {
        for (const ToonVec3& l : kLights)
        {
            for (const ToonVec3& n : Hemisphere(60))
            {
                EXPECT_NEAR(ToonRamp(n, l, Make(bands, 0.0f)), Lambert(n, l), 1.0f / 255.0f);
            }
        }
    }
}

TEST(ToonLight, BandingBlendsBetweenSmoothAndHard)
{
    const ToonVec3 n = ToonLightSafeNormalize({ 0.3f, 0.2f, 0.9f });
    const ToonVec3 l = { 0, 0, 1 };
    const float smooth = ToonRamp(n, l, Make(3, 0.0f));
    const float hard = ToonRamp(n, l, Make(3, 1.0f));
    const float half = ToonRamp(n, l, Make(3, 0.5f));
    EXPECT_NE(smooth, hard);
    EXPECT_NEAR(half, 0.5f * (smooth + hard), 1e-5f);
}

TEST(ToonLight, SingleBandIsOneFlatLevel)
{
    std::set<float> levels;
    for (const ToonVec3& n : Hemisphere(40)) levels.insert(ToonRamp(n, { 0, 0, 1 }, Make(1, 1.0f)));
    ASSERT_EQ(levels.size(), 1u);
    EXPECT_FLOAT_EQ(*levels.begin(), 0.5f);
}

TEST(ToonLight, LightBelowHorizonLeavesSurfaceInTheDarkestBand)
{
    const ToonVec3 l = { 0, 0, -1 };
    for (const ToonVec3& n : Hemisphere(30))
    {
        EXPECT_FLOAT_EQ(ToonRamp(n, l, Make(4, 1.0f)), 0.5f / 4.0f);
        EXPECT_FLOAT_EQ(ToonRamp(n, l, Make(4, 0.0f)), 0.0f);
    }
}

TEST(ToonLight, NonUnitNormalAndLightGiveTheSameShade)
{
    const LightParams p = Make(5, 1.0f);
    for (const ToonVec3& n : Hemisphere(20))
    {
        const float a = ToonRamp(n, { 0.2f, 0.1f, 0.9f }, p);
        const float b = ToonRamp({ n.x * 7.0f, n.y * 7.0f, n.z * 7.0f }, { 0.4f, 0.2f, 1.8f }, p);
        EXPECT_FLOAT_EQ(a, b);
    }
}

TEST(ToonLight, ZeroLengthInputsDoNotProduceNaN)
{
    const float a = ToonRamp({ 0, 0, 0 }, { 0, 0, 0 }, Make(3, 1.0f));
    EXPECT_FALSE(std::isnan(a));
    EXPECT_FLOAT_EQ(a, 2.5f / 3.0f);
    EXPECT_FALSE(std::isnan(ToonSlope({ 0, 0, 0 }, Make(3, 1.0f))));
}

TEST(ToonLight, GradientNormalMatchesAnalyticForPlanarRamp)   // AC 2
{
    const float grads[][2] = { { 0.0f, 0.0f }, { 0.5f, 0.0f }, { 0.0f, -0.75f }, { 1.2f, 0.7f }, { -2.0f, 3.0f } };
    for (float scale : { 0.5f, 1.0f, 4.0f })
    {
        for (const auto& g : grads)
        {
            // plane z = g0*x + g1*y: its normal (unnormalised) is (-g0, -g1, 1) with heights scaled by scale
            const float ex = -g[0] * scale, ey = -g[1] * scale;
            const float len = std::sqrt(ex * ex + ey * ey + 1.0f);
            const ToonVec3 n = ToonNormalFromGradient(g[0], g[1], scale);
            EXPECT_NEAR(n.x, ex / len, 1e-3f);
            EXPECT_NEAR(n.y, ey / len, 1e-3f);
            EXPECT_NEAR(n.z, 1.0f / len, 1e-3f);
            EXPECT_NEAR(n.x * n.x + n.y * n.y + n.z * n.z, 1.0f, 1e-5f);
        }
    }
}

TEST(ToonLight, ZeroGradientIsStraightUp)
{
    const ToonVec3 n = ToonNormalFromGradient(0.0f, 0.0f, 3.0f);
    EXPECT_FLOAT_EQ(n.x, 0.0f);
    EXPECT_FLOAT_EQ(n.y, 0.0f);
    EXPECT_FLOAT_EQ(n.z, 1.0f);
    const ToonVec3 m = ToonNormalFromGradient(2.0f, -1.0f, 0.0f);   // zero height scale is flat
    EXPECT_FLOAT_EQ(m.z, 1.0f);
}

TEST(ToonLight, SlopeIsZeroOnFlatOneAtSlopeMaxAndMonotonic)   // AC 3
{
    for (float maxDeg : { 10.0f, 30.0f, 45.0f, 80.0f })
    {
        const LightParams p = Make(3, 1.0f, maxDeg);
        EXPECT_NEAR(ToonSlope({ 0, 0, 1 }, p), 0.0f, 1e-6f);
        const float a = maxDeg * kToonLightDeg2Rad;
        EXPECT_NEAR(ToonSlope({ std::sin(a), 0.0f, std::cos(a) }, p), 1.0f, 1e-4f);
        float prev = -1.0f;
        for (int d = 0; d <= 90; ++d)
        {
            const float r = static_cast<float>(d) * kToonLightDeg2Rad;
            const float s = ToonSlope({ std::sin(r) * 0.6f, std::sin(r) * 0.8f, std::cos(r) }, p);
            EXPECT_GE(s, prev - 1e-6f) << "deg " << d;
            EXPECT_GE(s, 0.0f);
            EXPECT_LE(s, 1.0f);
            prev = s;
        }
        EXPECT_FLOAT_EQ(prev, 1.0f);
    }
}

TEST(ToonLight, SlopeIsHalfAtHalfTheAngleAndIgnoresNormalLength)
{
    const LightParams p = Make(3, 1.0f, 40.0f);
    const float a = 20.0f * kToonLightDeg2Rad;
    EXPECT_NEAR(ToonSlope({ std::sin(a), 0.0f, std::cos(a) }, p), 0.5f, 1e-4f);
    EXPECT_NEAR(ToonSlope({ 5.0f * std::sin(a), 0.0f, 5.0f * std::cos(a) }, p), 0.5f, 1e-4f);
}

namespace
{
    struct LightFixture
    {
        ToonParamBlock<LightParams> block;
        ParamError err;
        bool ok = false;
        LightFixture() { ok = block.Load(SidecarText().c_str(), "light_params", err); }
    };
}

TEST(ToonLightParams, SidecarLoadsAndBindingCoversEveryField)
{
    LightFixture f;
    ASSERT_TRUE(f.ok) << f.err.reason.AsCStr();
    EXPECT_TRUE(f.block.Report().IsClean());
    EXPECT_EQ(f.block.Binding().BindingCount(), 3u);
    EXPECT_EQ(f.block.File().Schema().GetAttributeCount(), 3u);
}

TEST(ToonLightParams, SidecarDefaultsEqualStructDefaults)
{
    LightFixture f;
    ASSERT_TRUE(f.ok);
    const LightParams& s = f.block.Snapshot();
    const LightParams d;
    EXPECT_EQ(s.bandCount, d.bandCount);
    EXPECT_FLOAT_EQ(s.banding, d.banding);
    EXPECT_FLOAT_EQ(s.slopeMax, d.slopeMax);
}

TEST(ToonLightParams, EveryFieldHasSidecarRangeAndDefaultAndSlopeMaxIsPositive)
{
    Json::Value doc;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(SidecarText());
    ASSERT_TRUE(Json::parseFromStream(b, in, &doc, &errs)) << errs;
    ASSERT_EQ(doc["entries"].size(), 3u);
    for (const Json::Value& e : doc["entries"])
    {
        const std::string key = e["key"].asString();
        EXPECT_EQ(key.rfind("light.", 0), 0u) << key;
        ASSERT_TRUE(e.isMember("min") && e.isMember("max") && e.isMember("default")) << key;
        EXPECT_LT(e["min"].asDouble(), e["max"].asDouble()) << key;
        EXPECT_GE(e["default"].asDouble(), e["min"].asDouble()) << key;
        EXPECT_LE(e["default"].asDouble(), e["max"].asDouble()) << key;
        if (key == "light.slopeMax") EXPECT_GT(e["min"].asDouble(), 0.0);
        if (key == "light.bandCount") EXPECT_GE(e["min"].asDouble(), 1.0);
    }
}

TEST(ToonLightParams, PackHasTheDocumentedLayoutAndTracksLiveTweaks)
{
    LightFixture f;
    ASSERT_TRUE(f.ok);
    auto p = f.block.Pack();
    ASSERT_EQ(p.size(), 4u);
    EXPECT_FLOAT_EQ(p[0], 3.0f);
    EXPECT_FLOAT_EQ(p[1], 1.0f);
    EXPECT_FLOAT_EQ(p[2], 45.0f);
    EXPECT_FLOAT_EQ(p[3], 0.0f);

    f.block.Attributes().SetBaseValue(StringCRC("light.bandCount"), 5.0f);
    f.block.Attributes().SetBaseValue(StringCRC("light.banding"), 0.4f);
    f.block.Attributes().SetBaseValue(StringCRC("light.slopeMax"), 60.0f);
    p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[0], 5.0f);
    EXPECT_FLOAT_EQ(p[1], 0.4f);
    EXPECT_FLOAT_EQ(p[2], 60.0f);
}

TEST(ToonLightParams, OutOfRangeTweakClampsToSchemaRange)
{
    LightFixture f;
    ASSERT_TRUE(f.ok);
    f.block.Attributes().SetBaseValue(StringCRC("light.slopeMax"), 0.0f);
    f.block.Attributes().SetBaseValue(StringCRC("light.bandCount"), 99.0f);
    f.block.Attributes().SetBaseValue(StringCRC("light.banding"), 5.0f);
    const auto p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[2], 1.0f);
    EXPECT_FLOAT_EQ(p[0], 16.0f);
    EXPECT_FLOAT_EQ(p[1], 1.0f);
}
