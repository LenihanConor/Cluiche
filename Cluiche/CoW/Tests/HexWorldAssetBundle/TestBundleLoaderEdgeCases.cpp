#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/PackManager.h>
#include <Modules/HexWorldAssetBundle/StartStateManager.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>
#include <Modules/HexWorldAssetBundle/Testing/ManagerFakes.h>

#include <memory>

using namespace CoW;
using namespace CoW::Testing;

namespace {
    Json::Value Captured(int v)
    {
        Json::Value j(Json::objectValue);
        j["v"] = v;
        return j;
    }

    void LoadToEnd(BundleLoaderFixture& f, BundleLoader& loader, const char* id = "isle", double tick = 0.0)
    {
        std::string err;
        ASSERT_TRUE(loader.RequestLoad(id, err)) << err;
        RunToEnd(loader, f, 200, tick);
    }
}

TEST(TestBundleLoaderEdge, EmptyAndSeparatorIdsFailInPrepareWithNothingApplied)
{
    const char* ids[] = { "", "a/b", "a\\b", "../isle", "isle/..", "a..b" };
    for (const char* id : ids)
    {
        BundleLoaderFixture f;
        BundleLoader loader(f.seams);
        LoadToEnd(f, loader, id);
        EXPECT_EQ(BundleLoadState::Failed, loader.State()) << id;
        EXPECT_EQ(0u, f.Applies()) << id;
        EXPECT_EQ(0u, f.Count("w:Capture")) << id;
        ASSERT_EQ(1u, f.events.failed.size()) << id;
        EXPECT_EQ(1u, f.events.failed[0].step) << id;
        EXPECT_NE(std::string::npos, loader.LastError().find("invalid bundle id")) << id;
        EXPECT_TRUE(f.events.loaded.empty()) << id;
    }
}

TEST(TestBundleLoaderEdge, BundleNamingItselfAsAnyPartFailsInPrepare)
{
    const char* bodies[] = {
        "\"terrain\":{\"baked\":\"Worlds/self.cowworld\"}",
        "\"terrain\":{\"baked\":\"Worlds/t.terrain\"},\"weather\":\"Worlds/self.cowworld\"",
        "\"terrain\":{\"baked\":\"Worlds/t.terrain\"},\"ecology\":\"Worlds/self.cowworld\"",
        "\"terrain\":{\"baked\":\"Worlds/t.terrain\"},\"hydro\":\"Worlds/self.cowworld\"",
        "\"terrain\":{\"baked\":\"Worlds/t.terrain\"},\"startState\":\"Worlds/self.cowworld\"",
    };
    for (const char* body : bodies)
    {
        BundleLoaderFixture f;
        f.files.Add("Worlds/self.cowworld", std::string("{\"format\":\"cow.world_bundle\",\"version\":1,") + body + "}");
        BundleLoader loader(f.seams);
        LoadToEnd(f, loader, "self");
        EXPECT_EQ(BundleLoadState::Failed, loader.State()) << body;
        EXPECT_EQ(0u, f.Applies()) << body;
        EXPECT_NE(std::string::npos, loader.LastError().find("references the bundle itself")) << body << " / " << loader.LastError();
    }
}

TEST(TestBundleLoaderEdge, DuplicateParticipantKindFirstRegistrationIsTheOneUsed)
{
    BundleLoaderFixture f;
    LoggingParticipant duplicate("w", "pack.w", f.log);
    EXPECT_FALSE(f.registry.Register(&duplicate));
    BundleLoader loader(f.seams);
    LoadToEnd(f, loader);
    EXPECT_EQ(BundleLoadState::Done, loader.State());
    EXPECT_EQ(1u, f.weather.mApplied.size());
    EXPECT_TRUE(duplicate.mApplied.empty());
    EXPECT_EQ(1u, f.Count("w:Capture"));   // the first one was captured exactly once
}

TEST(TestBundleLoaderEdge, ApplyThrowingInParametersIsARefusalAndRestoresEarlierParts)
{
    BundleLoaderFixture f;
    f.weather.SetCapture(Captured(1));
    f.ecology.ThrowOnApplyCall(1);
    BundleLoader loader(f.seams);
    LoadToEnd(f, loader);

    EXPECT_EQ(BundleLoadState::Failed, loader.State());
    ASSERT_EQ(1u, f.events.failed.size());
    EXPECT_EQ(3u, f.events.failed[0].step);
    EXPECT_NE(std::string::npos, f.events.failed[0].message.find("apply boom"));
    EXPECT_NE(std::string::npos, loader.LastError().find("ecology"));
    ASSERT_EQ(2u, f.weather.mApplied.size());               // the pack, then the restore
    EXPECT_EQ(1, f.weather.mApplied[1]["v"].asInt());
    EXPECT_EQ(0u, f.Count("t:Apply"));                      // terrain never started
    EXPECT_TRUE(f.events.loaded.empty());
    EXPECT_EQ("", loader.LoadedBundleId());
}

TEST(TestBundleLoaderEdge, ApplyThrowingInTerrainRestoresAllAndFails)
{
    BundleLoaderFixture f;
    f.weather.SetCapture(Captured(1));
    f.ecology.SetCapture(Captured(2));
    f.hydro.SetCapture(Captured(3));
    f.terrain.ThrowOnApplyCall(1);
    BundleLoader loader(f.seams);
    LoadToEnd(f, loader);

    EXPECT_EQ(BundleLoadState::Failed, loader.State());
    ASSERT_EQ(1u, f.events.failed.size());
    EXPECT_EQ(4u, f.events.failed[0].step);
    ASSERT_EQ(2u, f.weather.mApplied.size());
    ASSERT_EQ(2u, f.ecology.mApplied.size());
    ASSERT_EQ(2u, f.hydro.mApplied.size());
    EXPECT_EQ(1, f.weather.mApplied[1]["v"].asInt());
    EXPECT_EQ(2, f.ecology.mApplied[1]["v"].asInt());
    EXPECT_EQ(3, f.hydro.mApplied[1]["v"].asInt());
}

TEST(TestBundleLoaderEdge, ThrowDuringRestoreDoesNotCrashAndStillReportsOneFailure)
{
    BundleLoaderFixture f;
    f.weather.SetCapture(Captured(1));
    f.weather.ThrowOnApplyCall(2);      // the restore call
    f.ecology.RefuseApply("no");
    BundleLoader loader(f.seams);
    LoadToEnd(f, loader);

    EXPECT_EQ(BundleLoadState::Failed, loader.State());
    EXPECT_EQ(1u, f.events.failed.size());
    EXPECT_EQ(1, f.CountLogs(BundleLogLevel::Error));
}

TEST(TestBundleLoaderEdge, StartStateThrowingIsPartial)
{
    BundleLoaderFixture f;
    f.start.ThrowOnApplyCall(1);
    BundleLoader loader(f.seams);
    LoadToEnd(f, loader);

    EXPECT_EQ(BundleLoadState::Partial, loader.State());
    EXPECT_TRUE(loader.Degraded());
    ASSERT_EQ(1u, f.events.failed.size());
    EXPECT_EQ(6u, f.events.failed[0].step);
    EXPECT_TRUE(f.events.loaded.empty());
}

TEST(TestBundleLoaderEdge, ApplyReturningFalseWithNoMessageUsesTheFallbackText)
{
    BundleLoaderFixture f;
    f.hydro.RefuseApplyWithoutMessage();
    BundleLoader loader(f.seams);
    LoadToEnd(f, loader);

    EXPECT_EQ(BundleLoadState::Failed, loader.State());
    EXPECT_NE(std::string::npos, loader.LastError().find("hydro"));
    EXPECT_NE(std::string::npos, loader.LastError().find("apply failed"));
    ASSERT_EQ(1u, f.events.failed.size());
    EXPECT_FALSE(f.events.failed[0].message.empty());
}

TEST(TestBundleLoaderEdge, NullCaptureIsNotAppliedBackOnRollback)
{
    BundleLoaderFixture f;      // every participant's Capture() is a null Json value
    f.terrainSignal = FakeTerrain(0, true);
    BundleLoader loader(f.seams);
    LoadToEnd(f, loader);

    EXPECT_EQ(BundleLoadState::Failed, loader.State());
    EXPECT_EQ(1u, f.weather.mApplied.size());       // the pack only: no restore with null
    EXPECT_EQ(1u, f.ecology.mApplied.size());
    EXPECT_EQ(1u, f.hydro.mApplied.size());
    EXPECT_EQ(1u, f.events.failed.size());
}

TEST(TestBundleLoaderEdge, ThrowingCaptureDoesNotStopTheLoad)
{
    BundleLoaderFixture f;
    f.weather.ThrowOnCapture();
    BundleLoader loader(f.seams);
    LoadToEnd(f, loader);

    EXPECT_EQ(BundleLoadState::Done, loader.State());
    EXPECT_EQ(1u, f.events.loaded.size());
    EXPECT_TRUE(f.events.failed.empty());
}

TEST(TestBundleLoaderEdge, TerrainDoneInOnePollAndReadyAlreadyTrueFinishEvenAfterBothTimeouts)
{
    BundleLoaderFixture f;
    f.seams.terrainTimeoutSeconds = 0;
    f.seams.readyTimeoutSeconds = 0;
    BundleLoader loader(f.seams);
    LoadToEnd(f, loader, "isle", 1000.0);     // the clock jumps far past both timeouts on every frame

    EXPECT_EQ(BundleLoadState::Done, loader.State());
    EXPECT_EQ(1u, f.events.loaded.size());
    EXPECT_TRUE(f.events.failed.empty());
    EXPECT_FALSE(loader.Degraded());
    EXPECT_EQ(1u, f.Count("s:Apply"));
    EXPECT_EQ(1u, f.terrainSignal.mPolls);
}

TEST(TestBundleLoaderEdge, EveryApplyWarningIsLoggedOnceAndTheBundleStillLoads)
{
    BundleLoaderFixture f;
    f.weather.AddWarningsOnApply(3);
    f.ecology.AddWarningsOnApply(2);
    BundleLoader loader(f.seams);
    LoadToEnd(f, loader);

    EXPECT_EQ(BundleLoadState::Done, loader.State());
    EXPECT_EQ(5, f.CountLogs(BundleLogLevel::Warning));
    EXPECT_EQ(0, f.CountLogs(BundleLogLevel::Error));
    EXPECT_EQ(1u, f.events.loaded.size());
}

TEST(TestBundleLoaderEdge, LoadWhilePartialCleansTheStatusWhenItSucceeds)
{
    BundleLoaderFixture f;
    f.start.RefuseApply("no state");
    f.files.Add("Worlds/plain.cowworld",
        "{\"format\":\"cow.world_bundle\",\"version\":1,\"terrain\":{\"baked\":\"Worlds/t.terrain\"},\"weather\":\"Worlds/w.pack\"}");
    BundleLoader loader(f.seams);
    LoadToEnd(f, loader);
    ASSERT_EQ(BundleLoadState::Partial, loader.State());
    ASSERT_TRUE(loader.Degraded());

    std::string err;
    ASSERT_TRUE(loader.RequestLoad("plain", err)) << err;
    EXPECT_FALSE(loader.RequestLoad("isle", err));
    EXPECT_EQ("a bundle is loading", err);
    RunToEnd(loader, f);

    EXPECT_EQ(BundleLoadState::Done, loader.State());
    EXPECT_FALSE(loader.Partial());
    EXPECT_FALSE(loader.Degraded());
    EXPECT_EQ("plain", loader.StatusText());
    EXPECT_EQ("", loader.LastError());
    EXPECT_EQ(1u, f.events.loaded.size());
    EXPECT_EQ(1u, f.events.failed.size());      // only the earlier partial
}

TEST(TestBundleLoaderEdge, LoaderDestroyedMidLoadIsQuietAndALaterLoaderWorks)
{
    for (int updates = 0; updates <= 9; ++updates)
    {
        BundleLoaderFixture f;
        f.terrainSignal = FakeTerrain(3);
        f.ecology.SetNotReadyCalls(2);
        {
            auto loader = std::make_unique<BundleLoader>(f.seams);
            std::string err;
            ASSERT_TRUE(loader->RequestLoad("isle", err));
            for (int i = 0; i < updates; ++i) loader->Update();
            if (updates < 9) ASSERT_TRUE(loader->IsLoading()) << updates;
        }
        const size_t entriesBefore = f.log.entries.size();
        const size_t polls = f.terrainSignal.mPolls;
        const size_t lines = f.logLines.size();
        f.clock.now += 1000.0;
        EXPECT_EQ(entriesBefore, f.log.entries.size()) << updates;
        EXPECT_EQ(polls, f.terrainSignal.mPolls) << updates;
        EXPECT_EQ(lines, f.logLines.size()) << updates;
        EXPECT_TRUE(f.events.loaded.empty()) << updates;
        EXPECT_TRUE(f.events.failed.empty()) << updates;

        BundleLoader again(f.seams);
        std::string err;
        ASSERT_TRUE(again.RequestLoad("isle", err));
        RunToEnd(again, f);
        EXPECT_EQ(BundleLoadState::Done, again.State()) << updates;
        EXPECT_EQ(1u, f.events.loaded.size()) << updates;
    }
}

namespace {
    PackManagerSeams PackSeams(BundleLoaderFixture& f)
    {
        PackManagerSeams s;
        s.files = &f.files;
        s.registry = &f.registry;
        s.kinds = f.seams.kinds;
        s.log = f.seams.log;
        return s;
    }
}

TEST(TestBundleLoaderEdge, PackLoadWithAThrowingParticipantIsARefusalAndStatusIsUnchanged)
{
    BundleLoaderFixture f;
    f.weather.ThrowOnApplyCall(1);
    f.files.Add("Global/Weather/Packs/a.weather.json", BundleLoaderFixture::Pack("pack.w"));
    PackManager pm(PackSeams(f));
    std::string err;
    EXPECT_FALSE(pm.Load(PackKind::Weather, "a", err));
    EXPECT_NE(std::string::npos, err.find("apply boom"));
    EXPECT_EQ("", pm.CurrentPack(PackKind::Weather));
    EXPECT_EQ("", pm.StatusText());
}

TEST(TestBundleLoaderEdge, PackLoadWhoseApplyReturnsFalseWithNoMessageStillRefuses)
{
    BundleLoaderFixture f;
    f.weather.RefuseApplyWithoutMessage();
    f.files.Add("Global/Weather/Packs/a.weather.json", BundleLoaderFixture::Pack("pack.w"));
    PackManager pm(PackSeams(f));
    std::string err;
    EXPECT_FALSE(pm.Load(PackKind::Weather, "a", err));
    EXPECT_NE(std::string::npos, err.find("apply failed"));
}

TEST(TestBundleLoaderEdge, StartStateLoadWithAThrowingParticipantIsARefusal)
{
    BundleLoaderFixture f;
    FakeTerrainInfo terrain;
    terrain.hash = BundleLoaderFixture::HashOfTerrain();
    f.files.Add("Global/Ecology/StartStates/s1.ecostate.json",
        std::string("{\"format\":\"cow.ecology_start\",\"version\":1,\"world\":{\"hash\":\"") + terrain.hash + "\"},\"cells\":[]}");
    f.start.ThrowOnApplyCall(1);
    StartStateSeams seams;
    seams.files = &f.files;
    seams.registry = &f.registry;
    seams.kinds = f.seams.kinds;
    seams.terrain = &terrain;
    seams.log = f.seams.log;
    StartStateManager m(seams);
    std::string err;
    EXPECT_FALSE(m.Load("s1", err));
    EXPECT_NE(std::string::npos, err.find("apply boom"));
    EXPECT_EQ("", m.CurrentStartState());
}
