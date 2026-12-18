// SimRunner bake recipes: ValidateRecipe, RunPrecheck dispatch, RunPrechecks (declared ids only, declared order).
#include <gtest/gtest.h>

#include <DraoiHexWorld/WorldStructure.h>
#include <DraoiHexWorldSimRunner/Bake/Recipe.h>

#include <cstring>

using namespace Draoi::HexWorld::SimRunner::Bake;
using Dia::Core::StringCRC;
using Dia::Core::Containers::String256;
using Draoi::HexWorld::WaterSource;
using Draoi::HexWorld::WorldStructure;

namespace
{
    Recipe MakeRecipe(std::initializer_list<StringCRC> ids)
    {
        Recipe r;
        r.id          = StringCRC("test_world");
        r.displayName = "Test World";
        r.preset      = "highlands";
        r.seed        = 7;
        r.size        = kRecipeSizeSmall;
        for (const StringCRC& id : ids) AddPrecheck(r, id);
        return r;
    }

    bool Contains(const String256& s, const char* needle) { return std::strstr(s.AsCStr(), needle) != nullptr; }

    // Land everywhere except columns x < oceanColumns, which are ocean. 30x20.
    WorldStructure MakeWorld(int oceanColumns)
    {
        WorldStructure ws;
        ws.Resize({30, 20});
        for (int y = 0; y < 20; ++y)
            for (int x = 0; x < 30; ++x)
            {
                auto& c = ws.At(x, y);
                const bool ocean = x < oceanColumns;
                c.waterSource = ocean ? WaterSource::Ocean : WaterSource::None;
                c.landmass    = ocean ? 0 : 1;
            }
        return ws;
    }
}

TEST(SimRunnerBakeRecipe, ValidRecipePasses)
{
    String256 err;
    EXPECT_TRUE(ValidateRecipe(MakeRecipe({kOceanPresent, kCoastBand}), err));
    EXPECT_TRUE(err.IsEmpty());
}

TEST(SimRunnerBakeRecipe, ShippedStyleRecipesValidate)
{
    String256 err;
    EXPECT_TRUE(ValidateRecipe(MakeRecipe({kOceanPresent, kCoastBand, kRidgeCrossesWind, kLowlandsDownstream}), err)) << err.AsCStr();
    EXPECT_TRUE(ValidateRecipe(MakeRecipe({kInteriorFarFromWater}), err)) << err.AsCStr();
}

TEST(SimRunnerBakeRecipe, ZeroPrechecksIsValid)
{
    String256 err;
    EXPECT_TRUE(ValidateRecipe(MakeRecipe({}), err));
}

TEST(SimRunnerBakeRecipe, RejectsEmptyId)
{
    Recipe r = MakeRecipe({kOceanPresent});
    r.id = StringCRC();
    String256 err;
    EXPECT_FALSE(ValidateRecipe(r, err));
    EXPECT_TRUE(Contains(err, "id")) << err.AsCStr();
}

TEST(SimRunnerBakeRecipe, RejectsEmptyPreset)
{
    Recipe r = MakeRecipe({kOceanPresent});
    r.preset = "";
    String256 err;
    EXPECT_FALSE(ValidateRecipe(r, err));
    EXPECT_TRUE(Contains(err, "preset")) << err.AsCStr();
}

TEST(SimRunnerBakeRecipe, RejectsSeedZeroAndTooLarge)
{
    Recipe r = MakeRecipe({kOceanPresent});
    String256 err;
    r.seed = 0;
    EXPECT_FALSE(ValidateRecipe(r, err));
    EXPECT_TRUE(Contains(err, "seed")) << err.AsCStr();

    r.seed = (1ull << 53) + 1;
    err.Clear();
    EXPECT_FALSE(ValidateRecipe(r, err));
    EXPECT_TRUE(Contains(err, "seed")) << err.AsCStr();

    r.seed = (1ull << 53);   // boundary is valid
    EXPECT_TRUE(ValidateRecipe(r, err));
}

TEST(SimRunnerBakeRecipe, RejectsNonSmallSize)
{
    Recipe r = MakeRecipe({kOceanPresent});
    r.size = 1;
    String256 err;
    EXPECT_FALSE(ValidateRecipe(r, err));
    EXPECT_TRUE(Contains(err, "only Small is supported in version 1")) << err.AsCStr();
}

TEST(SimRunnerBakeRecipe, RejectsUnknownPrecheckNamingIt)
{
    String256 err;
    EXPECT_FALSE(ValidateRecipe(MakeRecipe({kOceanPresent, StringCRC("moon_present")}), err));
    EXPECT_TRUE(Contains(err, "moon_present")) << err.AsCStr();
}

TEST(SimRunnerBakeRecipe, RejectsDuplicatePrecheckNamingIt)
{
    String256 err;
    EXPECT_FALSE(ValidateRecipe(MakeRecipe({kOceanPresent, kCoastBand, kOceanPresent}), err));
    EXPECT_TRUE(Contains(err, "ocean_present")) << err.AsCStr();
    EXPECT_TRUE(Contains(err, "duplicate")) << err.AsCStr();
}

TEST(SimRunnerBakeRecipe, PrecheckNameLooksUpKnownIds)
{
    EXPECT_STREQ(PrecheckName(kRidgeCrossesWind), "ridge_crosses_wind");
    EXPECT_EQ(PrecheckName(StringCRC("nope")), nullptr);
}

TEST(SimRunnerBakeRecipe, RunPrecheckMatchesDirectCall)
{
    const WorldStructure ws = MakeWorld(15);
    const Thresholds t;
    const WindInput w;
    const PrecheckResult a = RunPrecheck(kOceanPresent, ws, t, w);
    const PrecheckResult b = CheckOceanPresent(ws, t);
    EXPECT_TRUE(a.id == b.id);
    EXPECT_EQ(a.passed, b.passed);
    EXPECT_DOUBLE_EQ(a.measured, b.measured);
    EXPECT_DOUBLE_EQ(a.margin, b.margin);
    const PrecheckResult c = RunPrecheck(kCoastBand, ws, t, w);
    EXPECT_DOUBLE_EQ(c.measured, CheckCoastBand(ws, t).measured);
}

TEST(SimRunnerBakeRecipe, RunPrecheckUnknownIdFailsPreservingId)
{
    const WorldStructure ws = MakeWorld(15);
    const PrecheckResult r = RunPrecheck(StringCRC("moon_present"), ws, Thresholds{}, WindInput{});
    EXPECT_FALSE(r.passed);
    EXPECT_TRUE(r.id == StringCRC("moon_present"));
    EXPECT_DOUBLE_EQ(r.measured, 0.0);
    EXPECT_LT(r.margin, 0.0);   // marker: unknown ids can never pass
}

TEST(SimRunnerBakeRecipe, RunsOnlyDeclaredChecksInDeclaredOrder)
{
    const WorldStructure ws = MakeWorld(15);   // passes ocean_present and coast_band; fails interior (undeclared)
    const PrecheckReport rep = RunPrechecks(MakeRecipe({kCoastBand, kOceanPresent}), ws, Thresholds{}, WindInput{});
    ASSERT_EQ(rep.results.Size(), 2u);
    EXPECT_TRUE(rep.results[0].id == kCoastBand);
    EXPECT_TRUE(rep.results[1].id == kOceanPresent);
    EXPECT_TRUE(rep.allPassed);
    EXPECT_TRUE(rep.firstFailure.IsEmpty());
}

TEST(SimRunnerBakeRecipe, UndeclaredFailingCheckDoesNotFailReport)
{
    const WorldStructure ws = MakeWorld(5);   // 100 ocean cells: ocean_present would fail, but is not declared
    EXPECT_FALSE(CheckOceanPresent(ws, Thresholds{}).passed);
    const PrecheckReport rep = RunPrechecks(MakeRecipe({kCoastBand}), ws, Thresholds{}, WindInput{});
    EXPECT_TRUE(rep.allPassed);
    EXPECT_EQ(rep.results.Size(), 1u);
}

TEST(SimRunnerBakeRecipe, AllRunAfterFirstFailureAndFirstFailureNamesFirst)
{
    const WorldStructure ws = MakeWorld(0);   // no ocean: ocean_present fails; coast_band fails (no water)
    const PrecheckReport rep = RunPrechecks(MakeRecipe({kCoastBand, kOceanPresent, kInteriorFarFromWater}), ws, Thresholds{}, WindInput{});
    ASSERT_EQ(rep.results.Size(), 3u);
    EXPECT_FALSE(rep.allPassed);
    EXPECT_FALSE(rep.results[0].passed);
    EXPECT_FALSE(rep.results[1].passed);
    EXPECT_TRUE(rep.results[2].passed);   // still ran after earlier failures
    EXPECT_TRUE(Contains(rep.firstFailure, "coast_band")) << rep.firstFailure.AsCStr();
    EXPECT_TRUE(Contains(rep.firstFailure, "measured 0")) << rep.firstFailure.AsCStr();
    EXPECT_TRUE(Contains(rep.firstFailure, "threshold 40")) << rep.firstFailure.AsCStr();
    EXPECT_TRUE(Contains(rep.firstFailure, "margin -40")) << rep.firstFailure.AsCStr();
}

TEST(SimRunnerBakeRecipe, ZeroPrecheckRecipePassesTrivially)
{
    const PrecheckReport rep = RunPrechecks(MakeRecipe({}), MakeWorld(15), Thresholds{}, WindInput{});
    EXPECT_TRUE(rep.allPassed);
    EXPECT_EQ(rep.results.Size(), 0u);
    EXPECT_TRUE(rep.firstFailure.IsEmpty());
}

TEST(SimRunnerBakeRecipe, InvalidRecipeIsNotRun)
{
    Recipe r = MakeRecipe({kOceanPresent});
    r.preset = "";
    const PrecheckReport rep = RunPrechecks(r, MakeWorld(15), Thresholds{}, WindInput{});
    EXPECT_FALSE(rep.allPassed);
    EXPECT_EQ(rep.results.Size(), 0u);
    EXPECT_TRUE(Contains(rep.firstFailure, "preset")) << rep.firstFailure.AsCStr();
}

TEST(SimRunnerBakeRecipe, RunPrechecksResultsMatchDirectCalls)
{
    const WorldStructure ws = MakeWorld(15);
    const Thresholds t;
    const PrecheckReport rep = RunPrechecks(MakeRecipe({kOceanPresent, kCoastBand}), ws, t, WindInput{});
    ASSERT_EQ(rep.results.Size(), 2u);
    EXPECT_DOUBLE_EQ(rep.results[0].measured, CheckOceanPresent(ws, t).measured);
    EXPECT_DOUBLE_EQ(rep.results[1].measured, CheckCoastBand(ws, t).measured);
}
