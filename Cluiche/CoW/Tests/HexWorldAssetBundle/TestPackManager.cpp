#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/PackManager.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>

using namespace CoW;
using namespace CoW::Testing;

namespace {
    PackManagerSeams MakeSeams(BundleLoaderFixture& f)
    {
        PackManagerSeams s;
        s.files = &f.files;
        s.registry = &f.registry;
        s.kinds = f.seams.kinds;
        s.log = f.seams.log;
        return s;
    }
}

TEST(PackManager, ListReportsHeaderOnlyEntries)
{
    BundleLoaderFixture f;
    f.files.Add("Global/Weather/Packs/harsh.weather.json", BundleLoaderFixture::Pack("pack.w", ",\"displayName\":\"Harsh Winters\""));
    f.files.Add("Global/Weather/Packs/mild.weather.json", BundleLoaderFixture::Pack("pack.w"));
    f.files.Add("Global/Weather/Packs/notes.txt", "ignored");
    PackManager pm(MakeSeams(f));
    const auto list = pm.List(PackKind::Weather);
    ASSERT_EQ(2u, list.size());
    EXPECT_EQ("harsh", list[0].id);
    EXPECT_EQ("Harsh Winters", list[0].displayName);
    EXPECT_EQ("mild", list[1].id);
    EXPECT_EQ("mild", list[1].displayName);   // falls back to the id
    EXPECT_FALSE(list[0].staleKnown);
    EXPECT_FALSE(list[0].stale);
    EXPECT_EQ(0u, f.Applies());               // listing never applies
}

TEST(PackManager, ListSkipsBadEnvelopeWithWarning)
{
    BundleLoaderFixture f;
    f.files.Add("Global/Weather/Packs/good.weather.json", BundleLoaderFixture::Pack("pack.w"));
    f.files.Add("Global/Weather/Packs/wrong.weather.json", BundleLoaderFixture::Pack("pack.other"));
    f.files.Add("Global/Weather/Packs/junk.weather.json", "not json");
    PackManager pm(MakeSeams(f));
    const auto list = pm.List(PackKind::Weather);
    ASSERT_EQ(1u, list.size());
    EXPECT_EQ("good", list[0].id);
    EXPECT_EQ(2, f.CountLogs(BundleLogLevel::Warning));
}

TEST(PackManager, ListEmptyWhenNoParticipant)
{
    BundleLoaderFixture f("w");
    f.files.Add("Global/Weather/Packs/a.weather.json", BundleLoaderFixture::Pack("pack.w"));
    PackManager pm(MakeSeams(f));
    EXPECT_TRUE(pm.List(PackKind::Weather).empty());
}

TEST(PackManager, LoadAppliesRawPackLiveAndSetsCustom)
{
    BundleLoaderFixture f;
    f.files.Add("Global/Weather/Packs/harsh.weather.json", BundleLoaderFixture::Pack("pack.w", ",\"gale\":9"));
    PackManager pm(MakeSeams(f));
    EXPECT_EQ("", pm.StatusText());
    std::string err;
    ASSERT_TRUE(pm.Load(PackKind::Weather, "harsh", err)) << err;
    ASSERT_EQ(1u, f.weather.mApplied.size());
    EXPECT_EQ(9, f.weather.mApplied[0]["gale"].asInt());
    EXPECT_EQ("harsh", pm.CurrentPack(PackKind::Weather));
    EXPECT_EQ("custom", pm.StatusText());
    EXPECT_EQ(1u, f.Applies());               // no initialisation, no other participant touched
    EXPECT_EQ(0u, f.Count("t:Apply"));
}

TEST(PackManager, LoadSurfacesApplyWarnings)
{
    // LoggingParticipant never warns; use a participant that does.
    struct Warner : Draoi::HexWorld::AssetBundle::IWorldAssetParticipant
    {
        Dia::Core::StringCRC Kind() const override { return "w"; }
        Dia::Core::StringCRC PackFormat() const override { return "pack.w"; }
        bool Apply(const Json::Value&, Draoi::HexWorld::AssetBundle::ApplyReport& r) override { r.AddWarning("clamped gale"); return true; }
        Json::Value Capture() const override { return Json::Value(); }
        bool IsReady(uint32_t) const override { return true; }
    } warner;
    BundleLoaderFixture f("w");
    f.registry.Register(&warner);
    f.files.Add("Global/Weather/Packs/a.weather.json", BundleLoaderFixture::Pack("pack.w"));
    PackManager pm(MakeSeams(f));
    std::string err;
    ASSERT_TRUE(pm.Load(PackKind::Weather, "a", err));
    EXPECT_EQ(1, f.CountLogs(BundleLogLevel::Warning));
}

TEST(PackManager, LoadRefusedWithoutParticipant)
{
    BundleLoaderFixture f("e");
    f.files.Add("Global/Ecology/Packs/a.ecology.json", BundleLoaderFixture::Pack("pack.e"));
    PackManager pm(MakeSeams(f));
    std::string err;
    EXPECT_FALSE(pm.Load(PackKind::Ecology, "a", err));
    EXPECT_NE(std::string::npos, err.find("no participant"));
    EXPECT_EQ("", pm.CurrentPack(PackKind::Ecology));
}

TEST(PackManager, LoadRefusedOnBadEnvelopeMissingFileAndBadId)
{
    BundleLoaderFixture f;
    f.files.Add("Global/Weather/Packs/wrong.weather.json", BundleLoaderFixture::Pack("pack.e"));
    f.files.Add("Global/Weather/Packs/new.weather.json", "{\"format\":\"pack.w\",\"version\":99}");
    PackManager pm(MakeSeams(f));
    std::string err;
    EXPECT_FALSE(pm.Load(PackKind::Weather, "wrong", err));
    EXPECT_FALSE(err.empty());
    err.clear();
    EXPECT_FALSE(pm.Load(PackKind::Weather, "new", err));
    EXPECT_FALSE(err.empty());
    err.clear();
    EXPECT_FALSE(pm.Load(PackKind::Weather, "missing", err));
    EXPECT_NE(std::string::npos, err.find("cannot read"));
    err.clear();
    EXPECT_FALSE(pm.Load(PackKind::Weather, "../x", err));
    EXPECT_FALSE(err.empty());
    EXPECT_EQ(0u, f.Applies());
    EXPECT_EQ("", pm.StatusText());
}

TEST(PackManager, ParticipantRefusalSurfacedAndStatusUnchanged)
{
    BundleLoaderFixture f;
    f.weather.RefuseApply("gale out of range");
    f.files.Add("Global/Weather/Packs/a.weather.json", BundleLoaderFixture::Pack("pack.w"));
    PackManager pm(MakeSeams(f));
    std::string err;
    EXPECT_FALSE(pm.Load(PackKind::Weather, "a", err));
    EXPECT_NE(std::string::npos, err.find("gale out of range"));
    EXPECT_EQ("", pm.CurrentPack(PackKind::Weather));
    EXPECT_EQ("", pm.StatusText());
}

TEST(PackManager, ClearAppliesEmptySparsePackAndForgetsCurrent)
{
    BundleLoaderFixture f;
    f.files.Add("Global/Weather/Packs/a.weather.json", BundleLoaderFixture::Pack("pack.w", ",\"gale\":9"));
    PackManager pm(MakeSeams(f));
    std::string err;
    ASSERT_TRUE(pm.Load(PackKind::Weather, "a", err));
    ASSERT_TRUE(pm.Clear(PackKind::Weather, err)) << err;
    ASSERT_EQ(2u, f.weather.mApplied.size());
    const Json::Value& empty = f.weather.mApplied[1];
    EXPECT_EQ(std::string("cow.weather_params"), empty["format"].asString());
    EXPECT_EQ(f.seams.kinds.packVersion, empty["version"].asInt());
    EXPECT_EQ(2u, empty.getMemberNames().size());   // envelope only
    EXPECT_EQ("", pm.CurrentPack(PackKind::Weather));
    EXPECT_EQ("", pm.StatusText());
}

TEST(PackManager, ClearRefusedWithoutParticipantOrOnRefusal)
{
    BundleLoaderFixture f("h");
    PackManager pm(MakeSeams(f));
    std::string err;
    EXPECT_FALSE(pm.Clear(PackKind::Hydro, err));
    EXPECT_NE(std::string::npos, err.find("no participant"));

    BundleLoaderFixture g;
    g.ecology.RefuseApply("nope");
    PackManager pm2(MakeSeams(g));
    err.clear();
    EXPECT_FALSE(pm2.Clear(PackKind::Ecology, err));
    EXPECT_NE(std::string::npos, err.find("nope"));
}

TEST(PackManager, CustomStatusStaysWhileAnyKindHasPack)
{
    BundleLoaderFixture f;
    f.files.Add("Global/Weather/Packs/a.weather.json", BundleLoaderFixture::Pack("pack.w"));
    f.files.Add("Global/Hydrology/Packs/b.hydro.json", BundleLoaderFixture::Pack("pack.h"));
    PackManager pm(MakeSeams(f));
    std::string err;
    ASSERT_TRUE(pm.Load(PackKind::Weather, "a", err));
    ASSERT_TRUE(pm.Load(PackKind::Hydro, "b", err));
    ASSERT_TRUE(pm.Clear(PackKind::Weather, err));
    EXPECT_EQ("custom", pm.StatusText());
    ASSERT_TRUE(pm.Clear(PackKind::Hydro, err));
    EXPECT_EQ("", pm.StatusText());
}

TEST(PackManager, ThreeKindsRouteToTheirOwnParticipantAndFolder)
{
    BundleLoaderFixture f;
    f.files.Add("Global/Weather/Packs/a.weather.json", BundleLoaderFixture::Pack("pack.w"));
    f.files.Add("Global/Ecology/Packs/a.ecology.json", BundleLoaderFixture::Pack("pack.e"));
    f.files.Add("Global/Hydrology/Packs/a.hydro.json", BundleLoaderFixture::Pack("pack.h"));
    PackManager pm(MakeSeams(f));
    std::string err;
    EXPECT_EQ(1u, pm.List(PackKind::Weather).size());
    EXPECT_EQ(1u, pm.List(PackKind::Ecology).size());
    EXPECT_EQ(1u, pm.List(PackKind::Hydro).size());
    ASSERT_TRUE(pm.Load(PackKind::Weather, "a", err));
    ASSERT_TRUE(pm.Load(PackKind::Ecology, "a", err));
    ASSERT_TRUE(pm.Load(PackKind::Hydro, "a", err));
    EXPECT_EQ(1u, f.weather.mApplied.size());
    EXPECT_EQ(1u, f.ecology.mApplied.size());
    EXPECT_EQ(1u, f.hydro.mApplied.size());
}
