// TestToonMarks.cpp - Colour and Surface Task 1 (AC 2, AC 7 for toonMarks) against the CPU reference of toon/marks.sh,
// plus the MarkParams convention (sidecar defaults == struct defaults, Pack layout, range clamp).

#include <gtest/gtest.h>

#include <DiaToonShading/MarkParams.h>
#include <DiaToonShading/Testing/MarkReference.h>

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
        const char* rel = "Dia/DiaToonShading/Testing/Data/mark_params.schema.json";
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

    constexpr float kPx = 0.002f;   // world units per pixel: a 0.2 cell is 100 px, well above the LOD fade

    // Mean coverage over a patch of `cells` x `cells` mark cells, `perCell` samples per cell side.
    double MeanCoverage(int id, float density, const MarkParams& p, float pixelScale = kPx, int cells = 40, int perCell = 8)
    {
        double sum = 0.0;
        const int n = cells * perCell;
        const float extent = static_cast<float>(cells) * p.cellSize;
        for (int j = 0; j < n; ++j)
        {
            for (int i = 0; i < n; ++i)
            {
                const float u = (static_cast<float>(i) + 0.5f) / n * extent;
                const float v = (static_cast<float>(j) + 0.5f) / n * extent;
                const float c = ToonMarks(u, v, static_cast<float>(id), density, pixelScale, p);
                EXPECT_GE(c, 0.0f);
                EXPECT_LE(c, 1.0f);
                sum += c;
            }
        }
        return sum / (static_cast<double>(n) * n);
    }

    // Big marks so a coarse sample grid measures how many cells hold one (density test).
    MarkParams Bold()
    {
        MarkParams p;
        p.positionJitter = 0.0f;
        p.dotRadius = 0.3f;
        p.lineWidthPx = 60.0f;
        p.speckRadiusPx = 60.0f;
        return p;
    }

    const int kCellMarkIds[] = { kToonMarkTicks, kToonMarkDots, kToonMarkStrokes, kToonMarkSpecks };
}

TEST(ToonMarks, DensityZeroDrawsNothingForEveryId)   // AC 2, AC 7
{
    const MarkParams d;
    for (int id = 0; id <= 4; ++id)
    {
        EXPECT_EQ(MeanCoverage(id, 0.0f, d, kPx, 10, 8), 0.0) << "id " << id;
        EXPECT_EQ(MeanCoverage(id, 0.0f, Bold(), kPx, 10, 8), 0.0) << "id " << id;
    }
}

TEST(ToonMarks, DefaultParametersAtDensityZeroReturnZeroWithin1Over255)   // AC 7
{
    const MarkParams d;
    for (int id = 0; id <= 4; ++id)
    {
        for (int i = 0; i < 400; ++i)
        {
            const float u = static_cast<float>(i % 20) * 0.093f, v = static_cast<float>(i / 20) * 0.071f;
            EXPECT_NEAR(ToonMarks(u, v, static_cast<float>(id), 0.0f, kPx, d), 0.0f, 1.0f / 255.0f);
        }
    }
}

TEST(ToonMarks, EachIdRendersItsPatternAtDensityOne)   // AC 2
{
    // Wide lines so a modest sample grid measures the area (the pattern shape is checked against its analytic area).
    MarkParams p;
    p.positionJitter = 0.0f;
    p.lineWidthPx = 30.0f;
    p.strokeLength = 0.4f;   // longer than a tick, still inside its cell
    const double cellArea = p.cellSize * p.cellSize;
    const double width = p.lineWidthPx * kPx;
    const double ticks = MeanCoverage(kToonMarkTicks, 1.0f, p, kPx, 10, 64);
    const double strokes = MeanCoverage(kToonMarkStrokes, 1.0f, p, kPx, 10, 64);
    const double dots = MeanCoverage(kToonMarkDots, 1.0f, p, kPx, 10, 64);
    const double veins = MeanCoverage(kToonMarkVeins, 1.0f, p);
    const double pi = 3.14159265358979;
    // Ticks and strokes are capsules: rectangle (2 * halfLength * cell by width) plus two half-disc ends.
    const double expectTick = (2.0 * p.tickLength * p.cellSize * width + pi * width * width / 4.0) / cellArea;
    const double expectStroke = (2.0 * p.strokeLength * p.cellSize * width + pi * width * width / 4.0) / cellArea;
    const double expectDot = pi * p.dotRadius * p.dotRadius;
    EXPECT_NEAR(ticks, expectTick, 0.10 * expectTick);
    EXPECT_NEAR(strokes, expectStroke, 0.10 * expectStroke);
    EXPECT_GT(strokes, ticks);                 // strokes are longer than ticks
    EXPECT_NEAR(dots, expectDot, 0.10 * expectDot);
    EXPECT_GT(veins, 0.001);
}

TEST(ToonMarks, SpecksArePixelSizedDotsInTheCellCentre)   // AC 2
{
    MarkParams p;
    p.positionJitter = 0.0f;
    p.speckRadiusPx = 2.0f;
    const float c = 0.5f * p.cellSize;
    EXPECT_NEAR(ToonMarks(c, c, 3.0f, 1.0f, kPx, p), 1.0f, 1e-6f);
    EXPECT_NEAR(ToonMarks(c + 1.5f * kPx, c, 3.0f, 1.0f, kPx, p), 1.0f, 1e-6f);
    EXPECT_EQ(ToonMarks(c + 3.0f * kPx, c, 3.0f, 1.0f, kPx, p), 0.0f);
    EXPECT_EQ(ToonMarks(c, c + 3.0f * kPx, 3.0f, 1.0f, kPx, p), 0.0f);
    // far smaller than a dot of the same cell
    EXPECT_EQ(ToonMarks(c + p.dotRadius * p.cellSize * 0.5f, c, 3.0f, 1.0f, kPx, p), 0.0f);
    EXPECT_NEAR(ToonMarks(c + p.dotRadius * p.cellSize * 0.5f, c, 1.0f, 1.0f, kPx, p), 1.0f, 1e-6f);
}

TEST(ToonMarks, DotsAreRoundAndCentredInTheirCell)   // AC 2
{
    MarkParams p;
    p.positionJitter = 0.0f;
    // find a cell that holds a dot at density 1, then probe it
    const float c = p.cellSize;
    EXPECT_NEAR(ToonMarks(0.5f * c, 0.5f * c, 1.0f, 1.0f, kPx, p), 1.0f, 1e-6f);
    EXPECT_NEAR(ToonMarks(0.5f * c + 0.9f * p.dotRadius * c, 0.5f * c, 1.0f, 1.0f, kPx, p), 1.0f, 1e-6f);
    EXPECT_EQ(ToonMarks(0.5f * c + 1.2f * p.dotRadius * c, 0.5f * c, 1.0f, 1.0f, kPx, p), 0.0f);
    EXPECT_EQ(ToonMarks(0.5f * c + 0.0f, 0.5f * c + 1.2f * p.dotRadius * c, 1.0f, 1.0f, kPx, p), 0.0f);
}

TEST(ToonMarks, MeasuredDensityScalesWithTheDensityInput)   // AC 2
{
    for (int id : kCellMarkIds)
    {
        const MarkParams p = Bold();
        const double full = MeanCoverage(id, 1.0f, p);
        ASSERT_GT(full, 0.01) << "id " << id;
        double prev = -1.0;
        for (float d : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
        {
            const double m = MeanCoverage(id, d, p);
            EXPECT_GE(m, prev) << "id " << id << " d " << d;
            EXPECT_NEAR(m / full, d, 0.07) << "id " << id << " d " << d;
            prev = m;
        }
    }
}

TEST(ToonMarks, VeinCoverageGrowsWithDensityFromZero)   // AC 2
{
    const MarkParams p;
    double prev = -1.0;
    for (float d : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
    {
        const double m = MeanCoverage(kToonMarkVeins, d, p);
        EXPECT_GT(m, prev) << "d " << d;
        prev = m;
    }
    EXPECT_EQ(MeanCoverage(kToonMarkVeins, 0.0f, p), 0.0);
}

TEST(ToonMarks, DensityOutsideZeroToOneIsClamped)
{
    const MarkParams p = Bold();
    EXPECT_EQ(MeanCoverage(kToonMarkDots, -0.5f, p, kPx, 10, 8), 0.0);
    EXPECT_DOUBLE_EQ(MeanCoverage(kToonMarkDots, 3.0f, p, kPx, 10, 8), MeanCoverage(kToonMarkDots, 1.0f, p, kPx, 10, 8));
}

TEST(ToonMarks, UnknownIdDrawsNothing)
{
    const MarkParams p = Bold();
    EXPECT_EQ(MeanCoverage(5, 1.0f, p, kPx, 10, 8), 0.0);
    EXPECT_EQ(MeanCoverage(-1, 1.0f, p, kPx, 10, 8), 0.0);
}

TEST(ToonMarks, MarksFadeOutAsCellsShrinkBelowTheMinimumPixelSize)
{
    MarkParams p = Bold();   // minCellPx 5, fullCellPx 9, cell 0.2
    const double full = MeanCoverage(kToonMarkDots, 1.0f, p, 0.2f / 12.0f, 10, 8);   // 12 px cells
    const double mid = MeanCoverage(kToonMarkDots, 1.0f, p, 0.2f / 7.0f, 10, 8);     // 7 px cells
    const double none = MeanCoverage(kToonMarkDots, 1.0f, p, 0.2f / 5.0f, 10, 8);    // 5 px cells
    const double tiny = MeanCoverage(kToonMarkDots, 1.0f, p, 0.2f / 2.0f, 10, 8);
    EXPECT_GT(full, 0.0);
    EXPECT_GT(mid, 0.0);
    EXPECT_EQ(none, 0.0);
    EXPECT_EQ(tiny, 0.0);
}

TEST(ToonMarks, FixedSeedIsStableAndAnotherSeedMovesThePattern)
{
    MarkParams a = Bold(), b = Bold();
    a.seed = 3.0f; b.seed = 40.0f;
    int differing = 0;
    for (int i = 0; i < 900; ++i)
    {
        const float u = static_cast<float>(i % 30) * 0.043f, v = static_cast<float>(i / 30) * 0.043f;
        const float c1 = ToonMarks(u, v, 1.0f, 0.5f, kPx, a);
        EXPECT_EQ(c1, ToonMarks(u, v, 1.0f, 0.5f, kPx, a));
        if (c1 != ToonMarks(u, v, 1.0f, 0.5f, kPx, b)) ++differing;
    }
    EXPECT_GT(differing, 50);
}

namespace
{
    struct MarkFixture
    {
        ToonParamBlock<MarkParams> block;
        ParamError err;
        bool ok = false;
        MarkFixture() { ok = block.Load(SidecarText().c_str(), "mark_params", err); }
    };
}

TEST(ToonMarkParams, SidecarLoadsAndBindingCoversEveryField)
{
    MarkFixture f;
    ASSERT_TRUE(f.ok) << f.err.reason.AsCStr();
    EXPECT_TRUE(f.block.Report().IsClean());
    EXPECT_EQ(f.block.Binding().BindingCount(), 14u);
    EXPECT_EQ(f.block.File().Schema().GetAttributeCount(), 14u);
}

TEST(ToonMarkParams, SidecarDefaultsEqualStructDefaults)
{
    MarkFixture f;
    ASSERT_TRUE(f.ok);
    const MarkParams& s = f.block.Snapshot();
    const MarkParams d;
    EXPECT_FLOAT_EQ(s.cellSize, d.cellSize);
    EXPECT_FLOAT_EQ(s.positionJitter, d.positionJitter);
    EXPECT_FLOAT_EQ(s.angle, d.angle);
    EXPECT_FLOAT_EQ(s.angleJitter, d.angleJitter);
    EXPECT_FLOAT_EQ(s.tickLength, d.tickLength);
    EXPECT_FLOAT_EQ(s.strokeLength, d.strokeLength);
    EXPECT_FLOAT_EQ(s.dotRadius, d.dotRadius);
    EXPECT_FLOAT_EQ(s.speckRadiusPx, d.speckRadiusPx);
    EXPECT_FLOAT_EQ(s.lineWidthPx, d.lineWidthPx);
    EXPECT_FLOAT_EQ(s.veinWidth, d.veinWidth);
    EXPECT_FLOAT_EQ(s.veinSoftness, d.veinSoftness);
    EXPECT_FLOAT_EQ(s.minCellPx, d.minCellPx);
    EXPECT_FLOAT_EQ(s.fullCellPx, d.fullCellPx);
    EXPECT_FLOAT_EQ(s.seed, d.seed);
}

TEST(ToonMarkParams, EveryFieldHasSidecarRangeAndDefault)
{
    Json::Value doc;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(SidecarText());
    ASSERT_TRUE(Json::parseFromStream(b, in, &doc, &errs)) << errs;
    ASSERT_EQ(doc["entries"].size(), 14u);
    for (const Json::Value& e : doc["entries"])
    {
        const std::string key = e["key"].asString();
        EXPECT_EQ(key.rfind("marks.", 0), 0u) << key;
        ASSERT_TRUE(e.isMember("min") && e.isMember("max") && e.isMember("default")) << key;
        EXPECT_LT(e["min"].asDouble(), e["max"].asDouble()) << key;
        EXPECT_GE(e["default"].asDouble(), e["min"].asDouble()) << key;
        EXPECT_LE(e["default"].asDouble(), e["max"].asDouble()) << key;
        if (key == "marks.cellSize" || key == "marks.veinSoftness") EXPECT_GT(e["min"].asDouble(), 0.0) << key;
    }
}

TEST(ToonMarkParams, PackHasTheDocumentedLayoutAndTracksLiveTweaks)
{
    MarkFixture f;
    ASSERT_TRUE(f.ok);
    auto p = f.block.Pack();
    ASSERT_EQ(p.size(), 16u);
    const float expected[] = { 0.2f, 0.5f, 0.0f, 40.0f,  0.3f, 0.5f, 0.15f, 0.75f,  1.5f, 0.05f, 0.01f, 5.0f,  9.0f, 0.0f, 0.0f, 0.0f };
    for (size_t i = 0; i < 16; ++i) EXPECT_FLOAT_EQ(p[i], expected[i]) << i;

    f.block.Attributes().SetBaseValue(StringCRC("marks.cellSize"), 0.5f);
    f.block.Attributes().SetBaseValue(StringCRC("marks.dotRadius"), 0.25f);
    f.block.Attributes().SetBaseValue(StringCRC("marks.veinSoftness"), 0.02f);
    f.block.Attributes().SetBaseValue(StringCRC("marks.seed"), 7.0f);
    p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[0], 0.5f);
    EXPECT_FLOAT_EQ(p[6], 0.25f);
    EXPECT_FLOAT_EQ(p[10], 0.02f);
    EXPECT_FLOAT_EQ(p[13], 7.0f);
}

TEST(ToonMarkParams, OutOfRangeTweakClampsToSchemaRange)
{
    MarkFixture f;
    ASSERT_TRUE(f.ok);
    f.block.Attributes().SetBaseValue(StringCRC("marks.cellSize"), 0.0f);
    f.block.Attributes().SetBaseValue(StringCRC("marks.dotRadius"), 9.0f);
    f.block.Attributes().SetBaseValue(StringCRC("marks.veinSoftness"), 0.0f);
    const auto p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[0], 0.01f);
    EXPECT_FLOAT_EQ(p[6], 0.5f);
    EXPECT_FLOAT_EQ(p[10], 0.001f);
}
