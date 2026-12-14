// HexWorldTestWorlds: cow.world.testworld.list / .bake. Registration through the SimCommandSet kit on the fake host, and the
// handlers on a real TestWorldBaker over a temp source tree.
#include <gtest/gtest.h>

#include <World/AssetBundle/TestWorldBaker.h>
#include <World/AssetBundle/TestWorldCommands.h>
#include <World/AssetBundle/Testing/TestWorldBakeRig.h>
#include <Shared/Debug/Testing/FakeSimCommandHost.h>

#include <DiaDebugServer/SimHelpInfo.h>

#include <cstring>
#include <filesystem>

using namespace CoW;
using namespace CoW::Testing::TestWorldRig;
namespace fs = std::filesystem;

namespace
{
struct Rig
{
    SourceTree tree;
    CountingTerrainBaker terrainBaker;
    TestWorldBaker baker;
    Draoi::HexWorld::WorldStructure world = MakeBakeableWorld();
    AcceptedWorld accepted = AcceptedFor(world, "highlands", 2);
    std::string notReady;   // non-empty: the accepted-world seam refuses with this
    TestWorldCommands commands;

    explicit Rig(const char* name)
        : tree(name), baker(terrainBaker, tree.Source()),
          commands(baker, [this](AcceptedWorld& out, std::string& why) {
              if (!notReady.empty()) { why = notReady; return false; }
              out = accepted;
              return true;
          })
    {
    }

    static Json::Value Args(const char* id, int overwrite = -1)   // overwrite: -1 absent, 0 false, 1 true
    {
        Json::Value a(Json::objectValue);
        if (id) a["id"] = id;
        if (overwrite >= 0) a["overwrite"] = overwrite != 0;
        return a;
    }
};

// A host that keeps the registered help so the limits can be checked.
struct RecordingHost : Debug::ISimCommandHost
{
    using EntryKind = Debug::EntryKind;
    struct Entry { Dia::Core::StringCRC name; EntryKind kind; Dia::DebugServer::SimHelpInfo help; Handler handler; };
    std::vector<Entry> entries;
    bool RegisterQuery(const Dia::Core::StringCRC& n, const Dia::DebugServer::SimHelpInfo& h, Handler f) override { entries.push_back({ n, EntryKind::kQuery, h, f }); return true; }
    bool RegisterCommand(const Dia::Core::StringCRC& n, const Dia::DebugServer::SimHelpInfo& h, Handler f) override { entries.push_back({ n, EntryKind::kCommand, h, f }); return true; }
    bool Unregister(const Dia::Core::StringCRC&, EntryKind) override { return true; }
};

bool Has(const std::string& text, const char* needle) { return text.find(needle) != std::string::npos; }
}

TEST(HexWorldTestWorldsCommands, RegistersListAsAQueryAndBakeAsACommandAllOrNothing)
{
    Rig r("twc_register");
    Debug::Testing::FakeSimCommandHost host;
    ASSERT_TRUE(r.commands.Register(host));
    EXPECT_TRUE(r.commands.IsRegistered());
    ASSERT_EQ(host.regCount, 2u);
    EXPECT_EQ(host.regNames[0], Dia::Core::StringCRC("cow.world.testworld.list"));
    EXPECT_EQ(host.regKinds[0], Debug::EntryKind::kQuery);
    EXPECT_EQ(host.regNames[1], Dia::Core::StringCRC("cow.world.testworld.bake"));
    EXPECT_EQ(host.regKinds[1], Debug::EntryKind::kCommand);

    r.commands.Unregister();
    EXPECT_FALSE(r.commands.IsRegistered());
    EXPECT_EQ(host.unregCount, 2u);
}

TEST(HexWorldTestWorldsCommands, ASecondRegistrationFailureRollsTheFirstBack)
{
    Rig r("twc_rollback");
    Debug::Testing::FakeSimCommandHost host;
    host.failOnNth = 2;
    EXPECT_FALSE(r.commands.Register(host));
    EXPECT_FALSE(r.commands.IsRegistered());
    EXPECT_EQ(host.regCount, 1u);
    EXPECT_EQ(host.unregCount, 1u) << "the list entry is unregistered again";
    EXPECT_EQ(host.unregNames[0], Dia::Core::StringCRC("cow.world.testworld.list"));
}

TEST(HexWorldTestWorldsCommands, FirstRegistrationFailureLeavesNothingRegistered)
{
    Rig r("twc_rollback1");
    Debug::Testing::FakeSimCommandHost host;
    host.failOnNth = 1;
    EXPECT_FALSE(r.commands.Register(host));
    EXPECT_EQ(host.regCount, 0u);
    EXPECT_EQ(host.unregCount, 0u);
    EXPECT_FALSE(r.commands.IsRegistered());
}

TEST(HexWorldTestWorldsCommands, HelpHasDescriptionCategoryOwnerParamsAndFitsTheSimHelpLimits)
{
    RecordingHost host;   // before the rig: the commands unregister through it when the rig goes
    Rig r("twc_help");
    ASSERT_TRUE(r.commands.Register(host));
    ASSERT_EQ(host.entries.size(), 2u);
    for (const RecordingHost::Entry& e : host.entries)
    {
        ASSERT_NE(e.help.meta.description, nullptr);
        EXPECT_GT(std::strlen(e.help.meta.description), 0u);
        EXPECT_LE(std::strlen(e.help.meta.description), Dia::DebugServer::kSimHelpMaxDescription) << e.name.AsChar();
        EXPECT_STREQ(e.help.meta.category, "cow.world");
        EXPECT_STREQ(e.help.meta.owner, "HexWorldAssetBundleModule");
        EXPECT_LE(std::strlen(e.name.AsChar()), 192u);
    }
    const Dia::DebugServer::SimHelpInfo& bake = host.entries[1].help;
    ASSERT_EQ(bake.meta.paramCount, 2u);
    EXPECT_STREQ(bake.meta.params[0].name, "id");
    EXPECT_TRUE(bake.meta.params[0].required);
    EXPECT_STREQ(bake.meta.params[1].name, "overwrite");
    EXPECT_FALSE(bake.meta.params[1].required);
    for (unsigned i = 0; i < bake.meta.paramCount; ++i)
        EXPECT_LE(std::strlen(bake.meta.params[i].description), Dia::DebugServer::kSimHelpMaxParamDescription);
    // The bake help documents the sequence that loads a recipe.
    EXPECT_TRUE(Has(bake.meta.description, "preset.load")) << bake.meta.description;
    EXPECT_TRUE(Has(bake.meta.description, "set_size")) << bake.meta.description;
    EXPECT_TRUE(Has(bake.meta.description, "regenerate")) << bake.meta.description;
    EXPECT_TRUE(host.entries[0].help.meta.noArgs);
}

TEST(HexWorldTestWorldsCommands, ListShowsEveryRecipeWithPrechecksBakedFlagHashAndLoadSequence)
{
    Rig r("twc_list");
    const Json::Value out = r.commands.HandleList(Json::Value(Json::objectValue));
    ASSERT_TRUE(out["success"].asBool());
    ASSERT_EQ(out["worlds"].size(), 2u);
    const Json::Value& coast = out["worlds"][0u];
    EXPECT_EQ(coast["id"].asString(), "coast_range");
    EXPECT_EQ(coast["preset"].asString(), "highlands");
    EXPECT_EQ(coast["seed"].asUInt64(), 2u);
    EXPECT_EQ(coast["size"].asString(), "Small");
    ASSERT_EQ(coast["prechecks"].size(), 4u);
    EXPECT_EQ(coast["prechecks"][0u].asString(), "ocean_present");
    EXPECT_FALSE(coast["baked"].asBool());
    EXPECT_EQ(coast["terrainHash"].asString(), "");
    EXPECT_TRUE(Has(coast["loadSequence"].asString(), "\"seed\":2")) << coast["loadSequence"].asString();
    EXPECT_EQ(out["worlds"][1u]["id"].asString(), "dry_interior");
    EXPECT_EQ(out["worlds"][1u]["prechecks"].size(), 1u);
}

TEST(HexWorldTestWorldsCommands, ListAfterABakeShowsBakedAndTheRecordedHash)
{
    Rig r("twc_list_baked");
    const Json::Value bake = r.commands.HandleBake(Rig::Args("coast_range", 1));
    ASSERT_TRUE(bake["success"].asBool()) << bake.toStyledString();
    const Json::Value out = r.commands.HandleList(Json::Value(Json::objectValue));
    EXPECT_TRUE(out["worlds"][0u]["baked"].asBool());
    EXPECT_EQ(out["worlds"][0u]["terrainHash"].asString(), bake["newHash"].asString());
    EXPECT_FALSE(out["worlds"][1u]["baked"].asBool());
}

TEST(HexWorldTestWorldsCommands, BakeSuccessReturnsOldAndNewHashPathsPrechecksAndWind)
{
    Rig r("twc_bake_ok");
    const Json::Value out = r.commands.HandleBake(Rig::Args("coast_range", 1));
    ASSERT_TRUE(out["success"].asBool()) << out.toStyledString();
    EXPECT_EQ(out["id"].asString(), "coast_range");
    EXPECT_EQ(out["oldHash"].asString(), "");
    EXPECT_EQ(out["newHash"].asString().size(), 16u);
    EXPECT_TRUE(Has(out["bakedPath"].asString(), "coast_range.wld.json"));
    EXPECT_TRUE(Has(out["bundlePath"].asString(), "coast_range.cowworld"));
    ASSERT_EQ(out["prechecks"].size(), 4u);
    for (const Json::Value& p : out["prechecks"])
    {
        EXPECT_TRUE(p["passed"].asBool()) << p.toStyledString();
        EXPECT_TRUE(p.isMember("measured"));
        EXPECT_TRUE(p.isMember("margin"));
    }
    EXPECT_NEAR(out["windRadians"].asDouble(), 1.5707963, 1e-3);
    EXPECT_FALSE(out["windEastWestTie"].asBool());
    EXPECT_TRUE(fs::exists(r.tree.Baked("coast_range")));

    const Json::Value again = r.commands.HandleBake(Rig::Args("coast_range", 1));
    ASSERT_TRUE(again["success"].asBool()) << again.toStyledString();
    EXPECT_EQ(again["oldHash"].asString(), out["newHash"].asString());
}

TEST(HexWorldTestWorldsCommands, BakeUnknownIdNamesTheIdField)
{
    Rig r("twc_unknown");
    const Json::Value out = r.commands.HandleBake(Rig::Args("moon"));
    EXPECT_FALSE(out["success"].asBool());
    EXPECT_EQ(out["field"].asString(), "id");
    EXPECT_TRUE(Has(out["error"].asString(), "id:")) << out["error"].asString();
    EXPECT_TRUE(Has(out["error"].asString(), "moon"));
    EXPECT_TRUE(Has(out["error"].asString(), "coast_range, dry_interior"));
    EXPECT_EQ(r.terrainBaker.calls, 0);
}

TEST(HexWorldTestWorldsCommands, BakeMissingOrWrongTypedArgumentsNameTheField)
{
    Rig r("twc_args");
    Json::Value out = r.commands.HandleBake(Rig::Args(nullptr));
    EXPECT_FALSE(out["success"].asBool());
    EXPECT_EQ(out["field"].asString(), "id");

    Json::Value numeric(Json::objectValue);
    numeric["id"] = 5;
    out = r.commands.HandleBake(numeric);
    EXPECT_EQ(out["field"].asString(), "id");

    Json::Value badOverwrite = Rig::Args("coast_range");
    badOverwrite["overwrite"] = "yes";
    out = r.commands.HandleBake(badOverwrite);
    EXPECT_FALSE(out["success"].asBool());
    EXPECT_EQ(out["field"].asString(), "overwrite");

    out = r.commands.HandleBake(Json::Value(Json::arrayValue));
    EXPECT_FALSE(out["success"].asBool());
    EXPECT_EQ(out["field"].asString(), "args");
    EXPECT_EQ(r.terrainBaker.calls, 0);
}

TEST(HexWorldTestWorldsCommands, BakeWhileGenerationIsNotReadyRefusesNamingTheWorldField)
{
    Rig r("twc_notready");
    r.notReady = "World Generation is still generating";
    const Json::Value out = r.commands.HandleBake(Rig::Args("coast_range", 1));
    EXPECT_FALSE(out["success"].asBool());
    EXPECT_EQ(out["field"].asString(), "world");
    EXPECT_TRUE(Has(out["error"].asString(), "still generating"));
    EXPECT_EQ(r.terrainBaker.calls, 0);
}

TEST(HexWorldTestWorldsCommands, BakeOfAWorldThatIsNotTheRecipeIsRefusedWithTheLoadSequence)
{
    Rig r("twc_provenance");
    r.accepted = AcceptedFor(r.world, "archipelago", 7);
    const Json::Value out = r.commands.HandleBake(Rig::Args("coast_range", 1));
    EXPECT_FALSE(out["success"].asBool());
    EXPECT_EQ(out["field"].asString(), "world");
    EXPECT_TRUE(Has(out["error"].asString(), "archipelago"));
    EXPECT_TRUE(Has(out["error"].asString(), "cow.worldgen.preset.load"));
    EXPECT_FALSE(fs::exists(r.tree.Baked("coast_range")));
}

TEST(HexWorldTestWorldsCommands, BakeWithAFailingPrecheckReturnsTheResultsAndWritesNothing)
{
    Rig r("twc_precheck");
    r.world = MakeBakeableWorld(0.30f, false, true);
    r.accepted = AcceptedFor(r.world, "highlands", 2);
    const Json::Value out = r.commands.HandleBake(Rig::Args("coast_range", 1));
    EXPECT_FALSE(out["success"].asBool());
    EXPECT_EQ(out["field"].asString(), "prechecks");
    ASSERT_EQ(out["prechecks"].size(), 4u);
    EXPECT_EQ(out["prechecks"][0u]["id"].asString(), "ocean_present");
    EXPECT_FALSE(out["prechecks"][0u]["passed"].asBool());
    EXPECT_LT(out["prechecks"][0u]["margin"].asDouble(), 0.0);
    EXPECT_FALSE(out["bakedWritten"].asBool());
    EXPECT_FALSE(fs::exists(r.tree.Baked("coast_range")));
    EXPECT_EQ(r.terrainBaker.calls, 0);
}

TEST(HexWorldTestWorldsCommands, BakeWithoutOverwriteOverAnExistingBundleNamesTheOverwriteField)
{
    Rig r("twc_overwrite");
    const Json::Value out = r.commands.HandleBake(Rig::Args("coast_range"));
    EXPECT_FALSE(out["success"].asBool());
    EXPECT_EQ(out["field"].asString(), "overwrite");
    EXPECT_FALSE(fs::exists(r.tree.Baked("coast_range")));
}
