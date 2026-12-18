// TestToonPalette.cpp - Colour and Surface Task 1 (AC 1, AC 7 for toonPaletteSlots) against the CPU reference of
// toon/palette.sh, plus the PaletteParams convention (sidecar defaults == struct defaults, Pack layout, range clamp).

#include <gtest/gtest.h>

#include <DiaToonShading/PaletteParams.h>
#include <DiaToonShading/Testing/PaletteReference.h>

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
        const char* rel = "Dia/DiaToonShading/Testing/Data/palette_params.schema.json";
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

    const ToonVec3 kPrimary = { 1.0f, 0.0f, 0.0f };
    const ToonVec3 kSecondary = { 0.0f, 1.0f, 0.0f };
    const ToonVec3 kAccent = { 0.0f, 0.0f, 1.0f };

    PaletteParams Make(float t1, float t2, float soft = 0.0f, float seed = 0.0f, float scale = 1.0f)
    {
        PaletteParams p;
        p.noiseScale = scale;
        p.secondaryThreshold = t1;
        p.accentThreshold = t2;
        p.edgeSoftness = soft;
        p.seed = seed;
        return p;
    }

    struct Shares { double primary = 0, secondary = 0, accent = 0; };

    constexpr int kGrid = 320;       // samples per side
    constexpr float kExtent = 48.0f; // uv units per side (noiseScale 1 = 48 noise cells per side)

    // Measures slot shares on a flat patch from the palette output (hard edges: each pixel is exactly one slot).
    Shares Measure(const PaletteParams& p)
    {
        Shares s;
        for (int j = 0; j < kGrid; ++j)
        {
            for (int i = 0; i < kGrid; ++i)
            {
                const float u = (static_cast<float>(i) + 0.5f) / kGrid * kExtent;
                const float v = (static_cast<float>(j) + 0.5f) / kGrid * kExtent;
                const ToonVec3 c = ToonPaletteSlots(kPrimary, kSecondary, kAccent, u, v, p);
                if (c.x > 0.5f) s.primary += 1.0;
                else if (c.y > 0.5f) s.secondary += 1.0;
                else s.accent += 1.0;
            }
        }
        const double n = static_cast<double>(kGrid) * kGrid;
        s.primary /= n; s.secondary /= n; s.accent /= n;
        return s;
    }

    // The noise values' own fraction at or above a threshold (independent of the palette function).
    double NoiseShareAtOrAbove(float t, float offsetX, float offsetY, float seed)
    {
        double hits = 0;
        for (int j = 0; j < kGrid; ++j)
        {
            for (int i = 0; i < kGrid; ++i)
            {
                const float u = (static_cast<float>(i) + 0.5f) / kGrid * kExtent + seed + offsetX;
                const float v = (static_cast<float>(j) + 0.5f) / kGrid * kExtent + seed + offsetY;
                if (ToonValueNoise(u, v) >= t) hits += 1.0;
            }
        }
        return hits / (static_cast<double>(kGrid) * kGrid);
    }
}

TEST(ToonPalette, SecondaryShareMatchesItsBandThresholdWithin3Points)   // AC 1
{
    // Value noise is symmetric about 0.5, so a threshold at 0.5 gives half the patch; the others follow the noise's own
    // distribution (measured independently of the palette function).
    for (float t : { 0.35f, 0.5f, 0.65f })
    {
        const Shares s = Measure(Make(t, 1.0f));
        EXPECT_NEAR(s.secondary, NoiseShareAtOrAbove(t, 0.0f, 0.0f, 0.0f), 0.03) << "t " << t;
        EXPECT_NEAR(s.accent, 0.0, 1e-9);
        EXPECT_NEAR(s.primary + s.secondary, 1.0, 1e-9);
    }
    EXPECT_NEAR(Measure(Make(0.5f, 1.0f)).secondary, 0.5, 0.03);
}

TEST(ToonPalette, AccentShareMatchesItsBandThresholdWithin3Points)   // AC 1
{
    for (float t : { 0.4f, 0.5f, 0.6f })
    {
        const Shares s = Measure(Make(1.0f, t));
        EXPECT_NEAR(s.accent, NoiseShareAtOrAbove(t, 31.7f, 17.3f, 0.0f), 0.03) << "t " << t;
        EXPECT_NEAR(s.secondary, 0.0, 1e-9);
    }
}

TEST(ToonPalette, TwoBandsGiveThreeSlotsWithAccentOverSecondary)   // AC 1
{
    const PaletteParams p = Make(0.5f, 0.6f);
    const Shares s = Measure(p);
    EXPECT_GT(s.primary, 0.1);
    EXPECT_GT(s.secondary, 0.1);
    EXPECT_GT(s.accent, 0.05);
    EXPECT_NEAR(s.primary + s.secondary + s.accent, 1.0, 1e-9);
    EXPECT_NEAR(s.accent, NoiseShareAtOrAbove(0.6f, 31.7f, 17.3f, 0.0f), 0.03);
}

TEST(ToonPalette, SharesShrinkAsThresholdsRise)
{
    double prev = 2.0;
    for (float t : { 0.2f, 0.4f, 0.5f, 0.6f, 0.8f, 1.0f })
    {
        const double sec = Measure(Make(t, 1.0f)).secondary;
        EXPECT_LE(sec, prev + 1e-9) << "t " << t;
        prev = sec;
    }
    EXPECT_NEAR(prev, 0.0, 1e-9);
    EXPECT_NEAR(Measure(Make(0.0f, 1.0f)).secondary, 1.0, 1e-9);
}

TEST(ToonPalette, FixedSeedGivesAStablePatternAndAnotherSeedMovesIt)   // AC 1
{
    const PaletteParams a = Make(0.5f, 0.6f, 0.0f, 12.0f);
    const PaletteParams b = Make(0.5f, 0.6f, 0.0f, 99.0f);
    int differing = 0;
    for (int i = 0; i < 400; ++i)
    {
        const float u = static_cast<float>(i % 20) * 0.7f, v = static_cast<float>(i / 20) * 0.7f;
        const ToonVec3 c1 = ToonPaletteSlots(kPrimary, kSecondary, kAccent, u, v, a);
        const ToonVec3 c2 = ToonPaletteSlots(kPrimary, kSecondary, kAccent, u, v, a);
        const ToonVec3 c3 = ToonPaletteSlots(kPrimary, kSecondary, kAccent, u, v, b);
        EXPECT_EQ(c1.x, c2.x); EXPECT_EQ(c1.y, c2.y); EXPECT_EQ(c1.z, c2.z);
        if (c1.x != c3.x || c1.y != c3.y || c1.z != c3.z) ++differing;
    }
    EXPECT_GT(differing, 40);
}

TEST(ToonPalette, EdgeSoftnessBlendsAndHardEdgeDoesNot)
{
    int blended = 0, blendedHard = 0;
    for (int i = 0; i < 2000; ++i)
    {
        const float u = static_cast<float>(i % 50) * 0.37f, v = static_cast<float>(i / 50) * 0.37f;
        const ToonVec3 soft = ToonPaletteSlots(kPrimary, kSecondary, kAccent, u, v, Make(0.5f, 1.0f, 0.2f));
        const ToonVec3 hard = ToonPaletteSlots(kPrimary, kSecondary, kAccent, u, v, Make(0.5f, 1.0f, 0.0f));
        if (soft.x > 0.01f && soft.y > 0.01f) ++blended;
        if (hard.x > 0.01f && hard.y > 0.01f) ++blendedHard;
        EXPECT_NEAR(soft.x + soft.y, 1.0f, 1e-5f);   // mix of two colours stays on the primary-secondary line
    }
    EXPECT_GT(blended, 50);
    EXPECT_EQ(blendedHard, 0);
}

TEST(ToonPalette, DefaultParametersReturnPrimary)   // AC 7
{
    const PaletteParams d;
    for (int i = 0; i < 2500; ++i)
    {
        const float u = static_cast<float>(i % 50) * 0.53f - 10.0f, v = static_cast<float>(i / 50) * 0.41f - 10.0f;
        const ToonVec3 c = ToonPaletteSlots({ 0.2f, 0.4f, 0.6f }, { 0.9f, 0.1f, 0.3f }, { 0.5f, 0.5f, 0.9f }, u, v, d);
        EXPECT_NEAR(c.x, 0.2f, 1.0f / 255.0f);
        EXPECT_NEAR(c.y, 0.4f, 1.0f / 255.0f);
        EXPECT_NEAR(c.z, 0.6f, 1.0f / 255.0f);
    }
}

namespace
{
    struct PaletteFixture
    {
        ToonParamBlock<PaletteParams> block;
        ParamError err;
        bool ok = false;
        PaletteFixture() { ok = block.Load(SidecarText().c_str(), "palette_params", err); }
    };
}

TEST(ToonPaletteParams, SidecarLoadsAndBindingCoversEveryField)
{
    PaletteFixture f;
    ASSERT_TRUE(f.ok) << f.err.reason.AsCStr();
    EXPECT_TRUE(f.block.Report().IsClean());
    EXPECT_EQ(f.block.Binding().BindingCount(), 5u);
    EXPECT_EQ(f.block.File().Schema().GetAttributeCount(), 5u);
}

TEST(ToonPaletteParams, SidecarDefaultsEqualStructDefaults)
{
    PaletteFixture f;
    ASSERT_TRUE(f.ok);
    const PaletteParams& s = f.block.Snapshot();
    const PaletteParams d;
    EXPECT_FLOAT_EQ(s.noiseScale, d.noiseScale);
    EXPECT_FLOAT_EQ(s.secondaryThreshold, d.secondaryThreshold);
    EXPECT_FLOAT_EQ(s.accentThreshold, d.accentThreshold);
    EXPECT_FLOAT_EQ(s.edgeSoftness, d.edgeSoftness);
    EXPECT_FLOAT_EQ(s.seed, d.seed);
}

TEST(ToonPaletteParams, EveryFieldHasSidecarRangeAndDefault)
{
    Json::Value doc;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(SidecarText());
    ASSERT_TRUE(Json::parseFromStream(b, in, &doc, &errs)) << errs;
    ASSERT_EQ(doc["entries"].size(), 5u);
    for (const Json::Value& e : doc["entries"])
    {
        const std::string key = e["key"].asString();
        EXPECT_EQ(key.rfind("palette.", 0), 0u) << key;
        ASSERT_TRUE(e.isMember("min") && e.isMember("max") && e.isMember("default")) << key;
        EXPECT_LT(e["min"].asDouble(), e["max"].asDouble()) << key;
        EXPECT_GE(e["default"].asDouble(), e["min"].asDouble()) << key;
        EXPECT_LE(e["default"].asDouble(), e["max"].asDouble()) << key;
        if (key.find("Threshold") != std::string::npos) EXPECT_LE(e["max"].asDouble(), 1.0) << key;
    }
}

TEST(ToonPaletteParams, PackHasTheDocumentedLayoutAndTracksLiveTweaks)
{
    PaletteFixture f;
    ASSERT_TRUE(f.ok);
    auto p = f.block.Pack();
    ASSERT_EQ(p.size(), 8u);
    EXPECT_FLOAT_EQ(p[0], 4.0f);
    EXPECT_FLOAT_EQ(p[1], 1.0f);
    EXPECT_FLOAT_EQ(p[2], 1.0f);
    EXPECT_FLOAT_EQ(p[3], 0.04f);
    EXPECT_FLOAT_EQ(p[4], 0.0f);

    f.block.Attributes().SetBaseValue(StringCRC("palette.noiseScale"), 8.0f);
    f.block.Attributes().SetBaseValue(StringCRC("palette.secondaryThreshold"), 0.5f);
    f.block.Attributes().SetBaseValue(StringCRC("palette.accentThreshold"), 0.7f);
    f.block.Attributes().SetBaseValue(StringCRC("palette.edgeSoftness"), 0.1f);
    f.block.Attributes().SetBaseValue(StringCRC("palette.seed"), 5.0f);
    p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[0], 8.0f);
    EXPECT_FLOAT_EQ(p[1], 0.5f);
    EXPECT_FLOAT_EQ(p[2], 0.7f);
    EXPECT_FLOAT_EQ(p[3], 0.1f);
    EXPECT_FLOAT_EQ(p[4], 5.0f);
}

TEST(ToonPaletteParams, OutOfRangeTweakClampsToSchemaRange)
{
    PaletteFixture f;
    ASSERT_TRUE(f.ok);
    f.block.Attributes().SetBaseValue(StringCRC("palette.secondaryThreshold"), 5.0f);
    f.block.Attributes().SetBaseValue(StringCRC("palette.accentThreshold"), -1.0f);
    f.block.Attributes().SetBaseValue(StringCRC("palette.edgeSoftness"), 9.0f);
    const auto p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[1], 1.0f);
    EXPECT_FLOAT_EQ(p[2], 0.0f);
    EXPECT_FLOAT_EQ(p[3], 0.5f);
}
