#include <gtest/gtest.h>
#include <DraoiHexWorldAssetBundle/CheckBundle.h>
#include <DraoiHexWorldAssetBundle/ParticipantRegistry.h>
#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
#include <DraoiHexWorldAssetBundle/Testing/FakeBundleFileSource.h>
#include <DraoiHexWorldAssetBundle/Testing/FakeParticipant.h>
#include <DiaCore/Json/external/json/json.h>

#include <string>

using namespace Draoi::HexWorld::AssetBundle;
using Draoi::HexWorld::AssetBundle::Testing::FakeBundleFileSource;
using Draoi::HexWorld::AssetBundle::Testing::FakeParticipant;

namespace
{
    const char* kBakedTerrain = "{\"cells\":[1,2,3]}";

    struct Fixture
    {
        FakeBundleFileSource files;
        FakeParticipant terrain{ "t" };
        FakeParticipant weather{ "w", "pack.w" };
        FakeParticipant ecology{ "e", "pack.e" };
        FakeParticipant hydro{ "h", "pack.h" };
        FakeParticipant start{ "s" };
        ParticipantRegistry registry;
        PartKinds kinds;

        Fixture()
        {
            registry.Register(&terrain);
            registry.Register(&weather);
            registry.Register(&ecology);
            registry.Register(&hydro);
            registry.Register(&start);
            kinds.terrain = "t";
            kinds.weather = "w";
            kinds.ecology = "e";
            kinds.hydro = "h";
            kinds.startState = "s";
        }

        void Bundle(const std::string& body, const char* id = "isle")
        {
            files.Add(std::string("Worlds/") + id + ".cowworld",
                "{\"format\":\"cow.world_bundle\",\"version\":1,\"displayName\":\"Isle\"," + body + "}");
        }

        CheckBundleResult Run(const std::string& id = "isle")
        {
            return CheckBundle(files, id, registry, kinds, "Worlds");
        }
    };

    std::string Pack(const char* fmt, int version, const std::string& extra = "")
    {
        return std::string("{\"format\":\"") + fmt + "\",\"version\":" + std::to_string(version)
            + (extra.empty() ? "" : "," + extra) + "}";
    }

    std::string HashOf(const char* json)
    {
        Json::Value v; Json::Reader r; r.parse(json, v);
        return WorldContentHash(v);
    }
}

TEST(TestCheckBundle, HappyPathAllParts)
{
    Fixture f;
    f.Bundle("\"terrain\":{\"baked\":\"Worlds/t.terrain\"},\"weather\":\"Worlds/w.pack\",\"ecology\":\"Worlds/e.pack\","
             "\"hydro\":\"Worlds/h.pack\",\"startState\":\"Worlds/s.state\"");
    f.files.Add("Worlds/t.terrain", kBakedTerrain);
    f.files.Add("Worlds/w.pack", Pack("pack.w", 1));
    f.files.Add("Worlds/e.pack", Pack("pack.e", 1));
    f.files.Add("Worlds/h.pack", Pack("pack.h", 1));
    f.files.Add("Worlds/s.state", "{\"world\":{\"hash\":\"" + HashOf(kBakedTerrain) + "\"},\"cells\":[]}");
    const auto r = f.Run();
    ASSERT_TRUE(r.ok) << (r.errors.empty() ? "" : r.errors[0]);
    EXPECT_TRUE(r.errors.empty());
    EXPECT_TRUE(r.warnings.empty());
    EXPECT_TRUE(r.hasWeather);
    EXPECT_TRUE(r.hasEcology);
    EXPECT_TRUE(r.hasHydro);
    EXPECT_TRUE(r.hasStartState);
    EXPECT_FALSE(r.startStateDropped);
    EXPECT_TRUE(r.terrainJson.isMember("cells"));
    EXPECT_EQ(r.spec.displayName, "Isle");
}

TEST(TestCheckBundle, MissingBundleFile)
{
    Fixture f;
    const auto r = f.Run();
    EXPECT_FALSE(r.ok);
    EXPECT_FALSE(r.errors.empty());
}

TEST(TestCheckBundle, MissingPartFile)
{
    Fixture f;
    f.Bundle("\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"},\"weather\":\"Worlds/w.pack\"");
    const auto r = f.Run();
    EXPECT_FALSE(r.ok);
    EXPECT_FALSE(r.errors.empty());
}

TEST(TestCheckBundle, MissingBakedTerrainFile)
{
    Fixture f;
    f.Bundle("\"terrain\":{\"baked\":\"Worlds/t.terrain\"}");
    EXPECT_FALSE(f.Run().ok);
}

TEST(TestCheckBundle, TooNewBundle)
{
    Fixture f;
    f.files.Add("Worlds/isle.cowworld",
        "{\"format\":\"cow.world_bundle\",\"version\":99,\"displayName\":\"x\",\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"}}");
    const auto r = f.Run();
    EXPECT_FALSE(r.ok);
    EXPECT_FALSE(r.errors.empty());
}

TEST(TestCheckBundle, WrongFormatPackRejected)
{
    Fixture f;
    f.Bundle("\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"},\"weather\":\"Worlds/w.pack\"");
    f.files.Add("Worlds/w.pack", Pack("pack.other", 1));
    const auto r = f.Run();
    EXPECT_FALSE(r.ok);
    EXPECT_FALSE(r.errors.empty());
}

TEST(TestCheckBundle, TooNewPackRejected)
{
    Fixture f;
    f.Bundle("\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"},\"weather\":\"Worlds/w.pack\"");
    f.files.Add("Worlds/w.pack", Pack("pack.w", 5));
    EXPECT_FALSE(f.Run().ok);
}

TEST(TestCheckBundle, OlderPackLoads)
{
    Fixture f;
    f.kinds.packVersion = 3;
    f.Bundle("\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"},\"weather\":\"Worlds/w.pack\"");
    f.files.Add("Worlds/w.pack", Pack("pack.w", 2));
    const auto r = f.Run();
    EXPECT_TRUE(r.ok);
    EXPECT_TRUE(r.hasWeather);
}

TEST(TestCheckBundle, StartStateOnPresetTerrainErrors)
{
    Fixture f;
    f.Bundle("\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"},\"startState\":\"Worlds/s.state\"");
    f.files.Add("Worlds/s.state", "{\"world\":{\"hash\":\"abc\"}}");
    const auto r = f.Run();
    EXPECT_FALSE(r.ok);
    EXPECT_FALSE(r.hasStartState);
}

TEST(TestCheckBundle, HashMismatchWarnsAndDropsStartState)
{
    Fixture f;
    f.Bundle("\"terrain\":{\"baked\":\"Worlds/t.terrain\"},\"startState\":\"Worlds/s.state\"");
    f.files.Add("Worlds/t.terrain", kBakedTerrain);
    f.files.Add("Worlds/s.state", "{\"world\":{\"hash\":\"deadbeef\"}}");
    const auto r = f.Run();
    EXPECT_TRUE(r.ok);
    EXPECT_FALSE(r.warnings.empty());
    EXPECT_TRUE(r.startStateDropped);
    EXPECT_FALSE(r.hasStartState);
}

TEST(TestCheckBundle, HashMatchKeepsStartState)
{
    Fixture f;
    f.Bundle("\"terrain\":{\"baked\":\"Worlds/t.terrain\"},\"startState\":\"Worlds/s.state\"");
    f.files.Add("Worlds/t.terrain", kBakedTerrain);
    f.files.Add("Worlds/s.state", "{\"world\":{\"hash\":\"" + HashOf(kBakedTerrain) + "\"}}");
    const auto r = f.Run();
    EXPECT_TRUE(r.ok);
    EXPECT_TRUE(r.hasStartState);
    EXPECT_FALSE(r.startStateDropped);
}

TEST(TestCheckBundle, MissingParticipantWarnsAndSkipsPack)
{
    Fixture f;
    FakeParticipant other{ "x", "pack.x" };
    ParticipantRegistry reg;
    reg.Register(&f.terrain);
    f.Bundle("\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"},\"weather\":\"Worlds/w.pack\"");
    f.files.Add("Worlds/w.pack", Pack("pack.w", 1));
    const auto r = CheckBundle(f.files, "isle", reg, f.kinds, "Worlds");
    EXPECT_TRUE(r.ok);
    EXPECT_FALSE(r.hasWeather);
    ASSERT_FALSE(r.warnings.empty());
    EXPECT_NE(r.warnings[0].find("no participant"), std::string::npos);
}

TEST(TestCheckBundle, BadIdRejected)
{
    Fixture f;
    EXPECT_FALSE(f.Run("").ok);
    EXPECT_FALSE(f.Run("a/b").ok);
    EXPECT_FALSE(f.Run("a\\b").ok);
    EXPECT_FALSE(f.Run("..").ok);
    EXPECT_FALSE(f.Run("a..b").ok);
}

TEST(TestCheckBundle, BasedOnRecordedAndEmptyWhenAbsent)
{
    Fixture f;
    f.Bundle("\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"},\"weather\":\"Worlds/w.pack\",\"ecology\":\"Worlds/e.pack\"");
    f.files.Add("Worlds/w.pack", Pack("pack.w", 1, "\"basedOn\":\"abc123\""));
    f.files.Add("Worlds/e.pack", Pack("pack.e", 1, "\"basedOn\":7"));
    const auto r = f.Run();
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.weatherBasedOn, "abc123");
    EXPECT_EQ(r.ecologyBasedOn, "");
    EXPECT_EQ(r.hydroBasedOn, "");
}

TEST(TestCheckBundle, SelfReferencingPartErrors)
{
    Fixture f;
    f.Bundle("\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"},\"weather\":\"Worlds/isle.cowworld\"");
    EXPECT_FALSE(f.Run().ok);
}

TEST(TestCheckBundle, NeverCallsApply)
{
    Fixture f;
    f.Bundle("\"terrain\":{\"baked\":\"Worlds/t.terrain\"},\"weather\":\"Worlds/w.pack\",\"startState\":\"Worlds/s.state\"");
    f.files.Add("Worlds/t.terrain", kBakedTerrain);
    f.files.Add("Worlds/w.pack", Pack("pack.w", 1));
    f.files.Add("Worlds/s.state", "{\"world\":{\"hash\":\"" + HashOf(kBakedTerrain) + "\"}}");
    ASSERT_TRUE(f.Run().ok);
    EXPECT_TRUE(f.terrain.mCalls.empty());
    EXPECT_TRUE(f.weather.mCalls.empty());
    EXPECT_TRUE(f.ecology.mCalls.empty());
    EXPECT_TRUE(f.hydro.mCalls.empty());
    EXPECT_TRUE(f.start.mCalls.empty());
}
