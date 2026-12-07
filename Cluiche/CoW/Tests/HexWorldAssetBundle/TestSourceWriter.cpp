#include "pch.h"
#include <gtest/gtest.h>

#include <Modules/HexWorldAssetBundle/SourceWriter.h>
#include <Modules/HexWorldAssetBundle/Testing/TempSourceBuilder.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace fs = std::filesystem;
using namespace CoW;

namespace
{
std::string ReadAll(const std::string& p)
{
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void WriteAll(const std::string& p, const std::string& text)
{
    fs::create_directories(fs::path(p).parent_path());
    std::ofstream f(p, std::ios::binary);
    f << text;
}

bool FailAfterFirstChunk(size_t bytesWritten) { return bytesWritten >= 1; }

bool AnyTmpUnder(const std::string& root)
{
    for (const auto& e : fs::recursive_directory_iterator(root))
        if (e.path().extension() == ".tmp") return true;
    return false;
}

size_t FileCount(const std::string& root)
{
    size_t n = 0;
    for (const auto& e : fs::recursive_directory_iterator(root)) if (e.is_regular_file()) ++n;
    return n;
}
}

TEST(TestSourceWriter, MissingSourceFailsWithExactMessageAndWritesNothing)
{
    CoW::Testing::TempSourceBuilder tmp("sw_missing");
    SourceWriter w("");
    EXPECT_FALSE(w.HasSource());
    const size_t before = FileCount(tmp.SourceRoot());
    const SaveResult r = w.Write("weather", "coast", "{}\n", false, CatalogueOwnership::NoRecord);
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.error, "saving needs a dev launch (`dia launch`): the `source` alias is missing");
    EXPECT_EQ(FileCount(tmp.SourceRoot()), before);
}

TEST(TestSourceWriter, InvalidIdAndUnknownKindWriteNothing)
{
    CoW::Testing::TempSourceBuilder tmp("sw_invalid");
    SourceWriter w(tmp.SourceRoot());
    const size_t before = FileCount(tmp.SourceRoot());
    EXPECT_FALSE(w.Write("weather", "../evil", "x", true, CatalogueOwnership::NoRecord).ok);
    EXPECT_FALSE(w.Write("weather", "Bad", "x", true, CatalogueOwnership::NoRecord).ok);
    EXPECT_FALSE(w.Write("nonsense", "ok", "x", true, CatalogueOwnership::NoRecord).ok);
    EXPECT_EQ(FileCount(tmp.SourceRoot()), before);
}

TEST(TestSourceWriter, CreatesFoldersAndFile)
{
    CoW::Testing::TempSourceBuilder tmp("sw_create");
    SourceWriter w(tmp.SourceRoot());
    const SaveResult r = w.Write("weather", "coast", "{\n  \"a\": 1\n}\n", false, CatalogueOwnership::NoRecord);
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_TRUE(r.createdNew);
    EXPECT_FALSE(r.overwritten);
    EXPECT_TRUE(fs::exists(r.path));
    EXPECT_EQ(ReadAll(r.path), "{\n  \"a\": 1\n}\n");
    EXPECT_NE(r.path.find("coast"), std::string::npos);
    EXPECT_FALSE(AnyTmpUnder(tmp.SourceRoot()));
}

TEST(TestSourceWriter, ExistingFileRefusedWithoutOverwriteThenReplacedWithIt)
{
    CoW::Testing::TempSourceBuilder tmp("sw_exists");
    SourceWriter w(tmp.SourceRoot());
    const SaveResult first = w.Write("ecology", "dry", "old\n", false, CatalogueOwnership::NoRecord);
    ASSERT_TRUE(first.ok) << first.error;

    const SaveResult refused = w.Write("ecology", "dry", "new\n", false, CatalogueOwnership::GameOwned);
    EXPECT_FALSE(refused.ok);
    EXPECT_FALSE(refused.error.empty());
    EXPECT_EQ(ReadAll(first.path), "old\n");

    const SaveResult replaced = w.Write("ecology", "dry", "new\n", true, CatalogueOwnership::GameOwned);
    ASSERT_TRUE(replaced.ok) << replaced.error;
    EXPECT_FALSE(replaced.createdNew);
    EXPECT_TRUE(replaced.overwritten);
    EXPECT_EQ(ReadAll(first.path), "new\n");
    EXPECT_FALSE(AnyTmpUnder(tmp.SourceRoot()));
}

TEST(TestSourceWriter, HandAuthoredRecordRefusedEvenWithOverwrite)
{
    CoW::Testing::TempSourceBuilder tmp("sw_hand");
    SourceWriter w(tmp.SourceRoot());
    const SaveResult seed = w.Write("hydro", "river", "orig\n", false, CatalogueOwnership::NoRecord);
    ASSERT_TRUE(seed.ok) << seed.error;

    const SaveResult r = w.Write("hydro", "river", "new\n", true, CatalogueOwnership::HandAuthored);
    EXPECT_FALSE(r.ok);
    EXPECT_FALSE(r.error.empty());
    EXPECT_EQ(ReadAll(seed.path), "orig\n");

    // Also refused when no file exists yet: nothing gets created.
    const size_t before = FileCount(tmp.SourceRoot());
    EXPECT_FALSE(w.Write("hydro", "other", "x\n", true, CatalogueOwnership::HandAuthored).ok);
    EXPECT_EQ(FileCount(tmp.SourceRoot()), before);
}

TEST(TestSourceWriter, InjectedFailureMidWriteKeepsOldFileAndLeavesNoTmp)
{
    CoW::Testing::TempSourceBuilder tmp("sw_inject");
    SourceWriter good(tmp.SourceRoot());
    const SaveResult seed = good.Write("weather", "storm", "old\n", false, CatalogueOwnership::NoRecord);
    ASSERT_TRUE(seed.ok) << seed.error;

    Draoi::HexWorld::SimRunner::AtomicWriteHooks hooks;
    hooks.failAfterBytes = &FailAfterFirstChunk;
    SourceWriter bad(tmp.SourceRoot(), &hooks);

    const std::string big(10000, 'x');
    const SaveResult r = bad.Write("weather", "storm", big, true, CatalogueOwnership::GameOwned);
    EXPECT_FALSE(r.ok);
    EXPECT_FALSE(r.error.empty());
    EXPECT_EQ(ReadAll(seed.path), "old\n");
    EXPECT_FALSE(AnyTmpUnder(tmp.SourceRoot()));

    // New file: failure leaves none.
    const SaveResult r2 = bad.Write("weather", "fresh", big, false, CatalogueOwnership::NoRecord);
    EXPECT_FALSE(r2.ok);
    EXPECT_FALSE(fs::exists(r2.path.empty() ? std::string("nonexistent") : r2.path));
    EXPECT_FALSE(AnyTmpUnder(tmp.SourceRoot()));
}
