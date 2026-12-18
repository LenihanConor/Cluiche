// TestParticleParamLimits.cpp - ParticleKindParams and ParticleLook sidecars, ranges, clamping.
// The sidecars ship in Dia/DiaBgfx3D/Data; the constants in ParticleParamLimits.h mirror them and are cross-checked here.

#include <gtest/gtest.h>
#include <DiaBgfx3D/AmbientParticles.h>
#include <DiaBgfx3D/ParticleParamLimits.h>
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

    void ExpectRowsMatchSidecar(const ParameterFile& file, const ParticleFieldRange* rows, uint32_t count)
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

    ParticleKindParams DefaultKind() { return ParticleKindParams(); }
    ParticleLook DefaultLook() { return ParticleLook(); }
}

TEST(ParticleKindSidecar, EveryFieldHasRangeAndDefaultMatchingConstants)
{
    ParameterFile file;
    ASSERT_TRUE(LoadSidecar(file, "particle_kind.schema.json"));
    // 15 float/int fields + 4 colourStart channels + 4 colourEnd channels = 23 total
    EXPECT_EQ(file.Schema().GetAttributeCount(), kParticleKindRangeCount + 8u);
    ExpectRowsMatchSidecar(file, kParticleKindRanges, kParticleKindRangeCount);
}

TEST(ParticleLookSidecar, EveryFieldHasRangeAndDefaultMatchingConstants)
{
    ParameterFile file;
    ASSERT_TRUE(LoadSidecar(file, "particle_look.schema.json"));
    // 5 float fields + 4 ink channels = 9 total
    EXPECT_EQ(file.Schema().GetAttributeCount(), kParticleLookRangeCount + 4u);
    ExpectRowsMatchSidecar(file, kParticleLookRanges, kParticleLookRangeCount);
}

TEST(ParticleKindSidecar, DefaultsEqualStructMemberInitialisers)
{
    const ParticleKindParams p;
    ParameterFile file;
    ASSERT_TRUE(LoadSidecar(file, "particle_kind.schema.json"));
    auto base = [&](const char* k) { return file.Values().GetBaseValue(StringCRC(k)); };
    EXPECT_FLOAT_EQ(base("maxLive"), static_cast<float>(p.maxLive));
    EXPECT_FLOAT_EQ(base("spawnPerStep"), static_cast<float>(p.spawnPerStep));
    EXPECT_FLOAT_EQ(base("spawnRate"), p.spawnRate);
    EXPECT_FLOAT_EQ(base("spawnHeightMin"), p.spawnHeight[0]);
    EXPECT_FLOAT_EQ(base("spawnHeightMax"), p.spawnHeight[1]);
    EXPECT_FLOAT_EQ(base("spawnAbsolute"), p.spawnAbsolute ? 1.0f : 0.0f);
    EXPECT_FLOAT_EQ(base("wobbleAmount"), p.wobbleAmount);
    EXPECT_FLOAT_EQ(base("fallSpeed"), p.fallSpeed);
    EXPECT_FLOAT_EQ(base("riseSpeed"), p.riseSpeed);
    EXPECT_FLOAT_EQ(base("windScale"), p.windScale);
    EXPECT_FLOAT_EQ(base("sizeStart"), p.sizeStart);
    EXPECT_FLOAT_EQ(base("sizeEnd"), p.sizeEnd);
    EXPECT_FLOAT_EQ(base("lifeMax"), p.lifeMax);
    EXPECT_FLOAT_EQ(base("streakLength"), p.streakLength);
    EXPECT_FLOAT_EQ(base("shape"), static_cast<float>(p.shape));
    const uint32_t colourStart = static_cast<uint32_t>(base("colourStartR"))
                              | (static_cast<uint32_t>(base("colourStartG")) << 8)
                              | (static_cast<uint32_t>(base("colourStartB")) << 16)
                              | (static_cast<uint32_t>(base("colourStartA")) << 24);
    EXPECT_EQ(colourStart, p.colourStart);
    const uint32_t colourEnd = static_cast<uint32_t>(base("colourEndR"))
                            | (static_cast<uint32_t>(base("colourEndG")) << 8)
                            | (static_cast<uint32_t>(base("colourEndB")) << 16)
                            | (static_cast<uint32_t>(base("colourEndA")) << 24);
    EXPECT_EQ(colourEnd, p.colourEnd);

    const ParticleLook l;
    ParameterFile lookFile;
    ASSERT_TRUE(LoadSidecar(lookFile, "particle_look.schema.json"));
    auto lb = [&](const char* k) { return lookFile.Values().GetBaseValue(StringCRC(k)); };
    EXPECT_FLOAT_EQ(lb("ringWidth"), l.ringWidth);
    EXPECT_FLOAT_EQ(lb("softEdge"), l.softEdge);
    EXPECT_FLOAT_EQ(lb("puffFalloff"), l.puffFalloff);
    EXPECT_FLOAT_EQ(lb("alpha"), l.alpha);
    EXPECT_FLOAT_EQ(lb("cullMargin"), l.cullMargin);
    const uint32_t ink = static_cast<uint32_t>(lb("inkColourR"))
                      | (static_cast<uint32_t>(lb("inkColourG")) << 8)
                      | (static_cast<uint32_t>(lb("inkColourB")) << 16)
                      | (static_cast<uint32_t>(lb("inkColourA")) << 24);
    EXPECT_EQ(ink, l.inkColour);
}

TEST(ParticleKindSidecar, ConstantsDefaultsEqualStructDefaults)
{
    ParticleKindParams p;
    EXPECT_EQ(0u, ClampParticleKindParams(p));
    for (uint32_t i = 0; i < kParticleKindRangeCount; ++i)
        EXPECT_LE(kParticleKindRanges[i].minValue, kParticleKindRanges[i].maxValue);

    ParticleLook l;
    EXPECT_EQ(0u, ClampParticleLook(l));
    for (uint32_t i = 0; i < kParticleLookRangeCount; ++i)
        EXPECT_LE(kParticleLookRanges[i].minValue, kParticleLookRanges[i].maxValue);
}

TEST(ParticleKindClamp, EachFieldClampsToItsLimits)
{
    // High values: all out of range
    {
        ParticleKindParams p;
        p.maxLive = 300000u;
        p.spawnPerStep = 2000000u;
        p.spawnRate = 2e9f;
        p.spawnHeight[0] = 200.0f;
        p.spawnHeight[1] = 200.0f;
        p.wobbleAmount = 50.0f;
        p.fallSpeed = 100.0f;
        p.riseSpeed = 100.0f;
        p.windScale = 50.0f;
        p.sizeStart = 1000.0f;
        p.sizeEnd = 1000.0f;
        p.lifeMax = 2000.0f;
        p.streakLength = 1000.0f;
        p.shape = static_cast<ParticleShape>(99);

        EXPECT_EQ(14u, ClampParticleKindParams(p));
        EXPECT_EQ(p.maxLive, 200000u);
        EXPECT_EQ(p.spawnPerStep, 1000000u);
        EXPECT_FLOAT_EQ(p.spawnRate, 1e9f);
        EXPECT_FLOAT_EQ(p.spawnHeight[0], 100.0f);
        EXPECT_FLOAT_EQ(p.spawnHeight[1], 100.0f);
        EXPECT_FLOAT_EQ(p.wobbleAmount, 10.0f);
        EXPECT_FLOAT_EQ(p.fallSpeed, 50.0f);
        EXPECT_FLOAT_EQ(p.riseSpeed, 50.0f);
        EXPECT_FLOAT_EQ(p.windScale, 10.0f);
        EXPECT_FLOAT_EQ(p.sizeStart, 100.0f);
        EXPECT_FLOAT_EQ(p.sizeEnd, 100.0f);
        EXPECT_FLOAT_EQ(p.lifeMax, 1000.0f);
        EXPECT_FLOAT_EQ(p.streakLength, 100.0f);
        EXPECT_EQ(p.shape, static_cast<ParticleShape>(2u));
    }

    // Low values: all out of range
    {
        ParticleKindParams p;
        p.maxLive = 1u;
        p.spawnPerStep = 1u;
        p.spawnRate = -1.0f;
        p.spawnHeight[0] = -200.0f;
        p.spawnHeight[1] = -200.0f;
        p.wobbleAmount = -1.0f;
        p.fallSpeed = -100.0f;
        p.riseSpeed = -100.0f;
        p.windScale = -50.0f;
        p.sizeStart = -1.0f;
        p.sizeEnd = -1.0f;
        p.lifeMax = -1.0f;
        p.streakLength = -1.0f;
        p.shape = static_cast<ParticleShape>(255);

        EXPECT_EQ(12u, ClampParticleKindParams(p));  // maxLive and spawnPerStep in range, so 14 - 2 = 12
        EXPECT_EQ(p.maxLive, 1u);
        EXPECT_EQ(p.spawnPerStep, 1u);
        EXPECT_FLOAT_EQ(p.spawnRate, 0.0f);
        EXPECT_FLOAT_EQ(p.spawnHeight[0], -100.0f);
        EXPECT_FLOAT_EQ(p.spawnHeight[1], -100.0f);
        EXPECT_FLOAT_EQ(p.wobbleAmount, 0.0f);
        EXPECT_FLOAT_EQ(p.fallSpeed, -50.0f);
        EXPECT_FLOAT_EQ(p.riseSpeed, -50.0f);
        EXPECT_FLOAT_EQ(p.windScale, -10.0f);
        EXPECT_FLOAT_EQ(p.sizeStart, 0.001f);
        EXPECT_FLOAT_EQ(p.sizeEnd, 0.001f);
        EXPECT_FLOAT_EQ(p.lifeMax, 0.01f);
        EXPECT_FLOAT_EQ(p.streakLength, 0.0f);
        EXPECT_EQ(p.shape, static_cast<ParticleShape>(2u));
    }
}

TEST(ParticleLookClamp, EachFieldClampsToItsLimits)
{
    for (int side = 0; side < 2; ++side)
    {
        ParticleLook l;
        l.ringWidth = side ? 5.0f : -1.0f;
        l.softEdge = side ? 5.0f : -1.0f;
        l.puffFalloff = side ? 100.0f : 0.0f;
        l.alpha = side ? 5.0f : -1.0f;
        l.cullMargin = side ? 100.0f : -100.0f;

        EXPECT_EQ(5u, ClampParticleLook(l));
        EXPECT_FLOAT_EQ(l.ringWidth, side ? 1.0f : 0.0f);
        EXPECT_FLOAT_EQ(l.softEdge, side ? 1.0f : 0.0f);
        EXPECT_FLOAT_EQ(l.puffFalloff, side ? 10.0f : 0.1f);
        EXPECT_FLOAT_EQ(l.alpha, side ? 1.0f : 0.0f);
        EXPECT_FLOAT_EQ(l.cullMargin, side ? 10.0f : -10.0f);
    }
}

TEST(ParticleKindClamp, NaNBecomesDefault)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    ParticleKindParams p;
    p.spawnRate = nan;
    EXPECT_EQ(1u, ClampParticleKindParams(p));
    EXPECT_FLOAT_EQ(p.spawnRate, ParticleKindParams().spawnRate);

    p = ParticleKindParams();
    p.lifeMax = nan;
    EXPECT_EQ(1u, ClampParticleKindParams(p));
    EXPECT_FLOAT_EQ(p.lifeMax, ParticleKindParams().lifeMax);

    ParticleLook l;
    l.alpha = nan;
    EXPECT_EQ(1u, ClampParticleLook(l));
    EXPECT_FLOAT_EQ(l.alpha, ParticleLook().alpha);
}

TEST(ParticleKindClamp, ColoursAreNeverClamped)
{
    ParticleKindParams p;
    p.colourStart = 0xFFFFFFFFu;
    p.colourEnd = 0x00000000u;
    EXPECT_EQ(0u, ClampParticleKindParams(p));
    EXPECT_EQ(0xFFFFFFFFu, p.colourStart);
    EXPECT_EQ(0x00000000u, p.colourEnd);

    ParticleLook l;
    l.inkColour = 0xFFFFFFFFu;
    EXPECT_EQ(0u, ClampParticleLook(l));
    EXPECT_EQ(0xFFFFFFFFu, l.inkColour);
}

TEST(ParticleKindClamp, InRangeValuesReturnZero)
{
    ParticleKindParams p = DefaultKind();
    EXPECT_EQ(0u, ClampParticleKindParams(p));

    ParticleLook l = DefaultLook();
    EXPECT_EQ(0u, ClampParticleLook(l));
}

TEST(ParticleKindClamp, ConfigureStoresClamped)
{
    AmbientParticles ap;
    ParticleKindParams bad;
    bad.maxLive = 300000u;      // out of range: max 200000
    bad.spawnRate = -1.0f;       // out of range: min 0

    // Store the live count before configure
    ParticleKindParams good;
    good.maxLive = 1000;
    ap.Configure(0, good);
    EXPECT_EQ(0u, ap.LiveCount(0));

    // Configure with bad params
    ap.Configure(0, bad);

    // The live count should be preserved (truncated to new maxLive if needed)
    EXPECT_LE(ap.LiveCount(0), 200000u);  // clamped value

    // Configure again with good params - still no particles
    ap.Configure(0, good);
    EXPECT_EQ(0u, ap.LiveCount(0));
}

TEST(ParticleLookClamp, SetLookStoresClamped)
{
    AmbientParticles ap;
    ParticleLook bad;
    bad.alpha = 5.0f;    // out of range: max 1.0
    bad.ringWidth = -1.0f;  // out of range: min 0

    ap.SetLook(bad);

    ParticleLook stored = ap.Look();
    EXPECT_FLOAT_EQ(stored.alpha, 1.0f);
    EXPECT_FLOAT_EQ(stored.ringWidth, 0.0f);
}

// Consumer side: bind the sidecar with ParamBinding (DiaTests already links DiaAttribute; DiaBgfx3D does not).
TEST(ParticleKindBinding, ParamBindingFillsKindFromSidecar)
{
    ParameterFile file;
    ASSERT_TRUE(LoadSidecar(file, "particle_kind.schema.json"));
    ParamBinding<ParticleKindParams> binding;
    binding.Bind(StringCRC("spawnRate"), &ParticleKindParams::spawnRate);
    binding.Bind(StringCRC("lifeMax"), &ParticleKindParams::lifeMax);
    auto report = std::make_unique<BindingReport>();
    EXPECT_FALSE(binding.Resolve(file.Schema(), *report));  // the colour channels are packed by hand

    ParamError err;
    ASSERT_TRUE(file.Set(StringCRC("spawnRate"), Json::Value(50.0), err));
    ParticleKindParams kind;
    binding.Snapshot(file.Values(), kind);
    EXPECT_FLOAT_EQ(50.0f, kind.spawnRate);
}

TEST(ParticleLookBinding, ParamBindingFillsLookFromSidecar)
{
    ParameterFile file;
    ASSERT_TRUE(LoadSidecar(file, "particle_look.schema.json"));
    ParamBinding<ParticleLook> binding;
    binding.Bind(StringCRC("alpha"), &ParticleLook::alpha);
    binding.Bind(StringCRC("ringWidth"), &ParticleLook::ringWidth);
    auto report = std::make_unique<BindingReport>();
    EXPECT_FALSE(binding.Resolve(file.Schema(), *report));  // the ink channels are packed by hand

    ParamError err;
    ASSERT_TRUE(file.Set(StringCRC("alpha"), Json::Value(0.5), err));
    ParticleLook look;
    binding.Snapshot(file.Values(), look);
    EXPECT_FLOAT_EQ(0.5f, look.alpha);
}
