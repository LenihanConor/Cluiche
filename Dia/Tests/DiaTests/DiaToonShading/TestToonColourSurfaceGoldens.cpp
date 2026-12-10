// TestToonColourSurfaceGoldens.cpp - Colour and Surface AC 8: one golden per function (toonPaletteSlots, toonMarks,
// toonOverlay, toonBandGrade, toonGradeCrossFade, toonGrain) on its synthetic input, rendered by the cooked test shaders
// fs_toon_palette / fs_toon_marks / fs_toon_overlay / fs_toon_grade / fs_toon_grain through the Foundation golden
// harness. A missing shader root FAILS the test; no device SKIPS it. Update the goldens with DIA_UPDATE_GOLDEN=1.

#include <gtest/gtest.h>

#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestShaders.h>
#include <DiaToonShading/BandGradeParams.h>
#include <DiaToonShading/GradePresetsParams.h>
#include <DiaToonShading/GrainParams.h>
#include <DiaToonShading/MarkParams.h>
#include <DiaToonShading/OverlayParams.h>
#include <DiaToonShading/PaletteParams.h>
#include <DiaToonShading/Testing/ToonGoldenHarness.h>

#include <algorithm>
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

    class ToonColourSurfaceGolden : public ::testing::Test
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

        Image RenderPalette(float secondaryThreshold = 0.45f)
        {
            PaletteParams p;
            p.secondaryThreshold = secondaryThreshold;
            p.accentThreshold = 0.7f;
            return Render("toon_palette", { { "u_toonPalette", Pack(p) }, { "u_toonPaletteCfg", { 1.0f, 0, 0, 0 } },
                                            { "u_toonPaletteColours", { 0.85f, 0.75f, 0.45f, 1,  0.25f, 0.45f, 0.70f, 1,  0.80f, 0.20f, 0.15f, 1 } } });
        }

        Image RenderMarks(float density = 0.8f)
        {
            MarkParams p;
            const float across = 2.0f;
            return Render("toon_marks", { { "u_toonMarks", Pack(p) }, { "u_toonMarksCfg", { 0.0f, density, across / kSize, across } } });
        }

        Image RenderOverlay(float strength = 1.0f)
        {
            OverlayParams p;
            p.strength = strength;
            p.threshold = 0.5f;
            p.falloff = 0.25f;
            p.weightA = 0.5f;
            return Render("toon_overlay", { { "u_toonOverlay", Pack(p) }, { "u_toonOverlayCfg", { 0.0f, 0, 0, 0 } },
                                            { "u_toonOverlayColours", { 0.35f, 0.55f, 0.30f, 1,  0.95f, 0.95f, 1.0f, 1 } } });
        }

        // view: 1 = band grade over the whole square, 2 = grade cross-fade over the whole square.
        Image RenderGrade(float view, float bandSat = 0.8f)
        {
            BandGradeParams b;
            b.sat0 = 0.0f; b.sat1 = bandSat; b.sat2 = -bandSat; b.sat3 = 0.0f;
            b.bareStrength = 1.0f;
            GradePresetsParams g;
            g.preset0Mode = GradePresetsParams::kModeScreen;   g.preset0R = 0.9f; g.preset0G = 0.8f; g.preset0B = 0.3f; g.preset0Strength = 0.8f;
            g.preset1Mode = GradePresetsParams::kModeMultiply; g.preset1R = 0.4f; g.preset1G = 0.5f; g.preset1B = 0.9f; g.preset1Strength = 0.9f;
            return Render("toon_grade", { { "u_toonBandGrade", Pack(b) }, { "u_toonGradePresets", Pack(g) },
                                          { "u_toonGradeColours", { 0.55f, 0.45f, 0.35f, view,  0.92f, 0.92f, 0.95f, 0 } } });
        }

        Image RenderGrain(float strength = 0.6f)
        {
            GrainParams p;
            p.strength = strength;
            p.cellsPerUv = 96.0f;
            return Render("toon_grain", { { "u_toonGrain", Pack(p) }, { "u_toonGrainColour", { 0.5f, 0.5f, 0.5f, 1 } } });
        }

        Dia::Bgfx::Testing::BgfxTestDevice mDevice;
        bool mShadersFound = false;
    };
}

TEST_F(ToonColourSurfaceGolden, PaletteMatchesGolden)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderPalette();
    ExpectVaried(img, "toon_palette");
    CheckGoldenImage(img, "toon_palette.tga");
}

TEST_F(ToonColourSurfaceGolden, MarksMatchesGolden)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderMarks();
    ExpectVaried(img, "toon_marks");
    CheckGoldenImage(img, "toon_marks.tga");
}

TEST_F(ToonColourSurfaceGolden, OverlayMatchesGolden)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderOverlay();
    ExpectVaried(img, "toon_overlay");
    CheckGoldenImage(img, "toon_overlay.tga");
}

TEST_F(ToonColourSurfaceGolden, BandGradeMatchesGolden)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderGrade(1.0f);
    ExpectVaried(img, "toon_band_grade");
    CheckGoldenImage(img, "toon_band_grade.tga");
}

TEST_F(ToonColourSurfaceGolden, GradeCrossFadeMatchesGolden)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderGrade(2.0f);
    ExpectVaried(img, "toon_grade_crossfade");
    CheckGoldenImage(img, "toon_grade_crossfade.tga");
}

TEST_F(ToonColourSurfaceGolden, GrainMatchesGolden)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderGrain();
    ExpectVaried(img, "toon_grain");
    CheckGoldenImage(img, "toon_grain.tga");
}

// The harness catches change: a different parameter fails the compare against the golden render.
TEST_F(ToonColourSurfaceGolden, ChangedParametersFailTheCompare)
{
    if (!RequireShaders()) { return; }
    float diff = 0.0f;
    EXPECT_FALSE(CompareImages(RenderPalette(0.3f), RenderPalette(0.45f), &diff));
    EXPECT_GT(diff, kGoldenToleranceLevels);
    EXPECT_FALSE(CompareImages(RenderMarks(0.3f), RenderMarks(0.8f)));
    EXPECT_FALSE(CompareImages(RenderOverlay(0.3f), RenderOverlay(1.0f)));
    EXPECT_FALSE(CompareImages(RenderGrade(1.0f, 0.2f), RenderGrade(1.0f, 0.8f)));
    EXPECT_FALSE(CompareImages(RenderGrain(0.2f), RenderGrain(0.6f)));
    EXPECT_TRUE(CompareImages(RenderGrain(), RenderGrain()));
}

// Strength 0 renders a flat base: the grain neutral default holds through the cooked shader.
TEST_F(ToonColourSurfaceGolden, GrainAtStrengthZeroIsFlat)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderGrain(0.0f);
    for (size_t i = 0; i + 3 < img.rgba.size(); i += 4)
    {
        ASSERT_NEAR(img.rgba[i], 128, 1);
    }
}
