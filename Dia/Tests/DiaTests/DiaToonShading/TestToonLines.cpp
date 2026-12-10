// TestToonLines.cpp - Ink and Lines Task 2 (AC 5) against the CPU reference of toon/lines.sh on a pixel grid with
// finite-difference fwidth, plus the LineParams convention (sidecar defaults == struct defaults, Pack layout).

#include <gtest/gtest.h>

#include <DiaToonShading/LineParams.h>
#include <DiaToonShading/Testing/LineReference.h>

#include <DiaCore/Json/external/json/json.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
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
        const char* rel = "Dia/DiaToonShading/Testing/Data/line_params.schema.json";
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
    struct Vec3 { float x, y, z; };
    float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

    // Unit hemisphere seen from +z, radius R pixels, centre at (0,0). Pixel outside the disc returns z = 0 (rim normal).
    Vec3 HemisphereNormal(float px, float py, float R)
    {
        const float x = px / R, y = py / R;
        const float z2 = 1.0f - x * x - y * y;
        return { x, y, z2 > 0.0f ? std::sqrt(z2) : 0.0f };
    }

    struct InkSpan { int start; int end; };   // inclusive pixel run where coverage > threshold

    std::vector<InkSpan> InkRuns(const std::vector<float>& cov, float threshold)
    {
        std::vector<InkSpan> runs;
        bool in = false;
        for (int i = 0; i < static_cast<int>(cov.size()); ++i)
        {
            if (cov[i] > threshold && !in) { runs.push_back({ i, i }); in = true; }
            else if (cov[i] > threshold) runs.back().end = i;
            else in = false;
        }
        return runs;
    }

    float Sum(const std::vector<float>& v) { float s = 0; for (float f : v) s += f; return s; }
}

TEST(ToonLines, HemisphereHasOneFormLineAtTheTerminator)   // AC 5
{
    const LineParams p;
    const float R = 200.0f;
    const Vec3 light = { 0.6f, 0.0f, 0.8f };   // terminator on the visible side at x = -0.8 R along y = 0
    const auto nl = [&](float px, float py) { return Dot(HemisphereNormal(px, py, R), light); };

    std::vector<float> cov;
    for (int x = -190; x <= 190; ++x)   // inside the disc, clear of the steep rim
    {
        const float px = static_cast<float>(x) + 0.37f;
        cov.push_back(ToonFormLine(nl(px, 0.0f), ToonGridFwidth(nl, px, 0.0f), 3.0f, p));
    }
    const std::vector<InkSpan> runs = InkRuns(cov, 0.01f);
    ASSERT_EQ(runs.size(), 1u);
    const float centre = 0.5f * static_cast<float>(runs[0].start + runs[0].end) - 190.0f + 0.37f;
    EXPECT_NEAR(centre, -0.8f * R, 3.0f);
    EXPECT_NEAR(Sum(cov), 3.0f, 1.0f);   // constant width
}

TEST(ToonLines, FormLineMovesWithTheLightDirection)
{
    const LineParams p;
    const float R = 200.0f;
    for (float a : { 0.3f, 0.6f, 0.75f })
    {
        const Vec3 light = { a, 0.0f, std::sqrt(1.0f - a * a) };
        const auto nl = [&](float px, float py) { return Dot(HemisphereNormal(px, py, R), light); };
        std::vector<float> cov;
        for (int x = -190; x <= 190; ++x)
        {
            const float px = static_cast<float>(x) + 0.37f;
            cov.push_back(ToonFormLine(nl(px, 0.0f), ToonGridFwidth(nl, px, 0.0f), 3.0f, p));
        }
        const std::vector<InkSpan> runs = InkRuns(cov, 0.01f);
        ASSERT_EQ(runs.size(), 1u) << a;
        const float centre = 0.5f * static_cast<float>(runs[0].start + runs[0].end) - 190.0f + 0.37f;
        EXPECT_NEAR(centre, -std::sqrt(1.0f - a * a) * R, 3.0f) << a;   // n.l = 0 at x = -sqrt(1 - a^2) R
    }
}

TEST(ToonLines, FormLineBiasMovesTheLine)
{
    LineParams p;
    p.formLineBias = 0.3f;
    EXPECT_GT(ToonFormLine(0.3f, 0.01f, 3.0f, p), 0.9f);
    EXPECT_FLOAT_EQ(ToonFormLine(0.0f, 0.01f, 3.0f, p), 0.0f);
}

TEST(ToonLines, FlatNDotLGivesZeroFormLine)   // AC 5 / no false lines
{
    const LineParams p;
    const Vec3 n = { 0.0f, 0.0f, 1.0f };
    const Vec3 light = { 0.0f, 0.0f, 1.0f };
    const auto nl = [&](float, float) { return Dot(n, light); };
    const float fw = ToonGridFwidth(nl, 5.0f, 5.0f);
    EXPECT_FLOAT_EQ(fw, 0.0f);
    EXPECT_FLOAT_EQ(ToonFormLine(Dot(n, light), fw, 3.0f, p), 0.0f);
    // flat and exactly on the terminator: still no false line
    EXPECT_FLOAT_EQ(ToonFormLine(0.0f, 0.0f, 3.0f, p), 0.0f);
}

TEST(ToonLines, ContoursOnALinearRampAreEvenlySpacedAtTheInterval)   // AC 5
{
    const LineParams p;
    const float gradient = 0.01f, interval = 0.5f;   // 50 px between contours
    const auto h = [&](float, float y) { return gradient * y; };
    std::vector<float> cov;
    for (int y = 0; y < 1000; ++y)
    {
        const float py = static_cast<float>(y) + 0.37f;
        cov.push_back(ToonContour(h(0, py), ToonGridFwidth(h, 0, py), interval, 3.0f, p));
    }
    const std::vector<InkSpan> runs = InkRuns(cov, 0.01f);
    ASSERT_GE(runs.size(), 19u);
    ASSERT_LE(runs.size(), 21u);
    for (size_t i = 1; i < runs.size(); ++i)
    {
        const float a = 0.5f * static_cast<float>(runs[i - 1].start + runs[i - 1].end);
        const float b = 0.5f * static_cast<float>(runs[i].start + runs[i].end);
        EXPECT_NEAR(b - a, interval / gradient, 1.0f) << i;
    }
    // each contour is the requested pixel width
    EXPECT_NEAR(Sum(cov) / static_cast<float>(runs.size()), 3.0f, 1.0f);
}

TEST(ToonLines, ContourWidthIsConstantAcrossZooms)
{
    const LineParams p;
    for (float gradient : { 0.002f, 0.01f, 0.05f })
    {
        const float interval = gradient * 60.0f;
        const auto h = [&](float, float y) { return gradient * y; };
        std::vector<float> cov;
        for (int y = 0; y < 1200; ++y)
        {
            const float py = static_cast<float>(y) + 0.37f;
            cov.push_back(ToonContour(h(0, py), ToonGridFwidth(h, 0, py), interval, 4.0f, p));
        }
        const size_t n = InkRuns(cov, 0.01f).size();
        ASSERT_GE(n, 19u) << gradient;
        EXPECT_NEAR(Sum(cov) / static_cast<float>(n), 4.0f, 1.0f) << gradient;
    }
}

TEST(ToonLines, ContourOffsetShiftsThePhase)
{
    LineParams p;
    p.contourOffset = 0.1f;
    // height 0.1 is now a contour; height 0 is not
    EXPECT_GT(ToonContour(0.1f, 0.01f, 0.5f, 3.0f, p), 0.9f);
    EXPECT_FLOAT_EQ(ToonContour(0.0f, 0.01f, 0.5f, 3.0f, p), 0.0f);
}

TEST(ToonLines, FlatHeightGivesZeroContourInk)   // AC 5 / no false lines
{
    const LineParams p;
    const auto h = [](float, float) { return 0.5f; };   // exactly on a contour
    const float fw = ToonGridFwidth(h, 3.0f, 3.0f);
    EXPECT_FLOAT_EQ(fw, 0.0f);
    EXPECT_FLOAT_EQ(ToonContour(0.5f, fw, 0.5f, 3.0f, p), 0.0f);
    EXPECT_FLOAT_EQ(ToonContour(0.0f, fw, 0.5f, 3.0f, p), 0.0f);
}

TEST(ToonLines, NonPositiveIntervalOrWidthGivesNoInk)
{
    const LineParams p;
    EXPECT_FLOAT_EQ(ToonContour(0.0f, 0.01f, 0.0f, 3.0f, p), 0.0f);
    EXPECT_FLOAT_EQ(ToonContour(0.0f, 0.01f, -1.0f, 3.0f, p), 0.0f);
    EXPECT_FLOAT_EQ(ToonContour(0.0f, 0.01f, 0.5f, 0.0f, p), 0.0f);
    EXPECT_FLOAT_EQ(ToonFormLine(0.0f, 0.01f, 0.0f, p), 0.0f);
}

TEST(ToonLines, CoverageStaysInUnitRange)
{
    const LineParams p;
    for (float d = 0.0f; d < 20.0f; d += 0.25f)
    {
        const float c = ToonLineCoverage(d, 4.0f, p);
        EXPECT_GE(c, 0.0f);
        EXPECT_LE(c, 1.0f);
    }
}

namespace
{
    struct LineFixture
    {
        ToonParamBlock<LineParams> block;
        ParamError err;
        bool ok = false;
        LineFixture() { ok = block.Load(SidecarText().c_str(), "line_params", err); }
    };
}

TEST(ToonLineParams, SidecarLoadsAndBindingCoversEveryField)
{
    LineFixture f;
    ASSERT_TRUE(f.ok) << f.err.reason.AsCStr();
    EXPECT_TRUE(f.block.Report().IsClean());
    EXPECT_EQ(f.block.Binding().BindingCount(), 3u);
    EXPECT_EQ(f.block.File().Schema().GetAttributeCount(), 3u);
}

TEST(ToonLineParams, SidecarDefaultsEqualStructDefaults)
{
    LineFixture f;
    ASSERT_TRUE(f.ok);
    const LineParams& s = f.block.Snapshot();
    const LineParams d;
    EXPECT_FLOAT_EQ(s.softness, d.softness);
    EXPECT_FLOAT_EQ(s.formLineBias, d.formLineBias);
    EXPECT_FLOAT_EQ(s.contourOffset, d.contourOffset);
}

TEST(ToonLineParams, EveryFieldHasSidecarRangeAndDefault)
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
        EXPECT_EQ(key.rfind("line.", 0), 0u) << key;
        ASSERT_TRUE(e.isMember("min") && e.isMember("max") && e.isMember("default")) << key;
        EXPECT_LT(e["min"].asDouble(), e["max"].asDouble()) << key;
        EXPECT_GE(e["default"].asDouble(), e["min"].asDouble()) << key;
        EXPECT_LE(e["default"].asDouble(), e["max"].asDouble()) << key;
    }
}

TEST(ToonLineParams, PackHasTheDocumentedLayoutAndTracksLiveTweaks)
{
    LineFixture f;
    ASSERT_TRUE(f.ok);
    auto p = f.block.Pack();
    ASSERT_EQ(p.size(), 4u);
    EXPECT_FLOAT_EQ(p[0], 1.0f);
    EXPECT_FLOAT_EQ(p[1], 0.0f);
    EXPECT_FLOAT_EQ(p[2], 0.0f);
    EXPECT_FLOAT_EQ(p[3], 0.0f);

    f.block.Attributes().SetBaseValue(StringCRC("line.softness"), 2.0f);
    f.block.Attributes().SetBaseValue(StringCRC("line.formLineBias"), 0.3f);
    f.block.Attributes().SetBaseValue(StringCRC("line.contourOffset"), 5.0f);
    p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[0], 2.0f);
    EXPECT_FLOAT_EQ(p[1], 0.3f);
    EXPECT_FLOAT_EQ(p[2], 5.0f);
}

TEST(ToonLineParams, OutOfRangeTweakClampsToSchemaRange)
{
    LineFixture f;
    ASSERT_TRUE(f.ok);
    f.block.Attributes().SetBaseValue(StringCRC("line.softness"), 99.0f);
    EXPECT_FLOAT_EQ(f.block.Pack()[0], 4.0f);
}
