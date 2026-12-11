// TestToonGolden.cpp - golden / read-back harness for the toon shader library (AC 5), plus the dx11 read-back halves
// of AC 2 (noise.sh vs the CPU reference at 1e-4) and AC 4 (fixed uniform layout round trip).
//
// Uses the headless BgfxTestDevice and the cooked toon test shaders (fs_toon_foundation / fs_toon_probe /
// fs_toon_packprobe); a missing shader root FAILS the test. Update the golden with DIA_UPDATE_GOLDEN=1.

#include <gtest/gtest.h>
#include <TestPaths.h>

#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestShaders.h>
#include <DiaToonShading/Testing/NoiseFixedPoints.h>
#include <DiaToonShading/Testing/ParamsReference.h>
#include <DiaToonShading/Testing/SampleParams.h>
#include <DiaToonShading/Testing/ToonGoldenHarness.h>

#include <cmath>
#include <filesystem>
#include <string>
#include <process.h>   // _getpid: shards are separate processes

using namespace Dia::ToonShading;
using namespace Dia::ToonShading::Testing;
using namespace Dia::ToonShading::Reference;

namespace
{
    namespace fs = std::filesystem;

    constexpr uint16_t kSize = 64;
    const char* kGoldenRel = "Dia/DiaToonShading/Testing/Data/golden/toon_foundation.tga";

    // Walks up from this source file to the repo root (the directory containing Dia/DiaToonShading).
    fs::path GoldenPath()
    {
        std::error_code ec;
        fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            if (fs::is_directory(dir / "Dia/DiaToonShading/Testing", ec)) { return dir / kGoldenRel; }
            const fs::path parent = dir.parent_path();
            if (parent == dir) { break; }
            dir = parent;
        }
        return fs::path(kGoldenRel);
    }

    Image Solid(uint16_t w, uint16_t h, uint8_t v)
    {
        Image img;
        img.width = w;
        img.height = h;
        img.rgba.assign(static_cast<size_t>(w) * h * 4, v);
        return img;
    }

    // Keeps the foundation shader out of saturation (the default SampleParams multiply it to plain white).
    SampleParams GoldenParams()
    {
        SampleParams p;
        p.strength = 0.05f;
        p.width = 0.05f;
        p.threshold = 0.05f;
        p.enabled = true;
        p.steps = 0;
        p.mode = SampleMode::Soft;
        return p;
    }

    std::vector<float> PackSample(const SampleParams& p)
    {
        std::vector<float> data(SampleParams::kSlotCount * kSlotComponents, 0.0f);
        SlotWriter w(data.data(), SampleParams::kSlotCount);
        p.Pack(w);
        return data;
    }

    fs::path TempFile(const char* name)
    {
        return Dia::Testing::TempDir() / (std::string("ToonGolden_") + std::to_string(_getpid()) + "_" + name);
    }
}

// ---- CPU only: compare + file handling ------------------------------------------------------

TEST(DiaToonShading_GoldenCompare, IdenticalImagesMatch)
{
    float diff = -1.0f;
    EXPECT_TRUE(CompareImages(Solid(8, 8, 100), Solid(8, 8, 100), &diff));
    EXPECT_FLOAT_EQ(0.0f, diff);
}

TEST(DiaToonShading_GoldenCompare, OneLevelDifferenceIsWithinToleranceTwoIsNot)
{
    EXPECT_TRUE(CompareImages(Solid(8, 8, 100), Solid(8, 8, 101)));
    EXPECT_FALSE(CompareImages(Solid(8, 8, 100), Solid(8, 8, 102)));
}

TEST(DiaToonShading_GoldenCompare, SingleHotPixelIsAveragedByTheThreeByThreeMean)
{
    Image a = Solid(8, 8, 100);
    Image b = Solid(8, 8, 100);
    b.rgba[(4 * 8 + 4) * 4] = 109;   // +9 in one channel of one pixel -> 3x3 mean moves by exactly 1
    EXPECT_TRUE(CompareImages(a, b));
    b.rgba[(4 * 8 + 4) * 4] = 112;   // +12 -> mean moves by 1.33
    EXPECT_FALSE(CompareImages(a, b));
}

TEST(DiaToonShading_GoldenCompare, SizeMismatchFails)
{
    float diff = 0.0f;
    EXPECT_FALSE(CompareImages(Solid(8, 8, 1), Solid(8, 4, 1), &diff));
    EXPECT_TRUE(std::isinf(diff));
}

TEST(DiaToonShading_GoldenCompare, MissingGoldenReportsMissing)
{
    const fs::path p = TempFile("missing.tga");
    fs::remove(p);
    EXPECT_EQ(GoldenOutcome::Missing, CheckGolden(Solid(4, 4, 9), p, false).outcome);
}

TEST(DiaToonShading_GoldenCompare, UpdateRewritesTheFileAndThenMatches)
{
    const fs::path p = TempFile("update.tga");
    fs::remove(p);
    Image first = Solid(8, 8, 50);
    first.rgba[7] = 200;
    EXPECT_EQ(GoldenOutcome::Updated, CheckGolden(first, p, true).outcome);
    EXPECT_EQ(GoldenOutcome::Match, CheckGolden(first, p, false).outcome);

    const Image other = Solid(8, 8, 90);
    const GoldenResult bad = CheckGolden(other, p, false);
    EXPECT_EQ(GoldenOutcome::Mismatch, bad.outcome);
    EXPECT_GT(bad.maxDiff, kGoldenToleranceLevels);

    EXPECT_EQ(GoldenOutcome::Updated, CheckGolden(other, p, true).outcome);   // update switch rewrites the stored file
    EXPECT_EQ(GoldenOutcome::Match, CheckGolden(other, p, false).outcome);
    fs::remove(p);
}

TEST(DiaToonShading_GoldenCompare, TgaRoundTripsExactly)
{
    Image img = Solid(5, 3, 0);
    for (size_t i = 0; i < img.rgba.size(); ++i) { img.rgba[i] = static_cast<uint8_t>(i * 7); }
    const fs::path p = TempFile("roundtrip.tga");
    ASSERT_TRUE(WriteTga(p, img));
    Image back;
    ASSERT_TRUE(ReadTga(p, back));
    EXPECT_EQ(img.width, back.width);
    EXPECT_EQ(img.height, back.height);
    EXPECT_EQ(img.rgba, back.rgba);
    fs::remove(p);
}

// ---- GPU: headless dx11 -----------------------------------------------------------------------

class DiaToonShading_GoldenGpu : public ::testing::Test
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

    Image RenderFoundation(const SampleParams& p)
    {
        ToonRenderHarness h(Dia::Bgfx::Testing::ShaderRoot());
        std::vector<ToonUniform> u;
        u.push_back({ "u_toonParams", PackSample(p) });
        Image img;
        EXPECT_TRUE(h.Render("toon_foundation", kSize, kSize, u, img));
        return img;
    }

    Dia::Bgfx::Testing::BgfxTestDevice mDevice;
    bool mShadersFound = false;
};

// AC 5: the foundation shader render matches the stored golden within 1/255 on a 3x3 mean.
TEST_F(DiaToonShading_GoldenGpu, FoundationRenderMatchesGolden)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderFoundation(GoldenParams());
    const fs::path golden = GoldenPath();
    const GoldenResult r = CheckGolden(img, golden, UpdateRequested());
    if (r.outcome == GoldenOutcome::Updated) { SUCCEED() << "golden updated: " << golden.string(); return; }
    EXPECT_NE(GoldenOutcome::Missing, r.outcome) << "no golden at " << golden.string() << " (run with DIA_UPDATE_GOLDEN=1)";
    EXPECT_EQ(GoldenOutcome::Match, r.outcome) << "max 3x3-mean diff " << r.maxDiff << " levels vs " << golden.string();
}

// AC 5: a deliberately different render (other uniform values through the same harness) fails the compare.
TEST_F(DiaToonShading_GoldenGpu, DifferentRenderFailsTheCompare)
{
    if (!RequireShaders()) { return; }
    const Image base = RenderFoundation(GoldenParams());
    SampleParams other = GoldenParams();
    other.strength = 0.2f;
    const Image changed = RenderFoundation(other);

    float diff = 0.0f;
    EXPECT_FALSE(CompareImages(changed, base, &diff));
    EXPECT_GT(diff, kGoldenToleranceLevels);

    // And the same inputs render identically twice (deterministic).
    EXPECT_TRUE(CompareImages(RenderFoundation(GoldenParams()), base));

    // Fail path through CheckGolden against a temp golden written from the base render.
    const fs::path p = TempFile("gpu.tga");
    EXPECT_EQ(GoldenOutcome::Updated, CheckGolden(base, p, true).outcome);
    EXPECT_EQ(GoldenOutcome::Match, CheckGolden(base, p, false).outcome);
    EXPECT_EQ(GoldenOutcome::Mismatch, CheckGolden(changed, p, false).outcome);
    fs::remove(p);
}

// AC 2: toon/noise.sh on dx11 matches the CPU reference at NoiseFixedPoints within 1e-4.
TEST_F(DiaToonShading_GoldenGpu, NoiseMatchesCpuReferenceOnDx11)
{
    if (!RequireShaders()) { return; }
    constexpr size_t kCount = sizeof(kNoiseFixedPoints) / sizeof(kNoiseFixedPoints[0]);
    ASSERT_LE(kCount, 16u);

    std::vector<float> pts(16 * 4, 0.0f);
    for (size_t i = 0; i < kCount; ++i) { pts[i * 4] = kNoiseFixedPoints[i].x; pts[i * 4 + 1] = kNoiseFixedPoints[i].y; }
    std::vector<ToonUniform> u;
    u.push_back({ "u_toonProbePts", pts });
    u.push_back({ "u_toonProbeCfg", { static_cast<float>(kNoiseFixedOctaves), kNoiseFixedLacunarity, kNoiseFixedGain, 0.0f } });

    ToonRenderHarness h(Dia::Bgfx::Testing::ShaderRoot());
    Image img;
    ASSERT_TRUE(h.Render("toon_probe", static_cast<uint16_t>(kCount), 4, u, img));

    for (size_t i = 0; i < kCount; ++i)
    {
        const NoiseFixedPoint& p = kNoiseFixedPoints[i];
        const float expected[4] = { p.hash, p.value, p.fbm, p.ridged };
        const char* names[4] = { "hash", "value", "fbm", "ridged" };
        for (int row = 0; row < 4; ++row)
        {
            const float got = DecodeUnit24(&img.rgba[(static_cast<size_t>(row) * kCount + i) * 4]);
            EXPECT_NEAR(expected[row], got, 1e-4f) << names[row] << " at (" << p.x << ", " << p.y << ")";
        }
    }
}

// AC 4 (second half): SampleParams::Pack through the shader's toon/params.sh helpers reads back as packed.
TEST_F(DiaToonShading_GoldenGpu, PackedParamsRoundTripThroughTheShader)
{
    if (!RequireShaders()) { return; }
    SampleParams p;
    p.strength = 0.75f;
    p.width = 3.5f;
    p.threshold = 0.125f;
    p.enabled = true;
    p.steps = 7;
    p.mode = SampleMode::Warp;
    const std::vector<float> packed = PackSample(p);

    ToonRenderHarness h(Dia::Bgfx::Testing::ShaderRoot());
    Image img;
    ASSERT_TRUE(h.Render("toon_packprobe", 8, 2, { { "u_toonParams", packed } }, img));

    for (uint32_t slot = 0; slot < 2; ++slot)
    {
        for (uint32_t comp = 0; comp < 4; ++comp)
        {
            const size_t col = slot * 4 + comp;
            const float raw = DecodeUnit24(&img.rgba[col * 4]) * 16.0f;
            const float decoded = DecodeUnit24(&img.rgba[(8 + col) * 4]) * 16.0f;
            const float cpuRaw = ToonSlotFloat(packed.data(), slot, comp);
            EXPECT_NEAR(cpuRaw, raw, 1e-4f) << "raw slot " << slot << " comp " << comp;
            const float cpuDecoded = (slot == 0 && comp == 3) ? (ToonParamBool(cpuRaw) ? 1.0f : 0.0f)
                                                              : static_cast<float>(ToonParamInt(cpuRaw));
            EXPECT_NEAR(cpuDecoded, decoded, 1e-4f) << "decoded slot " << slot << " comp " << comp;
        }
    }
    // Spot-check the semantic values too: bool enabled, int steps, enum ordinal.
    EXPECT_NEAR(1.0f, DecodeUnit24(&img.rgba[(8 + 3) * 4]) * 16.0f, 1e-4f);
    EXPECT_NEAR(7.0f, DecodeUnit24(&img.rgba[(8 + 4) * 4]) * 16.0f, 1e-4f);
    EXPECT_NEAR(2.0f, DecodeUnit24(&img.rgba[(8 + 5) * 4]) * 16.0f, 1e-4f);
}
