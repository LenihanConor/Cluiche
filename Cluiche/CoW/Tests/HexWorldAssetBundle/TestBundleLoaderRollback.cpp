#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>
#include <DiaAttribute/AssetEnvelope.h>

using namespace CoW;
using namespace CoW::Testing;

namespace {
    Json::Value Obj(const char* key, int v) { Json::Value j(Json::objectValue); j[key] = v; return j; }
    std::string S(const Json::Value& v) { return Dia::Attribute::SerialiseStable(v); }

    void SetCaptures(BundleLoaderFixture& f)
    {
        f.weather.SetCapture(Obj("oldW", 1));
        f.ecology.SetCapture(Obj("oldE", 2));
        f.hydro.SetCapture(Obj("oldH", 3));
    }
}

TEST(TestBundleLoaderRollback, RefusalOnSecondRollsBackFirst)
{
    BundleLoaderFixture f;
    SetCaptures(f);
    f.ecology.RefuseApply("nope");
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);

    EXPECT_EQ(loader.State(), BundleLoadState::Failed);
    // weather: new pack then restored snapshot, exactly the captured value
    ASSERT_EQ(f.weather.mApplied.size(), 2u);
    EXPECT_EQ(S(f.weather.mApplied[1]), S(Obj("oldW", 1)));
    // ecology refused once, never restored; hydro and terrain never touched
    EXPECT_EQ(f.ecology.mApplied.size(), 1u);
    EXPECT_TRUE(f.hydro.mApplied.empty());
    EXPECT_TRUE(f.terrain.mApplied.empty());
    ASSERT_EQ(f.events.failed.size(), 1u);
    EXPECT_EQ(f.events.failed[0].step, 3u);
    EXPECT_TRUE(f.events.loaded.empty());
    EXPECT_GE(f.CountLogs(BundleLogLevel::Error), 1);
    EXPECT_EQ(loader.LoadedBundleId(), "");
}

TEST(TestBundleLoaderRollback, TerrainFailedRestoresAllSnapshots)
{
    BundleLoaderFixture f;
    SetCaptures(f);
    f.terrainSignal = FakeTerrain(1, true);
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);

    EXPECT_EQ(loader.State(), BundleLoadState::Failed);
    ASSERT_EQ(f.weather.mApplied.size(), 2u);
    ASSERT_EQ(f.ecology.mApplied.size(), 2u);
    ASSERT_EQ(f.hydro.mApplied.size(), 2u);
    EXPECT_EQ(S(f.weather.mApplied[1]), S(Obj("oldW", 1)));
    EXPECT_EQ(S(f.ecology.mApplied[1]), S(Obj("oldE", 2)));
    EXPECT_EQ(S(f.hydro.mApplied[1]), S(Obj("oldH", 3)));
    EXPECT_EQ(f.Count("s:Apply"), 0u);
    ASSERT_EQ(f.events.failed.size(), 1u);
    EXPECT_EQ(f.events.failed[0].step, 4u);
}

TEST(TestBundleLoaderRollback, TerrainTimeoutRestoresSnapshot)
{
    BundleLoaderFixture f;
    SetCaptures(f);
    f.terrainSignal.NeverFinish();
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f, 200, 1.0);   // one fake second per Update; timeout is 10 s

    EXPECT_EQ(loader.State(), BundleLoadState::Failed);
    EXPECT_EQ(f.weather.mApplied.size(), 2u);
    EXPECT_EQ(S(f.hydro.mApplied[1]), S(Obj("oldH", 3)));
    EXPECT_EQ(f.events.failed.size(), 1u);
    EXPECT_TRUE(f.events.loaded.empty());
}

TEST(TestBundleLoaderRollback, PreviousWorldStaysAfterFailedSecondLoad)
{
    BundleLoaderFixture f;
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);
    ASSERT_EQ(loader.LoadedBundleId(), "isle");

    f.AddFullBundle("other");
    f.terrainSignal = FakeTerrain(0, true);
    loader.RequestLoad("other", err);
    RunToEnd(loader, f);
    EXPECT_EQ(loader.State(), BundleLoadState::Failed);
    EXPECT_EQ(loader.LoadedBundleId(), "isle");
    EXPECT_EQ(f.events.loaded.size(), 1u);
    EXPECT_EQ(f.events.failed.size(), 1u);
}

TEST(TestBundleLoaderRollback, TerrainRefusalRestoresSnapshot)
{
    BundleLoaderFixture f;
    SetCaptures(f);
    f.terrain.RefuseApply("bad terrain");
    BundleLoader loader(f.seams);
    std::string err;
    loader.RequestLoad("isle", err);
    RunToEnd(loader, f);
    EXPECT_EQ(loader.State(), BundleLoadState::Failed);
    EXPECT_EQ(S(f.weather.mApplied[1]), S(Obj("oldW", 1)));
    EXPECT_EQ(f.events.failed.size(), 1u);
}
