// CowDebugSectionSet registrar-level presence (shared debug sections AC 11): each CoW section exists exactly when its
// owner module is present, and Stop removes exactly what Start registered. Owners are constructed standalone (never
// started); the sections only hold references, so nothing is read.
// Heavy owner headers first: RandomStream.h (via WorldGenerationModule.h) breaks if a windows min/max macro is already defined.
#include "World/WorldGen/WorldGenerationModule.h"
#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <DiaVisualDebugger/Domain/ISection.h>
#include "Debug/DebugSections/CowDebugSectionSet.h"
#include "Game/GameSpeed/GameSpeedControllerModule.h"
#include "World/AssetBundle/HexWorldAssetBundleModule.h"
#include "World/WorldStep/WorldStepModule.h"

using namespace CoW::DebugSections;
using Dia::Core::StringCRC;

namespace {

class ForeignSection : public Dia::VisualDebugger::ISection
{
public:
    StringCRC GetId() const override { return StringCRC("foreign.owners"); }
    const char* GetDisplayName() const override { return "foreign"; }
    void GetJSONState(Json::Value&) override {}
    void OnCommand(StringCRC, const Json::Value&) override {}
};

struct OwnersFixture : ::testing::Test
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    CoW::GameSpeedControllerModule gameSpeed{ StringCRC("OwnersGameSpeed") };
    CoW::WorldStepModule worldStep{ StringCRC("OwnersWorldStep") };
    CoW::HexWorldAssetBundleModule worldBundle{ StringCRC("OwnersBundle") };
    CoW::WorldGenerationModule worldGen{ StringCRC("OwnersWorldGen") };

    bool Has(const char* id) const { return registry.Find(StringCRC(id)) != nullptr; }
};

} // namespace

TEST_F(OwnersFixture, OnlyGameSpeedGivesClockSectionOnly)
{
    CowDebugSectionSet set;
    CowDebugSectionSet::Owners o;
    o.gameSpeed = &gameSpeed;
    set.Start(registry, nullptr, o);
    EXPECT_TRUE(Has("clock"));
    EXPECT_FALSE(Has("world"));
    EXPECT_FALSE(Has("health"));
    EXPECT_EQ(set.SectionCount(), 1u);
}

TEST_F(OwnersFixture, OnlyWorldBundleGivesWorldSectionOnly)
{
    CowDebugSectionSet set;
    CowDebugSectionSet::Owners o;
    o.worldBundle = &worldBundle;
    set.Start(registry, nullptr, o);
    EXPECT_TRUE(Has("world"));
    EXPECT_FALSE(Has("clock"));
    EXPECT_FALSE(Has("health"));
    EXPECT_EQ(set.SectionCount(), 1u);
}

TEST_F(OwnersFixture, OnlyWorldStepGivesHealthSectionOnly)
{
    CowDebugSectionSet set;
    CowDebugSectionSet::Owners o;
    o.worldStep = &worldStep;
    set.Start(registry, nullptr, o);
    EXPECT_TRUE(Has("health"));
    EXPECT_FALSE(Has("clock"));    // the clock needs the game-speed owner; world step alone only adds its mode row
    EXPECT_FALSE(Has("world"));
    EXPECT_EQ(set.SectionCount(), 1u);
    EXPECT_FALSE(set.HasTimingContributor());   // no worldGen owner
}

// extract-hexworld-view task 7 part C1: the WorldGen stage has no WorldStep owner, yet its card uses `health` for the S-1
// stage timings, so worldGen alone now gives a health section (no step source: step_ms 0, state unknown) plus the contributor.
TEST_F(OwnersFixture, WorldGenWithoutWorldStepGivesHealthAndTimingContributor)
{
    CowDebugSectionSet set;
    CowDebugSectionSet::Owners o;
    o.worldGen = &worldGen;
    set.Start(registry, nullptr, o);
    EXPECT_TRUE(Has("health"));
    EXPECT_EQ(set.SectionCount(), 1u);
    EXPECT_TRUE(set.HasTimingContributor());
    EXPECT_FALSE(Has("clock"));
    EXPECT_FALSE(Has("world"));

    Json::Value state;
    registry.Find(StringCRC("health"))->GetJSONState(state);
    EXPECT_EQ(state["state"].asString(), "unknown");
    EXPECT_GT(state["rows"].size(), 0u);   // the S-1 stage rows + total

    set.Stop();
    EXPECT_FALSE(Has("health"));
    EXPECT_EQ(registry.GetCount(), 0);
    EXPECT_FALSE(set.HasTimingContributor());
}

TEST_F(OwnersFixture, AllOwnersGiveAllSectionsAndTimingContributor)
{
    CowDebugSectionSet set;
    CowDebugSectionSet::Owners o;
    o.gameSpeed = &gameSpeed;
    o.worldStep = &worldStep;
    o.worldBundle = &worldBundle;
    o.worldGen = &worldGen;
    set.Start(registry, nullptr, o);
    EXPECT_TRUE(Has("clock"));
    EXPECT_TRUE(Has("world"));
    EXPECT_TRUE(Has("health"));
    EXPECT_EQ(set.SectionCount(), 3u);
    EXPECT_TRUE(set.HasTimingContributor());
    set.Update();   // must be safe with a never-started worldGen
}

TEST_F(OwnersFixture, StopRemovesEverySectionAndLeavesForeignOnes)
{
    ForeignSection foreign;
    ASSERT_TRUE(registry.Register(foreign));
    CowDebugSectionSet set;
    CowDebugSectionSet::Owners o;
    o.gameSpeed = &gameSpeed;
    o.worldStep = &worldStep;
    o.worldBundle = &worldBundle;
    o.worldGen = &worldGen;
    set.Start(registry, nullptr, o);
    ASSERT_EQ(registry.GetCount(), 4);

    set.Stop();
    EXPECT_FALSE(Has("clock"));
    EXPECT_FALSE(Has("world"));
    EXPECT_FALSE(Has("health"));
    EXPECT_TRUE(Has("foreign.owners"));
    EXPECT_EQ(registry.GetCount(), 1);
    EXPECT_FALSE(set.HasTimingContributor());
}

TEST_F(OwnersFixture, RestartAfterStopRegistersAgain)
{
    CowDebugSectionSet set;
    CowDebugSectionSet::Owners o;
    o.gameSpeed = &gameSpeed;
    set.Start(registry, nullptr, o);
    set.Stop();
    ASSERT_FALSE(Has("clock"));
    set.Start(registry, nullptr, o);
    EXPECT_TRUE(Has("clock"));
}

TEST_F(OwnersFixture, SectionIdAlreadyRegisteredIsRejectedNotDuplicated)
{
    CowDebugSectionSet first, second;
    CowDebugSectionSet::Owners o;
    o.gameSpeed = &gameSpeed;
    first.Start(registry, nullptr, o);
    second.Start(registry, nullptr, o);   // duplicate "clock": rejected and logged
    EXPECT_EQ(registry.GetCount(), 1);
    EXPECT_EQ(second.SectionCount(), 0u);
    second.Stop();
    EXPECT_TRUE(Has("clock"));   // the second set must not unregister the first set's section
}

#endif // DIA_DEBUG
