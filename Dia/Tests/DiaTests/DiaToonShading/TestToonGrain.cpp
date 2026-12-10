// TestToonGrain.cpp - Colour and Surface Task 4 (AC 6 grain, AC 7 neutral-default sweep across all six functions)
// against the CPU references, plus the GrainParams convention (sidecar defaults == struct defaults, Pack layout, range clamp).

#include <gtest/gtest.h>

#include <DiaToonShading/GrainParams.h>
#include <DiaToonShading/Testing/GradeReference.h>
#include <DiaToonShading/Testing/GrainReference.h>
#include <DiaToonShading/Testing/MarkReference.h>
#include <DiaToonShading/Testing/OverlayReference.h>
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
        const char* rel = "Dia/DiaToonShading/Testing/Data/grain_params.schema.json";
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

    constexpr float k1 = 1.0f / 255.0f;
}

// ---- Grain (AC 6) ------------------------------------------------------------------------------------------------

TEST(ToonGrain, StrengthZeroIsTheIdentity)   // AC 6
{
    const GrainParams d;
    EXPECT_FLOAT_EQ(d.strength, 0.0f);
    for (int i = 0; i < 1000; ++i)
    {
        const float u = static_cast<float>(i % 40) * 0.0251f, v = static_cast<float>(i / 40) * 0.0397f;
        const ToonVec3 c = ToonGrain({ 0.2f, 0.4f, 0.6f }, u, v, d);
        EXPECT_FLOAT_EQ(c.x, 0.2f); EXPECT_FLOAT_EQ(c.y, 0.4f); EXPECT_FLOAT_EQ(c.z, 0.6f);
    }
}

TEST(ToonGrain, IsStableFromFrameToFrame)   // AC 6: no time input, same inputs give the same output
{
    GrainParams p; p.strength = 0.3f;
    for (int i = 0; i < 200; ++i)
    {
        const float u = static_cast<float>(i) * 0.0173f, v = static_cast<float>(i) * 0.0091f;
        const ToonVec3 a = ToonGrain({ 0.5f, 0.5f, 0.5f }, u, v, p);
        const ToonVec3 b = ToonGrain({ 0.5f, 0.5f, 0.5f }, u, v, p);
        EXPECT_EQ(a.x, b.x); EXPECT_EQ(a.y, b.y); EXPECT_EQ(a.z, b.z);
    }
}

TEST(ToonGrain, PositiveStrengthChangesTheOutputWithinTheBound)
{
    GrainParams p; p.strength = 0.2f;
    int changed = 0;
    const int n = 4000;
    for (int i = 0; i < n; ++i)
    {
        const float u = static_cast<float>(i % 80) * 0.0123f, v = static_cast<float>(i / 80) * 0.0187f;
        const ToonVec3 c = ToonGrain({ 0.5f, 0.5f, 0.5f }, u, v, p);
        EXPECT_LE(std::fabs(c.x - 0.5f), 0.5f * p.strength + 1e-6f);
        EXPECT_FLOAT_EQ(c.x, c.y);
        EXPECT_FLOAT_EQ(c.x, c.z);
        if (std::fabs(c.x - 0.5f) > 1e-4f) { ++changed; }
    }
    EXPECT_GT(changed, n * 9 / 10);
}

TEST(ToonGrain, IsZeroMeanOverManyCells)
{
    GrainParams p; p.strength = 1.0f; p.cellsPerUv = 100.0f;
    double sum = 0.0;
    const int n = 100;
    for (int y = 0; y < n; ++y)
    {
        for (int x = 0; x < n; ++x)
        {
            sum += ToonGrain({ 0.5f, 0.5f, 0.5f }, (static_cast<float>(x) + 0.5f) / 100.0f, (static_cast<float>(y) + 0.5f) / 100.0f, p).x - 0.5f;
        }
    }
    EXPECT_NEAR(sum / (n * n), 0.0, 0.02);
}

TEST(ToonGrain, StrengthScalesTheOffsetAndSeedChangesThePattern)
{
    GrainParams a; a.strength = 0.1f;
    GrainParams b = a; b.strength = 0.2f;
    GrainParams c = a; c.seed = 5.0f;
    const ToonVec3 pa = ToonGrain({ 0.5f, 0.5f, 0.5f }, 0.3217f, 0.6113f, a);
    const ToonVec3 pb = ToonGrain({ 0.5f, 0.5f, 0.5f }, 0.3217f, 0.6113f, b);
    EXPECT_NEAR(pb.x - 0.5f, 2.0f * (pa.x - 0.5f), 1e-5f);
    int different = 0;
    for (int i = 0; i < 100; ++i)
    {
        const float u = static_cast<float>(i) * 0.0173f;
        if (std::fabs(ToonGrain({ 0.5f, 0.5f, 0.5f }, u, 0.4f, a).x - ToonGrain({ 0.5f, 0.5f, 0.5f }, u, 0.4f, c).x) > 1e-4f) { ++different; }
    }
    EXPECT_GT(different, 80);
}

// ---- Neutral defaults (AC 7), one sweep across every function ---------------------------------------------------

TEST(ToonColourSurface, EveryFunctionAtDefaultParametersIsTheIdentity)   // AC 7
{
    const ToonVec3 base = { 0.2f, 0.4f, 0.6f };
    const ToonVec3 other = { 0.9f, 0.1f, 0.3f };
    const PaletteParams palette; const MarkParams marks; const OverlayParams overlay;
    const BandGradeParams band; const GradePresetsParams presets; const GrainParams grain;
    for (int i = 0; i < 400; ++i)
    {
        const float u = static_cast<float>(i % 20) * 0.37f - 3.0f, v = static_cast<float>(i / 20) * 0.29f - 3.0f;
        const float m = static_cast<float>(i % 20) * 0.1f - 0.5f;
        const float w = static_cast<float>(i % 10) * 0.2f;
        auto expectBase = [&](ToonVec3 c, const char* what)
        {
            EXPECT_NEAR(c.x, base.x, k1) << what; EXPECT_NEAR(c.y, base.y, k1) << what; EXPECT_NEAR(c.z, base.z, k1) << what;
        };
        expectBase(ToonPaletteSlots(base, other, { 0.5f, 0.5f, 0.9f }, u, v, palette), "palette");
        EXPECT_NEAR(ToonMarks(u, v, static_cast<float>(i % 5), 0.0f, 0.05f, marks), 0.0f, k1);
        expectBase(ToonOverlay(base, m, u, v, other, overlay), "overlay");
        expectBase(ToonBandGrade(base, m, other, band), "band grade");
        expectBase(ToonGradeCrossFade(base, { w, 1.0f - w, 2.0f, 0.5f }, presets), "cross-fade");
        expectBase(ToonGrain(base, u, v, grain), "grain");
    }
}

// ---- Parameter conventions --------------------------------------------------------------------------------------

namespace
{
    struct GrainFixture
    {
        ToonParamBlock<GrainParams> block;
        ParamError err;
        bool ok = false;
        GrainFixture() { ok = block.Load(SidecarText().c_str(), "grain_params", err); }
    };
}

TEST(ToonGrainParams, SidecarLoadsAndBindingCoversEveryField)
{
    GrainFixture f;
    ASSERT_TRUE(f.ok) << f.err.reason.AsCStr();
    EXPECT_TRUE(f.block.Report().IsClean());
    EXPECT_EQ(f.block.Binding().BindingCount(), 3u);
    EXPECT_EQ(f.block.File().Schema().GetAttributeCount(), 3u);
}

TEST(ToonGrainParams, SidecarDefaultsEqualStructDefaults)
{
    GrainFixture f;
    ASSERT_TRUE(f.ok);
    const GrainParams& s = f.block.Snapshot();
    const GrainParams d;
    EXPECT_FLOAT_EQ(s.strength, d.strength);
    EXPECT_FLOAT_EQ(s.cellsPerUv, d.cellsPerUv);
    EXPECT_FLOAT_EQ(s.seed, d.seed);
}

TEST(ToonGrainParams, EveryFieldHasSidecarRangeAndDefault)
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
        EXPECT_EQ(key.rfind("grain.", 0), 0u) << key;
        ASSERT_TRUE(e.isMember("min") && e.isMember("max") && e.isMember("default")) << key;
        EXPECT_LT(e["min"].asDouble(), e["max"].asDouble()) << key;
        EXPECT_GE(e["default"].asDouble(), e["min"].asDouble()) << key;
        EXPECT_LE(e["default"].asDouble(), e["max"].asDouble()) << key;
    }
}

TEST(ToonGrainParams, PackHasTheDocumentedLayoutAndTracksLiveTweaksAndClamps)
{
    GrainFixture f;
    ASSERT_TRUE(f.ok);
    auto p = f.block.Pack();
    ASSERT_EQ(p.size(), 4u);
    EXPECT_FLOAT_EQ(p[0], 0.0f);
    EXPECT_FLOAT_EQ(p[1], 512.0f);
    EXPECT_FLOAT_EQ(p[2], 0.0f);
    EXPECT_FLOAT_EQ(p[3], 0.0f);

    f.block.Attributes().SetBaseValue(StringCRC("grain.strength"), 0.4f);
    f.block.Attributes().SetBaseValue(StringCRC("grain.cellsPerUv"), 256.0f);
    f.block.Attributes().SetBaseValue(StringCRC("grain.seed"), 7.0f);
    p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[0], 0.4f);
    EXPECT_FLOAT_EQ(p[1], 256.0f);
    EXPECT_FLOAT_EQ(p[2], 7.0f);

    f.block.Attributes().SetBaseValue(StringCRC("grain.strength"), 5.0f);
    f.block.Attributes().SetBaseValue(StringCRC("grain.cellsPerUv"), 1.0f);
    p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[0], 1.0f);
    EXPECT_FLOAT_EQ(p[1], 16.0f);
}
