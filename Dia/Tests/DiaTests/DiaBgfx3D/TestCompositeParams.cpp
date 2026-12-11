// TestCompositeParams.cpp - Feature D task 7: depth convention from caps, CompositeParams sidecar and clamping.
// The sidecar ships in Dia/DiaBgfx3D/Data; kCompositeRanges mirrors it and is cross-checked here.

#include <gtest/gtest.h>
#include <DiaBgfx3D/PostProcessStack.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaAttribute/ParameterFile.h>
#include <DiaBgfx/Testing/BgfxTestDevice.h>
#include <bgfx/bgfx.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>

using namespace Dia::Bgfx3D;
using Dia::Attribute::ParameterFile;
using Dia::Attribute::ParamError;
using Dia::Core::StringCRC;

namespace
{
    std::string ReadSidecar(const char* name)
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / "Dia/DiaBgfx3D/Data" / name;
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
        ADD_FAILURE() << "sidecar not found: " << name;
        return std::string();
    }

    bool LoadComposite(ParameterFile& file)
    {
        const std::string text = ReadSidecar("composite_params.schema.json");
        ParamError err;
        const bool ok = !text.empty() && file.Load(text.c_str(), "composite_params.schema.json", nullptr, err);
        if (!ok) ADD_FAILURE() << err.key.AsCStr() << ": " << err.reason.AsCStr();
        return ok;
    }

    // Forward depth for a view distance z: the inverse of LinearizeDepth, written independently.
    float DepthD3D(float z, float n, float f) { return f * (z - n) / (z * (f - n)); }
}

// AC 15 -----------------------------------------------------------------------------------

TEST(DiaBgfx3D_CompositeParamsDepth, PerspectiveD3DRangeLinearisesNearMidFar)
{
    const float n = 0.1f, f = 100.0f;
    EXPECT_NEAR(LinearizeDepth(0.0f, n, f, false, false), n, 1e-3f);
    EXPECT_NEAR(LinearizeDepth(1.0f, n, f, false, false), f, 1e-3f);
    for (float z : { 0.5f, 5.0f, 40.0f })
        EXPECT_NEAR(LinearizeDepth(DepthD3D(z, n, f), n, f, false, false), z, 1e-3f * z) << z;
    // Known mid value: d = 0.5 -> n*f / (f - 0.5*(f-n)) = 10 / 50.05
    EXPECT_NEAR(LinearizeDepth(0.5f, n, f, false, false), 10.0f / 50.05f, 1e-3f);
}

TEST(DiaBgfx3D_CompositeParamsDepth, OrthographicD3DRangeIsLinear)
{
    const float n = 1.0f, f = 51.0f;
    EXPECT_NEAR(LinearizeDepth(0.0f, n, f, true, false), 1.0f, 1e-3f);
    EXPECT_NEAR(LinearizeDepth(0.5f, n, f, true, false), 26.0f, 1e-3f);
    EXPECT_NEAR(LinearizeDepth(1.0f, n, f, true, false), 51.0f, 1e-3f);
}

TEST(DiaBgfx3D_CompositeParamsDepth, GlRangeFormsUsedOnlyWhenHomogeneous)
{
    const float n = 0.1f, f = 100.0f;
    // GL perspective: d = 0 -> ndc -1 -> near; d = 1 -> far.
    EXPECT_NEAR(LinearizeDepth(0.0f, n, f, false, true), n, 1e-3f);
    EXPECT_NEAR(LinearizeDepth(1.0f, n, f, false, true), f, 1e-3f);
    // GL ortho: z = n + (d*0.5 + 0.5)(f - n): d = 0 is already halfway.
    EXPECT_NEAR(LinearizeDepth(0.0f, 1.0f, 51.0f, true, true), 26.0f, 1e-3f);
    EXPECT_NEAR(LinearizeDepth(1.0f, 1.0f, 51.0f, true, true), 51.0f, 1e-3f);
    // Perspective forms are the same function of stored d; the ortho forms disagree, so the switch is observable.
    EXPECT_NEAR(LinearizeDepth(0.5f, n, f, false, true), LinearizeDepth(0.5f, n, f, false, false), 1e-5f);
    EXPECT_GT(std::fabs(LinearizeDepth(0.5f, 1.0f, 51.0f, true, true) - LinearizeDepth(0.5f, 1.0f, 51.0f, true, false)), 1.0f);
}

TEST(DiaBgfx3D_CompositeParamsDepth, ConventionFollowsCameraAndCapsFlag)
{
    Dia::Graphics3D::Camera3D persp;
    persp.SetPerspective(Dia::Maths::Angle::FromDegrees(60.0f), 1.5f, 0.1f, 100.0f);
    Dia::Graphics3D::Camera3D ortho;
    ortho.SetOrthographic(-10, 10, -10, 10, 1.0f, 51.0f);

    const DepthConvention cp = MakeDepthConvention(persp, false);
    EXPECT_FALSE(cp.ortho);
    EXPECT_FLOAT_EQ(cp.nearZ, 0.1f);
    EXPECT_FLOAT_EQ(cp.farZ, 100.0f);
    EXPECT_FALSE(cp.homogeneousDepth);
    EXPECT_NEAR(LinearizeDepth(0.5f, cp), 10.0f / 50.05f, 1e-3f);

    const DepthConvention co = MakeDepthConvention(ortho, true);
    EXPECT_TRUE(co.ortho);
    EXPECT_TRUE(co.homogeneousDepth);
    EXPECT_NEAR(LinearizeDepth(0.0f, co), 26.0f, 1e-3f);

    float u[4];
    PackDepthUniform(co, u);
    EXPECT_FLOAT_EQ(u[0], 1.0f);
    EXPECT_FLOAT_EQ(u[1], 51.0f);
    EXPECT_FLOAT_EQ(u[2], 1.0f);
    EXPECT_FLOAT_EQ(u[3], 1.0f);
    PackDepthUniform(cp, u);
    EXPECT_FLOAT_EQ(u[2], 0.0f);
    EXPECT_FLOAT_EQ(u[3], 0.0f);
}

TEST(DiaBgfx3D_CompositeParamsDepth, CapsQueryMatchesBgfxAndIsD3DRangeOnDirectX)
{
    Dia::Bgfx::Testing::BgfxTestDevice device;
    if (!device.Init())
        GTEST_SKIP() << device.FailureReason();
    EXPECT_EQ(QueryHomogeneousDepth(), bgfx::getCaps()->homogeneousDepth);
    if (bgfx::getRendererType() == bgfx::RendererType::Direct3D11)
        EXPECT_FALSE(QueryHomogeneousDepth());
    device.Shutdown();
}

// AC 16 -----------------------------------------------------------------------------------

TEST(DiaBgfx3D_CompositeParamsSidecar, EveryFieldHasRangeAndDefaultMatchingConstants)
{
    ParameterFile file;
    ASSERT_TRUE(LoadComposite(file));
    // 19 floats + 2 bools + 5 colours x 4 channels
    EXPECT_EQ(file.Schema().GetAttributeCount(), kCompositeRangeCount + 2u + 20u);
    for (uint32_t i = 0; i < kCompositeRangeCount; ++i)
    {
        const Dia::Attribute::AttributeDefinition* def = file.Schema().FindAttribute(StringCRC(kCompositeRanges[i].key));
        ASSERT_NE(def, nullptr) << "sidecar lacks " << kCompositeRanges[i].key;
        EXPECT_FLOAT_EQ(def->minimum_value, kCompositeRanges[i].minValue) << kCompositeRanges[i].key;
        EXPECT_FLOAT_EQ(def->maximum_value, kCompositeRanges[i].maxValue) << kCompositeRanges[i].key;
        EXPECT_FLOAT_EQ(def->default_value, kCompositeRanges[i].defaultValue) << kCompositeRanges[i].key;
    }
}

TEST(DiaBgfx3D_CompositeParamsSidecar, DefaultsEqualStructInitialisers)
{
    ParameterFile file;
    ASSERT_TRUE(LoadComposite(file));
    auto base = [&](const char* k) { return file.Values().GetBaseValue(StringCRC(k)); };
    auto word = [&](const char* p)
    {
        const std::string s(p);
        return static_cast<uint32_t>(base((s + "R").c_str())) | (static_cast<uint32_t>(base((s + "G").c_str())) << 8)
             | (static_cast<uint32_t>(base((s + "B").c_str())) << 16) | (static_cast<uint32_t>(base((s + "A").c_str())) << 24);
    };
    const CompositeParams c;
    EXPECT_FLOAT_EQ(base("tilt.strength"), c.tilt.strength);
    EXPECT_FLOAT_EQ(base("tilt.focusY"), c.tilt.focusY);
    EXPECT_FLOAT_EQ(base("tilt.bandHalfWidth"), c.tilt.bandHalfWidth);
    EXPECT_FLOAT_EQ(base("tilt.maxBlurPx"), c.tilt.maxBlurPx);
    EXPECT_FLOAT_EQ(base("haze.strength"), c.haze.strength);
    EXPECT_FLOAT_EQ(base("haze.startDistance"), c.haze.startDistance);
    EXPECT_FLOAT_EQ(base("haze.scaleDistance"), c.haze.scaleDistance);
    EXPECT_FLOAT_EQ(base("haze.maxBlend"), c.haze.maxBlend);
    EXPECT_EQ(word("haze.colour"), c.haze.colour);
    EXPECT_FLOAT_EQ(base("sky.enabled"), c.sky.enabled ? 1.0f : 0.0f);
    EXPECT_EQ(word("sky.horizon"), c.sky.horizon);
    EXPECT_EQ(word("sky.zenith"), c.sky.zenith);
    EXPECT_EQ(word("sky.cloud"), c.sky.cloud);
    EXPECT_FLOAT_EQ(base("sky.cloudAmount"), c.sky.cloudAmount);
    EXPECT_FLOAT_EQ(base("sky.cloudScale"), c.sky.cloudScale);
    EXPECT_FLOAT_EQ(base("sky.cloudDriftSpeed"), c.sky.cloudDriftSpeed);
    EXPECT_FLOAT_EQ(base("sky.cloudEdgeInk"), c.sky.cloudEdgeInk);
    EXPECT_FLOAT_EQ(base("sky.cloudEdgeWidth"), c.sky.cloudEdgeWidth);
    EXPECT_FLOAT_EQ(base("sky.depthThreshold"), c.sky.depthThreshold);
    EXPECT_FLOAT_EQ(base("silhouette.enabled"), c.silhouette.enabled ? 1.0f : 0.0f);
    EXPECT_EQ(word("silhouette.inkColour"), c.silhouette.inkColour);
    EXPECT_FLOAT_EQ(base("silhouette.threshold"), c.silhouette.threshold);
    EXPECT_FLOAT_EQ(base("silhouette.softness"), c.silhouette.softness);
    EXPECT_FLOAT_EQ(base("silhouette.wobblePx"), c.silhouette.wobblePx);
    EXPECT_FLOAT_EQ(base("silhouette.wobbleHz"), c.silhouette.wobbleHz);
    EXPECT_FLOAT_EQ(base("vignette"), c.vignette);
}

TEST(DiaBgfx3D_CompositeParamsClamp, DefaultsAreUntouched)
{
    CompositeParams c;
    EXPECT_EQ(0u, ClampCompositeParams(c));
}

TEST(DiaBgfx3D_CompositeParamsClamp, EachOutOfRangeFieldClamps)
{
    CompositeParams c;
    c.tilt.strength = 5; c.tilt.focusY = -1; c.tilt.bandHalfWidth = 9; c.tilt.maxBlurPx = 999;
    c.haze.strength = 2; c.haze.startDistance = -3; c.haze.scaleDistance = 0; c.haze.maxBlend = 4;
    c.sky.cloudAmount = 3; c.sky.cloudScale = 0; c.sky.cloudDriftSpeed = 50; c.sky.cloudEdgeInk = -1; c.sky.cloudEdgeWidth = 9; c.sky.depthThreshold = 0.1f;
    c.silhouette.threshold = 2; c.silhouette.softness = -2; c.silhouette.wobblePx = 100; c.silhouette.wobbleHz = 1000;
    c.vignette = 7;
    EXPECT_EQ(kCompositeRangeCount, ClampCompositeParams(c));
    EXPECT_FLOAT_EQ(c.tilt.strength, 1.0f);
    EXPECT_FLOAT_EQ(c.tilt.focusY, 0.0f);
    EXPECT_FLOAT_EQ(c.tilt.maxBlurPx, 32.0f);
    EXPECT_FLOAT_EQ(c.haze.scaleDistance, 0.001f);
    EXPECT_FLOAT_EQ(c.haze.maxBlend, 1.0f);
    EXPECT_FLOAT_EQ(c.sky.cloudScale, 0.01f);
    EXPECT_FLOAT_EQ(c.sky.cloudEdgeWidth, 0.25f);
    EXPECT_FLOAT_EQ(c.sky.depthThreshold, 0.5f);
    EXPECT_FLOAT_EQ(c.silhouette.wobbleHz, 120.0f);
    EXPECT_FLOAT_EQ(c.vignette, 1.0f);
    EXPECT_EQ(0u, ClampCompositeParams(c)); // idempotent
}

TEST(DiaBgfx3D_CompositeParamsClamp, CloudEdgeWidthClampsToItsRangeWithOneWarning)
{
    CompositeParams c;
    c.sky.cloudEdgeWidth = 0.0f;
    EXPECT_EQ(1u, ClampCompositeParams(c));
    EXPECT_FLOAT_EQ(c.sky.cloudEdgeWidth, 0.001f);
    c.sky.cloudEdgeWidth = 3.0f;
    EXPECT_EQ(1u, ClampCompositeParams(c));
    EXPECT_FLOAT_EQ(c.sky.cloudEdgeWidth, 0.25f);
    EXPECT_EQ(0u, ClampCompositeParams(c));
}

TEST(DiaBgfx3D_CompositeParamsSidecar, HasTheCloudEdgeWidthEntry)
{
    ParameterFile file;
    ASSERT_TRUE(LoadComposite(file));
    const Dia::Attribute::AttributeDefinition* def = file.Schema().FindAttribute(StringCRC("sky.cloudEdgeWidth"));
    ASSERT_NE(def, nullptr);
    EXPECT_FLOAT_EQ(def->minimum_value, 0.001f);
    EXPECT_FLOAT_EQ(def->maximum_value, 0.25f);
    EXPECT_FLOAT_EQ(def->default_value, 0.03f);
}

TEST(DiaBgfx3D_CompositeParamsClamp, NaNBecomesDefaultAndColoursAreNeverClamped)
{
    CompositeParams c;
    c.haze.maxBlend = std::numeric_limits<float>::quiet_NaN();
    c.haze.colour = 0xDEADBEEF;
    c.silhouette.inkColour = 0xFFFFFFFF;
    EXPECT_EQ(1u, ClampCompositeParams(c));
    EXPECT_FLOAT_EQ(c.haze.maxBlend, 0.85f);
    EXPECT_EQ(c.haze.colour, 0xDEADBEEFu);
    EXPECT_EQ(c.silhouette.inkColour, 0xFFFFFFFFu);
}

TEST(DiaBgfx3D_CompositeParamsClamp, SetCompositeClampsAndChangesApplyOnNextRead)
{
    PostProcessStack stack;
    CompositeParams c;
    c.haze.maxBlend = 0.4f;
    c.sky.cloudScale = 6.0f;
    stack.SetComposite(c);
    EXPECT_FLOAT_EQ(stack.GetComposite().haze.maxBlend, 0.4f);
    EXPECT_FLOAT_EQ(stack.GetComposite().sky.cloudScale, 6.0f);

    c.haze.maxBlend = 0.7f; // live change, no rebuild / re-init
    c.sky.cloudScale = 1.5f;
    stack.SetComposite(c);
    EXPECT_FLOAT_EQ(stack.GetComposite().haze.maxBlend, 0.7f);
    EXPECT_FLOAT_EQ(stack.GetComposite().sky.cloudScale, 1.5f);

    c.haze.maxBlend = 9.0f;
    stack.SetComposite(c);
    EXPECT_FLOAT_EQ(stack.GetComposite().haze.maxBlend, 1.0f);
}
