#include <gtest/gtest.h>
#include <DraoiHexWorldAssetBundle/BundleHandOut.h>
#include <DraoiHexWorldAssetBundle/ParticipantRegistry.h>
#include <DraoiHexWorldAssetBundle/Testing/FakeParticipant.h>
#include <DiaCore/Json/external/json/json.h>

using namespace Draoi::HexWorld::AssetBundle;
using Draoi::HexWorld::AssetBundle::Testing::FakeParticipant;

namespace
{
    struct Fixture
    {
        FakeParticipant terrain{ "t" };
        FakeParticipant weather{ "w", "pack.w" };
        FakeParticipant ecology{ "e", "pack.e" };
        FakeParticipant hydro{ "h", "pack.h" };
        FakeParticipant start{ "s" };
        ParticipantRegistry registry;
        PartKinds kinds;
        CheckBundleResult checked;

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

            checked.ok = true;
            checked.spec.terrain.isPreset = true;
            checked.spec.terrain.preset = "isle";
            checked.spec.terrain.seed = 42;
            checked.spec.terrain.size = WorldSize::Standard;
            checked.weatherJson["tag"] = "w";
            checked.ecologyJson["tag"] = "e";
            checked.hydroJson["tag"] = "h";
            checked.startStateJson["tag"] = "s";
            checked.hasWeather = checked.hasEcology = checked.hasHydro = checked.hasStartState = true;
        }
    };
}

TEST(TestBundleHandOut, EntriesKeyedByKindInOrder)
{
    Fixture f;
    const auto plan = BuildHandOutPlan(f.checked, f.registry, f.kinds);
    ASSERT_TRUE(plan.ok);
    ASSERT_EQ(plan.entries.size(), 5u);
    EXPECT_EQ(plan.entries[0].kind, Dia::Core::StringCRC("w"));
    EXPECT_EQ(plan.entries[1].kind, Dia::Core::StringCRC("e"));
    EXPECT_EQ(plan.entries[2].kind, Dia::Core::StringCRC("h"));
    EXPECT_EQ(plan.entries[3].kind, Dia::Core::StringCRC("t"));
    EXPECT_EQ(plan.entries[4].kind, Dia::Core::StringCRC("s"));
    EXPECT_EQ(plan.entries[0].participant, &f.weather);
    EXPECT_EQ(plan.entries[3].participant, &f.terrain);
    EXPECT_EQ(plan.entries[0].Get()["tag"].asString(), "w");
    EXPECT_EQ(plan.entries[4].Get()["tag"].asString(), "s");
    EXPECT_TRUE(plan.skippedWarnings.empty());
}

TEST(TestBundleHandOut, MissingParticipantsSkippedWithOneWarningEach)
{
    Fixture f;
    ParticipantRegistry reg;
    reg.Register(&f.terrain);
    reg.Register(&f.ecology);
    const auto plan = BuildHandOutPlan(f.checked, reg, f.kinds);
    ASSERT_TRUE(plan.ok);
    ASSERT_EQ(plan.entries.size(), 2u);
    ASSERT_EQ(plan.skippedWarnings.size(), 3u);
    ASSERT_EQ(plan.skippedLabels.size(), 3u);
    EXPECT_EQ(plan.skippedLabels[0], "weather");
    EXPECT_EQ(plan.skippedLabels[1], "hydro");
    EXPECT_EQ(plan.skippedLabels[2], "start state");
    EXPECT_EQ(plan.skippedWarnings[0], "no participant for weather: part skipped");
}

TEST(TestBundleHandOut, MissingTerrainParticipantFails)
{
    Fixture f;
    ParticipantRegistry reg;
    reg.Register(&f.weather);
    const auto plan = BuildHandOutPlan(f.checked, reg, f.kinds);
    EXPECT_FALSE(plan.ok);
    ASSERT_EQ(plan.errors.size(), 1u);
}

TEST(TestBundleHandOut, DroppedStartStateOmitted)
{
    Fixture f;
    f.checked.hasStartState = false;
    f.checked.startStateDropped = true;
    const auto plan = BuildHandOutPlan(f.checked, f.registry, f.kinds);
    ASSERT_TRUE(plan.ok);
    ASSERT_EQ(plan.entries.size(), 4u);
    EXPECT_EQ(plan.entries.back().kind, Dia::Core::StringCRC("t"));
    EXPECT_TRUE(plan.skippedWarnings.empty());
}

TEST(TestBundleHandOut, AbsentPartsAreNotHandedOut)
{
    Fixture f;
    f.checked.hasWeather = f.checked.hasEcology = f.checked.hasHydro = f.checked.hasStartState = false;
    const auto plan = BuildHandOutPlan(f.checked, f.registry, f.kinds);
    ASSERT_TRUE(plan.ok);
    ASSERT_EQ(plan.entries.size(), 1u);
}

TEST(TestBundleHandOut, PresetTerrainObjectShapeWithLargeSeed)
{
    Fixture f;
    f.checked.spec.terrain.seed = 18446744073709551615ULL;
    f.checked.spec.terrain.size = WorldSize::Large;
    const auto plan = BuildHandOutPlan(f.checked, f.registry, f.kinds);
    const HandOutEntry* t = nullptr;
    for (const auto& e : plan.entries) if (e.label == "terrain") t = &e;
    ASSERT_NE(t, nullptr);
    const Json::Value& v = t->Get();
    EXPECT_EQ(v["preset"].asString(), "isle");
    EXPECT_EQ(v["size"].asString(), "Large");
    ASSERT_TRUE(v["seed"].isUInt64());
    EXPECT_EQ(v["seed"].asUInt64(), 18446744073709551615ULL);
}

TEST(TestBundleHandOut, PresetSizeNames)
{
    Fixture f;
    f.checked.spec.terrain.size = WorldSize::Small;
    EXPECT_EQ(BuildHandOutPlan(f.checked, f.registry, f.kinds).entries[3].Get()["size"].asString(), "Small");
    f.checked.spec.terrain.size = WorldSize::Standard;
    EXPECT_EQ(BuildHandOutPlan(f.checked, f.registry, f.kinds).entries[3].Get()["size"].asString(), "Standard");
}

TEST(TestBundleHandOut, BakedTerrainGetsTheDocument)
{
    Fixture f;
    f.checked.spec.terrain.isPreset = false;
    f.checked.spec.terrain.baked = "Worlds/t.terrain";
    f.checked.terrainJson["cells"].append(1);
    const auto plan = BuildHandOutPlan(f.checked, f.registry, f.kinds);
    ASSERT_TRUE(plan.ok);
    EXPECT_EQ(plan.entries[3].Get()["cells"].size(), 1u);
}

TEST(TestBundleHandOut, PlanBuildingDoesNotApply)
{
    Fixture f;
    BuildHandOutPlan(f.checked, f.registry, f.kinds);
    EXPECT_TRUE(f.weather.mCalls.empty());
    EXPECT_TRUE(f.terrain.mCalls.empty());
    EXPECT_TRUE(f.start.mCalls.empty());
}

TEST(TestBundleHandOut, ApplyEntryForwardsJsonAndResult)
{
    Fixture f;
    const auto plan = BuildHandOutPlan(f.checked, f.registry, f.kinds);
    ApplyReport report;
    EXPECT_TRUE(ApplyEntry(plan.entries[0], report));
    ASSERT_EQ(f.weather.mCalls.size(), 1u);
    EXPECT_EQ(f.weather.mCalls[0].mPart["tag"].asString(), "w");

    f.terrain.RefuseApply("no");
    EXPECT_FALSE(ApplyEntry(plan.entries[3], report));
    EXPECT_EQ(report.mError, "no");
    EXPECT_EQ(f.terrain.mCalls[0].mPart["preset"].asString(), "isle");
}
