// deploy-and-aliases row 12: pack.list / pack.load / bundle.list / terrain.list / startstate.load read through the
// AssetLocator (via LocatorBundleFileSource), so a file created in the source tree after start is seen with no pipeline run.
#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/LocatorBundleFileSource.h>
#include <Modules/HexWorldAssetBundle/Testing/AssetLocatorFakes.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>
#include <Modules/HexWorldAssetBundle/Testing/ManagerFakes.h>
#include <Modules/HexWorldAssetBundle/WorldAssetKinds.h>
#include <Modules/HexWorldAssetBundle/WorldBundleCommands.h>

#include <DiaAPI/CommandRegistry/CommandRegistry.h>

using namespace CoW;
using namespace CoW::Testing;

namespace
{
    bool Ok(const Json::Value& r) { return r["success"].asBool(); }

    // Same wiring as WorldCommandRig, but every file read goes through a locator over a fake source + deployed tree.
    struct LocatorRig
    {
        BundleLoaderFixture f;
        FakeAssetFileSystem fs;
        AssetLocator locator;
        LocatorBundleFileSource files;
        FakeTerrainInfo terrainInfo;
        FakeSessionFiles sessionFiles;
        std::unique_ptr<BundleLoader> loader;
        std::unique_ptr<PackManager> packs;
        std::unique_ptr<StartStateManager> startState;
        std::unique_ptr<SessionHint> hint;
        std::unique_ptr<WorldBundleCommands> commands;

        explicit LocatorRig(bool withSource = true)
            : locator(fs, withSource ? "src" : "", "world")
        {
            files.SetLocator(&locator);
            if (Dia::API::IsInitialized()) Dia::API::Shutdown();
            Dia::API::Initialize();
            terrainInfo.hash = BundleLoaderFixture::HashOfTerrain();

            f.seams.files = &files;
            f.seams.bundleFolder = WorldBundleCommandSeams().bundleFolder;
            loader.reset(new BundleLoader(f.seams));
            PackManagerSeams ps;
            ps.files = &files; ps.registry = &f.registry; ps.kinds = f.seams.kinds; ps.log = f.seams.log;
            packs.reset(new PackManager(ps));
            StartStateSeams ss;
            ss.files = &files; ss.registry = &f.registry; ss.kinds = f.seams.kinds; ss.terrain = &terrainInfo; ss.log = f.seams.log;
            startState.reset(new StartStateManager(ss));
            hint.reset(new SessionHint(sessionFiles, f.clock.Fn()));

            WorldBundleCommandSeams cs;
            cs.loader = loader.get(); cs.packs = packs.get(); cs.startState = startState.get(); cs.hint = hint.get();
            cs.files = &files; cs.registry = &f.registry; cs.kinds = f.seams.kinds;
            cs.stageName = []() { return std::string("WeatherTestbed"); };
            cs.log = f.seams.log;
            commands.reset(new WorldBundleCommands(cs));
            commands->Register();
        }
        ~LocatorRig()
        {
            commands.reset();
            if (Dia::API::IsInitialized()) Dia::API::Shutdown();
        }
        Json::Value RunArgs(const char* name, std::initializer_list<const char*> args)
        {
            Json::Value p(Json::objectValue);
            Json::Value a(Json::arrayValue);
            for (const char* s : args) a.append(s);
            p["args"] = a;
            return Dia::API::ExecuteCommandJson(Dia::Core::StringCRC(name), p);
        }
        Json::Value Run(const char* name) { return Dia::API::ExecuteCommandJson(Dia::Core::StringCRC(name), Json::Value(Json::objectValue)); }
    };

    const char* kSrcWeather = "src/Global/Weather/Packs/";
    const char* kDepWeather = "world/Weather/Packs/";
}

TEST(TestAssetLocatorLoaderIntegration, PackCreatedInSourceAfterStartIsListedAndLoadable)
{
    LocatorRig r;
    EXPECT_EQ(0u, r.RunArgs("cow.world.pack.list", { "weather" })["data"]["packs"].size());
    r.fs.AddFile(std::string(kSrcWeather) + "harsh.weather.json", BundleLoaderFixture::Pack("pack.w", ",\"displayName\":\"Harsh\""));

    const Json::Value list = r.RunArgs("cow.world.pack.list", { "weather" });
    ASSERT_TRUE(Ok(list)) << list.toStyledString();
    ASSERT_EQ(1u, list["data"]["packs"].size());
    EXPECT_EQ("harsh", list["data"]["packs"][0]["id"].asString());
    EXPECT_EQ("Harsh", list["data"]["packs"][0]["displayName"].asString());

    const Json::Value load = r.RunArgs("cow.world.pack.load", { "weather", "harsh" });
    ASSERT_TRUE(Ok(load)) << load.toStyledString();
    EXPECT_EQ(1u, r.f.weather.mApplied.size());
    EXPECT_EQ("harsh", r.packs->CurrentPack(PackKind::Weather));
}

TEST(TestAssetLocatorLoaderIntegration, DeployedOnlyPackListsWithNoSourceTree)
{
    LocatorRig r(false);
    r.fs.AddFile(std::string(kDepWeather) + "calm.weather.json", BundleLoaderFixture::Pack("pack.w"));
    const Json::Value list = r.RunArgs("cow.world.pack.list", { "weather" });
    ASSERT_TRUE(Ok(list)) << list.toStyledString();
    ASSERT_EQ(1u, list["data"]["packs"].size());
    EXPECT_EQ("calm", list["data"]["packs"][0]["id"].asString());
    EXPECT_TRUE(Ok(r.RunArgs("cow.world.pack.load", { "weather", "calm" })));
    EXPECT_EQ(0u, r.fs.OpensUnder("src"));   // no source root: that tree is never touched
}

TEST(TestAssetLocatorLoaderIntegration, SourceAndDeployedPacksUnionWithSourceWinning)
{
    LocatorRig r;
    r.fs.AddFile(std::string(kDepWeather) + "a.weather.json", BundleLoaderFixture::Pack("pack.w", ",\"displayName\":\"Deployed A\""));
    r.fs.AddFile(std::string(kSrcWeather) + "a.weather.json", BundleLoaderFixture::Pack("pack.w", ",\"displayName\":\"Source A\""));
    r.fs.AddFile(std::string(kDepWeather) + "b.weather.json", BundleLoaderFixture::Pack("pack.w"));
    const Json::Value list = r.RunArgs("cow.world.pack.list", { "weather" });
    ASSERT_EQ(2u, list["data"]["packs"].size());
    EXPECT_EQ("Source A", list["data"]["packs"][0]["displayName"].asString());
    EXPECT_EQ("b", list["data"]["packs"][1]["id"].asString());
}

TEST(TestAssetLocatorLoaderIntegration, EcologyAndHydroPacksUseTheirOwnFolders)
{
    LocatorRig r;
    r.fs.AddFile("src/Global/Ecology/Packs/lush.ecology.json", BundleLoaderFixture::Pack("pack.e"));
    r.fs.AddFile("world/Hydrology/Packs/wet.hydro.json", BundleLoaderFixture::Pack("pack.h"));
    EXPECT_EQ("lush", r.RunArgs("cow.world.pack.list", { "ecology" })["data"]["packs"][0]["id"].asString());
    EXPECT_EQ("wet", r.RunArgs("cow.world.pack.list", { "hydro" })["data"]["packs"][0]["id"].asString());
    EXPECT_EQ(0u, r.RunArgs("cow.world.pack.list", { "weather" })["data"]["packs"].size());
}

TEST(TestAssetLocatorLoaderIntegration, BundleListAndTerrainListReadThroughLocator)
{
    LocatorRig r;
    r.fs.AddFile("src/Global/Worlds/isle.cowworld", "{\"displayName\":\"Isle\"}");
    r.fs.AddFile("world/WorldGen/Baked/alpha.wld.json", "{\"cells\":[1],\"origin\":\"generated\",\"size\":64}");
    const Json::Value b = r.Run("cow.world.bundle.list");
    ASSERT_TRUE(Ok(b)) << b.toStyledString();
    EXPECT_NE(std::string::npos, b.toStyledString().find("Isle"));
    const Json::Value t = r.Run("cow.world.terrain.list");
    ASSERT_TRUE(Ok(t)) << t.toStyledString();
    EXPECT_NE(std::string::npos, t.toStyledString().find("alpha"));
}

TEST(TestAssetLocatorLoaderIntegration, StartStateLoadReadsThroughLocator)
{
    LocatorRig r;
    r.fs.AddFile("src/Global/Ecology/StartStates/s1.ecostate.json",
        std::string("{\"format\":\"cow.ecology_start\",\"version\":1,\"world\":{\"hash\":\"") + r.terrainInfo.hash + "\"},\"cells\":[]}");
    std::string error;
    EXPECT_TRUE(r.startState->Load("s1", error)) << error;
    std::string missing;
    EXPECT_FALSE(r.startState->Load("nope", missing));
    EXPECT_NE(std::string::npos, missing.find("cannot read start state"));
}

TEST(TestAssetLocatorLoaderIntegration, AdapterListMatchesRealSourceShapeAndRejectsEscapes)
{
    LocatorRig r;
    r.fs.AddFile("world/Weather/Packs/b.weather.json", "{}");
    r.fs.AddFile("src/Global/Weather/Packs/a.weather.json", "{}");
    const std::vector<std::string> names = r.files.List("Global/Weather/Packs");
    ASSERT_EQ(2u, names.size());
    EXPECT_EQ("Global/Weather/Packs/a.weather.json", names[0]);   // folder + "/" + file name, sorted
    EXPECT_EQ("Global/Weather/Packs/b.weather.json", names[1]);
    std::string text;
    EXPECT_TRUE(r.files.Read("Global/Weather/Packs/a.weather.json", text));
    EXPECT_FALSE(r.files.Read("Global/../secret.json", text));
    EXPECT_TRUE(r.files.List("Global/../x").empty());
}
