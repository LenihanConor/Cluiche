#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/AssetLocator.h>
#include <Modules/HexWorldAssetBundle/Testing/AssetLocatorFakes.h>

#include <string>

using namespace CoW;

namespace {
    const char* kRel = "Weather/Packs/a.weather.json";
    const std::string kSrcRoot = "Assets/CoW";
    const std::string kWorldRoot = "global/world";
    const std::string kSrcFile = "Assets/CoW/Global/Weather/Packs/a.weather.json";
    const std::string kWorldFile = "global/world/Weather/Packs/a.weather.json";

    struct Trees
    {
        FakeAssetFileSystem fs;
        Trees(bool inSource, bool inWorld)
        {
            if (inSource) fs.AddFile(kSrcFile, "source text");
            if (inWorld) fs.AddFile(kWorldFile, "world text");
        }
    };
}

TEST(TestAssetLocatorResolve, NeitherTree_WithSource_NotFound)
{
    Trees t(false, false);
    AssetLocator loc(t.fs, kSrcRoot, kWorldRoot);
    EXPECT_FALSE(loc.Resolve(kRel).found);
    EXPECT_FALSE(loc.Exists(kRel));
    std::string text;
    EXPECT_FALSE(loc.Read(kRel, text));
}

TEST(TestAssetLocatorResolve, NeitherTree_NoSource_NotFound)
{
    Trees t(false, false);
    AssetLocator loc(t.fs, "", kWorldRoot);
    EXPECT_FALSE(loc.Resolve(kRel).found);
    EXPECT_FALSE(loc.Exists(kRel));
    EXPECT_EQ(t.fs.OpensUnder(kSrcRoot), 0u);
}

TEST(TestAssetLocatorResolve, SourceOnly_WithSource_FoundInSource)
{
    Trees t(true, false);
    AssetLocator loc(t.fs, kSrcRoot, kWorldRoot);
    const ResolvedPath r = loc.Resolve(kRel);
    EXPECT_TRUE(r.found);
    EXPECT_EQ(r.origin, AssetOrigin::Source);
    EXPECT_EQ(r.path, kSrcFile);
    std::string text;
    EXPECT_TRUE(loc.Read(kRel, text));
    EXPECT_EQ(text, "source text");
}

TEST(TestAssetLocatorResolve, SourceOnly_NoSource_NotFoundAndSourceUntouched)
{
    Trees t(true, false);
    AssetLocator loc(t.fs, "", kWorldRoot);
    EXPECT_FALSE(loc.Resolve(kRel).found);
    EXPECT_FALSE(loc.Exists(kRel));
    std::string text;
    EXPECT_FALSE(loc.Read(kRel, text));
    EXPECT_EQ(t.fs.OpensUnder(kSrcRoot), 0u);
}

TEST(TestAssetLocatorResolve, WorldOnly_WithSource_FallsBackToWorld)
{
    Trees t(false, true);
    AssetLocator loc(t.fs, kSrcRoot, kWorldRoot);
    const ResolvedPath r = loc.Resolve(kRel);
    EXPECT_TRUE(r.found);
    EXPECT_EQ(r.origin, AssetOrigin::Deployed);
    EXPECT_EQ(r.path, kWorldFile);
    std::string text;
    EXPECT_TRUE(loc.Read(kRel, text));
    EXPECT_EQ(text, "world text");
}

TEST(TestAssetLocatorResolve, WorldOnly_NoSource_FoundAndSourceUntouched)
{
    Trees t(false, true);
    AssetLocator loc(t.fs, "", kWorldRoot);
    const ResolvedPath r = loc.Resolve(kRel);
    EXPECT_TRUE(r.found);
    EXPECT_EQ(r.origin, AssetOrigin::Deployed);
    EXPECT_TRUE(loc.Exists(kRel));
    std::string text;
    EXPECT_TRUE(loc.Read(kRel, text));
    EXPECT_EQ(text, "world text");
    EXPECT_EQ(t.fs.OpensUnder(kSrcRoot), 0u);
}

TEST(TestAssetLocatorResolve, Both_WithSource_SourcePreferred)
{
    Trees t(true, true);
    AssetLocator loc(t.fs, kSrcRoot, kWorldRoot);
    const ResolvedPath r = loc.Resolve(kRel);
    EXPECT_TRUE(r.found);
    EXPECT_EQ(r.origin, AssetOrigin::Source);
    EXPECT_EQ(r.path, kSrcFile);
    std::string text;
    EXPECT_TRUE(loc.Read(kRel, text));
    EXPECT_EQ(text, "source text");
}

TEST(TestAssetLocatorResolve, Both_NoSource_WorldUsedAndSourceUntouched)
{
    Trees t(true, true);
    AssetLocator loc(t.fs, "", kWorldRoot);
    const ResolvedPath r = loc.Resolve(kRel);
    EXPECT_TRUE(r.found);
    EXPECT_EQ(r.origin, AssetOrigin::Deployed);
    std::string text;
    EXPECT_TRUE(loc.Read(kRel, text));
    EXPECT_EQ(text, "world text");
    EXPECT_EQ(t.fs.OpensUnder(kSrcRoot), 0u);
}

TEST(TestAssetLocatorResolve, RejectedPath_NotFoundOpensNothing)
{
    Trees t(true, true);
    AssetLocator loc(t.fs, kSrcRoot, kWorldRoot);
    EXPECT_FALSE(loc.Resolve("../x.json").found);
    std::string text;
    EXPECT_FALSE(loc.Read("../x.json", text));
    EXPECT_EQ(t.fs.OpenCount(), 0u);
}
