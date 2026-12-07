#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/AssetLocator.h>
#include <Modules/HexWorldAssetBundle/Testing/AssetLocatorFakes.h>

#include <string>

using namespace CoW;

namespace {
    struct Fixture
    {
        FakeAssetFileSystem fs;
        AssetLocator locator{ fs, "Assets/CoW", "global/world" };
    };
}

TEST(TestAssetLocatorContainment, RejectedPathsOpenNothing)
{
    const char* bad[] = {
        "", "../x.json", "a/../../x.json", "a/..", "..", "..\\x.json", "a\\..\\..\\x.json",
        "C:/x.json", "c:\\x.json", "C:", "/x.json", "\\x.json", "\\\\server\\share\\x.json",
        "\\\\?\\C:\\x.json", "//server/share/x.json",
    };
    for (const char* p : bad)
    {
        Fixture f;
        EXPECT_FALSE(AssetLocator::IsContainedRelPath(p)) << p;
        EXPECT_FALSE(f.locator.Exists(p)) << p;
        EXPECT_EQ(f.fs.OpenCount(), 0u) << p;
    }
}

TEST(TestAssetLocatorContainment, LegalNestedPathAccepted)
{
    EXPECT_TRUE(AssetLocator::IsContainedRelPath("Ecology/Packs/lush.ecology.json"));
    EXPECT_TRUE(AssetLocator::IsContainedRelPath("Ecology\\Packs\\lush.ecology.json"));
    EXPECT_TRUE(AssetLocator::IsContainedRelPath("a..b/c.json"));
}

TEST(TestAssetLocatorContainment, NormalisesSeparatorsAndDotSegments)
{
    std::string out;
    ASSERT_TRUE(AssetLocator::NormaliseRelPath("Ecology\\Packs\\lush.ecology.json", out));
    EXPECT_EQ(out, "Ecology/Packs/lush.ecology.json");
    ASSERT_TRUE(AssetLocator::NormaliseRelPath("./a/./b.json", out));
    EXPECT_EQ(out, "a/b.json");
    EXPECT_FALSE(AssetLocator::NormaliseRelPath("a/b/", out));
    EXPECT_FALSE(AssetLocator::NormaliseRelPath(".", out));
}

TEST(TestAssetLocatorContainment, ConstructionKeepsRoots)
{
    FakeAssetFileSystem fs;
    AssetLocator withSource(fs, "Assets/CoW", "global/world");
    EXPECT_TRUE(withSource.HasSource());
    EXPECT_EQ(withSource.WorldRoot(), "global/world");
    AssetLocator noSource(fs, "", "global/world");
    EXPECT_FALSE(noSource.HasSource());
    EXPECT_EQ(fs.OpenCount(), 0u);
}
