// TestToonShadowWarpValue.cpp - Shadow Tint, Warped Noise and Palette by Value Task 1 (AC 1-4, 6, 8): the CPU references of
// toonShadowTint / toonWarp / toonPaletteByValue (neutral identity, set values, edge values), the ShadowParams convention
// (sidecar defaults == struct defaults, Pack layout, range clamp), and one golden per function through the Foundation
// golden harness. A missing shader root FAILS the golden tests; no device SKIPS them. Update the goldens with
// DIA_UPDATE_GOLDEN=1.

#include <gtest/gtest.h>

#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <DiaBgfx/Testing/BgfxTestShaders.h>
#include <DiaToonShading/PaletteParams.h>
#include <DiaToonShading/ShadowParams.h>
#include <DiaToonShading/Testing/LightReference.h>
#include <DiaToonShading/Testing/NoiseReference.h>
#include <DiaToonShading/Testing/PaletteReference.h>
#include <DiaToonShading/Testing/ToonGoldenHarness.h>

#include <DiaCore/Json/external/json/json.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace Dia::ToonShading;
using namespace Dia::ToonShading::Reference;
using namespace Dia::ToonShading::Testing;
using Dia::Attribute::ParamError;
using Dia::Core::StringCRC;

namespace
{
    namespace fs = std::filesystem;

    std::string ReadSidecar()
    {
        const char* rel = "Dia/DiaToonShading/Testing/Data/shadow_params.schema.json";
        std::error_code ec;
        fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const fs::path candidate = dir / rel;
            if (fs::is_regular_file(candidate, ec))
            {
                std::ifstream in(candidate, std::ios::binary);
                std::stringstream ss;
                ss << in.rdbuf();
                return ss.str();
            }
            const fs::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        ADD_FAILURE() << "sidecar not found: " << rel;
        return std::string();
    }

    const std::string& SidecarText() { static const std::string t = ReadSidecar(); return t; }

    ShadowParams MakeShadow(float tint, float lift, float r = 0.4f, float g = 0.5f, float b = 0.8f)
    {
        ShadowParams p;
        p.colourR = r; p.colourG = g; p.colourB = b;
        p.tint = tint; p.lift = lift;
        return p;
    }

    PaletteParams MakePalette(float secondary, float accent, float soft)
    {
        PaletteParams p;
        p.secondaryThreshold = secondary;
        p.accentThreshold = accent;
        p.edgeSoftness = soft;
        return p;
    }
}

// ---- toonShadowTint reference (AC 2) ---------------------------------------------------------------------------------

TEST(ToonShadowTint, NeutralDefaultsReturnLitExactly)   // AC 2
{
    const ShadowParams d;
    for (int i = 0; i <= 100; ++i)
    {
        const float lit = static_cast<float>(i) / 100.0f;
        const ToonVec3 c = ToonShadowTint(lit, d);
        EXPECT_EQ(c.x, lit); EXPECT_EQ(c.y, lit); EXPECT_EQ(c.z, lit);
    }
}

TEST(ToonShadowTint, FullyLitIsUnaffectedByTintAndLift)
{
    const ToonVec3 c = ToonShadowTint(1.0f, MakeShadow(1.0f, 1.0f));
    EXPECT_EQ(c.x, 1.0f); EXPECT_EQ(c.y, 1.0f); EXPECT_EQ(c.z, 1.0f);
}

TEST(ToonShadowTint, FullShadowFullTintIsTheShadowColourAtLiftZero)
{
    const ToonVec3 c = ToonShadowTint(0.0f, MakeShadow(1.0f, 0.0f, 0.2f, 0.4f, 0.6f));
    // lit 0 and lift 0 scales the colour by 0; with lift 1 the dark side is lifted to full light then tinted.
    EXPECT_FLOAT_EQ(c.x, 0.0f); EXPECT_FLOAT_EQ(c.y, 0.0f); EXPECT_FLOAT_EQ(c.z, 0.0f);
    const ToonVec3 lifted = ToonShadowTint(0.0f, MakeShadow(1.0f, 1.0f, 0.2f, 0.4f, 0.6f));
    EXPECT_FLOAT_EQ(lifted.x, 0.2f); EXPECT_FLOAT_EQ(lifted.y, 0.4f); EXPECT_FLOAT_EQ(lifted.z, 0.6f);
}

TEST(ToonShadowTint, LiftRaisesTheDarkSideTowardFullLight)
{
    const ToonVec3 none = ToonShadowTint(0.25f, MakeShadow(0.0f, 0.0f));
    const ToonVec3 half = ToonShadowTint(0.25f, MakeShadow(0.0f, 0.5f));
    const ToonVec3 full = ToonShadowTint(0.25f, MakeShadow(0.0f, 1.0f));
    EXPECT_FLOAT_EQ(none.x, 0.25f);
    EXPECT_FLOAT_EQ(half.x, 0.25f + 0.75f * 0.5f);
    EXPECT_FLOAT_EQ(full.x, 1.0f);
}

TEST(ToonShadowTint, TintPullsTheDarkSideTowardTheColourAndScalesWithDarkness)
{
    const ShadowParams p = MakeShadow(1.0f, 0.0f, 0.2f, 0.4f, 0.6f);
    const ToonVec3 c = ToonShadowTint(0.5f, p);
    // shade 0.5, tint amount 1 * (1 - 0.5): channel = 0.5 * mix(1, colour, 0.5)
    EXPECT_FLOAT_EQ(c.x, 0.5f * (1.0f + (0.2f - 1.0f) * 0.5f));
    EXPECT_FLOAT_EQ(c.y, 0.5f * (1.0f + (0.4f - 1.0f) * 0.5f));
    EXPECT_FLOAT_EQ(c.z, 0.5f * (1.0f + (0.6f - 1.0f) * 0.5f));
    EXPECT_GT(c.z, c.x);   // the bluer colour keeps more blue than red
}

// ---- toonWarp reference (AC 3) ---------------------------------------------------------------------------------------

TEST(ToonWarp, StrengthZeroReturnsPExactly)   // AC 3
{
    for (int i = 0; i < 200; ++i)
    {
        const float x = static_cast<float>(i) * 0.371f - 20.0f, y = static_cast<float>(i) * -0.53f + 7.0f;
        const ToonWarpPoint w = ToonWarp(x, y, 0.0f, 4, 2.0f, 0.5f);
        EXPECT_EQ(w.x, x); EXPECT_EQ(w.y, y);
    }
}

TEST(ToonWarp, MatchesTheFbmDefinitionWithTheFixedOffsets)
{
    const float x = 3.7f, y = -1.2f, s = 0.6f;
    const ToonWarpPoint w = ToonWarp(x, y, s, 3, 2.0f, 0.5f);
    EXPECT_FLOAT_EQ(w.x, x + s * (2.0f * ToonFbm(x + 5.2f, y + 1.3f, 3, 2.0f, 0.5f) - 1.0f));
    EXPECT_FLOAT_EQ(w.y, y + s * (2.0f * ToonFbm(x + 1.7f, y + 9.2f, 3, 2.0f, 0.5f) - 1.0f));
}

TEST(ToonWarp, DisplacementIsBoundedByStrengthAndScalesWithIt)
{
    for (int i = 0; i < 400; ++i)
    {
        const float x = static_cast<float>(i % 20) * 0.77f, y = static_cast<float>(i / 20) * 0.61f;
        const ToonWarpPoint a = ToonWarp(x, y, 0.5f, 4, 2.0f, 0.5f);
        const ToonWarpPoint b = ToonWarp(x, y, 1.0f, 4, 2.0f, 0.5f);
        EXPECT_LE(std::fabs(a.x - x), 0.5f + 1e-5f); EXPECT_LE(std::fabs(a.y - y), 0.5f + 1e-5f);
        EXPECT_NEAR(b.x - x, 2.0f * (a.x - x), 1e-4f);
        EXPECT_NEAR(b.y - y, 2.0f * (a.y - y), 1e-4f);
    }
}

TEST(ToonWarp, ZeroOctavesGivesAConstantHalfOffsetOfZero)
{
    // fbm with no octaves is 0.5, so 2 * 0.5 - 1 = 0: the point is unmoved.
    const ToonWarpPoint w = ToonWarp(2.5f, 4.5f, 1.0f, 0, 2.0f, 0.5f);
    EXPECT_FLOAT_EQ(w.x, 2.5f); EXPECT_FLOAT_EQ(w.y, 4.5f);
}

TEST(ToonWarp, NonZeroStrengthMovesMostPoints)
{
    int moved = 0;
    for (int i = 0; i < 100; ++i)
    {
        const ToonWarpPoint w = ToonWarp(static_cast<float>(i) * 0.9f, static_cast<float>(i) * 0.4f, 0.5f, 3, 2.0f, 0.5f);
        if (w.x != static_cast<float>(i) * 0.9f) ++moved;
    }
    EXPECT_GT(moved, 90);
}

// ---- toonPaletteByValue reference (AC 4) -----------------------------------------------------------------------------

namespace
{
    const ToonVec3 kPrimary = { 0.2f, 0.4f, 0.6f };
    const ToonVec3 kSecondary = { 0.9f, 0.1f, 0.3f };
    const ToonVec3 kAccent = { 0.5f, 0.5f, 0.9f };
}

TEST(ToonPaletteByValue, DefaultThresholdsReturnPrimary)   // AC 4
{
    const PaletteParams d;
    for (int i = 0; i < 100; ++i)
    {
        const ToonVec3 c = ToonPaletteByValue(kPrimary, kSecondary, kAccent, static_cast<float>(i) * 0.0099f, d);
        EXPECT_EQ(c.x, kPrimary.x); EXPECT_EQ(c.y, kPrimary.y); EXPECT_EQ(c.z, kPrimary.z);
    }
}

TEST(ToonPaletteByValue, HardBandsSplitTheValueRampIntoThreeSlots)   // AC 4
{
    const PaletteParams p = MakePalette(0.4f, 0.7f, 0.0f);
    const ToonVec3 lo = ToonPaletteByValue(kPrimary, kSecondary, kAccent, 0.39f, p);
    const ToonVec3 mid = ToonPaletteByValue(kPrimary, kSecondary, kAccent, 0.4f, p);
    const ToonVec3 hi = ToonPaletteByValue(kPrimary, kSecondary, kAccent, 0.7f, p);
    EXPECT_EQ(lo.x, kPrimary.x);
    EXPECT_FLOAT_EQ(mid.x, kSecondary.x); EXPECT_FLOAT_EQ(mid.y, kSecondary.y); EXPECT_FLOAT_EQ(mid.z, kSecondary.z);
    EXPECT_FLOAT_EQ(hi.x, kAccent.x); EXPECT_FLOAT_EQ(hi.y, kAccent.y); EXPECT_FLOAT_EQ(hi.z, kAccent.z);
}

TEST(ToonPaletteByValue, SoftEdgesBlendAcrossTheEdgeWidth)
{
    const PaletteParams p = MakePalette(0.5f, 1.0f, 0.2f);
    const ToonVec3 start = ToonPaletteByValue(kPrimary, kSecondary, kAccent, 0.5f, p);
    const ToonVec3 half = ToonPaletteByValue(kPrimary, kSecondary, kAccent, 0.6f, p);
    const ToonVec3 end = ToonPaletteByValue(kPrimary, kSecondary, kAccent, 0.7f, p);
    EXPECT_FLOAT_EQ(start.x, kPrimary.x);
    EXPECT_FLOAT_EQ(half.x, 0.5f * (kPrimary.x + kSecondary.x));   // smoothstep(0.5) = 0.5
    EXPECT_FLOAT_EQ(end.x, kSecondary.x);
}

TEST(ToonPaletteByValue, AccentIsLaidOverSecondaryAndThresholdsAtZeroCoverEverything)
{
    const PaletteParams all = MakePalette(0.0f, 0.0f, 0.0f);
    const ToonVec3 c = ToonPaletteByValue(kPrimary, kSecondary, kAccent, 0.0f, all);
    EXPECT_FLOAT_EQ(c.x, kAccent.x); EXPECT_FLOAT_EQ(c.y, kAccent.y); EXPECT_FLOAT_EQ(c.z, kAccent.z);
    const PaletteParams sec = MakePalette(0.0f, 1.0f, 0.0f);
    const ToonVec3 s = ToonPaletteByValue(kPrimary, kSecondary, kAccent, 0.0f, sec);
    EXPECT_FLOAT_EQ(s.x, kSecondary.x);
}

// ---- ShadowParams convention (AC 1) ----------------------------------------------------------------------------------

namespace
{
    struct ShadowFixture
    {
        ToonParamBlock<ShadowParams> block;
        ParamError err;
        bool ok = false;
        ShadowFixture() { ok = block.Load(SidecarText().c_str(), "shadow_params", err); }
    };
}

TEST(ToonShadowParams, SidecarLoadsAndBindingCoversEveryField)
{
    ShadowFixture f;
    ASSERT_TRUE(f.ok) << f.err.reason.AsCStr();
    EXPECT_TRUE(f.block.Report().IsClean());
    EXPECT_EQ(f.block.Binding().BindingCount(), 5u);
    EXPECT_EQ(f.block.File().Schema().GetAttributeCount(), 5u);
}

TEST(ToonShadowParams, SidecarDefaultsEqualStructDefaults)   // AC 1
{
    ShadowFixture f;
    ASSERT_TRUE(f.ok);
    const ShadowParams& s = f.block.Snapshot();
    const ShadowParams d;
    EXPECT_FLOAT_EQ(s.colourR, d.colourR);
    EXPECT_FLOAT_EQ(s.colourG, d.colourG);
    EXPECT_FLOAT_EQ(s.colourB, d.colourB);
    EXPECT_FLOAT_EQ(s.tint, d.tint);
    EXPECT_FLOAT_EQ(s.lift, d.lift);
}

TEST(ToonShadowParams, EveryFieldHasSidecarRangeAndDefaultInZeroToOne)
{
    Json::Value doc;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(SidecarText());
    ASSERT_TRUE(Json::parseFromStream(b, in, &doc, &errs)) << errs;
    ASSERT_EQ(doc["entries"].size(), 5u);
    for (const Json::Value& e : doc["entries"])
    {
        const std::string key = e["key"].asString();
        EXPECT_EQ(key.rfind("shadow.", 0), 0u) << key;
        ASSERT_TRUE(e.isMember("min") && e.isMember("max") && e.isMember("default")) << key;
        EXPECT_DOUBLE_EQ(e["min"].asDouble(), 0.0) << key;
        EXPECT_DOUBLE_EQ(e["max"].asDouble(), 1.0) << key;
        EXPECT_GE(e["default"].asDouble(), 0.0) << key;
        EXPECT_LE(e["default"].asDouble(), 1.0) << key;
    }
}

TEST(ToonShadowParams, PackHasTheDocumentedLayoutAndTracksLiveTweaks)   // AC 1
{
    ShadowFixture f;
    ASSERT_TRUE(f.ok);
    auto p = f.block.Pack();
    ASSERT_EQ(p.size(), 8u);
    EXPECT_FLOAT_EQ(p[0], 0.45f);
    EXPECT_FLOAT_EQ(p[1], 0.52f);
    EXPECT_FLOAT_EQ(p[2], 0.75f);
    EXPECT_FLOAT_EQ(p[3], 0.0f);
    EXPECT_FLOAT_EQ(p[4], 0.0f);
    for (int i = 5; i < 8; ++i) EXPECT_FLOAT_EQ(p[i], 0.0f) << i;

    f.block.Attributes().SetBaseValue(StringCRC("shadow.colourR"), 0.1f);
    f.block.Attributes().SetBaseValue(StringCRC("shadow.colourG"), 0.2f);
    f.block.Attributes().SetBaseValue(StringCRC("shadow.colourB"), 0.3f);
    f.block.Attributes().SetBaseValue(StringCRC("shadow.tint"), 0.6f);
    f.block.Attributes().SetBaseValue(StringCRC("shadow.lift"), 0.7f);
    p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[0], 0.1f);
    EXPECT_FLOAT_EQ(p[1], 0.2f);
    EXPECT_FLOAT_EQ(p[2], 0.3f);
    EXPECT_FLOAT_EQ(p[3], 0.6f);
    EXPECT_FLOAT_EQ(p[4], 0.7f);
}

TEST(ToonShadowParams, OutOfRangeTweakClampsToSchemaRange)
{
    ShadowFixture f;
    ASSERT_TRUE(f.ok);
    f.block.Attributes().SetBaseValue(StringCRC("shadow.tint"), 5.0f);
    f.block.Attributes().SetBaseValue(StringCRC("shadow.lift"), -1.0f);
    const auto p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[3], 1.0f);
    EXPECT_FLOAT_EQ(p[4], 0.0f);
}

// ---- goldens (AC 2-4, 6): one per function through the cooked test shaders ---------------------------------------------

namespace
{
    constexpr uint16_t kSize = 96;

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

    class ToonShadowWarpValueGolden : public ::testing::Test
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

        Image Render(const char* fsName, const std::vector<ToonUniform>& u)
        {
            ToonRenderHarness h(Dia::Bgfx::Testing::ShaderRoot());
            Image img;
            EXPECT_TRUE(h.Render(fsName, kSize, kSize, u, img)) << fsName;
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

        static uint8_t Channel(const Image& img, int x, int y, int c)
        {
            return img.rgba[(static_cast<size_t>(y) * img.width + x) * 4 + c];
        }

        Image RenderShadow(const ShadowParams& p) { return Render("toon_shadow", { { "u_toonShadow", Pack(p) } }); }

        Image RenderWarp(float strength)
        {
            return Render("toon_warp", { { "u_toonWarpCfg", { 6.0f, strength, 3.0f, 2.0f,  0.5f, 0, 0, 0 } } });
        }

        Image RenderPaletteValue(float secondary = 0.4f)
        {
            PaletteParams p;
            p.secondaryThreshold = secondary;
            p.accentThreshold = 0.7f;
            return Render("toon_palettevalue", { { "u_toonPalette", Pack(p) },
                { "u_toonPaletteColours", { 0.85f, 0.75f, 0.45f, 1,  0.25f, 0.45f, 0.70f, 1,  0.80f, 0.20f, 0.15f, 1 } } });
        }

        Dia::Bgfx::Testing::BgfxTestDevice mDevice;
        bool mShadersFound = false;
    };
}

TEST_F(ToonShadowWarpValueGolden, ShadowTintMatchesGolden)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderShadow(MakeShadow(0.8f, 0.35f, 0.45f, 0.52f, 0.75f));
    ExpectVaried(img, "toon_shadow");
    CheckGoldenImage(img, "toon_shadow.tga");
}

TEST_F(ToonShadowWarpValueGolden, ShadowTintAtNeutralDefaultsIsTheLightRamp)   // AC 2
{
    if (!RequireShaders()) { return; }
    const Image img = RenderShadow(ShadowParams());
    for (int x = 0; x < kSize; ++x)
    {
        const float lit = (static_cast<float>(x) + 0.5f) / kSize;
        const int expected = static_cast<int>(lit * 255.0f + 0.5f);
        for (int c = 0; c < 3; ++c)
        {
            ASSERT_NEAR(Channel(img, x, kSize / 2, c), expected, 1) << "x " << x << " channel " << c;
        }
    }
}

TEST_F(ToonShadowWarpValueGolden, ShadowTintShaderMatchesTheReference)   // AC 2
{
    if (!RequireShaders()) { return; }
    const ShadowParams p = MakeShadow(0.8f, 0.35f, 0.45f, 0.52f, 0.75f);
    const Image img = RenderShadow(p);
    for (int x = 0; x < kSize; ++x)
    {
        const ToonVec3 e = ToonShadowTint((static_cast<float>(x) + 0.5f) / kSize, p);
        ASSERT_NEAR(Channel(img, x, kSize / 2, 0), e.x * 255.0f, 1.5f) << "x " << x;
        ASSERT_NEAR(Channel(img, x, kSize / 2, 1), e.y * 255.0f, 1.5f) << "x " << x;
        ASSERT_NEAR(Channel(img, x, kSize / 2, 2), e.z * 255.0f, 1.5f) << "x " << x;
    }
}

TEST_F(ToonShadowWarpValueGolden, WarpMatchesGolden)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderWarp(0.7f);
    ExpectVaried(img, "toon_warp");
    CheckGoldenImage(img, "toon_warp.tga");
}

TEST_F(ToonShadowWarpValueGolden, WarpAtStrengthZeroIsTheUnwarpedSawtooth)   // AC 3
{
    if (!RequireShaders()) { return; }
    const Image img = RenderWarp(0.0f);
    for (int x = 0; x < kSize; ++x)
    {
        const float p = (static_cast<float>(x) + 0.5f) / kSize * 6.0f;
        const float f = p - std::floor(p);
        // Skip the sample next to a wrap, where 8 bit rounding of the saw-tooth jumps.
        if (f < 0.03f || f > 0.97f) { continue; }
        ASSERT_NEAR(Channel(img, x, kSize / 2, 0), f * 255.0f, 1.5f) << "x " << x;
    }
}

TEST_F(ToonShadowWarpValueGolden, PaletteByValueMatchesGolden)
{
    if (!RequireShaders()) { return; }
    const Image img = RenderPaletteValue();
    ExpectVaried(img, "toon_palettevalue");
    CheckGoldenImage(img, "toon_palette_value.tga");
}

TEST_F(ToonShadowWarpValueGolden, PaletteByValueAtDefaultThresholdsIsPrimary)   // AC 4
{
    if (!RequireShaders()) { return; }
    const Image img = Render("toon_palettevalue", { { "u_toonPalette", Pack(PaletteParams()) },
        { "u_toonPaletteColours", { 0.85f, 0.75f, 0.45f, 1,  0.25f, 0.45f, 0.70f, 1,  0.80f, 0.20f, 0.15f, 1 } } });
    for (size_t i = 0; i + 3 < img.rgba.size(); i += 4)
    {
        ASSERT_NEAR(img.rgba[i], 0.85f * 255.0f, 1.0f);
        ASSERT_NEAR(img.rgba[i + 1], 0.75f * 255.0f, 1.0f);
        ASSERT_NEAR(img.rgba[i + 2], 0.45f * 255.0f, 1.0f);
    }
}

// The harness catches change: a different parameter fails the compare against the golden render.
TEST_F(ToonShadowWarpValueGolden, ChangedParametersFailTheCompare)
{
    if (!RequireShaders()) { return; }
    float diff = 0.0f;
    EXPECT_FALSE(CompareImages(RenderShadow(MakeShadow(0.2f, 0.0f)), RenderShadow(MakeShadow(0.8f, 0.35f)), &diff));
    EXPECT_GT(diff, kGoldenToleranceLevels);
    EXPECT_FALSE(CompareImages(RenderWarp(0.2f), RenderWarp(0.7f)));
    EXPECT_FALSE(CompareImages(RenderPaletteValue(0.2f), RenderPaletteValue(0.4f)));
    EXPECT_TRUE(CompareImages(RenderWarp(0.7f), RenderWarp(0.7f)));
}
