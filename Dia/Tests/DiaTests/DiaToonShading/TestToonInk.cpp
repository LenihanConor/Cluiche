// TestToonInk.cpp - Ink and Lines Task 1 (AC 1-4) against the CPU reference of toon/ink.sh on a pixel grid with
// finite-difference fwidth, plus the InkParams convention (sidecar defaults == struct defaults, Pack layout).
// Zoom scales the field gradient; tilt foreshortens the screen y axis (the ramp runs along y).

#include <gtest/gtest.h>

#include <DiaToonShading/InkParams.h>
#include <DiaToonShading/Testing/InkReference.h>

#include <DiaCore/Json/external/json/json.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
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
        const char* rel = "Dia/DiaToonShading/Testing/Data/ink_params.schema.json";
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

    InkParams NoVariation()
    {
        InkParams p;
        p.widthVariation = 0.0f;
        return p;
    }

    const float kZooms[] = { 0.002f, 0.01f, 0.05f };   // field units per pixel
    const float kTilts[] = { 1.0f, 0.5f };             // y foreshortening (1 = face on)

    // Ink width in pixels along the ramp (y axis): the integral of coverage over pixel centres of one column.
    float MeasureIsoWidth(float gradient, float tilt, float level, float weight, const InkParams& p, float widthPx)
    {
        const auto field = [&](float, float y) { return gradient * tilt * y; };
        float sum = 0.0f;
        const int rows = 4000;
        // Place the line at a non-integer pixel so the result does not depend on pixel alignment.
        const float offset = level / (gradient * tilt);
        for (int y = 0; y < rows; ++y)
        {
            const float py = static_cast<float>(y) - 1000.0f + 0.37f + std::floor(offset);
            const float f = field(0.0f, py);
            sum += ToonIsoInk(f, ToonGridFwidth(field, 0.0f, py), level, widthPx, weight, 0.3f, 0.7f, p);
        }
        return sum;
    }

    float MeasureEdgeWidth(float gradient, float tilt, float weight, const InkParams& p, float widthPx, int* inkBeyondThreshold)
    {
        const auto margin = [&](float, float y) { return gradient * tilt * y; };
        float sum = 0.0f;
        *inkBeyondThreshold = 0;
        for (int y = -50; y < 4000; ++y)
        {
            const float py = static_cast<float>(y) + 0.37f;
            const float m = margin(0.0f, py);
            const float ink = ToonEdgeInk(m, ToonGridFwidth(margin, 0.0f, py), widthPx, weight, 0.3f, 0.7f, p);
            if (m >= p.edgeThreshold && ink > 0.0f) ++*inkBeyondThreshold;
            // pixels at margin < 0 are the other side of the border; count the half-line on the positive side only
            if (m >= 0.0f) sum += ink;
        }
        return sum;
    }
}

TEST(ToonInk, IsoInkIsTheSamePixelWidthAtThreeZoomsAndTwoTilts)   // AC 1
{
    const InkParams p = NoVariation();
    for (float zoom : kZooms)
    {
        for (float tilt : kTilts)
        {
            const float w = MeasureIsoWidth(zoom, tilt, 0.0f, 1.0f, p, 3.0f);
            EXPECT_NEAR(w, 3.0f, 1.0f) << "zoom " << zoom << " tilt " << tilt;
        }
    }
}

TEST(ToonInk, IsoInkWidthFollowsRequestedPixelWidth)
{
    const InkParams p = NoVariation();
    EXPECT_NEAR(MeasureIsoWidth(0.01f, 1.0f, 0.5f, 1.0f, p, 5.0f), 5.0f, 1.0f);
    EXPECT_NEAR(MeasureIsoWidth(0.01f, 1.0f, 0.5f, 1.0f, p, 2.0f), 2.0f, 1.0f);
}

TEST(ToonInk, WeightScalesWidthInRatio)   // AC 2
{
    const InkParams p = NoVariation();
    const float w1 = MeasureIsoWidth(0.01f, 1.0f, 0.0f, 1.0f, p, 4.0f);
    const float w12 = MeasureIsoWidth(0.01f, 1.0f, 0.0f, 1.2f, p, 4.0f);
    const float w15 = MeasureIsoWidth(0.01f, 1.0f, 0.0f, 1.5f, p, 4.0f);
    EXPECT_NEAR(w12 / w1, 1.2f, 0.12f);
    EXPECT_NEAR(w15 / w1, 1.5f, 0.15f);
}

TEST(ToonInk, ZeroWeightGivesNoInk)
{
    EXPECT_FLOAT_EQ(MeasureIsoWidth(0.01f, 1.0f, 0.0f, 0.0f, NoVariation(), 4.0f), 0.0f);
}

TEST(ToonInk, NoiseVariationChangesWidthWithinItsAmount)
{
    InkParams p;
    p.widthVariation = 0.5f;
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < 40; ++i)
    {
        const float n = ToonValueNoise(i * 0.37f * p.noiseScale, 0.7f * p.noiseScale);
        const float w = 4.0f * (1.0f + p.widthVariation * (2.0f * n - 1.0f));
        lo = std::min(lo, w);
        hi = std::max(hi, w);
        // integrated coverage along a column matches the noise driven width
        const float expected = w;
        const auto field = [](float, float y) { return 0.01f * y; };
        float sum = 0.0f;
        for (int y = -100; y < 100; ++y)
        {
            const float py = y + 0.37f;
            sum += ToonIsoInk(field(0, py), ToonGridFwidth(field, 0, py), 0.0f, 4.0f, 1.0f, i * 0.37f, 0.7f, p);
        }
        EXPECT_NEAR(sum, expected, 1.0f) << "i " << i;
    }
    EXPECT_GT(hi - lo, 0.5f);          // it does vary
    EXPECT_GE(lo, 4.0f * 0.5f - 1e-4f);   // within widthVariation of the base
    EXPECT_LE(hi, 4.0f * 1.5f + 1e-4f);
}

TEST(ToonInk, EdgeInkOnlyBelowThresholdAtConstantWidth)   // AC 3
{
    const InkParams p = NoVariation();   // edgeThreshold 0.25
    for (float zoom : kZooms)
    {
        for (float tilt : kTilts)
        {
            int beyond = 0;
            const float w = MeasureEdgeWidth(zoom, tilt, 1.0f, p, 3.0f, &beyond);
            EXPECT_EQ(beyond, 0) << "ink at or above threshold, zoom " << zoom << " tilt " << tilt;
            // one side of a line centred on the border: half the width
            EXPECT_NEAR(w, 1.5f, 0.75f) << "zoom " << zoom << " tilt " << tilt;
        }
    }
}

TEST(ToonInk, EdgeInkGateIsTheThresholdValue)
{
    InkParams p = NoVariation();
    p.edgeThreshold = 0.1f;
    // gradient 0.05 per pixel, width 20 px would reach margin 0.5, but the gate cuts at 0.1
    const auto margin = [](float, float y) { return 0.05f * y; };
    for (int y = 0; y < 30; ++y)
    {
        const float m = margin(0, static_cast<float>(y));
        const float ink = ToonEdgeInk(m, ToonGridFwidth(margin, 0, static_cast<float>(y)), 20.0f, 1.0f, 0.0f, 0.0f, p);
        if (m >= 0.1f) EXPECT_FLOAT_EQ(ink, 0.0f) << y; else EXPECT_GT(ink, 0.0f) << y;
    }
}

TEST(ToonInk, ConstantFieldGivesZeroInkAtEveryZoomAndTilt)   // AC 4
{
    const InkParams p;
    for (float zoom : kZooms)
    {
        for (float tilt : kTilts)
        {
            const float fw = ToonGridFwidth([&](float, float) { return 0.5f; }, 3.0f, 3.0f);
            EXPECT_FLOAT_EQ(fw, 0.0f);
            // the field sits exactly on the level: still no false line
            EXPECT_FLOAT_EQ(ToonIsoInk(0.5f, fw, 0.5f, 3.0f, 1.0f, 0.2f, 0.4f, p), 0.0f) << zoom << " " << tilt;
            EXPECT_FLOAT_EQ(ToonIsoInk(0.0f, fw, 0.5f, 3.0f, 1.5f, 0.2f, 0.4f, p), 0.0f);
        }
    }
}

TEST(ToonInk, ConstantMarginOfOneGivesZeroEdgeInk)   // AC 4
{
    const InkParams p;
    const float fw = ToonGridFwidth([](float, float) { return 1.0f; }, 7.0f, 9.0f);
    EXPECT_FLOAT_EQ(ToonEdgeInk(1.0f, fw, 3.0f, 1.0f, 0.1f, 0.2f, p), 0.0f);
    // a flat margin below threshold is still a flat field: no ink
    EXPECT_FLOAT_EQ(ToonEdgeInk(0.0f, 0.0f, 3.0f, 1.0f, 0.1f, 0.2f, p), 0.0f);
}

TEST(ToonInk, CoverageStaysInUnitRange)
{
    const InkParams p;
    for (float d = 0.0f; d < 20.0f; d += 0.25f)
    {
        const float c = ToonInkCoverage(d, 4.0f, 1.2f, 0.3f, 0.1f, p);
        EXPECT_GE(c, 0.0f);
        EXPECT_LE(c, 1.0f);
    }
}

namespace
{
    struct InkFixture
    {
        ToonParamBlock<InkParams> block;
        ParamError err;
        bool ok = false;
        InkFixture() { ok = block.Load(SidecarText().c_str(), "ink_params", err); }
    };
}

TEST(ToonInkParams, SidecarLoadsAndBindingCoversEveryField)
{
    InkFixture f;
    ASSERT_TRUE(f.ok) << f.err.reason.AsCStr();
    EXPECT_TRUE(f.block.Report().IsClean());
    EXPECT_EQ(f.block.Binding().BindingCount(), 4u);
    EXPECT_EQ(f.block.File().Schema().GetAttributeCount(), 4u);
}

TEST(ToonInkParams, SidecarDefaultsEqualStructDefaults)
{
    InkFixture f;
    ASSERT_TRUE(f.ok);
    const InkParams& s = f.block.Snapshot();
    const InkParams d;
    EXPECT_FLOAT_EQ(s.widthVariation, d.widthVariation);
    EXPECT_FLOAT_EQ(s.noiseScale, d.noiseScale);
    EXPECT_FLOAT_EQ(s.edgeThreshold, d.edgeThreshold);
    EXPECT_FLOAT_EQ(s.softness, d.softness);
}

TEST(ToonInkParams, EveryFieldHasSidecarRangeAndDefault)
{
    Json::Value doc;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(SidecarText());
    ASSERT_TRUE(Json::parseFromStream(b, in, &doc, &errs)) << errs;
    ASSERT_EQ(doc["entries"].size(), 4u);
    for (const Json::Value& e : doc["entries"])
    {
        const std::string key = e["key"].asString();
        EXPECT_EQ(key.rfind("ink.", 0), 0u) << key;
        ASSERT_TRUE(e.isMember("min") && e.isMember("max") && e.isMember("default")) << key;
        EXPECT_LT(e["min"].asDouble(), e["max"].asDouble()) << key;
        EXPECT_GE(e["default"].asDouble(), e["min"].asDouble()) << key;
        EXPECT_LE(e["default"].asDouble(), e["max"].asDouble()) << key;
    }
}

TEST(ToonInkParams, PackHasTheDocumentedLayoutAndTracksLiveTweaks)
{
    InkFixture f;
    ASSERT_TRUE(f.ok);
    auto p = f.block.Pack();
    ASSERT_EQ(p.size(), 4u);
    EXPECT_FLOAT_EQ(p[0], 0.25f);
    EXPECT_FLOAT_EQ(p[1], 8.0f);
    EXPECT_FLOAT_EQ(p[2], 0.25f);
    EXPECT_FLOAT_EQ(p[3], 1.0f);

    f.block.Attributes().SetBaseValue(StringCRC("ink.widthVariation"), 0.6f);
    f.block.Attributes().SetBaseValue(StringCRC("ink.noiseScale"), 12.0f);
    f.block.Attributes().SetBaseValue(StringCRC("ink.edgeThreshold"), 0.4f);
    f.block.Attributes().SetBaseValue(StringCRC("ink.softness"), 2.0f);
    p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[0], 0.6f);
    EXPECT_FLOAT_EQ(p[1], 12.0f);
    EXPECT_FLOAT_EQ(p[2], 0.4f);
    EXPECT_FLOAT_EQ(p[3], 2.0f);
}

TEST(ToonInkParams, OutOfRangeTweakClampsToSchemaRange)
{
    InkFixture f;
    ASSERT_TRUE(f.ok);
    f.block.Attributes().SetBaseValue(StringCRC("ink.softness"), 99.0f);
    EXPECT_FLOAT_EQ(f.block.Pack()[3], 4.0f);
}
