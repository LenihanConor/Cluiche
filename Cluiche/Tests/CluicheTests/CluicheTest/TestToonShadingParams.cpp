// ToonShading stage parameters (E2E showcase task 5, AC 3): the attribute set is generated from the sidecars with no
// per-technique code. Set by name, restore, clamp and the packed uniform frame that crosses to the render thread.

#include <gtest/gtest.h>

#include "Modules/TestStages/ToonShadingParams.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>

using namespace CluicheTest;
using Dia::Core::StringCRC;

namespace
{
    constexpr const char* kStageDir = "Cluiche/Assets/CluicheTest/Stages/ToonShadingTestStage/params";
    constexpr const char* kLibraryDir = "Dia/DiaToonShading/Testing/Data";

    std::filesystem::path FindRepoPath(const std::string& rel)
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / rel;
            if (std::filesystem::exists(candidate, ec)) return candidate;
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        ADD_FAILURE() << "repo path not found: " << rel;
        return std::filesystem::path();
    }

    std::string ReadFile(const std::filesystem::path& p)
    {
        std::ifstream in(p, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }

    std::string StageText(const char* name) { return ReadFile(FindRepoPath(std::string(kStageDir) + "/" + name)); }

    ToonShadingParamTexts RepoTexts()
    {
        ToonShadingParamTexts t;
        t.stage = StageText("stage_params.schema.json");
        t.light = StageText("light_params.schema.json");
        t.hatch = StageText("hatch_params.schema.json");
        t.ink = StageText("ink_params.schema.json");
        t.line = StageText("line_params.schema.json");
        t.palette = StageText("palette_params.schema.json");
        t.bandGrade = StageText("band_grade_params.schema.json");
        t.grain = StageText("grain_params.schema.json");
        for (const char* g : { "palette", "band_grade", "grain" })
            t.lookPacks.emplace_back(g, StageText((std::string("look_") + g + ".json").c_str()));
        return t;
    }

    struct Fixture
    {
        ToonShadingParamSet set;
        std::string error;
        bool ok = false;
        Fixture() { ok = set.LoadFromTexts(RepoTexts(), error); }
        ToonShadingParamFrame Frame() { ToonShadingParamFrame f; set.Pack(f); return f; }
        float Get(const char* key) const { float v = -12345.f; set.Get(key, v); return v; }
    };

    bool SameFrame(const ToonShadingParamFrame& a, const ToonShadingParamFrame& b)
    {
        return std::memcmp(a.stage, b.stage, sizeof(a.stage)) == 0 && std::memcmp(a.light, b.light, sizeof(a.light)) == 0 &&
               std::memcmp(a.hatch, b.hatch, sizeof(a.hatch)) == 0 && std::memcmp(a.ink, b.ink, sizeof(a.ink)) == 0 &&
               std::memcmp(a.line, b.line, sizeof(a.line)) == 0 && std::memcmp(a.palette, b.palette, sizeof(a.palette)) == 0 &&
               std::memcmp(a.bandGrade, b.bandGrade, sizeof(a.bandGrade)) == 0 && std::memcmp(a.grain, b.grain, sizeof(a.grain)) == 0;
    }
}

TEST(ToonShadingParams, LoadsEverySidecarAndLookPack)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    EXPECT_TRUE(f.set.IsLoaded());
    EXPECT_GT(f.set.ControlCount(), 60u);   // 40 stage + 3 light + 7 hatch + 4 ink + 3 line + 5 palette + 11 grade + 3 grain
}

TEST(ToonShadingParams, EveryControlHasRangeAndBaselineWithinIt)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    const Json::Value controls = f.set.ControlsJson();
    ASSERT_EQ(controls.size(), f.set.ControlCount());
    for (const Json::Value& c : controls)
    {
        const std::string key = c["key"].asString();
        EXPECT_LT(c["min"].asDouble(), c["max"].asDouble()) << key;
        EXPECT_GE(c["default"].asDouble(), c["min"].asDouble()) << key;
        EXPECT_LE(c["default"].asDouble(), c["max"].asDouble()) << key;
        EXPECT_GT(c["step"].asDouble(), 0.0) << key;
        EXPECT_EQ(c["type"].asString(), "slider") << key;
        EXPECT_DOUBLE_EQ(c["value"].asDouble(), c["default"].asDouble()) << key;
    }
}

TEST(ToonShadingParams, StageStructDefaultsMatchItsSidecar)
{
    Dia::ToonShading::ToonParamBlock<ToonStageParams> block;
    Dia::Attribute::ParamError err;
    ASSERT_TRUE(block.Load(StageText("stage_params.schema.json").c_str(), "stage_params", err)) << err.reason.AsCStr();
    const ToonStageParams& s = block.Snapshot();
    const ToonStageParams d;
    EXPECT_FLOAT_EQ(s.frequency, d.frequency);
    EXPECT_FLOAT_EQ(s.driftX, d.driftX);
    EXPECT_FLOAT_EQ(s.driftY, d.driftY);
    EXPECT_EQ(s.octaves, d.octaves);
    EXPECT_FLOAT_EQ(s.lacunarity, d.lacunarity);
    EXPECT_FLOAT_EQ(s.gain, d.gain);
    EXPECT_FLOAT_EQ(s.ridgedMix, d.ridgedMix);
    EXPECT_FLOAT_EQ(s.lightX, d.lightX);
    EXPECT_FLOAT_EQ(s.lightY, d.lightY);
    EXPECT_FLOAT_EQ(s.lightZ, d.lightZ);
    EXPECT_FLOAT_EQ(s.heightScale, d.heightScale);
    EXPECT_FLOAT_EQ(s.isoLevel, d.isoLevel);
    EXPECT_FLOAT_EQ(s.isoWidthPx, d.isoWidthPx);
    EXPECT_FLOAT_EQ(s.contourInterval, d.contourInterval);
    EXPECT_FLOAT_EQ(s.contourWidthPx, d.contourWidthPx);
    EXPECT_FLOAT_EQ(s.hatchSlopeGain, d.hatchSlopeGain);
    EXPECT_FLOAT_EQ(s.hatchPixelScale, d.hatchPixelScale);
    EXPECT_FLOAT_EQ(s.hatchStrength, d.hatchStrength);
    EXPECT_FLOAT_EQ(s.inkWeight, d.inkWeight);
    EXPECT_FLOAT_EQ(s.inkR, d.inkR);
    EXPECT_FLOAT_EQ(s.inkG, d.inkG);
    EXPECT_FLOAT_EQ(s.inkB, d.inkB);
    EXPECT_FLOAT_EQ(s.paperLevel, d.paperLevel);
    EXPECT_FLOAT_EQ(s.primaryR, d.primaryR);
    EXPECT_FLOAT_EQ(s.primaryG, d.primaryG);
    EXPECT_FLOAT_EQ(s.primaryB, d.primaryB);
    EXPECT_FLOAT_EQ(s.secondaryR, d.secondaryR);
    EXPECT_FLOAT_EQ(s.secondaryG, d.secondaryG);
    EXPECT_FLOAT_EQ(s.secondaryB, d.secondaryB);
    EXPECT_FLOAT_EQ(s.accentR, d.accentR);
    EXPECT_FLOAT_EQ(s.accentG, d.accentG);
    EXPECT_FLOAT_EQ(s.accentB, d.accentB);
    EXPECT_EQ(s.rampOn, d.rampOn);
    EXPECT_EQ(s.hatchOn, d.hatchOn);
    EXPECT_EQ(s.inkOn, d.inkOn);
    EXPECT_EQ(s.contoursOn, d.contoursOn);
    EXPECT_EQ(s.paletteOn, d.paletteOn);
    EXPECT_EQ(s.gradeOn, d.gradeOn);
    EXPECT_EQ(s.grainOn, d.grainOn);
}

TEST(ToonShadingParams, LookPackOverridesTheLibraryDefaultsAndBecomesTheBaseline)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    EXPECT_FLOAT_EQ(f.Get("palette.noiseScale"), 3.0f);
    EXPECT_FLOAT_EQ(f.Get("palette.secondaryThreshold"), 0.5f);
    EXPECT_FLOAT_EQ(f.Get("bandGrade.sat0"), -0.5f);
    EXPECT_FLOAT_EQ(f.Get("grain.strength"), 0.12f);
    EXPECT_FLOAT_EQ(f.Get("light.bandCount"), 3.0f);   // not in the pack: library default
    float baseline = 0.0f;
    ASSERT_TRUE(f.set.BaselineOf("grain.strength", baseline));
    EXPECT_FLOAT_EQ(baseline, 0.12f);
}

TEST(ToonShadingParams, FrameCarriesTheStageLookUniformLayouts)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    const ToonShadingParamFrame frame = f.Frame();
    EXPECT_EQ(frame.revision, f.set.Revision());
    const float* stage = frame.stage;
    EXPECT_FLOAT_EQ(stage[ToonStageParams::kSceneSlot * 4 + 0], 6.0f);           // frequency
    EXPECT_FLOAT_EQ(stage[ToonStageParams::kSceneSlot * 4 + 3], 5.0f);           // octaves
    EXPECT_FLOAT_EQ(stage[(ToonStageParams::kSceneSlot + 1) * 4 + 2], 0.3f);     // ridgedMix
    EXPECT_FLOAT_EQ(stage[ToonStageParams::kComposeSlot * 4 + 0], -0.5f);        // light x
    EXPECT_FLOAT_EQ(stage[(ToonStageParams::kComposeSlot + 3) * 4 + 3], 0.9f);   // paper level
    EXPECT_FLOAT_EQ(stage[ToonStageParams::kPaletteColourSlot * 4 + 0], 0.80f);  // primary r
    EXPECT_FLOAT_EQ(stage[(ToonStageParams::kPaletteColourSlot + 2) * 4 + 2], 0.28f);   // accent b
    for (uint32_t i = 0; i < 4; ++i)
        EXPECT_FLOAT_EQ(stage[ToonStageParams::kToggleSlot * 4 + i], 1.0f) << "toggle " << i;
    for (uint32_t i = 0; i < 3; ++i)
        EXPECT_FLOAT_EQ(stage[(ToonStageParams::kToggleSlot + 1) * 4 + i], 1.0f) << "toggle " << (4 + i);
    EXPECT_FLOAT_EQ(frame.light[0], 3.0f);        // bandCount
    EXPECT_FLOAT_EQ(frame.palette[0], 3.0f);      // noiseScale (look pack)
    EXPECT_FLOAT_EQ(frame.grain[0], 0.12f);       // strength (look pack)
}

TEST(ToonShadingParams, SetByNameChangesTheValueTheFrameAndTheRevision)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    const ToonShadingParamFrame before = f.Frame();
    const uint32_t rev = f.set.Revision();

    float applied = 0.0f;
    EXPECT_EQ(f.set.Set("light.bandCount", 6.0f, &applied), ToonShadingParamSet::SetResult::Ok);
    EXPECT_FLOAT_EQ(applied, 6.0f);
    EXPECT_FLOAT_EQ(f.Get("light.bandCount"), 6.0f);
    EXPECT_GT(f.set.Revision(), rev);
    const ToonShadingParamFrame after = f.Frame();
    EXPECT_FLOAT_EQ(after.light[0], 6.0f);
    EXPECT_FALSE(SameFrame(before, after));

    EXPECT_EQ(f.set.Set("stage.inkOn", 0.0f), ToonShadingParamSet::SetResult::Ok);
    EXPECT_FLOAT_EQ(f.Frame().stage[ToonStageParams::kToggleSlot * 4 + 2], 0.0f);
    EXPECT_EQ(f.set.Set("hatch.strokeAngle", -30.0f), ToonShadingParamSet::SetResult::Ok);
    EXPECT_FLOAT_EQ(f.Get("hatch.strokeAngle"), -30.0f);
}

TEST(ToonShadingParams, RestoreReturnsTheOriginalFrameExactly)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    const ToonShadingParamFrame original = f.Frame();

    f.set.Set("light.bandCount", 9.0f);
    f.set.Set("palette.noiseScale", 40.0f);
    f.set.Set("stage.grainOn", 0.0f);
    ASSERT_FALSE(SameFrame(original, f.Frame()));

    EXPECT_TRUE(f.set.Restore("light.bandCount"));
    EXPECT_FLOAT_EQ(f.Get("light.bandCount"), 3.0f);
    EXPECT_FALSE(SameFrame(original, f.Frame())) << "other keys still changed";

    f.set.RestoreAll();
    EXPECT_TRUE(SameFrame(original, f.Frame()));
    EXPECT_FLOAT_EQ(f.Get("palette.noiseScale"), 3.0f) << "restore goes to the look-pack value, not the library default";
}

TEST(ToonShadingParams, OutOfRangeValuesClampToTheSidecarRange)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    float applied = 0.0f;
    EXPECT_EQ(f.set.Set("light.banding", 5.0f, &applied), ToonShadingParamSet::SetResult::Clamped);
    EXPECT_FLOAT_EQ(applied, 1.0f);
    EXPECT_FLOAT_EQ(f.Get("light.banding"), 1.0f);
    EXPECT_EQ(f.set.Set("light.slopeMax", -10.0f, &applied), ToonShadingParamSet::SetResult::Clamped);
    EXPECT_FLOAT_EQ(applied, 1.0f);
    EXPECT_EQ(f.set.Set("light.bandCount", 1000.0f, &applied), ToonShadingParamSet::SetResult::Clamped);
    EXPECT_FLOAT_EQ(applied, 16.0f);
    EXPECT_EQ(f.set.Set("stage.rampOn", 7.0f, &applied), ToonShadingParamSet::SetResult::Clamped);
    EXPECT_FLOAT_EQ(applied, 1.0f);
    EXPECT_FLOAT_EQ(f.Frame().light[1], 1.0f);
}

TEST(ToonShadingParams, WholeKindsRoundToTheNearestWholeValue)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    EXPECT_EQ(f.set.Set("light.bandCount", 3.6f), ToonShadingParamSet::SetResult::Ok);
    EXPECT_FLOAT_EQ(f.Get("light.bandCount"), 4.0f);
    EXPECT_EQ(f.set.Set("stage.rampOn", 0.4f), ToonShadingParamSet::SetResult::Ok);
    EXPECT_FLOAT_EQ(f.Get("stage.rampOn"), 0.0f);
}

TEST(ToonShadingParams, UnknownKeyAndNonFiniteValueChangeNothing)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    const ToonShadingParamFrame before = f.Frame();
    const uint32_t rev = f.set.Revision();
    EXPECT_EQ(f.set.Set("light.nonsense", 1.0f), ToonShadingParamSet::SetResult::UnknownKey);
    EXPECT_EQ(f.set.Set(nullptr, 1.0f), ToonShadingParamSet::SetResult::UnknownKey);
    EXPECT_EQ(f.set.Set("light.banding", std::numeric_limits<float>::quiet_NaN()), ToonShadingParamSet::SetResult::Rejected);
    EXPECT_EQ(f.set.Set("light.banding", std::numeric_limits<float>::infinity()), ToonShadingParamSet::SetResult::Rejected);
    EXPECT_FALSE(f.set.Restore("light.nonsense"));
    EXPECT_EQ(f.set.Revision(), rev);
    EXPECT_TRUE(SameFrame(before, f.Frame()));
    EXPECT_TRUE(f.set.DescribeJson("light.nonsense").isMember("error"));
}

TEST(ToonShadingParams, ControlsJsonReflectsLiveValues)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    f.set.Set("ink.softness", 2.5f);
    const Json::Value d = f.set.DescribeJson("ink.softness");
    EXPECT_NEAR(d["value"].asDouble(), 2.5, 1e-6);
    EXPECT_NEAR(d["default"].asDouble(), 1.0, 1e-6);
    bool found = false;
    for (const Json::Value& c : f.set.ControlsJson())
    {
        if (c["key"].asString() == "ink.softness") { found = true; EXPECT_NEAR(c["value"].asDouble(), 2.5, 1e-6); }
    }
    EXPECT_TRUE(found);
}

TEST(ToonShadingParams, EverySetRoundTripsThroughTheFrame)
{
    // Every control moved off its baseline must change the packed frame, and restoring must undo it: nothing is bound
    // to a key that never reaches a uniform (the whole point of generating the set from the sidecars).
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    const ToonShadingParamFrame original = f.Frame();
    std::string inert;
    for (uint32_t i = 0; i < f.set.ControlCount(); ++i)
    {
        const char* key = f.set.KeyAt(i);
        float lo = 0, hi = 0;
        const Json::Value d = f.set.DescribeJson(key);
        lo = d["min"].asFloat();
        hi = d["max"].asFloat();
        float base = 0;
        f.set.BaselineOf(key, base);
        const float target = (std::fabs(hi - base) > std::fabs(base - lo)) ? hi : lo;
        ASSERT_EQ(f.set.Set(key, target), ToonShadingParamSet::SetResult::Ok) << key;
        if (SameFrame(original, f.Frame())) inert += std::string(key) + " ";   // accepted but no uniform moved
        EXPECT_TRUE(f.set.Restore(key)) << key;
        EXPECT_TRUE(SameFrame(original, f.Frame())) << "restore of " << key;
    }
    EXPECT_TRUE(inert.empty()) << "keys that never reach a uniform: " << inert;
}

TEST(ToonShadingParams, BrokenSidecarFailsLoadNamingTheGroup)
{
    ToonShadingParamTexts t = RepoTexts();
    t.hatch = "{ not json";
    ToonShadingParamSet set;
    std::string error;
    EXPECT_FALSE(set.LoadFromTexts(t, error));
    EXPECT_NE(error.find("hatch"), std::string::npos) << error;
    EXPECT_FALSE(set.IsLoaded());
    EXPECT_EQ(set.ControlCount(), 0u);
}

TEST(ToonShadingParams, LookPackNamingAnUnknownGroupFailsLoad)
{
    ToonShadingParamTexts t = RepoTexts();
    t.lookPacks.emplace_back("bogus", "{ \"format\": \"x\", \"version\": 1 }");
    ToonShadingParamSet set;
    std::string error;
    EXPECT_FALSE(set.LoadFromTexts(t, error));
    EXPECT_NE(error.find("bogus"), std::string::npos) << error;
}

TEST(ToonShadingParams, LoadFromDirectoryReadsTheShippedFilesAndReportsAMissingOne)
{
    ToonShadingParamSet ok;
    std::string error;
    EXPECT_TRUE(ok.LoadFromDirectory(FindRepoPath(kStageDir).string(), error)) << error;

    ToonShadingParamSet missing;
    EXPECT_FALSE(missing.LoadFromDirectory((FindRepoPath(kStageDir) / "nope").string(), error));
    EXPECT_FALSE(error.empty());
}

TEST(ToonShadingParams, StageCopiesOfLibrarySidecarsAreIdentical)
{
    // The stage ships copies (the runtime reads files next to the stage); a library range or default change must be
    // carried over, or the stage would silently run with stale ranges.
    const char* names[] = { "light", "hatch", "ink", "line", "palette", "band_grade", "grain" };
    for (const char* n : names)
    {
        const std::string file = std::string(n) + "_params.schema.json";
        const std::string lib = ReadFile(FindRepoPath(std::string(kLibraryDir) + "/" + file));
        EXPECT_FALSE(lib.empty()) << file;
        EXPECT_EQ(lib, StageText(file.c_str())) << file << " differs from the library sidecar";
    }
}

// ---- Deterministic capture mode (E2E showcase task 6, AC 4) ----------------------------------------------------

TEST(ToonShadingCapture, SeedAndPinAttributesHaveSidecarDefaultsAndRanges)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    // Capture mode is on by default so an automation run is golden-stable without any command.
    EXPECT_FLOAT_EQ(f.Get("stage.pinTime"), 1.0f);
    EXPECT_FLOAT_EQ(f.Get("stage.pinnedTime"), 60.0f);
    EXPECT_FLOAT_EQ(f.Get("stage.seed"), 7.0f);
    const ToonStageParams d;
    EXPECT_EQ(d.pinTime, true);
    EXPECT_FLOAT_EQ(d.pinnedTime, 60.0f);
    EXPECT_EQ(d.seed, 7);

    float applied = 0.0f;
    EXPECT_EQ(f.set.Set("stage.seed", 100000.0f, &applied), ToonShadingParamSet::SetResult::Clamped);
    EXPECT_FLOAT_EQ(applied, 255.0f);
    EXPECT_EQ(f.set.Set("stage.seed", -3.0f, &applied), ToonShadingParamSet::SetResult::Clamped);
    EXPECT_FLOAT_EQ(applied, 0.0f);
    EXPECT_EQ(f.set.Set("stage.pinnedTime", 1.0e9f, &applied), ToonShadingParamSet::SetResult::Clamped);
    EXPECT_FLOAT_EQ(applied, 2000.0f);
    EXPECT_EQ(f.set.Set("stage.pinTime", 0.4f), ToonShadingParamSet::SetResult::Ok);
    EXPECT_FLOAT_EQ(f.Get("stage.pinTime"), 0.0f);
}

TEST(ToonShadingCapture, PinnedTimeOverridesTheTickCountExactly)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    ASSERT_EQ(f.set.Set("stage.seed", 0.0f), ToonShadingParamSet::SetResult::Ok);
    ASSERT_EQ(f.set.Set("stage.driftX", 0.25f), ToonShadingParamSet::SetResult::Ok);
    ASSERT_EQ(f.set.Set("stage.driftY", -0.125f), ToonShadingParamSet::SetResult::Ok);
    ASSERT_EQ(f.set.Set("stage.pinnedTime", 40.0f), ToonShadingParamSet::SetResult::Ok);
    const ToonShadingParamFrame frame = f.Frame();

    const ToonSceneOffset a = ResolveSceneOffset(frame.stage, 0);
    const ToonSceneOffset b = ResolveSceneOffset(frame.stage, 123456);
    EXPECT_FLOAT_EQ(a.x, 10.0f);
    EXPECT_FLOAT_EQ(a.y, -5.0f);
    EXPECT_FLOAT_EQ(a.x, b.x) << "pinned: tick count must not matter";
    EXPECT_FLOAT_EQ(a.y, b.y);
}

TEST(ToonShadingCapture, UnpinnedTimeFollowsTheTickCount)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    f.set.Set("stage.seed", 0.0f);
    f.set.Set("stage.driftX", 0.25f);
    f.set.Set("stage.driftY", -0.125f);
    f.set.Set("stage.pinTime", 0.0f);
    const ToonShadingParamFrame frame = f.Frame();
    const ToonSceneOffset a = ResolveSceneOffset(frame.stage, 8);
    EXPECT_FLOAT_EQ(a.x, 2.0f);
    EXPECT_FLOAT_EQ(a.y, -1.0f);
    const ToonSceneOffset b = ResolveSceneOffset(frame.stage, 16);
    EXPECT_FLOAT_EQ(b.x, 4.0f);
}

TEST(ToonShadingCapture, SeedShiftsTheFieldAndSameSeedRepeats)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.error;
    f.set.Set("stage.seed", 3.0f);
    const ToonSceneOffset a = ResolveSceneOffset(f.Frame().stage, 0);
    const ToonSceneOffset a2 = ResolveSceneOffset(f.Frame().stage, 99);
    f.set.Set("stage.seed", 4.0f);
    const ToonSceneOffset b = ResolveSceneOffset(f.Frame().stage, 0);
    EXPECT_FLOAT_EQ(a.x, a2.x);
    EXPECT_FLOAT_EQ(a.y, a2.y);
    EXPECT_TRUE(a.x != b.x || a.y != b.y);
    // Each seed step lands on a whole lattice cell so the field is a different arrangement, not a slide of the same one.
    EXPECT_FLOAT_EQ(b.x - a.x, std::round(b.x - a.x));
    EXPECT_FLOAT_EQ(b.y - a.y, std::round(b.y - a.y));
}
