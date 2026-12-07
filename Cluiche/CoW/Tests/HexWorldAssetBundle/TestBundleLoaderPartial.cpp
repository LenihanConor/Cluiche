#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>

using namespace CoW;
using namespace CoW::Testing;

TEST(TestBundleLoaderPartial, HashMismatchLoadsWithoutStartState)
{
    BundleLoaderFixture f;
    f.files.Add("Worlds/s.state", "{\"world\":{\"hash\":\"0000\"},\"cells\":[]}");
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);
    EXPECT_EQ(loader.State(), BundleLoadState::Done);
    EXPECT_FALSE(loader.Partial());
    EXPECT_FALSE(loader.Degraded());
    EXPECT_EQ(loader.StatusText(), "isle");
    EXPECT_EQ(f.Count("s:Apply"), 0u);
    EXPECT_GE(f.CountLogs(BundleLogLevel::Warning), 1);
    EXPECT_EQ(f.events.loaded.size(), 1u);
    EXPECT_TRUE(f.events.failed.empty());
}

TEST(TestBundleLoaderPartial, ReadyTimeoutIsPartial)
{
    BundleLoaderFixture f;
    f.hydro.SetNotReadyCalls(1000000);
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f, 200, 1.0);   // ready timeout is 5 s

    EXPECT_EQ(loader.State(), BundleLoadState::Partial);
    EXPECT_TRUE(loader.Partial());
    EXPECT_TRUE(loader.Degraded());
    EXPECT_EQ(loader.StatusText(), "partial");
    EXPECT_EQ(loader.LoadedBundleId(), "isle");
    EXPECT_EQ(f.Count("s:Apply"), 0u);
    EXPECT_EQ(f.Count("w:Apply"), 1u);   // new parameters stay applied, no rollback
    EXPECT_EQ(f.Count("t:Apply"), 1u);
    ASSERT_EQ(f.events.failed.size(), 1u);
    EXPECT_EQ(f.events.failed[0].step, 5u);
    EXPECT_TRUE(f.events.loaded.empty());
    EXPECT_EQ(f.CountLogs(BundleLogLevel::Error), 1);
    EXPECT_EQ(loader.Counters().partials, 1u);
}

TEST(TestBundleLoaderPartial, StartStateRefusalIsPartial)
{
    BundleLoaderFixture f;
    f.start.RefuseApply("no state");
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);

    EXPECT_EQ(loader.State(), BundleLoadState::Partial);
    EXPECT_TRUE(loader.Degraded());
    EXPECT_EQ(loader.StatusText(), "partial");
    EXPECT_EQ(f.Count("w:Apply"), 1u);
    EXPECT_EQ(f.Count("e:Apply"), 1u);
    EXPECT_EQ(f.Count("h:Apply"), 1u);
    EXPECT_EQ(f.Count("t:Apply"), 1u);
    ASSERT_EQ(f.events.failed.size(), 1u);
    EXPECT_EQ(f.events.failed[0].step, 6u);
    EXPECT_TRUE(f.events.loaded.empty());
}

TEST(TestBundleLoaderPartial, LoadAllowedWhilePartial)
{
    BundleLoaderFixture f;
    f.start.RefuseApply("no state");
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);
    ASSERT_EQ(loader.State(), BundleLoadState::Partial);

    ASSERT_TRUE(loader.RequestLoad("isle", err));
    EXPECT_TRUE(loader.IsLoading());
}
