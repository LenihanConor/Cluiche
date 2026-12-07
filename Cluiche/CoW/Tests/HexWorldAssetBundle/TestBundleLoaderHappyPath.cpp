#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>

using namespace CoW;
using namespace CoW::Testing;

TEST(TestBundleLoaderHappyPath, CallOrderExact)
{
    BundleLoaderFixture f;
    BundleLoader loader(f.seams);
    std::string err;
    ASSERT_TRUE(loader.RequestLoad("isle", err));
    RunToEnd(loader, f);
    ASSERT_EQ(loader.State(), BundleLoadState::Done);

    const std::vector<std::string> expected = {
        "w:Capture", "e:Capture", "h:Capture",
        "w:Apply", "e:Apply", "h:Apply",
        "t:Apply",
        "w:IsReady", "e:IsReady", "h:IsReady",
        "s:Apply" };
    EXPECT_EQ(f.log.entries, expected);
}

TEST(TestBundleLoaderHappyPath, OneStepPerUpdateAndSingleEvent)
{
    BundleLoaderFixture f;
    BundleLoader loader(f.seams);
    std::string err;
    ASSERT_TRUE(loader.RequestLoad("isle", err));
    EXPECT_EQ(loader.State(), BundleLoadState::Prepare);
    EXPECT_TRUE(f.log.entries.empty());

    const BundleLoadState expectedStates[] = {
        BundleLoadState::Snapshot, BundleLoadState::ApplyParameters, BundleLoadState::Terrain,
        BundleLoadState::Terrain,  // terrain applied, waiting on the signal
        BundleLoadState::Ready, BundleLoadState::StartState, BundleLoadState::Done };
    for (BundleLoadState s : expectedStates)
    {
        loader.Update();
        EXPECT_EQ(loader.State(), s);
    }
    EXPECT_EQ(f.events.loaded.size(), 1u);
    EXPECT_TRUE(f.events.failed.empty());
    // further updates do nothing and publish nothing
    const size_t calls = f.log.entries.size();
    loader.Update(); loader.Update();
    EXPECT_EQ(f.log.entries.size(), calls);
    EXPECT_EQ(f.events.loaded.size(), 1u);
}

TEST(TestBundleLoaderHappyPath, ParametersBeforeTerrain)
{
    BundleLoaderFixture f;
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    // Stop right after the terrain is applied: all three parameter Applies precede it.
    int guard = 0;
    while (f.Count("t:Apply") == 0 && guard++ < 20) loader.Update();
    ASSERT_EQ(f.Count("t:Apply"), 1u);
    EXPECT_EQ(f.Count("w:Apply"), 1u);
    EXPECT_EQ(f.Count("e:Apply"), 1u);
    EXPECT_EQ(f.Count("h:Apply"), 1u);
    EXPECT_EQ(f.log.entries.back(), "t:Apply");
}

TEST(TestBundleLoaderHappyPath, StatusBecomesBundleId)
{
    BundleLoaderFixture f;
    BundleLoader loader(f.seams);
    EXPECT_EQ(loader.StatusText(), "");
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);
    EXPECT_EQ(loader.LoadedBundleId(), "isle");
    EXPECT_EQ(loader.StatusText(), "isle");
    EXPECT_FALSE(loader.Degraded());
    EXPECT_FALSE(loader.Partial());
    ASSERT_EQ(f.events.loaded.size(), 1u);
    EXPECT_EQ(f.events.loaded[0], Dia::Core::StringCRC("isle").Value());
    EXPECT_EQ(loader.Counters().loads, 1u);
}

TEST(TestBundleLoaderHappyPath, SlowTerrainAndReadyStillOneEvent)
{
    BundleLoaderFixture f;
    f.terrainSignal = FakeTerrain(3);
    f.weather.SetNotReadyCalls(2);
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);
    EXPECT_EQ(loader.State(), BundleLoadState::Done);
    EXPECT_EQ(f.events.loaded.size(), 1u);
    EXPECT_EQ(f.Count("t:Apply"), 1u);
    EXPECT_EQ(f.Count("w:IsReady"), 3u);
}
