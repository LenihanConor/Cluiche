#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>
#include <Modules/HexWorldAssetBundle/HexWorldAssetBundleApi.h>

using namespace CoW;
using namespace CoW::Testing;

namespace {
Json::Value TerrainCapture()
{
    Json::Value v(Json::objectValue);
    v["source"] = "baked:Worlds/t.terrain";
    v["id"] = "t";
    v["hash"] = "00ff00ff00ff00ff";
    v["size"] = "Small";
    return v;
}

struct ApiRig
{
    BundleLoaderFixture f;
    BundleLoader loader;
    HexWorldAssetBundleApi api;
    ApiRig() : loader(f.seams), api(loader, f.registry, f.seams.kinds) { f.terrain.SetCapture(TerrainCapture()); }
    void Pump() { RunToEnd(loader, f); }
};
}

TEST(HexWorldAssetBundleApi, PendingThenLoaded)
{
    ApiRig r;
    std::string err;
    ASSERT_TRUE(r.api.RequestLoad("isle", err));
    WorldBundleStatus status;
    EXPECT_EQ(WorldBundlePoll::kPending, r.api.Poll(status, err));
    r.loader.Update();
    EXPECT_EQ(WorldBundlePoll::kPending, r.api.Poll(status, err));
    r.Pump();
    ASSERT_EQ(WorldBundlePoll::kLoaded, r.api.Poll(status, err));
    EXPECT_EQ("isle", status.bundleId);
    EXPECT_EQ("Small", status.terrainSize);
    EXPECT_EQ("00ff00ff00ff00ff", status.contentHash);
    EXPECT_EQ(7u, status.worldRevision);
    EXPECT_TRUE(status.staleParts.empty());
    EXPECT_FALSE(status.partial);
}

TEST(HexWorldAssetBundleApi, FailureCarriesTheReason)
{
    ApiRig r;
    std::string err;
    ASSERT_TRUE(r.api.RequestLoad("no_such_bundle", err));
    r.Pump();
    WorldBundleStatus status;
    ASSERT_EQ(WorldBundlePoll::kFailed, r.api.Poll(status, err));
    EXPECT_FALSE(err.empty());
    EXPECT_EQ(r.loader.LastError(), err);
}

TEST(HexWorldAssetBundleApi, TerrainFailureCarriesTheReason)
{
    ApiRig r;
    r.f.terrainSignal = FakeTerrain(0, true);
    std::string err;
    ASSERT_TRUE(r.api.RequestLoad("isle", err));
    r.Pump();
    WorldBundleStatus status;
    ASSERT_EQ(WorldBundlePoll::kFailed, r.api.Poll(status, err));
    EXPECT_EQ("terrain generation failed", err);
}

TEST(HexWorldAssetBundleApi, SecondRequestWhileLoadingIsRefused)
{
    ApiRig r;
    std::string err;
    ASSERT_TRUE(r.api.RequestLoad("isle", err));
    std::string busy;
    EXPECT_FALSE(r.api.RequestLoad("isle", busy));
    EXPECT_EQ("a bundle is loading", busy);
    r.Pump();
    WorldBundleStatus status;
    EXPECT_EQ(WorldBundlePoll::kLoaded, r.api.Poll(status, err));
    EXPECT_TRUE(r.api.RequestLoad("isle", err));   // accepted again once idle
}

TEST(HexWorldAssetBundleApi, PollWithoutARequestFails)
{
    ApiRig r;
    WorldBundleStatus status;
    std::string err;
    EXPECT_EQ(WorldBundlePoll::kFailed, r.api.Poll(status, err));
    EXPECT_FALSE(err.empty());
}

TEST(HexWorldAssetBundleApi, IsReadyDelegatesToTheParameterParticipants)
{
    ApiRig r;
    r.f.ecology.SetNotReadyCalls(1);
    EXPECT_FALSE(r.api.IsReady(7));
    EXPECT_TRUE(r.api.IsReady(7));
    EXPECT_GE(r.f.Count("w:IsReady"), 1u);
    EXPECT_GE(r.f.Count("e:IsReady"), 1u);
    EXPECT_GE(r.f.Count("h:IsReady"), 1u);
}

TEST(HexWorldAssetBundleApi, IsReadyIsTrueWithNoParticipants)
{
    BundleLoaderFixture f("weh");
    BundleLoader loader(f.seams);
    HexWorldAssetBundleApi api(loader, f.registry, f.seams.kinds);
    EXPECT_TRUE(api.IsReady(3));
}

TEST(HexWorldAssetBundleApi, NullObjectTerrainYieldsEmptySizeAndHash)
{
    BundleLoaderFixture f;   // terrain participant keeps its default (null) Capture()
    BundleLoader loader(f.seams);
    HexWorldAssetBundleApi api(loader, f.registry, f.seams.kinds);
    std::string err;
    ASSERT_TRUE(api.RequestLoad("isle", err));
    RunToEnd(loader, f);
    WorldBundleStatus status;
    ASSERT_EQ(WorldBundlePoll::kLoaded, api.Poll(status, err));
    EXPECT_EQ("", status.terrainSize);
    EXPECT_EQ("", status.contentHash);
}

TEST(HexWorldAssetBundleApi, StalePartsComeFromTheSeam)
{
    BundleLoaderFixture f;
    f.terrain.SetCapture(TerrainCapture());
    BundleLoader loader(f.seams);
    HexWorldAssetBundleApi api(loader, f.registry, f.seams.kinds, [](const char* part) { return std::string(part) == "weather" || std::string(part) == "hydro"; });
    std::string err;
    ASSERT_TRUE(api.RequestLoad("isle", err));
    RunToEnd(loader, f);
    WorldBundleStatus status;
    ASSERT_EQ(WorldBundlePoll::kLoaded, api.Poll(status, err));
    ASSERT_EQ(2u, status.staleParts.size());
    EXPECT_EQ("weather", status.staleParts[0]);
    EXPECT_EQ("hydro", status.staleParts[1]);
}

TEST(HexWorldAssetBundleApi, PartialLoadIsLoadedAndFlagged)
{
    ApiRig r;
    r.f.hydro.SetNotReadyCalls(1000000);
    std::string err;
    ASSERT_TRUE(r.api.RequestLoad("isle", err));
    RunToEnd(r.loader, r.f, 200, 1.0);
    WorldBundleStatus status;
    ASSERT_EQ(WorldBundlePoll::kLoaded, r.api.Poll(status, err));
    EXPECT_TRUE(status.partial);
    EXPECT_EQ("isle", status.bundleId);
    EXPECT_EQ("partial", r.api.Describe().state);
}

TEST(HexWorldAssetBundleApi, DescribeReportsStateWithoutSideEffects)
{
    ApiRig r;
    EXPECT_EQ("idle", r.api.Describe().state);
    std::string err;
    r.api.RequestLoad("isle", err);
    EXPECT_EQ("prepare", r.api.Describe().state);
    r.Pump();
    WorldBundleStatus d = r.api.Describe();
    EXPECT_EQ("done", d.state);
    EXPECT_EQ("isle", d.bundleId);
    EXPECT_EQ("", d.lastError);
    r.api.RequestLoad("no_such_bundle", err);
    r.Pump();
    d = r.api.Describe();
    EXPECT_EQ("failed", d.state);
    EXPECT_FALSE(d.lastError.empty());
}
