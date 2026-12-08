// The validate hook: after cow.worldgen.validate {file}, World Generation tells the asset-bundle module (through
// IWorldValidatedReceiver) whether the file passed, so the catalogue record's `validated` flag follows.
#include <gtest/gtest.h>
#include <Modules/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include "WorldGenAppFixture.h"
#include <Shared/CoWNodeKinds.h>
#include <DraoiHexWorldTerrain/WorldGenSession.h>
#include <Shared/WorldGeneration/CoWTesting/GuaranteeSpecTestHelpers.h>
#include <DraoiHexWorldTerrain/Testing/SessionDrive.h>
#include <DraoiHexWorldTerrain/Testing/TestPlacers.h>

using namespace CoW;
using namespace CoW::WorldGeneration;
using namespace CoW::WorldGeneration::Testing;
using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Testing;

namespace
{
    namespace fs = std::filesystem;

    Json::Value Obj() { return Json::Value(Json::objectValue); }

    struct FakeReceiver : IWorldValidatedReceiver
    {
        struct Call { std::string relPath; bool ok; };
        std::vector<Call> calls;
        bool succeed = true;
        bool SetWorldValidated(const std::string& relPath, bool ok, std::string* error) override
        {
            calls.push_back({ relPath, ok });
            if (!succeed && error) *error = "fake refusal";
            return succeed;
        }
    };

    bool WriteWorldFile(const fs::path& target, uint64_t seed, bool violating)
    {
        TestPlacer hearth("CoW.Site.Hearth", {}, 5);
        CoWSiteRegistry registry;
        TestSession s;
        if (violating)
        {
            if (!registry.Register(&hearth)) return false;
            s.SetSiteRegistry(&registry);
        }
        // A violating world needs the site pass (Regenerate). A passing one is a terrain-only preview (Set): an imported
        // world carries no node-limited excuses, so the WorldLayout guarantee only passes on worlds without regions.
        Json::Value regen = Obj();
        regen["seed"] = static_cast<Json::UInt64>(seed);
        Dia::Maths::RandomStream rng{ 1 };
        if (!(violating ? s.Regenerate(regen) : s.Set(regen))["success"].asBool()) return false;
        for (int i = 0; i < 400 && (s.IsDirty() || s.IsGenerating()); ++i) s.Tick(rng);
        return s.ExportWorldToPath(target.string())["success"].asBool();
    }

    Json::Value FileArgs(const fs::path& file, const fs::path& root)
    {
        Json::Value a = Obj();
        a["file"] = file.string();
        a["root"] = root.string();
        return a;
    }
}

TEST(WorldGenValidateHook, PassingFileNotifiesTheReceiverWithTheRelativePathAndTrue)
{
    WgAppFixture f("hook_ok");
    ASSERT_TRUE(f.Boot());
    FakeReceiver receiver;
    f.wg->SetWorldValidatedReceiver(&receiver);
    fs::create_directories(f.dir / "WorldGen" / "Baked");
    const fs::path good = f.dir / "WorldGen" / "Baked" / "isle.wld.json";
    ASSERT_TRUE(WriteWorldFile(good, 21, false));

    const Json::Value r = f.wg->ValidateWorld(FileArgs(good, f.dir));
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    ASSERT_TRUE(r["ok"].asBool());
    ASSERT_EQ(receiver.calls.size(), 1u);
    EXPECT_EQ(receiver.calls[0].relPath, "WorldGen/Baked/isle.wld.json");
    EXPECT_TRUE(receiver.calls[0].ok);
}

TEST(WorldGenValidateHook, FailingFilePassesFalse)
{
    WgAppFixture f("hook_bad");
    ASSERT_TRUE(f.Boot());
    FakeReceiver receiver;
    f.wg->SetWorldValidatedReceiver(&receiver);
    const fs::path bad = f.dir / "bad.wld.json";
    ASSERT_TRUE(WriteWorldFile(bad, 12, true));

    const Json::Value r = f.wg->ValidateWorld(FileArgs(bad, f.dir));
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    ASSERT_FALSE(r["ok"].asBool());
    ASSERT_EQ(receiver.calls.size(), 1u);
    EXPECT_EQ(receiver.calls[0].relPath, "bad.wld.json");
    EXPECT_FALSE(receiver.calls[0].ok);
}

TEST(WorldGenValidateHook, NoRootPassesTheFileName)
{
    WgAppFixture f("hook_noroot");
    ASSERT_TRUE(f.Boot());
    FakeReceiver receiver;
    f.wg->SetWorldValidatedReceiver(&receiver);
    const fs::path good = f.dir / "isle.wld.json";
    ASSERT_TRUE(WriteWorldFile(good, 21, false));
    Json::Value a = Obj();
    a["file"] = good.string();
    ASSERT_TRUE(f.wg->ValidateWorld(a)["success"].asBool());
    ASSERT_EQ(receiver.calls.size(), 1u);
    EXPECT_EQ(receiver.calls[0].relPath, "isle.wld.json");
}

TEST(WorldGenValidateHook, NoArgFormNeverNotifies)
{
    WgAppFixture f("hook_noarg");
    ASSERT_TRUE(f.Boot());
    f.Pump(6);
    FakeReceiver receiver;
    f.wg->SetWorldValidatedReceiver(&receiver);
    ASSERT_TRUE(f.wg->ValidateWorld(Obj())["success"].asBool());
    EXPECT_TRUE(receiver.calls.empty());
}

TEST(WorldGenValidateHook, FilesThatDoNotLoadNeverNotify)
{
    WgAppFixture f("hook_load_fail");
    ASSERT_TRUE(f.Boot());
    FakeReceiver receiver;
    f.wg->SetWorldValidatedReceiver(&receiver);
    const fs::path garbage = f.dir / "garbage.wld.json";
    { std::ofstream(garbage) << "{ not json"; }
    EXPECT_FALSE(f.wg->ValidateWorld(FileArgs(garbage, f.dir))["success"].asBool());
    EXPECT_FALSE(f.wg->ValidateWorld(FileArgs(f.dir / "nope.wld.json", f.dir))["success"].asBool());
    EXPECT_TRUE(receiver.calls.empty());
}

TEST(WorldGenValidateHook, NoReceiverMeansNoCallAndNoError)
{
    WgAppFixture f("hook_none");
    ASSERT_TRUE(f.Boot());   // no HexWorldAssetBundleModule in this application, no receiver installed
    const fs::path good = f.dir / "isle.wld.json";
    ASSERT_TRUE(WriteWorldFile(good, 21, false));
    const Json::Value r = f.wg->ValidateWorld(FileArgs(good, f.dir));
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_TRUE(r["ok"].asBool());
    EXPECT_FALSE(r.isMember("error"));
}

TEST(WorldGenValidateHook, AReceiverRefusalDoesNotFailTheValidateReply)
{
    WgAppFixture f("hook_refuse");
    ASSERT_TRUE(f.Boot());
    FakeReceiver receiver;
    receiver.succeed = false;
    f.wg->SetWorldValidatedReceiver(&receiver);
    const fs::path good = f.dir / "isle.wld.json";
    ASSERT_TRUE(WriteWorldFile(good, 21, false));
    const Json::Value r = f.wg->ValidateWorld(FileArgs(good, f.dir));
    ASSERT_TRUE(r["success"].asBool()) << r.toStyledString();
    EXPECT_TRUE(r["ok"].asBool());
    EXPECT_EQ(receiver.calls.size(), 1u);
}
