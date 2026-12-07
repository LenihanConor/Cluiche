#include "pch.h"
#include <gtest/gtest.h>

#include <Modules/HexWorldAssetBundle/Testing/TempSourceBuilder.h>

#include <filesystem>

namespace fs = std::filesystem;

TEST(SaveAsScaffold, TempSourceBuilderCreatesGlobalAndCatalogue)
{
    // Test that the TempSourceBuilder helper compiles and runs correctly
    CoW::Testing::TempSourceBuilder builder("scaffold_test");

    // Assert that the Global folder exists
    const std::string globalPath = builder.Path("Global");
    EXPECT_TRUE(fs::exists(globalPath)) << "Global folder not created at " << globalPath;

    // Assert that the catalogue copy exists
    const std::string cataloguePath = builder.Path("Global/assets.catalogue.json");
    EXPECT_TRUE(fs::exists(cataloguePath)) << "Catalogue not copied to " << cataloguePath;

    // Assert that the catalogue file has content
    EXPECT_GT(fs::file_size(cataloguePath), 0) << "Catalogue file is empty";
}
