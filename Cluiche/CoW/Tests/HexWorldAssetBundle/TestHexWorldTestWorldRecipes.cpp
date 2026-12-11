// HexWorldTestWorlds: the shipped recipe table (coast_range, dry_interior) is data; these tests pin it.
#include "pch.h"
#include <gtest/gtest.h>

#include <World/AssetBundle/TestWorldRecipes.h>
#include <World/AssetBundle/Testing/TestWorldBakeRig.h>

#include <DiaCore/Json/external/json/json.h>

#include <string>

using namespace CoW;
namespace Bake = Draoi::HexWorld::SimRunner::Bake;
using Dia::Core::StringCRC;

namespace
{
std::vector<StringCRC> Declared(const Bake::Recipe& r)
{
    std::vector<StringCRC> out;
    for (unsigned i = 0; i < r.prechecks.Size(); ++i) out.push_back(r.prechecks[i]);
    return out;
}
}

TEST(HexWorldTestWorldsRecipes, TableHoldsExactlyTheTwoSharedWorlds)
{
    EXPECT_EQ(TestWorldRecipeCount(), 2u);
    EXPECT_STREQ(TestWorldRecipeName(0), "coast_range");
    EXPECT_STREQ(TestWorldRecipeName(1), "dry_interior");
    EXPECT_EQ(TestWorldRecipeIds(), "coast_range, dry_interior");
    EXPECT_NE(FindTestWorldRecipe("coast_range"), nullptr);
    EXPECT_NE(FindTestWorldRecipe("dry_interior"), nullptr);
    EXPECT_EQ(FindTestWorldRecipe("moon"), nullptr);
    EXPECT_EQ(FindTestWorldRecipe(""), nullptr);
}

TEST(HexWorldTestWorldsRecipes, CoastRangeIsHighlandsSeed7SmallWithFourDeclaredPrechecks)
{
    const Bake::Recipe* r = FindTestWorldRecipe("coast_range");
    ASSERT_NE(r, nullptr);
    EXPECT_STREQ(r->preset.AsCStr(), "highlands");
    EXPECT_EQ(r->seed, 7u);
    EXPECT_EQ(r->size, Bake::kRecipeSizeSmall);
    EXPECT_STREQ(r->displayName.AsCStr(), "Coast Range");
    const std::vector<StringCRC> want = { Bake::kOceanPresent, Bake::kCoastBand, Bake::kRidgeCrossesWind, Bake::kLowlandsDownstream };
    EXPECT_EQ(Declared(*r), want);
}

TEST(HexWorldTestWorldsRecipes, DryInteriorIsContinentalSeed11SmallWithInteriorPrecheckOnly)
{
    const Bake::Recipe* r = FindTestWorldRecipe("dry_interior");
    ASSERT_NE(r, nullptr);
    EXPECT_STREQ(r->preset.AsCStr(), "continental");
    EXPECT_EQ(r->seed, 11u);
    EXPECT_EQ(r->size, Bake::kRecipeSizeSmall);
    EXPECT_STREQ(r->displayName.AsCStr(), "Dry Interior");
    const std::vector<StringCRC> want = { Bake::kInteriorFarFromWater };
    EXPECT_EQ(Declared(*r), want);
}

TEST(HexWorldTestWorldsRecipes, EveryShippedRecipePassesValidateRecipe)
{
    for (unsigned i = 0; i < TestWorldRecipeCount(); ++i)
    {
        Dia::Core::Containers::String256 error;
        EXPECT_TRUE(Bake::ValidateRecipe(TestWorldRecipeAt(i), error)) << TestWorldRecipeName(i) << ": " << error.AsCStr();
    }
}

TEST(HexWorldTestWorldsRecipes, RecipeIdsHashToTheirPlainNames)
{
    for (unsigned i = 0; i < TestWorldRecipeCount(); ++i)
        EXPECT_EQ(TestWorldRecipeAt(i).id, StringCRC(TestWorldRecipeName(i)));
}

// The recipe must say the same thing as the committed recipe bundle it replaces (display name, preset, seed, size).
TEST(HexWorldTestWorldsRecipes, RecipesMatchTheShippedRecipeBundlesInTheSourceTree)
{
    for (unsigned i = 0; i < TestWorldRecipeCount(); ++i)
    {
        const std::string id = TestWorldRecipeName(i);
        const std::string path = Dia::Testing::RepoPath(("Cluiche/Assets/CoW/Global/Worlds/" + id + ".cowworld").c_str()).generic_string();
        Json::Value doc;
        Json::Reader reader;
        const std::string text = CoW::Testing::TestWorldRig::ReadFile(path);
        ASSERT_TRUE(reader.parse(text, doc)) << path;
        const Bake::Recipe& r = TestWorldRecipeAt(i);
        EXPECT_EQ(doc["displayName"].asString(), r.displayName.AsCStr()) << id;
        // Once baked the bundle is {terrain: {baked}}; before that it is the recipe itself.
        if (doc["terrain"].isMember("preset"))
        {
            EXPECT_EQ(doc["terrain"]["preset"].asString(), r.preset.AsCStr()) << id;
            EXPECT_EQ(doc["terrain"]["seed"].asUInt64(), r.seed) << id;
            EXPECT_EQ(doc["terrain"]["size"].asString(), "Small") << id;
        }
        else
        {
            EXPECT_EQ(doc["terrain"]["baked"].asString(), "WorldGen/Baked/" + id + ".wld.json") << id;
        }
    }
}
