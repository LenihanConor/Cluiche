// TestToonHatch.cpp - Light and Hatch Task 2 (AC 4, 6) against the CPU reference of toon/hatch.sh, plus the
// HatchParams convention (sidecar defaults == struct defaults, Pack layout, range clamp).

#include <gtest/gtest.h>

#include <DiaToonShading/HatchParams.h>
#include <DiaToonShading/Testing/HatchReference.h>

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
        const char* rel = "Dia/DiaToonShading/Testing/Data/hatch_params.schema.json";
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

    HatchParams Make(float strokeAngle = 45.0f, float crossThreshold = 0.5f, float spacingPx = 8.0f)
    {
        HatchParams p;
        p.strokeAngle = strokeAngle;
        p.crossHatchThreshold = crossThreshold;
        p.spacingMinPx = spacingPx;
        return p;
    }

    // Ink at points displaced along the primary stroke direction from (ox, oy): differs only if a cross stroke is there.
    float MaxAlongStrokeVariation(float coverage, const HatchParams& p, float ox, float oy)
    {
        const float a = p.strokeAngle * 0.017453292519943295f;
        float lo = 2.0f, hi = -1.0f;
        for (int k = 0; k < 64; ++k)
        {
            const float t = static_cast<float>(k) * 1.37f;
            const float v = ToonHatch({ ox + std::cos(a) * t, oy + std::sin(a) * t }, coverage, 0.5f, 1.0f, p);
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
        return hi - lo;
    }

    // Largest across-stroke variation over a grid of start points, for a given coverage.
    float WorstAlongVariation(float coverage, const HatchParams& p)
    {
        float worst = 0.0f;
        for (int j = 0; j < 8; ++j)
        {
            for (int i = 0; i < 8; ++i)
            {
                worst = std::max(worst, MaxAlongStrokeVariation(coverage, p, 0.9f * i + 0.2f, 1.1f * j + 0.3f));
            }
        }
        return worst;
    }
}

TEST(ToonHatch, MeasuredCoverageTracksTargetWithin5Points)   // AC 4
{
    for (float target : { 0.10f, 0.15f, 0.40f, 0.70f, 0.80f })
    {
        const float measured = MeasureHatchCoverage(target, 0.5f, 1.0f, Make());
        EXPECT_NEAR(measured, target, 0.05f) << "target " << target;
    }
}

TEST(ToonHatch, CoverageHoldsAtOtherAnglesSpacingsAndPixelScales)   // AC 4
{
    for (float angle : { 0.0f, 20.0f, 45.0f, -60.0f, 90.0f })
    {
        for (float spacing : { 5.0f, 8.0f, 11.0f })
        {
            for (float target : { 0.15f, 0.40f, 0.80f })
            {
                const float m = MeasureHatchCoverage(target, 0.5f, 1.0f, Make(angle, 0.5f, spacing));
                EXPECT_NEAR(m, target, 0.05f) << "angle " << angle << " spacing " << spacing << " target " << target;
            }
        }
    }
    for (float ps : { 0.25f, 3.0f })
    {
        EXPECT_NEAR(MeasureHatchCoverage(0.4f, 0.5f, ps, Make()), 0.4f, 0.05f) << "pixelScale " << ps;
    }
}

TEST(ToonHatch, CoverageHoldsForCrossThresholdSettings)   // AC 4
{
    for (float thr : { 0.2f, 0.5f, 0.9f })
    {
        for (float target : { 0.10f, 0.40f, 0.70f, 0.80f })
        {
            EXPECT_NEAR(MeasureHatchCoverage(target, 0.5f, 1.0f, Make(45.0f, thr)), target, 0.05f) << "thr " << thr << " target " << target;
        }
    }
}

TEST(ToonHatch, ZeroCoverageIsNoInkAndFullCoverageIsAllInk)
{
    EXPECT_FLOAT_EQ(MeasureHatchCoverage(0.0f, 0.5f, 1.0f, Make()), 0.0f);
    EXPECT_FLOAT_EQ(MeasureHatchCoverage(1.0f, 0.5f, 1.0f, Make()), 1.0f);
}

TEST(ToonHatch, CoverageIsMonotonicInTarget)
{
    float prev = -1.0f;
    for (int i = 0; i <= 20; ++i)
    {
        const float m = MeasureHatchCoverage(static_cast<float>(i) / 20.0f, 0.5f, 1.0f, Make(), 128, 128);
        EXPECT_GE(m, prev - 0.01f) << "i " << i;
        prev = m;
    }
}

TEST(ToonHatch, InkStaysInZeroToOneAndIsFiniteIncludingZeroPixelScale)
{
    for (float ps : { 0.0f, 0.5f, 1.0f, 100.0f })
    {
        for (float cov : { -0.5f, 0.0f, 0.3f, 0.7f, 1.0f, 2.0f })
        {
            for (int i = 0; i < 50; ++i)
            {
                const float v = ToonHatch({ i * 0.73f, i * 1.31f }, cov, 0.2f, ps, Make());
                EXPECT_FALSE(std::isnan(v));
                EXPECT_GE(v, 0.0f);
                EXPECT_LE(v, 1.0f);
            }
        }
    }
}

TEST(ToonHatch, DeterministicAndInvariantUnderUniformScaleOfUvAndPixelScale)
{
    HatchParams p = Make();
    p.noiseAmount = 0.6f;
    for (int i = 0; i < 40; ++i)
    {
        const float x = i * 0.91f, y = i * 0.37f + 2.0f;
        EXPECT_FLOAT_EQ(ToonHatch({ x, y }, 0.6f, 0.4f, 1.0f, p), ToonHatch({ x, y }, 0.6f, 0.4f, 1.0f, p));
        EXPECT_NEAR(ToonHatch({ x * 4.0f, y * 4.0f }, 0.6f, 0.4f, 4.0f, p), ToonHatch({ x, y }, 0.6f, 0.4f, 1.0f, p), 2e-3f);
    }
}

TEST(ToonHatch, ShadeGainZeroIgnoresShade)
{
    const HatchParams p = Make();
    for (float shade : { 0.0f, 0.25f, 0.5f, 1.0f })
    {
        EXPECT_NEAR(MeasureHatchCoverage(0.4f, shade, 1.0f, p), MeasureHatchCoverage(0.4f, 0.5f, 1.0f, p), 1e-5f);
    }
}

TEST(ToonHatch, ShadeGainShiftsTargetTowardDarkAndAwayFromLit)
{
    HatchParams p = Make();
    p.shadeGain = 0.6f;
    EXPECT_NEAR(MeasureHatchCoverage(0.4f, 0.0f, 1.0f, p), 0.4f + 0.3f, 0.05f);   // dark: more ink
    EXPECT_NEAR(MeasureHatchCoverage(0.4f, 1.0f, 1.0f, p), 0.4f - 0.3f, 0.05f);   // lit: less ink
    EXPECT_NEAR(MeasureHatchCoverage(0.4f, 0.5f, 1.0f, p), 0.4f, 0.05f);          // mid shade: unchanged
    EXPECT_FLOAT_EQ(MeasureHatchCoverage(0.9f, 0.0f, 1.0f, p), 1.0f);             // target clamps at 1
    EXPECT_FLOAT_EQ(MeasureHatchCoverage(0.1f, 1.0f, 1.0f, p), 0.0f);             // and at 0
}

TEST(ToonHatch, NoiseChangesStrokesButNotMeanCoverage)
{
    HatchParams quiet = Make();
    HatchParams noisy = Make();
    noisy.noiseAmount = 1.0f;
    int differing = 0;
    for (int i = 0; i < 400; ++i)
    {
        const ToonVec2 uv = { 0.5f + (i % 20) * 1.0f, 0.5f + (i / 20) * 1.0f };
        if (std::fabs(ToonHatch(uv, 0.3f, 0.5f, 1.0f, quiet) - ToonHatch(uv, 0.3f, 0.5f, 1.0f, noisy)) > 0.05f) ++differing;
    }
    EXPECT_GT(differing, 20);
    for (float target : { 0.15f, 0.40f, 0.70f })
    {
        EXPECT_NEAR(MeasureHatchCoverage(target, 0.5f, 1.0f, noisy, 384, 384), target, 0.05f) << "target " << target;
    }
}

TEST(ToonHatch, NoCrossStrokesBelowThresholdAndCrossStrokesAbove)   // AC 6
{
    const HatchParams p = Make(30.0f, 0.5f);
    // Below and at the threshold the ink never changes along the stroke direction (one direction only).
    for (float cov : { 0.10f, 0.30f, 0.49f, 0.5f })
    {
        EXPECT_NEAR(WorstAlongVariation(cov, p), 0.0f, 1e-3f) << "coverage " << cov;
    }
    // Above it the second direction crosses the first.
    for (float cov : { 0.55f, 0.70f, 0.80f })
    {
        EXPECT_GT(WorstAlongVariation(cov, p), 0.4f) << "coverage " << cov;
    }
}

TEST(ToonHatch, CrossThresholdIsAParameter)   // AC 6
{
    HatchParams low = Make(30.0f, 0.2f);
    HatchParams high = Make(30.0f, 0.9f);
    EXPECT_GT(WorstAlongVariation(0.5f, low), 0.4f);
    EXPECT_NEAR(WorstAlongVariation(0.5f, high), 0.0f, 1e-3f);
}

TEST(ToonHatch, ShadeDrivenCoverageCrossesTheThresholdToo)   // AC 6
{
    HatchParams p = Make(30.0f, 0.5f);
    p.shadeGain = 1.0f;
    EXPECT_NEAR(WorstAlongVariation(0.4f, p), 0.0f, 1e-3f);   // shade 0.5: target 0.4, below
    // shade 0.0 raises the target to 0.9; need ToonHatch with that shade
    float lo = 2.0f, hi = -1.0f;
    const float a = 30.0f * 0.017453292519943295f;
    for (int k = 0; k < 64; ++k)
    {
        const float v = ToonHatch({ 3.3f + std::cos(a) * k * 1.37f, 2.2f + std::sin(a) * k * 1.37f }, 0.4f, 0.0f, 1.0f, p);
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    EXPECT_GT(hi - lo, 0.4f);
}

namespace
{
    struct HatchFixture
    {
        ToonParamBlock<HatchParams> block;
        ParamError err;
        bool ok = false;
        HatchFixture() { ok = block.Load(SidecarText().c_str(), "hatch_params", err); }
    };
}

TEST(ToonHatchParams, SidecarLoadsAndBindingCoversEveryField)
{
    HatchFixture f;
    ASSERT_TRUE(f.ok) << f.err.reason.AsCStr();
    EXPECT_TRUE(f.block.Report().IsClean());
    EXPECT_EQ(f.block.Binding().BindingCount(), 7u);
    EXPECT_EQ(f.block.File().Schema().GetAttributeCount(), 7u);
}

TEST(ToonHatchParams, SidecarDefaultsEqualStructDefaults)
{
    HatchFixture f;
    ASSERT_TRUE(f.ok);
    const HatchParams& s = f.block.Snapshot();
    const HatchParams d;
    EXPECT_FLOAT_EQ(s.shadeGain, d.shadeGain);
    EXPECT_FLOAT_EQ(s.noiseAmount, d.noiseAmount);
    EXPECT_FLOAT_EQ(s.crossHatchThreshold, d.crossHatchThreshold);
    EXPECT_FLOAT_EQ(s.strokeAngle, d.strokeAngle);
    EXPECT_FLOAT_EQ(s.crossAngleOffset, d.crossAngleOffset);
    EXPECT_FLOAT_EQ(s.spacingMinPx, d.spacingMinPx);
    EXPECT_FLOAT_EQ(s.spacingMaxPx, d.spacingMaxPx);
    EXPECT_FLOAT_EQ(d.shadeGain, 0.0f);     // neutral defaults
    EXPECT_FLOAT_EQ(d.noiseAmount, 0.0f);
}

TEST(ToonHatchParams, EveryFieldHasSidecarRangeAndDefaultAndSpacingIsPositive)
{
    Json::Value doc;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(SidecarText());
    ASSERT_TRUE(Json::parseFromStream(b, in, &doc, &errs)) << errs;
    ASSERT_EQ(doc["entries"].size(), 7u);
    for (const Json::Value& e : doc["entries"])
    {
        const std::string key = e["key"].asString();
        EXPECT_EQ(key.rfind("hatch.", 0), 0u) << key;
        ASSERT_TRUE(e.isMember("min") && e.isMember("max") && e.isMember("default")) << key;
        EXPECT_LT(e["min"].asDouble(), e["max"].asDouble()) << key;
        EXPECT_GE(e["default"].asDouble(), e["min"].asDouble()) << key;
        EXPECT_LE(e["default"].asDouble(), e["max"].asDouble()) << key;
        if (key == "hatch.spacingMinPx" || key == "hatch.spacingMaxPx") EXPECT_GT(e["min"].asDouble(), 0.0);
        if (key == "hatch.crossHatchThreshold") EXPECT_LT(e["max"].asDouble(), 1.0);
    }
}

TEST(ToonHatchParams, PackHasTheDocumentedLayoutAndTracksLiveTweaks)
{
    HatchFixture f;
    ASSERT_TRUE(f.ok);
    auto p = f.block.Pack();
    ASSERT_EQ(p.size(), 8u);
    EXPECT_FLOAT_EQ(p[0], 0.0f);
    EXPECT_FLOAT_EQ(p[1], 0.0f);
    EXPECT_FLOAT_EQ(p[2], 0.5f);
    EXPECT_FLOAT_EQ(p[3], 45.0f);
    EXPECT_FLOAT_EQ(p[4], 90.0f);
    EXPECT_FLOAT_EQ(p[5], 6.0f);
    EXPECT_FLOAT_EQ(p[6], 12.0f);
    EXPECT_FLOAT_EQ(p[7], 0.0f);

    f.block.Attributes().SetBaseValue(StringCRC("hatch.shadeGain"), 0.7f);
    f.block.Attributes().SetBaseValue(StringCRC("hatch.noiseAmount"), 0.3f);
    f.block.Attributes().SetBaseValue(StringCRC("hatch.crossHatchThreshold"), 0.6f);
    f.block.Attributes().SetBaseValue(StringCRC("hatch.strokeAngle"), -20.0f);
    f.block.Attributes().SetBaseValue(StringCRC("hatch.crossAngleOffset"), 60.0f);
    f.block.Attributes().SetBaseValue(StringCRC("hatch.spacingMinPx"), 4.0f);
    f.block.Attributes().SetBaseValue(StringCRC("hatch.spacingMaxPx"), 20.0f);
    p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[0], 0.7f);
    EXPECT_FLOAT_EQ(p[1], 0.3f);
    EXPECT_FLOAT_EQ(p[2], 0.6f);
    EXPECT_FLOAT_EQ(p[3], -20.0f);
    EXPECT_FLOAT_EQ(p[4], 60.0f);
    EXPECT_FLOAT_EQ(p[5], 4.0f);
    EXPECT_FLOAT_EQ(p[6], 20.0f);
}

TEST(ToonHatchParams, OutOfRangeTweakClampsToSchemaRange)
{
    HatchFixture f;
    ASSERT_TRUE(f.ok);
    f.block.Attributes().SetBaseValue(StringCRC("hatch.spacingMinPx"), 0.0f);
    f.block.Attributes().SetBaseValue(StringCRC("hatch.crossHatchThreshold"), 5.0f);
    f.block.Attributes().SetBaseValue(StringCRC("hatch.noiseAmount"), -3.0f);
    const auto p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[5], 2.0f);
    EXPECT_FLOAT_EQ(p[2], 0.95f);
    EXPECT_FLOAT_EQ(p[1], 0.0f);
}
