#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/AssetLocator.h>
#include <Modules/HexWorldAssetBundle/Testing/AssetLocatorFakes.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace CoW;

// Gap audit for deploy-and-aliases (row 14). AC coverage map:
//  AC1  TestAssetLocatorEdges.RealCowDiagameDeclaresWorldNotSource (+ plan row 1 `dia validate manifest`)
//  AC2  TestAssetLocatorResolve.SourceOnly_WithSource_FoundInSource / Both_WithSource_SourcePreferred
//  AC3  TestAssetLocatorResolve.*_NoSource_*SourceUntouched, TestAssetLocatorList.NoSource_NeverTouchesSourceRoot
//  AC4  TestAssetLocatorList.Union_SortedById_EachCarriesOwnOrigin / SourceShadowsDeployed
//  AC5  TestAssetLocatorContainment.RejectedPathsOpenNothing, TestAssetLocatorResolve.RejectedPath_NotFoundOpensNothing
//  AC6  TestAssetLocatorLoaderIntegration.PackCreatedInSourceAfterStartIsListedAndLoadable
//  AC7  TestAssetLocatorDeployedEquivalence.Fake_/RealDisk_SourceAndDeployedTreesResolveReadAndListIdentically
//  AC8  DiaCLI pytest (plan row 10), not a GoogleTest
//  AC9  TestWorldAssetCatalogueConsistency.* (five failing fixtures, passing fixture, real catalogue)
//  AC10 TestWorldAssetKinds.* + plan row 12 grep gate
//  AC11 TestCatalogueFormatIdTypes.*
//  AC12 TestAssetLocatorList.SizeDiffers_LogsOncePerDifferingPath

namespace {
    const std::string kSrc = "S";
    const std::string kWorld = "W";

    // Exists says yes, Read says no: an unreadable file, or one removed between Exists and Read.
    class UnreadableFs : public FakeAssetFileSystem
    {
    public:
        bool Read(const std::string& fullPath, std::string& text) override { ++readCalls; (void)text; (void)fullPath; return false; }
        int readCalls = 0;
    };

    std::string FindCowDiagame()
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::current_path(ec);
        while (!dir.empty())
        {
            const std::filesystem::path c = dir / "Cluiche/Assets/CoW/cow.diagame";
            if (std::filesystem::exists(c, ec)) return c.generic_string();
            if (dir.parent_path() == dir) break;
            dir = dir.parent_path();
        }
        return std::string();
    }
}

TEST(TestAssetLocatorEdges, RealCowDiagameDeclaresWorldNotSource)
{
    RealAssetFileSystem fs;
    const std::string path = FindCowDiagame();
    ASSERT_FALSE(path.empty());
    std::string text;
    ASSERT_TRUE(fs.Read(path, text));
    EXPECT_NE(text.find("\"world\": \"./global/world\""), std::string::npos);
    EXPECT_EQ(text.find("\"source\""), std::string::npos);
}

// ---- path forms --------------------------------------------------------------------------------------------------

TEST(TestAssetLocatorEdges, UncAndExtendedPrefixPathsRejected)
{
    FakeAssetFileSystem fs;
    AssetLocator loc(fs, kSrc, kWorld);
    const char* bad[] = { "\\\\server\\share\\a.json", "//server/share/a.json", "\\\\?\\C:\\a.json", "\\\\?\\UNC\\s\\a.json",
                          "\\\\.\\pipe\\a", "C:\\a.json", "C:a.json", "c:/a.json" };
    for (const char* p : bad)
    {
        EXPECT_FALSE(AssetLocator::IsContainedRelPath(p)) << p;
        std::string t;
        EXPECT_FALSE(loc.Read(p, t)) << p;
        EXPECT_FALSE(loc.Resolve(p).found) << p;
    }
    EXPECT_EQ(fs.OpenCount(), 0u);
}

TEST(TestAssetLocatorEdges, MixedSeparatorsNormaliseToOneForm)
{
    std::string n;
    ASSERT_TRUE(AssetLocator::NormaliseRelPath("a\\b/c\\d.json", n));
    EXPECT_EQ(n, "a/b/c/d.json");
    ASSERT_TRUE(AssetLocator::NormaliseRelPath("a//b\\\\c.json", n));
    EXPECT_EQ(n, "a/b/c.json");

    FakeAssetFileSystem fs;
    fs.AddFile("W/a/b/c.json", "x");
    AssetLocator loc(fs, "", kWorld);
    std::string t;
    EXPECT_TRUE(loc.Read("a\\b/c.json", t));
    EXPECT_EQ(t, "x");
}

TEST(TestAssetLocatorEdges, DotSegmentsDroppedAndDotDotRejectedAnywhere)
{
    std::string n;
    ASSERT_TRUE(AssetLocator::NormaliseRelPath("./a/./b/./c.json", n));
    EXPECT_EQ(n, "a/b/c.json");
    EXPECT_FALSE(AssetLocator::IsContainedRelPath("."));
    EXPECT_FALSE(AssetLocator::IsContainedRelPath("./"));
    EXPECT_FALSE(AssetLocator::IsContainedRelPath("./."));
    EXPECT_FALSE(AssetLocator::IsContainedRelPath(".."));
    EXPECT_FALSE(AssetLocator::IsContainedRelPath("a/b/.."));
    EXPECT_FALSE(AssetLocator::IsContainedRelPath("a/../b.json"));
    EXPECT_FALSE(AssetLocator::IsContainedRelPath("a\\..\\b.json"));
    EXPECT_TRUE(AssetLocator::IsContainedRelPath("a/..b.json"));   // a name containing dots is not a ".." segment
    EXPECT_TRUE(AssetLocator::IsContainedRelPath("a/b..json"));
    EXPECT_TRUE(AssetLocator::IsContainedRelPath(".hidden.json"));
}

TEST(TestAssetLocatorEdges, TrailingSeparatorRejected)
{
    EXPECT_FALSE(AssetLocator::IsContainedRelPath("a/b/"));
    EXPECT_FALSE(AssetLocator::IsContainedRelPath("a\\"));
    EXPECT_FALSE(AssetLocator::IsContainedRelPath("a/b/./"));
    FakeAssetFileSystem fs;
    AssetLocator loc(fs, kSrc, kWorld);
    EXPECT_FALSE(loc.Resolve("a/b/").found);
    EXPECT_EQ(fs.OpenCount(), 0u);
}

TEST(TestAssetLocatorEdges, NullAndEmptyRejected)
{
    FakeAssetFileSystem fs;
    AssetLocator loc(fs, kSrc, kWorld);
    std::string t;
    EXPECT_FALSE(loc.Resolve(nullptr).found);
    EXPECT_FALSE(loc.Read(nullptr, t));
    EXPECT_FALSE(loc.Read("", t));
    EXPECT_EQ(fs.OpenCount(), 0u);
}

TEST(TestAssetLocatorEdges, CaseDifferencesAreDistinctIdsInTheLocator)
{
    // The locator does no case folding; on Windows the real FS decides whether the casing matches.
    FakeAssetFileSystem fs;
    fs.AddFile("W/Weather/Packs/Foo.weather.json", "upper");
    fs.AddFile("W/Weather/Packs/foo.weather.json", "lower");
    AssetLocator loc(fs, "", kWorld);
    std::string t;
    ASSERT_TRUE(loc.Read("Weather/Packs/Foo.weather.json", t));
    EXPECT_EQ(t, "upper");
    ASSERT_TRUE(loc.Read("Weather/Packs/foo.weather.json", t));
    EXPECT_EQ(t, "lower");
    EXPECT_FALSE(loc.Resolve("Weather/Packs/FOO.weather.json").found);
    AssetList out;
    loc.List("Weather/Packs", ".weather.json", out);
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(out[0].id, "Foo");
    EXPECT_EQ(out[1].id, "foo");
    // A differently-cased folder is a different folder.
    loc.List("weather/packs", ".weather.json", out);
    EXPECT_TRUE(out.empty());
}

TEST(TestAssetLocatorEdges, FolderAndExtensionCaseOnRealDiskFollowTheFileSystem)
{
    namespace fsys = std::filesystem;
    const fsys::path root = fsys::temp_directory_path() / "cow_locator_edges_case";
    std::error_code ec;
    fsys::remove_all(root, ec);
    fsys::create_directories(root / "Packs", ec);
    { std::ofstream(root / "Packs" / "A.weather.json") << "{}"; }
    RealAssetFileSystem real;
    AssetLocator loc(real, "", root.generic_string());
    // Exactly-cased lookups always work; differently-cased ones agree with what the OS says for the same path.
    EXPECT_TRUE(loc.Resolve("Packs/A.weather.json").found);
    const bool osSaysYes = fsys::is_regular_file(root / "packs" / "a.weather.json", ec);
    EXPECT_EQ(loc.Resolve("packs/a.weather.json").found, osSaysYes);
    // The listed id keeps the on-disk casing.
    AssetList out;
    loc.List("Packs", ".weather.json", out);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].id, "A");
    fsys::remove_all(root, ec);
}

// ---- List --------------------------------------------------------------------------------------------------------

TEST(TestAssetLocatorEdges, ExtensionLongerThanTheIdListsNothing)
{
    FakeAssetFileSystem fs;
    fs.AddFile("W/F/a.json", "1");                   // shorter than ".weather.json"
    fs.AddFile("W/F/.weather.json", "1");            // exactly the extension: empty id
    fs.AddFile("W/F/x.weather.json", "1");           // the one real entry
    fs.AddFile("W/F/weather.json", "1");             // ends with the text but not the dot-led extension
    AssetLocator loc(fs, "", kWorld);
    AssetList out;
    loc.List("F", ".weather.json", out);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].id, "x");
}

TEST(TestAssetLocatorEdges, EmptyOrNullExtensionListsEveryFileByFullName)
{
    FakeAssetFileSystem fs;
    fs.AddFile("W/F/a.json", "1");
    fs.AddFile("W/F/b", "1");
    AssetLocator loc(fs, "", kWorld);
    AssetList out;
    loc.List("F", "", out);
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(out[0].id, "a.json");
    loc.List("F", nullptr, out);
    EXPECT_EQ(out.size(), 2u);
}

TEST(TestAssetLocatorEdges, NullFolderListsNothingAndDoesNotThrow)
{
    FakeAssetFileSystem fs;
    AssetLocator loc(fs, kSrc, kWorld);
    AssetList out;
    out.push_back(AssetListEntry{});
    EXPECT_NO_THROW(loc.List(nullptr, ".json", out));
    EXPECT_TRUE(out.empty());
    EXPECT_EQ(fs.OpenCount(), 0u);
}

// Decision: an empty or "." folder (and "./", ".\\") names the Global root itself: <source>/Global and <world>.
TEST(TestAssetLocatorEdges, EmptyFolderListsTheGlobalRoot)
{
    FakeAssetFileSystem fs;
    fs.AddFile("S/Global/top.json", "src");
    fs.AddFile("W/top2.json", "dep");
    fs.AddFile("W/sub/nested.json", "dep");           // not directly in the root
    AssetLocator loc(fs, kSrc, kWorld);
    AssetList out;
    EXPECT_NO_THROW(loc.List("", ".json", out));
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(out[0].id, "top");
    EXPECT_EQ(out[0].origin, AssetOrigin::Source);
    EXPECT_EQ(out[0].path, "S/Global/top.json");
    EXPECT_EQ(out[1].id, "top2");
    EXPECT_EQ(out[1].path, "W/top2.json");
}

TEST(TestAssetLocatorEdges, DotFolderListsTheGlobalRootLikeEmpty)
{
    FakeAssetFileSystem fs;
    fs.AddFile("S/Global/top.json", "src");
    fs.AddFile("W/top2.json", "dep");
    AssetLocator loc(fs, kSrc, kWorld);
    for (const char* folder : { ".", "./", ".\\", "./." })
    {
        AssetList out;
        EXPECT_NO_THROW(loc.List(folder, ".json", out)) << folder;
        ASSERT_EQ(out.size(), 2u) << folder;
        EXPECT_EQ(out[0].id, "top") << folder;
        EXPECT_EQ(out[1].id, "top2") << folder;
    }
}

TEST(TestAssetLocatorEdges, EmptyFolderOnRealDiskDoesNotThrow)
{
    RealAssetFileSystem real;
    AssetLocator loc(real, "", (std::filesystem::temp_directory_path() / "cow_locator_edges_no_such_dir").generic_string());
    AssetList out;
    EXPECT_NO_THROW(loc.List("", ".json", out));
    EXPECT_NO_THROW(loc.List(".", ".json", out));
    EXPECT_TRUE(out.empty());
}

TEST(TestAssetLocatorEdges, FolderEscapesRejected)
{
    FakeAssetFileSystem fs;
    AssetLocator loc(fs, kSrc, kWorld);
    AssetList out;
    for (const char* f : { "..", "a/../..", "/abs", "C:/x", "\\\\srv\\share", "\\\\?\\C:\\x" })
    {
        loc.List(f, ".json", out);
        EXPECT_TRUE(out.empty()) << f;
    }
    EXPECT_EQ(fs.OpenCount(), 0u);
}

TEST(TestAssetLocatorEdges, FolderWithTrailingSeparatorListsTheFolder)
{
    FakeAssetFileSystem fs;
    fs.AddFile("W/F/a.json", "1");
    AssetLocator loc(fs, "", kWorld);
    AssetList out;
    loc.List("F/", ".json", out);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].path, "W/F/a.json");
}

// ---- file failures -----------------------------------------------------------------------------------------------

TEST(TestAssetLocatorEdges, UnreadableFileReadsFalseAndCountsAMiss)
{
    UnreadableFs fs;
    fs.AddFile("W/a.json", "x");
    AssetLocator loc(fs, "", kWorld);
    AssetLocatorCounters c;
    loc.SetCounters(&c);
    EXPECT_TRUE(loc.Resolve("a.json").found);       // Exists is true ...
    std::string t = "untouched";
    EXPECT_FALSE(loc.Read("a.json", t));            // ... the open fails
    EXPECT_EQ(t, "untouched");
    EXPECT_EQ(fs.readCalls, 1);
    EXPECT_EQ(c.misses, 1u);
    EXPECT_EQ(c.readsSource + c.readsDeployed, 0u);
}

TEST(TestAssetLocatorEdges, SourceCopyUnreadableDoesNotFallBackToWorld)
{
    // Resolve picks the source copy; if its open fails the read fails rather than silently switching trees.
    UnreadableFs fs;
    fs.AddFile("S/Global/a.json", "src");
    fs.AddFile("W/a.json", "dep");
    AssetLocator loc(fs, kSrc, kWorld);
    std::string t;
    EXPECT_FALSE(loc.Read("a.json", t));
    EXPECT_EQ(fs.readCalls, 1);
}

TEST(TestAssetLocatorEdges, RealReadOfMissingFileIsFalse)
{
    RealAssetFileSystem real;
    std::string t;
    EXPECT_FALSE(real.Read((std::filesystem::temp_directory_path() / "cow_locator_edges_missing.json").generic_string(), t));
    EXPECT_FALSE(real.Exists("cow_locator_edges_missing_dir/also_missing.json"));
    std::uint64_t bytes = 0;
    EXPECT_FALSE(real.Size("cow_locator_edges_missing_dir/also_missing.json", bytes));
    EXPECT_TRUE(real.List("cow_locator_edges_missing_dir").empty());
}

// ---- roots -------------------------------------------------------------------------------------------------------

TEST(TestAssetLocatorEdges, BothRootsEqualStillResolvesAndLists)
{
    FakeAssetFileSystem fs;
    fs.AddFile("R/Global/a.json", "src");            // source tree view: R/Global/<rel>
    fs.AddFile("R/b.json", "dep");                   // world tree view: R/<rel>
    fs.AddFile("R/Global/b.json", "srcb");
    AssetLocator loc(fs, "R", "R");
    std::string t;
    ASSERT_TRUE(loc.Read("a.json", t));
    EXPECT_EQ(t, "src");
    ASSERT_TRUE(loc.Read("b.json", t));
    EXPECT_EQ(t, "srcb");                            // source still preferred
    AssetList out;
    loc.List("", ".json", out);
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(out[0].origin, AssetOrigin::Source);
    EXPECT_EQ(out[1].origin, AssetOrigin::Source);
}

TEST(TestAssetLocatorEdges, SourceRootThatDoesNotExistOnDiskFallsThroughToWorld)
{
    // Real FS: a source root that is not a directory simply finds nothing; the world tree still serves.
    namespace fsys = std::filesystem;
    const fsys::path root = fsys::temp_directory_path() / "cow_locator_edges_world";
    std::error_code ec;
    fsys::remove_all(root, ec);
    fsys::create_directories(root / "F", ec);
    { std::ofstream(root / "F" / "a.json") << "dep"; }
    RealAssetFileSystem real;
    AssetLocator loc(real, (fsys::temp_directory_path() / "cow_locator_edges_no_source").generic_string(), root.generic_string());
    const ResolvedPath r = loc.Resolve("F/a.json");
    ASSERT_TRUE(r.found);
    EXPECT_EQ(r.origin, AssetOrigin::Deployed);
    AssetList out;
    loc.List("F", ".json", out);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].origin, AssetOrigin::Deployed);
    fsys::remove_all(root, ec);
}

// ---- very long ids -----------------------------------------------------------------------------------------------

TEST(TestAssetLocatorEdges, VeryLongIdsResolveReadAndListOnTheFake)
{
    const std::string id(5000, 'x');
    const std::string name = id + ".weather.json";
    FakeAssetFileSystem fs;
    fs.AddFile("W/F/" + name, "long");
    AssetLocator loc(fs, "", kWorld);
    std::string t;
    ASSERT_TRUE(loc.Read(("F/" + name).c_str(), t));
    EXPECT_EQ(t, "long");
    AssetList out;
    loc.List("F", ".weather.json", out);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].id, id);
}

TEST(TestAssetLocatorEdges, VeryLongPathsOnRealDiskFailCleanlyWithoutThrowing)
{
    RealAssetFileSystem real;
    AssetLocator loc(real, "", (std::filesystem::temp_directory_path() / "cow_locator_edges_long").generic_string());
    const std::string longRel = std::string(300, 'd') + "/" + std::string(300, 'e') + "/" + std::string(5000, 'f') + ".json";
    std::string t;
    EXPECT_NO_THROW({ EXPECT_FALSE(loc.Resolve(longRel.c_str()).found); });
    EXPECT_NO_THROW({ EXPECT_FALSE(loc.Read(longRel.c_str(), t)); });
    AssetList out;
    EXPECT_NO_THROW(loc.List(longRel.c_str(), ".json", out));
    EXPECT_TRUE(out.empty());
}
