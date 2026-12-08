// World Generation imports (name-based and path-based) announce the imported world exactly like a generation does:
// WorldGenerationComplete once, carrying the world's revision and the file's recorded seed; downstream modules that
// initialise on that message (Weather) therefore initialise once from an imported world.
#include <gtest/gtest.h>
#include <Modules/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include "WorldGenAppFixture.h"

using namespace Dia::Core;
using namespace CoW;

namespace
{
    // Stands in for a downstream module (Weather): initialises from the world when WorldGenerationComplete arrives.
    struct FakeDownstream
    {
        int initialisations = 0;
        uint32_t initialisedAtRevision = 0;
        uint64_t initialisedWithSeed = 0;
        Dia::MessageBus::BusSubscriptionHandle sub;

        explicit FakeDownstream(WgAppFixture& f)
        {
            sub = f.bus->GetBus().Subscribe<WorldGenerationComplete>(StringCRC("FakeWeatherInit"),
                [this](const WorldGenerationComplete& m)
                {
                    ++initialisations;
                    initialisedAtRevision = m.worldRevision;
                    initialisedWithSeed = m.seed;
                });
        }
    };

    constexpr int kDivergeSeed = 4242;
}

TEST(WorldGenImportPublishesComplete, PathImportPublishesOnceWithRevisionAndFileSeed)
{
    WgAppFixture f("pub_path");
    ASSERT_TRUE(f.Boot());
    const uint64_t fileSeed = f.wg->GetSession().Seed();
    ASSERT_NE(fileSeed, static_cast<uint64_t>(kDivergeSeed));
    const wgfs::path file = f.ExportThenDiverge("a.wld.json");
    f.Pump(6);
    ASSERT_NE(f.wg->GetSession().Seed(), fileSeed);
    const size_t before = f.msgs.size();

    ASSERT_TRUE(f.wg->ImportWorldFileFromPath(file.string())["success"].asBool());
    f.Pump(8);
    ASSERT_EQ(f.msgs.size(), before + 1);
    EXPECT_EQ(f.msgs.back().worldRevision, f.wg->GetWorldRevision());
    EXPECT_EQ(f.msgs.back().seed, fileSeed);
    EXPECT_EQ(f.msgs.back().retryAttempts, 0u);
    f.Pump(10);
    EXPECT_EQ(f.msgs.size(), before + 1);
}

TEST(WorldGenImportPublishesComplete, NameImportPublishesOnceWithRevisionAndFileSeed)
{
    WgAppFixture f("pub_name");
    ASSERT_TRUE(f.Boot());
    f.wg->GetSession().SetWorldDirectories("", f.dir.string());
    const uint64_t fileSeed = f.wg->GetSession().Seed();
    Json::Value ex(Json::objectValue);
    ex["name"] = "w";
    ASSERT_TRUE(f.wg->ExportWorldFile(ex)["success"].asBool());
    Json::Value a(Json::objectValue);
    a["seed"] = kDivergeSeed;
    f.wg->GetSession().Set(a);
    f.wg->NotifyAction();
    f.Pump(6);
    ASSERT_NE(f.wg->GetSession().Seed(), fileSeed);
    const size_t before = f.msgs.size();

    ASSERT_TRUE(f.wg->ImportWorldFile(ex)["success"].asBool());
    f.Pump(8);
    ASSERT_EQ(f.msgs.size(), before + 1);
    EXPECT_EQ(f.msgs.back().worldRevision, f.wg->GetWorldRevision());
    EXPECT_EQ(f.msgs.back().seed, fileSeed);
    EXPECT_EQ(f.msgs.back().retryAttempts, 0u);
    f.Pump(10);
    EXPECT_EQ(f.msgs.size(), before + 1);
}

TEST(WorldGenImportPublishesComplete, DownstreamInitialisesExactlyOnceFromAPathImportedWorld)
{
    WgAppFixture f("down_path");
    ASSERT_TRUE(f.Boot());
    const uint64_t fileSeed = f.wg->GetSession().Seed();
    const wgfs::path file = f.ExportThenDiverge("a.wld.json");
    f.Pump(6);

    FakeDownstream down(f);   // subscribes after the divergence: only the import's message can reach it
    ASSERT_TRUE(f.wg->ImportWorldFileFromPath(file.string())["success"].asBool());
    f.Pump(12);
    EXPECT_EQ(down.initialisations, 1);
    EXPECT_EQ(down.initialisedAtRevision, f.wg->GetWorldRevision());
    EXPECT_EQ(down.initialisedWithSeed, fileSeed);
}

TEST(WorldGenImportPublishesComplete, DownstreamInitialisesExactlyOnceFromANameImportedWorld)
{
    WgAppFixture f("down_name");
    ASSERT_TRUE(f.Boot());
    f.wg->GetSession().SetWorldDirectories("", f.dir.string());
    const uint64_t fileSeed = f.wg->GetSession().Seed();
    Json::Value ex(Json::objectValue);
    ex["name"] = "w";
    ASSERT_TRUE(f.wg->ExportWorldFile(ex)["success"].asBool());
    Json::Value a(Json::objectValue);
    a["seed"] = kDivergeSeed;
    f.wg->GetSession().Set(a);
    f.wg->NotifyAction();
    f.Pump(6);

    FakeDownstream down(f);
    ASSERT_TRUE(f.wg->ImportWorldFile(ex)["success"].asBool());
    f.Pump(12);
    EXPECT_EQ(down.initialisations, 1);
    EXPECT_EQ(down.initialisedAtRevision, f.wg->GetWorldRevision());
    EXPECT_EQ(down.initialisedWithSeed, fileSeed);
}

TEST(WorldGenImportPublishesComplete, AFailedImportPublishesNothingForEitherForm)
{
    WgAppFixture f("fail");
    ASSERT_TRUE(f.Boot());
    f.wg->GetSession().SetWorldDirectories("", f.dir.string());
    f.Pump(6);
    FakeDownstream down(f);
    Json::Value missing(Json::objectValue);
    missing["name"] = "nope";
    EXPECT_FALSE(f.wg->ImportWorldFile(missing)["success"].asBool());
    EXPECT_FALSE(f.wg->ImportWorldFileFromPath((f.dir / "nope.wld.json").string())["success"].asBool());
    f.Pump(10);
    EXPECT_EQ(down.initialisations, 0);
}
