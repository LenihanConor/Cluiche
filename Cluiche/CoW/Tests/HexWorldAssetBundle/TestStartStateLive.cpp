#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/StartStateManager.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>
#include <Modules/HexWorldAssetBundle/Testing/ManagerFakes.h>

using namespace CoW;
using namespace CoW::Testing;

namespace {
    struct Rig
    {
        BundleLoaderFixture f;
        FakeTerrainInfo terrain;
        StartStateSeams seams;
        Rig()
        {
            terrain.hash = BundleLoaderFixture::HashOfTerrain();
            f.files.Add("Global/Ecology/StartStates/s1.ecostate.json",
                std::string("{\"format\":\"cow.ecology_start\",\"version\":1,\"world\":{\"hash\":\"") + terrain.hash + "\"},\"cells\":[{\"q\":1}]}");
            seams.files = &f.files;
            seams.registry = &f.registry;
            seams.kinds = f.seams.kinds;
            seams.terrain = &terrain;
            seams.log = f.seams.log;
        }
    };
}

TEST(StartStateLive, LoadAppliesOnCurrentStateAndRecordsId)
{
    Rig r;
    StartStateManager m(r.seams);
    std::string err;
    ASSERT_TRUE(m.Load("s1", err)) << err;
    EXPECT_EQ("s1", m.CurrentStartState());
    ASSERT_EQ(1u, r.f.start.mApplied.size());
    EXPECT_EQ(1, r.f.start.mApplied[0]["cells"].size());
    EXPECT_EQ(1u, r.f.Applies());   // only the start-state participant is touched
}

TEST(StartStateLive, RefusedWhenParticipantMissing)
{
    Rig r;
    BundleLoaderFixture bare("s");
    r.seams.registry = &bare.registry;
    StartStateManager m(r.seams);
    std::string err;
    EXPECT_FALSE(m.Load("s1", err));
    EXPECT_NE(std::string::npos, err.find("no start-state participant"));
    EXPECT_EQ("", m.CurrentStartState());
}

TEST(StartStateLive, RefusedWhenTerrainNotBaked)
{
    Rig r;
    r.terrain.baked = false;
    StartStateManager m(r.seams);
    std::string err;
    EXPECT_FALSE(m.Load("s1", err));
    EXPECT_NE(std::string::npos, err.find("not baked"));
    EXPECT_EQ(0u, r.f.Applies());
}

TEST(StartStateLive, RefusedWhenParticipantNotReady)
{
    Rig r;
    r.f.start.SetNotReadyCalls(1);
    StartStateManager m(r.seams);
    std::string err;
    EXPECT_FALSE(m.Load("s1", err));
    EXPECT_NE(std::string::npos, err.find("not ready"));
    EXPECT_EQ(0u, r.f.Applies());
    err.clear();
    EXPECT_TRUE(m.Load("s1", err)) << err;   // ready on the next ask
}

TEST(StartStateLive, RefusedWhenHashDiffers)
{
    Rig r;
    r.terrain.hash = "0000000000000000";
    StartStateManager m(r.seams);
    std::string err;
    EXPECT_FALSE(m.Load("s1", err));
    EXPECT_NE(std::string::npos, err.find("does not match"));
    EXPECT_EQ(0u, r.f.Applies());
    EXPECT_EQ("", m.CurrentStartState());
}

TEST(StartStateLive, RefusedOnMissingFileBadEnvelopeBadId)
{
    Rig r;
    r.f.files.Add("Global/Ecology/StartStates/bad.ecostate.json", "{\"format\":\"other\",\"version\":1}");
    r.f.files.Add("Global/Ecology/StartStates/nohash.ecostate.json", "{\"format\":\"cow.ecology_start\",\"version\":1}");
    StartStateManager m(r.seams);
    std::string err;
    EXPECT_FALSE(m.Load("missing", err));
    EXPECT_NE(std::string::npos, err.find("cannot read"));
    err.clear();
    EXPECT_FALSE(m.Load("bad", err));
    EXPECT_FALSE(err.empty());
    err.clear();
    EXPECT_FALSE(m.Load("nohash", err));
    EXPECT_NE(std::string::npos, err.find("does not match"));
    err.clear();
    EXPECT_FALSE(m.Load("a/b", err));
    EXPECT_FALSE(err.empty());
    EXPECT_EQ(0u, r.f.Applies());
}

TEST(StartStateLive, ParticipantRefusalSurfaced)
{
    Rig r;
    r.f.start.RefuseApply("unknown node");
    StartStateManager m(r.seams);
    std::string err;
    EXPECT_FALSE(m.Load("s1", err));
    EXPECT_NE(std::string::npos, err.find("unknown node"));
    EXPECT_EQ("", m.CurrentStartState());
}

TEST(StartStateLive, ClearForgetsIdAndChangesNoCells)
{
    Rig r;
    StartStateManager m(r.seams);
    std::string err;
    ASSERT_TRUE(m.Load("s1", err));
    const size_t applies = r.f.Applies();
    m.Clear();
    EXPECT_EQ("", m.CurrentStartState());
    EXPECT_EQ(applies, r.f.Applies());   // zero extra Apply calls
}
