// TestToonLightHatchGoldens.cpp - Light and Hatch AC 7: one golden per function (toonRamp, toonNormalFromGradient,
// toonSlope, toonHatch) on its synthetic input, rendered by the cooked test shaders fs_toon_light / fs_toon_hatch
// through the Foundation golden harness. A missing shader root FAILS the
// test; no device SKIPS it. Update the goldens with DIA_UPDATE_GOLDEN=1.

#include <gtest/gtest.h>

#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestShaders.h>
#include <DiaToonShading/HatchParams.h>
#include <DiaToonShading/LightParams.h>
#include <DiaToonShading/Testing/ToonGoldenHarness.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>

using namespace Dia::ToonShading;
using namespace Dia::ToonShading::Testing;

namespace
{
    namespace fs = std::filesystem;

    constexpr uint16_t kSize = 96;

    // Walks up from this source file to the repo root (the directory containing Dia/DiaToonShading).
    fs::path GoldenPath(const char* name)
    {
        const std::string rel = std::string("Dia/DiaToonShading/Testing/Data/golden/") + name;
        std::error_code ec;
        fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            if (fs::is_directory(dir / "Dia/DiaToonShading/Testing", ec)) { return dir / rel; }
            const fs::path parent = dir.parent_path();
            if (parent == dir) { break; }
            dir = parent;
        }
        return fs::path(rel);
    }

    template <typename P>
    std::vector<float> Pack(const P& p)
    {
        std::vector<float> data(P::kSlotCount * kSlotComponents, 0.0f);
        SlotWriter w(data.data(), P::kSlotCount);
        p.Pack(w);
        return data;
    }
}


class ToonGoldenFixture : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!mDevice.Init())
            GTEST_SKIP() << mDevice.FailureReason();
        mShadersFound = Dia::Bgfx::Testing::IsAvailable();
    }

    void TearDown() override { mDevice.Shutdown(); }

    bool RequireShaders()
    {
        EXPECT_TRUE(mShadersFound) << Dia::Bgfx::Testing::MissingMessage();
        return mShadersFound;
    }

    Image Render(const char* fs, const std::vector<ToonUniform>& u)
    {
        ToonRenderHarness h(Dia::Bgfx::Testing::ShaderRoot());
        Image img;
        EXPECT_TRUE(h.Render(fs, kSize, kSize, u, img)) << fs;
        return img;
    }

    void CheckGoldenImage(const Image& img, const char* golden)
    {
        const fs::path path = GoldenPath(golden);
        const GoldenResult r = CheckGolden(img, path, UpdateRequested());
        if (r.outcome == GoldenOutcome::Updated) { SUCCEED() << "golden updated: " << path.string(); return; }
        EXPECT_NE(GoldenOutcome::Missing, r.outcome) << "no golden at " << path.string() << " (run with DIA_UPDATE_GOLDEN=1)";
        EXPECT_EQ(GoldenOutcome::Match, r.outcome) << "max 3x3-mean diff " << r.maxDiff << " levels vs " << path.string();
    }

    // The pixels differ from one another (not a blank or uniform image).
    static void ExpectVaried(const Image& img, const char* what)
    {
        uint8_t lo = 255, hi = 0;
        for (size_t i = 0; i + 3 < img.rgba.size(); i += 4)
        {
            lo = std::min(lo, img.rgba[i]);
            hi = std::max(hi, img.rgba[i]);
        }
        EXPECT_GT(hi - lo, 40) << "image is (nearly) uniform: " << what;
    }

    // mode: 0 = ramp, 1 = slope sweep, 2 = gradient normal.
    Image RenderLight(float mode, int32_t bandCount = 3)
    {
        LightParams p;
        p.bandCount = bandCount;
        p.banding = 1.0f;
        return Render("toon_light", { { "u_toonLight", Pack(p) }, { "u_toonLightCfg", { 0.4f, 0.5f, 0.76f, mode } } });
    }

    Image RenderHatch(float coverage = 0.40f)
    {
        HatchParams p;
        p.noiseAmount = 0.0f;
        const float pixelScale = 0.05f;
        return Render("toon_hatch", { { "u_toonHatch", Pack(p) },
                                      { "u_toonHatchCfg", { coverage, 0.5f, pixelScale, pixelScale * kSize } } });
    }

    Dia::Bgfx::Testing::BgfxTestDevice mDevice;
    bool mShadersFound = false;
};

class ToonLightGolden : public ToonGoldenFixture {};
class ToonHatchGolden : public ToonGoldenFixture {};

TEST_F(ToonLightGolden, RampMatchesGolden)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderLight(0.0f);
    ExpectVaried(img, "toon_ramp");
    CheckGoldenImage(img, "toon_ramp.tga");
}

TEST_F(ToonLightGolden, GradientNormalMatchesGolden)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderLight(2.0f);
    ExpectVaried(img, "toon_gradient_normal");
    CheckGoldenImage(img, "toon_gradient_normal.tga");
}

TEST_F(ToonLightGolden, SlopeMatchesGolden)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderLight(1.0f);
    ExpectVaried(img, "toon_slope");
    CheckGoldenImage(img, "toon_slope.tga");
}

TEST_F(ToonHatchGolden, HatchMatchesGolden)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderHatch();
    ExpectVaried(img, "toon_hatch");
    CheckGoldenImage(img, "toon_hatch.tga");
}

// The harness catches change: a different band count / hatch coverage fails the compare against the golden render.
TEST_F(ToonLightGolden, ChangedBandCountFailsTheCompare)
{
    if (!RequireShaders()) { return; }
    float diff = 0.0f;
    EXPECT_FALSE(CompareImages(RenderLight(0.0f, 5), RenderLight(0.0f, 3), &diff));
    EXPECT_GT(diff, kGoldenToleranceLevels);
}

TEST_F(ToonHatchGolden, ChangedCoverageFailsTheCompare)
{
    if (!RequireShaders()) { return; }
    float diff = 0.0f;
    EXPECT_FALSE(CompareImages(RenderHatch(0.7f), RenderHatch(0.4f), &diff));
    EXPECT_GT(diff, kGoldenToleranceLevels);
    EXPECT_TRUE(CompareImages(RenderHatch(), RenderHatch()));
}
