// TestSpriteStyle.cpp - Instanced Sprites task 9 (AC 16): SpriteStyle and SwayParams sidecars, ranges, clamping.
// The sidecars ship in Dia/DiaBgfx3D/Data; the constants in SpriteStyleLimits.h mirror them and are cross-checked here.

#include <gtest/gtest.h>
#include <DiaBgfx3D/SpriteInstanceRenderer.h>
#include <DiaBgfx3D/SpriteStyleLimits.h>
#include <DiaBgfx3D/SpriteMath.h>
#include <DiaBgfx3D/SpriteAtlas.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaAttribute/ParamBinding.h>
#include <DiaAttribute/ParameterFile.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>

using namespace Dia::Bgfx3D;
using Dia::Attribute::ParameterFile;
using Dia::Attribute::ParamError;
using Dia::Attribute::ParamBinding;
using Dia::Attribute::BindingReport;
using Dia::Core::StringCRC;

namespace
{
    std::string ReadData(const char* name)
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

    bool LoadSidecar(ParameterFile& file, const char* name)
    {
        const std::string text = ReadData(name);
        ParamError err;
        const bool ok = !text.empty() && file.Load(text.c_str(), name, nullptr, err);
        if (!ok) ADD_FAILURE() << name << ": " << err.key.AsCStr() << ": " << err.reason.AsCStr();
        return ok;
    }

    void ExpectRowsMatchSidecar(const ParameterFile& file, const SpriteFieldRange* rows, uint32_t count)
    {
        for (uint32_t i = 0; i < count; ++i)
        {
            const Dia::Attribute::AttributeDefinition* def = file.Schema().FindAttribute(StringCRC(rows[i].key));
            ASSERT_NE(def, nullptr) << "sidecar lacks " << rows[i].key;
            EXPECT_FLOAT_EQ(def->minimum_value, rows[i].minValue) << rows[i].key;
            EXPECT_FLOAT_EQ(def->maximum_value, rows[i].maxValue) << rows[i].key;
            EXPECT_FLOAT_EQ(def->default_value, rows[i].defaultValue) << rows[i].key;
        }
    }

    SpriteStyle DefaultStyle() { return SpriteStyle(); }
}

TEST(SpriteStyleSidecar, EveryStyleFieldHasRangeAndDefaultMatchingConstants)
{
    ParameterFile file;
    ASSERT_TRUE(LoadSidecar(file, "sprite_style.schema.json"));
    // 4 float fields + 4 ink channels.
    EXPECT_EQ(file.Schema().GetAttributeCount(), kSpriteStyleRangeCount + 4u);
    ExpectRowsMatchSidecar(file, kSpriteStyleRanges, kSpriteStyleRangeCount);
}

TEST(SpriteStyleSidecar, EverySwayFieldHasRangeAndDefaultMatchingConstants)
{
    ParameterFile file;
    ASSERT_TRUE(LoadSidecar(file, "sprite_sway.schema.json"));
    EXPECT_EQ(file.Schema().GetAttributeCount(), kSwayParamRangeCount);
    ExpectRowsMatchSidecar(file, kSwayParamRanges, kSwayParamRangeCount);
}

TEST(SpriteStyleSidecar, DefaultsEqualStructMemberInitialisers)
{
    const SpriteStyle s;
    ParameterFile file;
    ASSERT_TRUE(LoadSidecar(file, "sprite_style.schema.json"));
    auto base = [&](const char* k) { return file.Values().GetBaseValue(StringCRC(k)); };
    EXPECT_FLOAT_EQ(base("alpha"), s.alpha);
    EXPECT_FLOAT_EQ(base("uprightBlend"), s.uprightBlend);
    EXPECT_FLOAT_EQ(base("cutoff"), s.cutoff);
    EXPECT_FLOAT_EQ(base("groundDepthBias"), s.groundDepthBias);
    const uint32_t ink = static_cast<uint32_t>(base("inkColourR")) | (static_cast<uint32_t>(base("inkColourG")) << 8)
                       | (static_cast<uint32_t>(base("inkColourB")) << 16) | (static_cast<uint32_t>(base("inkColourA")) << 24);
    EXPECT_EQ(ink, s.inkColour);

    const SwayParams w;
    ParameterFile swayFile;
    ASSERT_TRUE(LoadSidecar(swayFile, "sprite_sway.schema.json"));
    auto sb = [&](const char* k) { return swayFile.Values().GetBaseValue(StringCRC(k)); };
    EXPECT_FLOAT_EQ(sb("swayFreq"), w.swayFreq);
    EXPECT_FLOAT_EQ(sb("swayBaseAmp"), w.swayBaseAmp);
    EXPECT_FLOAT_EQ(sb("swayGustAmp"), w.swayGustAmp);
    EXPECT_FLOAT_EQ(sb("swayPhaseScale"), w.swayPhaseScale);
    EXPECT_FLOAT_EQ(sb("swayFalloffPower"), w.swayFalloffPower);
}

TEST(SpriteStyleSidecar, ConstantsDefaultsEqualStructDefaultsAndLieInRange)
{
    SpriteStyle s;
    EXPECT_EQ(0u, ClampSpriteStyle(s));
    SwayParams w;
    EXPECT_EQ(0u, ClampSwayParams(w));
    for (uint32_t i = 0; i < kSpriteStyleRangeCount; ++i) EXPECT_LE(kSpriteStyleRanges[i].minValue, kSpriteStyleRanges[i].maxValue);
    for (uint32_t i = 0; i < kSwayParamRangeCount; ++i) EXPECT_LE(kSwayParamRanges[i].minValue, kSwayParamRanges[i].maxValue);
}

TEST(SpriteStyleClamp, EachFieldClampsToItsLimits)
{
    for (int side = 0; side < 2; ++side)
    {
        SpriteStyle s;
        s.alpha = side ? 9.0f : -9.0f;
        s.uprightBlend = side ? 9.0f : -9.0f;
        s.cutoff = side ? 9.0f : -9.0f;
        s.groundDepthBias = side ? 99.0f : -99.0f;
        EXPECT_EQ(4u, ClampSpriteStyle(s));
        EXPECT_FLOAT_EQ(s.alpha, side ? 1.0f : 0.0f);
        EXPECT_FLOAT_EQ(s.groundDepthBias, side ? 2.0f : 0.0f);

        SwayParams w;
        w.swayFreq = side ? 1e6f : -1.0f; w.swayBaseAmp = side ? 5.0f : -1.0f; w.swayGustAmp = side ? 5.0f : -1.0f;
        w.swayPhaseScale = side ? 1e6f : -1.0f; w.swayFalloffPower = side ? 100.0f : 0.0f;
        EXPECT_EQ(5u, ClampSwayParams(w));
        EXPECT_FLOAT_EQ(w.swayFalloffPower, side ? 8.0f : 0.1f);
        EXPECT_FLOAT_EQ(w.swayFreq, side ? 20.0f : 0.0f);
    }
}

TEST(SpriteStyleClamp, NaNBecomesDefault)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    SpriteStyle s;
    s.cutoff = nan;
    EXPECT_EQ(1u, ClampSpriteStyle(s));
    EXPECT_FLOAT_EQ(s.cutoff, SpriteStyle().cutoff);
    SwayParams w;
    w.swayPhaseScale = nan;
    EXPECT_EQ(1u, ClampSwayParams(w));
    EXPECT_FLOAT_EQ(w.swayPhaseScale, SwayParams().swayPhaseScale);
}

TEST(SpriteStyleClamp, InkColourIsNeverClamped)
{
    SpriteStyle s;
    s.inkColour = 0xFFFFFFFFu;
    EXPECT_EQ(0u, ClampSpriteStyle(s));
    EXPECT_EQ(0xFFFFFFFFu, s.inkColour);
}

TEST(SpriteStyleClamp, DrawWarnsOncePerExcursionNotPerFrame)
{
    SpriteInstanceRenderer r;
    ASSERT_TRUE(r.Init());
    Dia::Graphics3D::Camera3D camera;
    SpriteAtlas atlas;
    SpriteDrawViews views;
    SpriteStyle bad;
    bad.alpha = 5.0f;
    bad.cutoff = -1.0f;
    SwayParams badSway;
    badSway.swayFreq = 1000.0f;

    for (int i = 0; i < 10; ++i) r.Draw(views, camera, atlas, bad, 0.1f * i, &badSway);
    EXPECT_EQ(1u, r.StyleClampWarnings());
    EXPECT_EQ(1u, r.SwayClampWarnings());
    EXPECT_FLOAT_EQ(5.0f, bad.alpha);   // the caller's struct is not modified

    // Back in range, then out again: a second excursion warns again.
    const SpriteStyle good = DefaultStyle();
    const SwayParams goodSway;
    r.Draw(views, camera, atlas, good, 0.0f, &goodSway);
    EXPECT_EQ(1u, r.StyleClampWarnings());
    r.Draw(views, camera, atlas, bad, 0.0f, &badSway);
    r.Draw(views, camera, atlas, bad, 0.0f, &badSway);
    EXPECT_EQ(2u, r.StyleClampWarnings());
    EXPECT_EQ(2u, r.SwayClampWarnings());
}

TEST(SpriteStyleClamp, InRangeValuesNeverWarn)
{
    SpriteInstanceRenderer r;
    ASSERT_TRUE(r.Init());
    Dia::Graphics3D::Camera3D camera;
    SpriteAtlas atlas;
    SwayParams sway;
    for (int i = 0; i < 5; ++i) r.Draw(SpriteDrawViews(), camera, atlas, SpriteStyle(), 0.0f, &sway);
    EXPECT_EQ(0u, r.StyleClampWarnings());
    EXPECT_EQ(0u, r.SwayClampWarnings());
}

TEST(SpriteStyleSway, PhaseScaleAndFalloffChangeSwayOnNextCallWithoutRebuild)
{
    SwayParams p;
    p.swayBaseAmp = 0.2f;
    const float a = SwayOffset(1.3f, &p, 0.37f, 0.0f, 0.5f, false);
    p.swayPhaseScale = 80.0f;
    const float b = SwayOffset(1.3f, &p, 0.37f, 0.0f, 0.5f, false);
    EXPECT_NE(a, b);
    p.swayFalloffPower = 4.0f;
    const float c = SwayOffset(1.3f, &p, 0.37f, 0.0f, 0.5f, false);
    EXPECT_NE(b, c);
    // The uniform block carries the new values straight away.
    SpriteAtlasDesc atlasDesc;
    const SpriteUniformBlock u = BuildSpriteUniforms(SpriteStyle(), &p, atlasDesc, SpriteCameraBasis(), 0.0f);
    EXPECT_FLOAT_EQ(80.0f, u.sway1[0]);
    EXPECT_FLOAT_EQ(4.0f, u.sway1[1]);
}

// Consumer side: bind the sidecar with ParamBinding (DiaTests already links DiaAttribute; DiaBgfx3D does not).
TEST(SpriteStyleBinding, ParamBindingFillsStyleAndSwayFromSidecar)
{
    ParameterFile file;
    ASSERT_TRUE(LoadSidecar(file, "sprite_style.schema.json"));
    ParamBinding<SpriteStyle> binding;
    binding.Bind(StringCRC("alpha"), &SpriteStyle::alpha);
    binding.Bind(StringCRC("uprightBlend"), &SpriteStyle::uprightBlend);
    binding.Bind(StringCRC("cutoff"), &SpriteStyle::cutoff);
    binding.Bind(StringCRC("groundDepthBias"), &SpriteStyle::groundDepthBias);
    auto report = std::make_unique<BindingReport>();
    EXPECT_FALSE(binding.Resolve(file.Schema(), *report));   // the four ink channels are packed by hand
    EXPECT_EQ(4u, report->unboundParameters.Size());
    EXPECT_EQ(0u, report->bindingsWithoutEntry.Size());
    EXPECT_EQ(0u, report->kindMismatches.Size());

    ParamError err;
    ASSERT_TRUE(file.Set(StringCRC("cutoff"), Json::Value(0.8), err));
    SpriteStyle style;
    binding.Snapshot(file.Values(), style);
    EXPECT_FLOAT_EQ(0.8f, style.cutoff);
    EXPECT_FLOAT_EQ(SpriteStyle().alpha, style.alpha);
    EXPECT_EQ(0u, ClampSpriteStyle(style));
    EXPECT_FALSE(file.Set(StringCRC("cutoff"), Json::Value(7.0), err));   // out of range is refused at the source

    ParameterFile swayFile;
    ASSERT_TRUE(LoadSidecar(swayFile, "sprite_sway.schema.json"));
    ParamBinding<SwayParams> sb;
    sb.Bind(StringCRC("swayFreq"), &SwayParams::swayFreq);
    sb.Bind(StringCRC("swayBaseAmp"), &SwayParams::swayBaseAmp);
    sb.Bind(StringCRC("swayGustAmp"), &SwayParams::swayGustAmp);
    sb.Bind(StringCRC("swayPhaseScale"), &SwayParams::swayPhaseScale);
    sb.Bind(StringCRC("swayFalloffPower"), &SwayParams::swayFalloffPower);
    auto sreport = std::make_unique<BindingReport>();
    EXPECT_TRUE(sb.Resolve(swayFile.Schema(), *sreport));
    ASSERT_TRUE(swayFile.Set(StringCRC("swayPhaseScale"), Json::Value(90.0), err));
    SwayParams sway;
    sb.Snapshot(swayFile.Values(), sway);
    EXPECT_FLOAT_EQ(90.0f, sway.swayPhaseScale);
    EXPECT_FLOAT_EQ(SwayParams().swayFalloffPower, sway.swayFalloffPower);
}
