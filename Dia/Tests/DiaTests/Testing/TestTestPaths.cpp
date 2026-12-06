#include <TestPaths.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

TEST(TestPaths, RepoRootContainsPipelineToml)
{
    EXPECT_TRUE(fs::exists(Dia::Testing::RepoRoot() / "pipeline.toml"));
}

TEST(TestPaths, RepoPathJoinsUnderTheRoot)
{
    EXPECT_EQ(Dia::Testing::RepoPath("Dia/DiaCore"), Dia::Testing::RepoRoot() / "Dia" / "DiaCore");
    EXPECT_TRUE(fs::exists(Dia::Testing::RepoPath("Dia/DiaCore")));
}

TEST(TestPaths, FindRepoRootFromWalksUpToPipelineToml)
{
    const fs::path deep = Dia::Testing::RepoPath("Dia/DiaCore/Containers");
    EXPECT_EQ(Dia::Testing::FindRepoRootFrom(deep), Dia::Testing::RepoRoot());
}

TEST(TestPaths, FindRepoRootFromReturnsEmptyWhenNoMarkerExists)
{
    const fs::path tmp = fs::temp_directory_path() / "dia_testpaths_no_marker";
    fs::create_directories(tmp);
    // temp may itself sit under a repo with a pipeline.toml only in pathological setups; skip then.
    if (fs::exists(tmp.parent_path() / "pipeline.toml"))
    {
        GTEST_SKIP() << "temp dir parent has a pipeline.toml";
    }
    EXPECT_TRUE(Dia::Testing::FindRepoRootFrom(tmp).empty());
    fs::remove_all(tmp);
}
