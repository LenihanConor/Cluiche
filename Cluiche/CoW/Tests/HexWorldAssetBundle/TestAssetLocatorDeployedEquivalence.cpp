#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/AssetLocator.h>
#include <Modules/HexWorldAssetBundle/Testing/AssetLocatorFakes.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace CoW;

namespace {
    struct FixtureFile { const char* rel; const char* text; };
    struct FixtureFolder { const char* folder; const char* ext; };

    // One fixture list, relative to Global/ (source) == relative to global/world/ (deployed).
    const std::vector<FixtureFile> kFixture = {
        { "WorldGen/Baked/x.wld.json",         "{\"x\":1}" },
        { "WorldGen/Baked/y.wld.json",         "{\"y\":22}" },
        { "Ecology/Packs/lush.ecology.json",   "{\"lush\":true}" },
        { "Ecology/Packs/arid.ecology.json",   "{\"arid\":true}" },
        { "Worlds/a.cowworld",                 "world-a" },
        { "Worlds/b.cowworld",                 "world-b-longer" },
    };
    const std::vector<FixtureFolder> kFolders = {
        { "WorldGen/Baked", ".wld.json" },
        { "Ecology/Packs",  ".ecology.json" },
        { "Worlds",         ".cowworld" },
    };

    const std::string kSrcRoot = "Assets/CoW";
    const std::string kWorldRoot = "global/world";

    void BuildSourceTree(FakeAssetFileSystem& fs)
    {
        for (const auto& f : kFixture) fs.AddFile(kSrcRoot + "/Global/" + f.rel, f.text);
    }
    void BuildDeployedTree(FakeAssetFileSystem& fs)
    {
        for (const auto& f : kFixture) fs.AddFile(kWorldRoot + "/" + f.rel, f.text);
    }

    // Asserts resolve/read/list equivalence between a source-style and a deployed-style locator.
    void ExpectEquivalent(const AssetLocator& src, const AssetLocator& dep)
    {
        for (const auto& f : kFixture)
        {
            const ResolvedPath rs = src.Resolve(f.rel);
            const ResolvedPath rd = dep.Resolve(f.rel);
            ASSERT_TRUE(rs.found) << f.rel;
            ASSERT_TRUE(rd.found) << f.rel;
            EXPECT_EQ(rs.origin, AssetOrigin::Source) << f.rel;
            EXPECT_EQ(rd.origin, AssetOrigin::Deployed) << f.rel;

            std::string ts, td;
            ASSERT_TRUE(src.Read(f.rel, ts)) << f.rel;
            ASSERT_TRUE(dep.Read(f.rel, td)) << f.rel;
            EXPECT_EQ(ts, td) << f.rel;
            EXPECT_EQ(ts, f.text) << f.rel;
        }
        for (const auto& fo : kFolders)
        {
            AssetList ls, ld;
            src.List(fo.folder, fo.ext, ls);
            dep.List(fo.folder, fo.ext, ld);
            ASSERT_FALSE(ls.empty()) << fo.folder;
            ASSERT_EQ(ls.size(), ld.size()) << fo.folder;
            for (size_t i = 0; i < ls.size(); ++i)
            {
                EXPECT_EQ(ls[i].id, ld[i].id) << fo.folder;
                EXPECT_EQ(ls[i].origin, AssetOrigin::Source);
                EXPECT_EQ(ld[i].origin, AssetOrigin::Deployed);
            }
        }
    }

    std::filesystem::path MakeTempRoot()
    {
        static std::atomic<int> sCounter{0};
        const auto base = std::filesystem::temp_directory_path() /
            ("AssetLocatorEquiv_" + std::to_string(sCounter++) + "_" +
             std::to_string(std::filesystem::file_time_type::clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(base);
        return base;
    }

    void WriteReal(const std::filesystem::path& root, const std::string& rel, const std::string& text)
    {
        const auto p = root / rel;
        std::filesystem::create_directories(p.parent_path());
        std::ofstream o(p, std::ios::binary);
        o << text;
    }
}

TEST(TestAssetLocatorDeployedEquivalence, Fake_SourceAndDeployedTreesResolveReadAndListIdentically)
{
    FakeAssetFileSystem fsSrc, fsDep;
    BuildSourceTree(fsSrc);
    BuildDeployedTree(fsDep);
    AssetLocator src(fsSrc, kSrcRoot, kWorldRoot);   // dev launch, only the source tree populated
    AssetLocator dep(fsDep, "", kWorldRoot);         // deployed launch, no source
    ExpectEquivalent(src, dep);
}

TEST(TestAssetLocatorDeployedEquivalence, Fake_DeployedLocatorNeverTouchesSourceRoot)
{
    FakeAssetFileSystem fsDep;
    BuildDeployedTree(fsDep);
    AssetLocator dep(fsDep, "", kWorldRoot);
    for (const auto& f : kFixture) { std::string t; EXPECT_TRUE(dep.Read(f.rel, t)); }
    AssetList l;
    for (const auto& fo : kFolders) dep.List(fo.folder, fo.ext, l);
    EXPECT_EQ(fsDep.OpensUnder("Assets/"), 0u);
}

TEST(TestAssetLocatorDeployedEquivalence, Fake_SubfolderListingDoesNotLeakAcrossFolders)
{
    FakeAssetFileSystem fsSrc, fsDep;
    BuildSourceTree(fsSrc);
    BuildDeployedTree(fsDep);
    AssetLocator src(fsSrc, kSrcRoot, kWorldRoot);
    AssetLocator dep(fsDep, "", kWorldRoot);
    AssetList ls, ld;
    src.List("Ecology/Packs", ".ecology.json", ls);
    dep.List("Ecology/Packs", ".ecology.json", ld);
    ASSERT_EQ(ls.size(), 2u);
    ASSERT_EQ(ld.size(), 2u);
    EXPECT_EQ(ls[0].id, "arid");
    EXPECT_EQ(ls[1].id, "lush");
    EXPECT_EQ(ld[0].id, "arid");
    EXPECT_EQ(ld[1].id, "lush");
}

TEST(TestAssetLocatorDeployedEquivalence, RealDisk_SourceAndDeployedTreesResolveReadAndListIdentically)
{
    const auto root = MakeTempRoot();
    const std::string srcRoot = (root / "Assets" / "CoW").generic_string();
    const std::string worldRoot = (root / "global" / "world").generic_string();
    for (const auto& f : kFixture)
    {
        WriteReal(root, std::string("Assets/CoW/Global/") + f.rel, f.text);
        WriteReal(root, std::string("global/world/") + f.rel, f.text);
    }

    RealAssetFileSystem fs;
    // Both trees exist on disk; source-style locator reads Global/, deployed-style has no source at all.
    AssetLocator src(fs, srcRoot, std::string("__no_such_world_root__"));
    AssetLocator dep(fs, "", worldRoot);
    ExpectEquivalent(src, dep);

    std::error_code ec;
    std::filesystem::remove_all(root, ec);
}
