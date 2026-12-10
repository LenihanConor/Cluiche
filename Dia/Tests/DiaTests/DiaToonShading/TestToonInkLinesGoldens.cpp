// TestToonInkLinesGoldens.cpp - Ink and Lines AC 7: one golden per toon ink/line function on its synthetic input
// (toonIsoInk, toonEdgeInk, toonFormLine, toonContour, toonBoilOffset), rendered by the cooked test shaders
// fs_toon_ink / fs_toon_lines / fs_toon_boil through the Foundation golden harness. A missing shader root FAILS the
// test; no device SKIPS it. Update the goldens with DIA_UPDATE_GOLDEN=1.

#include <gtest/gtest.h>

#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestShaders.h>
#include <DiaToonShading/BoilParams.h>
#include <DiaToonShading/InkParams.h>
#include <DiaToonShading/LineParams.h>
#include <DiaToonShading/Testing/ToonGoldenHarness.h>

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

    // Pixels whose red channel is far from the paper background (ink is dark on pale paper), and total pixels.
    size_t InkPixels(const Image& img)
    {
        size_t n = 0;
        for (size_t i = 0; i + 3 < img.rgba.size(); i += 4)
        {
            if (img.rgba[i] < 140) { ++n; }
        }
        return n;
    }
}

class DiaToonShading_InkLinesGolden : public ::testing::Test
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

    // Non-trivial ink (not blank, not saturated), then the golden compare.
    void CheckImage(const Image& img, const char* golden)
    {
        const size_t ink = InkPixels(img);
        const size_t total = static_cast<size_t>(img.width) * img.height;
        EXPECT_GT(ink, total / 100) << "image is (nearly) blank: " << golden;
        EXPECT_LT(ink, total / 2) << "image is saturated with ink: " << golden;

        const fs::path path = GoldenPath(golden);
        const GoldenResult r = CheckGolden(img, path, UpdateRequested());
        if (r.outcome == GoldenOutcome::Updated) { SUCCEED() << "golden updated: " << path.string(); return; }
        EXPECT_NE(GoldenOutcome::Missing, r.outcome) << "no golden at " << path.string() << " (run with DIA_UPDATE_GOLDEN=1)";
        EXPECT_EQ(GoldenOutcome::Match, r.outcome) << "max 3x3-mean diff " << r.maxDiff << " levels vs " << path.string();
    }

    Image RenderInk(float mode, float widthPx = 4.0f)
    {
        InkParams p;
        p.softness = 1.0f;
        return Render("toon_ink", { { "u_toonInk", Pack(p) }, { "u_toonInkCfg", { 0.5f, widthPx, 1.0f, mode } } });
    }

    Image RenderLines(float mode)
    {
        LineParams p;
        return Render("toon_lines", { { "u_toonLine", Pack(p) },
                                      { "u_toonLineCfg", { 0.5f, 0.5f, 0.7f, 3.0f } },   // light dir xyz, widthPx
                                      { "u_toonLineCfg2", { 0.1f, mode, 0.0f, 0.0f } } });   // contour interval, mode
    }

    Image RenderBoil(float boilFrame)
    {
        BoilParams b;
        b.on = true;
        b.amplitude = 0.05f;
        b.frequency = 6.0f;
        InkParams p;
        p.softness = 1.0f;
        return Render("toon_boil", { { "u_toonBoil", Pack(b) }, { "u_toonInk", Pack(p) },
                                     { "u_toonBoilCfg", { boilFrame, 3.0f, 0.5f, 0.0f } } });
    }

    Dia::Bgfx::Testing::BgfxTestDevice mDevice;
    bool mShadersFound = false;
};

TEST_F(DiaToonShading_InkLinesGolden, IsoInkMatchesGolden)
{
    if (!RequireShaders()) { return; }
    CheckImage(RenderInk(0.0f), "toon_iso_ink.tga");
}

TEST_F(DiaToonShading_InkLinesGolden, EdgeInkMatchesGolden)
{
    if (!RequireShaders()) { return; }
    CheckImage(RenderInk(1.0f), "toon_edge_ink.tga");
}

TEST_F(DiaToonShading_InkLinesGolden, FormLineMatchesGolden)
{
    if (!RequireShaders()) { return; }
    CheckImage(RenderLines(0.0f), "toon_form_line.tga");
}

TEST_F(DiaToonShading_InkLinesGolden, ContourMatchesGolden)
{
    if (!RequireShaders()) { return; }
    CheckImage(RenderLines(1.0f), "toon_contour.tga");
}

TEST_F(DiaToonShading_InkLinesGolden, BoilMatchesGolden)
{
    if (!RequireShaders()) { return; }
    CheckImage(RenderBoil(3.0f), "toon_boil.tga");
}

// The harness catches change: a different width and a different boil frame both fail the compare against the golden render.
TEST_F(DiaToonShading_InkLinesGolden, ChangedInputsFailTheCompare)
{
    if (!RequireShaders()) { return; }
    float diff = 0.0f;
    EXPECT_FALSE(CompareImages(RenderInk(0.0f, 8.0f), RenderInk(0.0f, 4.0f), &diff));
    EXPECT_GT(diff, kGoldenToleranceLevels);
    EXPECT_FALSE(CompareImages(RenderBoil(4.0f), RenderBoil(3.0f), &diff));
    EXPECT_GT(diff, kGoldenToleranceLevels);
    EXPECT_TRUE(CompareImages(RenderBoil(3.0f), RenderBoil(3.0f)));
}
