#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/SessionHint.h>
#include <Modules/HexWorldAssetBundle/RealSessionFiles.h>
#include <Modules/HexWorldAssetBundle/Testing/ManagerFakes.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFakes.h>

#include <filesystem>

using namespace CoW;
using namespace CoW::Testing;

namespace {
    struct Rig
    {
        FakeSessionFiles files;
        FakeClock clock;
        std::vector<std::string> warnings;
        SessionHint hint{ files, clock.Fn(), [this](bool warn, const std::string& m) { if (warn) warnings.push_back(m); } };
    };
}

TEST(SessionHint, WriteThenReadFreshReturnsAndDeletes)
{
    Rig r;
    r.clock.now = 1000.0;
    ASSERT_TRUE(r.hint.Write("isle", "WeatherTestbed"));
    ASSERT_EQ(1u, r.files.files.count(kSessionHintPath));
    Json::Value v; Json::Reader rd; ASSERT_TRUE(rd.parse(r.files.files[kSessionHintPath], v));
    EXPECT_EQ("isle", v["bundle"].asString());
    EXPECT_EQ("WeatherTestbed", v["from_stage"].asString());
    EXPECT_DOUBLE_EQ(1000.0, v["written_at"].asDouble());

    r.clock.now = 1030.0;
    SessionHintData d;
    ASSERT_TRUE(r.hint.ReadFresh(d));
    EXPECT_EQ("isle", d.bundle);
    EXPECT_EQ("WeatherTestbed", d.fromStage);
    EXPECT_EQ(0u, r.files.files.count(kSessionHintPath));   // deleted after read
    EXPECT_FALSE(r.hint.ReadFresh(d));                       // second read: absent
}

TEST(SessionHint, ExactlySixtySecondsIsStillFresh)
{
    Rig r;
    r.clock.now = 5.0;
    r.hint.Write("a", "s");
    r.clock.now = 65.0;
    SessionHintData d;
    EXPECT_TRUE(r.hint.ReadFresh(d));
}

TEST(SessionHint, StaleHintDeletedUnread)
{
    Rig r;
    r.clock.now = 5.0;
    r.hint.Write("a", "s");
    r.clock.now = 65.5;
    SessionHintData d;
    EXPECT_FALSE(r.hint.ReadFresh(d));
    EXPECT_EQ(0u, r.files.files.count(kSessionHintPath));
    EXPECT_EQ(1u, r.files.removed.size());
}

TEST(SessionHint, NegativeAgeDeletedUnread)
{
    Rig r;
    r.clock.now = 5000.0;
    r.hint.Write("a", "s");
    r.clock.now = 100.0;
    SessionHintData d;
    EXPECT_FALSE(r.hint.ReadFresh(d));
    EXPECT_EQ(0u, r.files.files.count(kSessionHintPath));
}

TEST(SessionHint, AbsentIsNoneAndNoWarning)
{
    Rig r;
    SessionHintData d;
    EXPECT_FALSE(r.hint.ReadFresh(d));
    EXPECT_TRUE(r.warnings.empty());
    EXPECT_TRUE(r.files.removed.empty());
}

TEST(SessionHint, BadJsonOrWrongTypesDeletedWithWarning)
{
    const char* bad[] = {
        "not json",
        "[1,2]",
        "{\"bundle\":5,\"from_stage\":\"s\",\"written_at\":1}",
        "{\"bundle\":\"a\",\"from_stage\":3,\"written_at\":1}",
        "{\"bundle\":\"a\",\"from_stage\":\"s\",\"written_at\":\"now\"}",
        "{\"bundle\":\"\",\"from_stage\":\"s\",\"written_at\":1}",
        "{\"from_stage\":\"s\",\"written_at\":1}",
    };
    for (const char* text : bad)
    {
        Rig r;
        r.clock.now = 2.0;
        r.files.files[kSessionHintPath] = text;
        SessionHintData d;
        EXPECT_FALSE(r.hint.ReadFresh(d)) << text;
        EXPECT_EQ(0u, r.files.files.count(kSessionHintPath)) << text;
        EXPECT_EQ(1u, r.warnings.size()) << text;
    }
}

TEST(SessionHint, WriteFailureReported)
{
    Rig r;
    r.files.failWrite = true;
    EXPECT_FALSE(r.hint.Write("a", "s"));
    EXPECT_EQ(1u, r.warnings.size());
}

TEST(SessionHint, RealFilesRoundTrip)
{
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "cow_session_hint_test";
    fs::remove_all(dir);
    const std::string path = (dir / "session" / "next_bundle.json").generic_string();
    RealSessionFiles real;
    ASSERT_TRUE(real.Write(path, "hello"));
    std::string text;
    ASSERT_TRUE(real.Read(path, text));
    EXPECT_EQ("hello", text);
    EXPECT_TRUE(real.Remove(path));
    EXPECT_FALSE(real.Read(path, text));
    fs::remove_all(dir);
}
