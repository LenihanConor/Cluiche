// TestToonBoil.cpp - Ink and Lines Task 3 (AC 6) against the CPU reference of toon/boil.sh, plus the BoilParams
// convention (sidecar defaults == struct defaults, Pack layout, live tweak).

#include <gtest/gtest.h>

#include <DiaToonShading/BoilParams.h>
#include <DiaToonShading/Testing/BoilReference.h>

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
        const char* rel = "Dia/DiaToonShading/Testing/Data/boil_params.schema.json";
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
}


namespace
{
    BoilParams OnParams()
    {
        BoilParams p;
        p.on = true;
        return p;
    }
}

TEST(ToonBoil, PositionsChangeBetweenBoilFrames)   // AC 6
{
    const BoilParams p = OnParams();
    int changed = 0, total = 0;
    for (int i = 0; i < 20; ++i)
    {
        const float u = 0.137f * static_cast<float>(i), v = 0.291f * static_cast<float>(i) + 0.05f;
        for (int f = 0; f < 10; ++f)
        {
            const ToonVec2 a = ToonBoilOffset(u, v, static_cast<float>(f), p);
            const ToonVec2 b = ToonBoilOffset(u, v, static_cast<float>(f + 1), p);
            ++total;
            if (a.x != b.x || a.y != b.y) ++changed;
        }
    }
    EXPECT_EQ(changed, total);
}

TEST(ToonBoil, StableWithinAFrame)   // AC 6
{
    const BoilParams p = OnParams();
    for (int f = 0; f < 6; ++f)
    {
        const ToonVec2 base = ToonBoilOffset(0.37f, 0.62f, static_cast<float>(f), p);
        for (float frac : { 0.1f, 0.5f, 0.99f })
        {
            const ToonVec2 o = ToonBoilOffset(0.37f, 0.62f, static_cast<float>(f) + frac, p);
            EXPECT_FLOAT_EQ(o.x, base.x) << f << " " << frac;
            EXPECT_FLOAT_EQ(o.y, base.y) << f << " " << frac;
        }
    }
}

TEST(ToonBoil, OffGivesExactlyZeroForEveryFrameAndUv)   // AC 6 / TOON-005
{
    BoilParams p;
    p.amplitude = 0.1f;
    ASSERT_FALSE(p.on);
    for (int f = 0; f < 200; ++f)
    {
        for (int i = 0; i < 20; ++i)
        {
            const ToonVec2 o = ToonBoilOffset(0.31f * static_cast<float>(i) - 2.0f, 0.77f * static_cast<float>(i), static_cast<float>(f) + 0.25f, p);
            EXPECT_EQ(o.x, 0.0f);
            EXPECT_EQ(o.y, 0.0f);
        }
    }
}

TEST(ToonBoil, OffByDefault)   // TOON-005
{
    const BoilParams p;
    EXPECT_FALSE(p.on);
}

TEST(ToonBoil, OffsetIsBoundedByAmplitude)
{
    BoilParams p = OnParams();
    for (float amp : { 0.0f, 0.005f, 0.1f })
    {
        p.amplitude = amp;
        for (int f = 0; f < 50; ++f)
        {
            for (int i = 0; i < 40; ++i)
            {
                const ToonVec2 o = ToonBoilOffset(0.173f * static_cast<float>(i), 0.411f * static_cast<float>(i) - 3.0f, static_cast<float>(f), p);
                EXPECT_LE(std::fabs(o.x), amp + 1e-6f);
                EXPECT_LE(std::fabs(o.y), amp + 1e-6f);
            }
        }
    }
}

TEST(ToonBoil, OffsetIsDeterministicAndNonTrivial)
{
    const BoilParams p = OnParams();
    const ToonVec2 a = ToonBoilOffset(0.4f, 0.9f, 3.0f, p);
    const ToonVec2 b = ToonBoilOffset(0.4f, 0.9f, 3.0f, p);
    EXPECT_EQ(a.x, b.x);
    EXPECT_EQ(a.y, b.y);
    float maxAbs = 0.0f;
    for (int i = 0; i < 100; ++i)
    {
        const ToonVec2 o = ToonBoilOffset(0.173f * static_cast<float>(i), 0.3f, 1.0f, p);
        maxAbs = std::fmax(maxAbs, std::fabs(o.x));
    }
    EXPECT_GT(maxAbs, 0.25f * p.amplitude);
}

TEST(ToonBoil, FrequencyChangesTheSpatialPattern)
{
    BoilParams lo = OnParams(), hi = OnParams();
    lo.frequency = 1.0f;
    hi.frequency = 20.0f;
    int differing = 0;
    for (int i = 0; i < 20; ++i)
    {
        const float u = 0.21f * static_cast<float>(i) + 0.1f;
        if (ToonBoilOffset(u, 0.3f, 2.0f, lo).x != ToonBoilOffset(u, 0.3f, 2.0f, hi).x) ++differing;
    }
    EXPECT_GT(differing, 15);
}

namespace
{
    struct BoilFixture
    {
        ToonParamBlock<BoilParams> block;
        ParamError err;
        bool ok = false;
        BoilFixture() { ok = block.Load(SidecarText().c_str(), "boil_params", err); }
    };
}

TEST(ToonBoilParams, SidecarLoadsAndBindingCoversEveryField)
{
    BoilFixture f;
    ASSERT_TRUE(f.ok) << f.err.reason.AsCStr();
    EXPECT_TRUE(f.block.Report().IsClean());
    EXPECT_EQ(f.block.Binding().BindingCount(), 3u);
    EXPECT_EQ(f.block.File().Schema().GetAttributeCount(), 3u);
}

TEST(ToonBoilParams, SidecarDefaultsEqualStructDefaults)
{
    BoilFixture f;
    ASSERT_TRUE(f.ok);
    const BoilParams& s = f.block.Snapshot();
    const BoilParams d;
    EXPECT_EQ(s.on, d.on);
    EXPECT_FALSE(s.on);
    EXPECT_FLOAT_EQ(s.amplitude, d.amplitude);
    EXPECT_FLOAT_EQ(s.frequency, d.frequency);
}

TEST(ToonBoilParams, EveryFieldHasSidecarRangeAndDefault)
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
        EXPECT_EQ(key.rfind("boil.", 0), 0u) << key;
        ASSERT_TRUE(e.isMember("default")) << key;
        if (e["type"].asString() == "bool")
        {
            continue;
        }
        ASSERT_TRUE(e.isMember("min") && e.isMember("max")) << key;
        EXPECT_LT(e["min"].asDouble(), e["max"].asDouble()) << key;
        EXPECT_GE(e["default"].asDouble(), e["min"].asDouble()) << key;
        EXPECT_LE(e["default"].asDouble(), e["max"].asDouble()) << key;
    }
}

TEST(ToonBoilParams, PackHasTheDocumentedLayoutAndTracksLiveTweaks)
{
    BoilFixture f;
    ASSERT_TRUE(f.ok);
    auto p = f.block.Pack();
    ASSERT_EQ(p.size(), 4u);
    EXPECT_FLOAT_EQ(p[0], 0.0f);
    EXPECT_FLOAT_EQ(p[1], 0.01f);
    EXPECT_FLOAT_EQ(p[2], 6.0f);
    EXPECT_FLOAT_EQ(p[3], 0.0f);

    f.block.Attributes().SetBaseValue(StringCRC("boil.on"), 1.0f);
    f.block.Attributes().SetBaseValue(StringCRC("boil.amplitude"), 0.05f);
    f.block.Attributes().SetBaseValue(StringCRC("boil.frequency"), 12.0f);
    p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[0], 1.0f);
    EXPECT_FLOAT_EQ(p[1], 0.05f);
    EXPECT_FLOAT_EQ(p[2], 12.0f);
    EXPECT_TRUE(f.block.Snapshot().on);
}

TEST(ToonBoilParams, OutOfRangeTweakClampsToSchemaRange)
{
    BoilFixture f;
    ASSERT_TRUE(f.ok);
    f.block.Attributes().SetBaseValue(StringCRC("boil.amplitude"), 5.0f);
    EXPECT_FLOAT_EQ(f.block.Pack()[1], 0.1f);
}
