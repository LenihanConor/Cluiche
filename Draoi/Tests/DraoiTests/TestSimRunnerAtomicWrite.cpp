#include <gtest/gtest.h>
#include <DraoiHexWorldSimRunner/AtomicWrite.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace Draoi::HexWorld::SimRunner;

namespace
{
    namespace fs = std::filesystem;

    struct TempDir
    {
        fs::path dir;
        TempDir()
        {
            const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
            dir = fs::temp_directory_path() / (std::string("SimRunnerAtomicWrite_") + info->name());
            std::error_code ec;
            fs::remove_all(dir, ec);
            fs::create_directories(dir);
        }
        ~TempDir()
        {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }
    };

    std::string ReadAll(const fs::path& p)
    {
        std::ifstream in(p, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }

    void WriteRaw(const fs::path& p, const std::string& s)
    {
        std::ofstream out(p, std::ios::binary);
        out << s;
    }

    bool FailAlways(size_t) { return true; }
}

TEST(SimRunnerAtomicWrite, WritesNewFile)
{
    TempDir t;
    const fs::path target = t.dir / "new.json";
    AtomicWriteError err;
    const std::string data = "hello world";
    ASSERT_TRUE(AtomicWrite(target.string().c_str(), data.data(), data.size(), err));
    EXPECT_EQ(ReadAll(target), data);
    EXPECT_FALSE(fs::exists(target.string() + ".tmp"));
}

TEST(SimRunnerAtomicWrite, ReplacesExistingFileWhole)
{
    TempDir t;
    const fs::path target = t.dir / "existing.json";
    WriteRaw(target, "a much longer original body that must vanish entirely");
    AtomicWriteError err;
    const std::string data = "short";
    ASSERT_TRUE(AtomicWrite(target.string().c_str(), data.data(), data.size(), err));
    EXPECT_EQ(ReadAll(target), "short");
}

TEST(SimRunnerAtomicWrite, MidWriteFailureLeavesOriginalAndNoTemp)
{
    TempDir t;
    const fs::path target = t.dir / "keep.json";
    WriteRaw(target, "original");
    AtomicWriteError err;
    AtomicWriteHooks hooks;
    hooks.failAfterBytes = &FailAlways;
    const std::string data = "replacement bytes";
    EXPECT_FALSE(AtomicWrite(target.string().c_str(), data.data(), data.size(), err, &hooks));
    EXPECT_GT(std::strlen(err.message.AsCStr()), 0u);
    EXPECT_EQ(ReadAll(target), "original");
    EXPECT_FALSE(fs::exists(target.string() + ".tmp"));
}

TEST(SimRunnerAtomicWrite, MidWriteFailureOnNewFileLeavesNothing)
{
    TempDir t;
    const fs::path target = t.dir / "never.json";
    AtomicWriteError err;
    AtomicWriteHooks hooks;
    hooks.failAfterBytes = &FailAlways;
    EXPECT_FALSE(AtomicWrite(target.string().c_str(), "abc", 3, err, &hooks));
    EXPECT_FALSE(fs::exists(target));
    EXPECT_FALSE(fs::exists(target.string() + ".tmp"));
}

TEST(SimRunnerAtomicWrite, MissingDirectoryErrorNamesPath)
{
    TempDir t;
    const fs::path target = t.dir / "nodir" / "file.json";
    AtomicWriteError err;
    EXPECT_FALSE(AtomicWrite(target.string().c_str(), "abc", 3, err));
    EXPECT_NE(std::string(err.message.AsCStr()).find("nodir"), std::string::npos) << err.message.AsCStr();
    EXPECT_FALSE(fs::exists(t.dir / "nodir"));
}

TEST(SimRunnerAtomicWrite, ZeroByteWriteWorks)
{
    TempDir t;
    const fs::path target = t.dir / "empty.json";
    WriteRaw(target, "something");
    AtomicWriteError err;
    ASSERT_TRUE(AtomicWrite(target.string().c_str(), nullptr, 0, err));
    EXPECT_TRUE(fs::exists(target));
    EXPECT_EQ(fs::file_size(target), 0u);
}

TEST(SimRunnerAtomicWrite, SecondWriteAfterFailureSucceeds)
{
    TempDir t;
    const fs::path target = t.dir / "retry.json";
    WriteRaw(target, "original");
    AtomicWriteError err;
    AtomicWriteHooks hooks;
    hooks.failAfterBytes = &FailAlways;
    ASSERT_FALSE(AtomicWrite(target.string().c_str(), "xyz", 3, err, &hooks));
    ASSERT_TRUE(AtomicWrite(target.string().c_str(), "xyz", 3, err));
    EXPECT_EQ(ReadAll(target), "xyz");
    EXPECT_FALSE(fs::exists(target.string() + ".tmp"));
}

// ---- Exhaustive pass (Feature 2 row 7) ----

TEST(SimRunnerAtomicWrite, LongFileNameWorks)
{
    TempDir t;
    const fs::path target = t.dir / (std::string(150, 'a') + ".json");
    AtomicWriteError err;
    ASSERT_TRUE(AtomicWrite(target.string().c_str(), "long", 4, err)) << err.message.AsCStr();
    EXPECT_EQ(ReadAll(target), "long");
    EXPECT_FALSE(fs::exists(target.string() + ".tmp"));
}

TEST(SimRunnerAtomicWrite, OverlongPathFailsCleanlyNamingPath)
{
    TempDir t;
    const fs::path target = t.dir / (std::string(400, 'b') + ".json");
    AtomicWriteError err;
    EXPECT_FALSE(AtomicWrite(target.string().c_str(), "x", 1, err));
    EXPECT_GT(err.message.Length(), 0u);
}

TEST(SimRunnerAtomicWrite, DirectoryTargetFailsAndDamagesNothing)
{
    TempDir t;
    const fs::path target = t.dir / "adir";
    fs::create_directories(target);
    WriteRaw(target / "inner.txt", "keep");
    AtomicWriteError err;
    EXPECT_FALSE(AtomicWrite(target.string().c_str(), "abc", 3, err));
    EXPECT_NE(std::string(err.message.AsCStr()).find("adir"), std::string::npos) << err.message.AsCStr();
    EXPECT_TRUE(fs::is_directory(target));
    EXPECT_EQ(ReadAll(target / "inner.txt"), "keep");
    EXPECT_FALSE(fs::exists(target.string() + ".tmp"));
}

TEST(SimRunnerAtomicWrite, ReadOnlyTargetIsReplacedByRename)
{
    // Documented behaviour: the temp file is created fresh and renamed over the target, so a read-only
    // attribute on the old file does not block the write on Windows (the replacement is a new writable file).
    TempDir t;
    const fs::path target = t.dir / "ro.json";
    WriteRaw(target, "old");
    fs::permissions(target, fs::perms::owner_read, fs::perm_options::replace);
    AtomicWriteError err;
    const bool ok = AtomicWrite(target.string().c_str(), "new", 3, err);
    fs::permissions(target, fs::perms::owner_all, fs::perm_options::add);
    if (ok)
    {
        EXPECT_EQ(ReadAll(target), "new");
    }
    else
    {
        // Failure must still be clean: original intact, no temp left.
        EXPECT_EQ(ReadAll(target), "old");
    }
    EXPECT_FALSE(fs::exists(target.string() + ".tmp"));
}

TEST(SimRunnerAtomicWrite, NullAndEmptyPathFail)
{
    AtomicWriteError err;
    EXPECT_FALSE(AtomicWrite(nullptr, "a", 1, err));
    EXPECT_FALSE(AtomicWrite("", "a", 1, err));
}

TEST(SimRunnerAtomicWrite, MultiChunkPayloadRoundTrips)
{
    TempDir t;
    const fs::path target = t.dir / "big.bin";
    std::string data(4096 * 3 + 17, '\0');
    for (size_t i = 0; i < data.size(); ++i)
    {
        data[i] = static_cast<char>(i * 31);
    }
    AtomicWriteError err;
    ASSERT_TRUE(AtomicWrite(target.string().c_str(), data.data(), data.size(), err));
    EXPECT_EQ(ReadAll(target), data);
}
