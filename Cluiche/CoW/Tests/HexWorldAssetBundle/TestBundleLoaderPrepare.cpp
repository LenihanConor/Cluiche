#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>

using namespace CoW;
using namespace CoW::Testing;

namespace {
    void ExpectPrepareFailure(BundleLoaderFixture& f, const char* id = "isle")
    {
        BundleLoader loader(f.seams);
        std::string err;
        ASSERT_TRUE(loader.RequestLoad(id, err));
        RunToEnd(loader, f);
        EXPECT_EQ(loader.State(), BundleLoadState::Failed);
        EXPECT_EQ(f.Applies(), 0u);
        EXPECT_EQ(f.Count("w:Capture"), 0u);
        EXPECT_EQ(loader.LoadedBundleId(), "");
        EXPECT_TRUE(f.events.loaded.empty());
        ASSERT_EQ(f.events.failed.size(), 1u);
        EXPECT_FALSE(loader.LastError().empty());
        EXPECT_EQ(f.CountLogs(BundleLogLevel::Error), 1);
    }
}

TEST(TestBundleLoaderPrepare, MissingFile)
{
    BundleLoaderFixture f;
    ExpectPrepareFailure(f, "nope");
}

TEST(TestBundleLoaderPrepare, TooNewVersion)
{
    BundleLoaderFixture f;
    f.files.Add("Worlds/isle.cowworld",
        "{\"format\":\"cow.world_bundle\",\"version\":99,\"displayName\":\"x\",\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"}}");
    ExpectPrepareFailure(f);
}

TEST(TestBundleLoaderPrepare, WrongFormat)
{
    BundleLoaderFixture f;
    f.files.Add("Worlds/isle.cowworld",
        "{\"format\":\"something.else\",\"version\":1,\"displayName\":\"x\",\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"}}");
    ExpectPrepareFailure(f);
}

TEST(TestBundleLoaderPrepare, StartStateOnPresetTerrain)
{
    BundleLoaderFixture f;
    f.files.Add("Worlds/isle.cowworld",
        "{\"format\":\"cow.world_bundle\",\"version\":1,\"displayName\":\"x\","
        "\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"},\"startState\":\"Worlds/s.state\"}");
    ExpectPrepareFailure(f);
}

TEST(TestBundleLoaderPrepare, SecondLoadWhileLoadingRefused)
{
    BundleLoaderFixture f;
    BundleLoader loader(f.seams);
    std::string err;
    ASSERT_TRUE(loader.RequestLoad("isle", err));
    loader.Update();
    EXPECT_FALSE(loader.RequestLoad("isle", err));
    EXPECT_EQ(err, "a bundle is loading");
    RunToEnd(loader, f);
    EXPECT_EQ(f.events.loaded.size(), 1u);
    // once finished, a new load is accepted
    EXPECT_TRUE(loader.RequestLoad("isle", err));
}

TEST(TestBundleLoaderPrepare, FailedPrepareLeavesPreviousWorld)
{
    BundleLoaderFixture f;
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);
    ASSERT_EQ(loader.LoadedBundleId(), "isle");
    const size_t applies = f.Applies();
    loader.RequestLoad("missing", err);
    RunToEnd(loader, f);
    EXPECT_EQ(loader.State(), BundleLoadState::Failed);
    EXPECT_EQ(loader.LoadedBundleId(), "isle");
    EXPECT_EQ(f.Applies(), applies);
    EXPECT_EQ(f.events.failed.size(), 1u);
}

TEST(TestBundleLoaderPrepare, MissingNonTerrainParticipantWarnsAndLoads)
{
    BundleLoaderFixture f("e");   // ecology participant not registered
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);
    EXPECT_EQ(loader.State(), BundleLoadState::Done);
    EXPECT_EQ(f.Count("e:Apply"), 0u);
    ASSERT_EQ(loader.SkippedLabels().size(), 1u);
    EXPECT_EQ(loader.SkippedLabels()[0], "ecology");
    EXPECT_EQ(f.events.loaded.size(), 1u);
    // CheckBundle ignores the pack ("no participant") and the plan never sees it: still one warning total.
    EXPECT_EQ(f.CountLogs(BundleLogLevel::Warning), 1);
}

TEST(TestBundleLoaderPrepare, MissingTerrainParticipantFails)
{
    BundleLoaderFixture f("t");
    ExpectPrepareFailure(f);
}

TEST(TestBundleLoaderPrepare, DroppedStartStateOneWarning)
{
    BundleLoaderFixture f;
    f.files.Add("Worlds/s.state", "{\"world\":{\"hash\":\"deadbeef\"},\"cells\":[]}");
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);
    EXPECT_EQ(loader.State(), BundleLoadState::Done);
    EXPECT_EQ(f.CountLogs(BundleLogLevel::Warning), 1);
    EXPECT_EQ(f.Count("s:Apply"), 0u);
}
