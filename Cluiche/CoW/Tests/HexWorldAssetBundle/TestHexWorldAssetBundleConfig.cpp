#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/BundleModuleConfig.h>
#include <Modules/HexWorldAssetBundle/ParticipantWiring.h>
#include <Modules/HexWorldAssetBundle/Testing/FakeParticipantProvider.h>
#include <DraoiHexWorldAssetBundle/Testing/FakeParticipant.h>

using namespace CoW;
using Draoi::HexWorld::AssetBundle::Testing::FakeParticipant;

TEST(HexWorldAssetBundleConfig, ParsesFullConfig)
{
    const auto cfg = ParseBundleModuleConfig(
        R"({"participants":[{"kind":"terrain","module":"WorldGenerationModule"},{"kind":"weather","module":"WeatherModule"}],
            "terrainTimeoutSeconds":30,"readyTimeoutSeconds":10})");
    ASSERT_EQ(2u, cfg.participants.size());
    EXPECT_EQ("terrain", cfg.participants[0].kind);
    EXPECT_EQ("WeatherModule", cfg.participants[1].module);
    EXPECT_EQ(30, cfg.terrainTimeoutSeconds);
    EXPECT_EQ(10, cfg.readyTimeoutSeconds);
    EXPECT_TRUE(cfg.warnings.empty());
}

TEST(HexWorldAssetBundleConfig, DefaultsApplied)
{
    for (const char* json : { "{}", "", static_cast<const char*>(nullptr) })
    {
        const auto cfg = ParseBundleModuleConfig(json);
        EXPECT_TRUE(cfg.participants.empty());
        EXPECT_EQ(120, cfg.terrainTimeoutSeconds);
        EXPECT_EQ(60, cfg.readyTimeoutSeconds);
        EXPECT_TRUE(cfg.warnings.empty());
    }
}

TEST(HexWorldAssetBundleConfig, BadJsonWarnsAndDefaults)
{
    const auto cfg = ParseBundleModuleConfig("{not json");
    EXPECT_EQ(120, cfg.terrainTimeoutSeconds);
    EXPECT_EQ(1u, cfg.warnings.size());
    EXPECT_EQ(1u, ParseBundleModuleConfig("[1,2]").warnings.size());
}

TEST(HexWorldAssetBundleConfig, WrongTypesWarnAndDefault)
{
    const auto cfg = ParseBundleModuleConfig(
        R"({"participants":[{"kind":5,"module":"M"},{"kind":"ok","module":"M"},"x"],
            "terrainTimeoutSeconds":"fast","readyTimeoutSeconds":-3})");
    ASSERT_EQ(1u, cfg.participants.size());
    EXPECT_EQ("ok", cfg.participants[0].kind);
    EXPECT_EQ(120, cfg.terrainTimeoutSeconds);
    EXPECT_EQ(60, cfg.readyTimeoutSeconds);
    EXPECT_EQ(4u, cfg.warnings.size());
    EXPECT_EQ(1u, ParseBundleModuleConfig(R"({"participants":7})").warnings.size());
}

namespace {
BundleModuleConfig TwoKinds()
{
    return ParseBundleModuleConfig(
        R"({"participants":[{"kind":"terrain","module":"WorldGenerationModule"},{"kind":"weather","module":"WeatherModule"}]})");
}
}

TEST(HexWorldAssetBundleConfig, RegistersPresentParticipants)
{
    FakeParticipant terrain("terrain"), weather("weather", "cow.weather_params");
    Testing::FakeParticipantProvider gen, wx;
    gen.Add(&terrain);
    wx.Add(&weather);
    ParticipantWiring wiring;
    wiring.Register(TwoKinds(), [&](const std::string& m) -> IWorldAssetParticipantProvider* {
        return m == "WorldGenerationModule" ? static_cast<IWorldAssetParticipantProvider*>(&gen) : &wx;
    });
    EXPECT_EQ(2u, wiring.PresentKinds().size());
    EXPECT_TRUE(wiring.AbsentKinds().empty());
    EXPECT_EQ(&terrain, wiring.Registry().Find(Dia::Core::StringCRC("terrain")));
    EXPECT_EQ(&weather, wiring.Registry().Find(Dia::Core::StringCRC("weather")));
}

TEST(HexWorldAssetBundleConfig, AbsentModuleMeansNoParticipant)
{
    FakeParticipant terrain("terrain");
    Testing::FakeParticipantProvider gen;
    gen.Add(&terrain);
    ParticipantWiring wiring;
    wiring.Register(TwoKinds(), [&](const std::string& m) -> IWorldAssetParticipantProvider* {
        return m == "WorldGenerationModule" ? &gen : nullptr;
    });
    ASSERT_EQ(1u, wiring.PresentKinds().size());
    ASSERT_EQ(1u, wiring.AbsentKinds().size());
    EXPECT_EQ("weather", wiring.AbsentKinds()[0]);
    EXPECT_EQ(nullptr, wiring.Registry().Find(Dia::Core::StringCRC("weather")));
}

TEST(HexWorldAssetBundleConfig, ProviderReturningNullIsAbsent)
{
    Testing::FakeParticipantProvider empty;
    ParticipantWiring wiring;
    wiring.Register(TwoKinds(), [&](const std::string&) -> IWorldAssetParticipantProvider* { return &empty; });
    EXPECT_TRUE(wiring.PresentKinds().empty());
    EXPECT_EQ(2u, wiring.AbsentKinds().size());
}

TEST(HexWorldAssetBundleConfig, NullResolverResultAndEmptyResolver)
{
    ParticipantWiring a;
    a.Register(TwoKinds(), [](const std::string&) -> IWorldAssetParticipantProvider* { return nullptr; });
    EXPECT_EQ(2u, a.AbsentKinds().size());
    ParticipantWiring b;
    b.Register(TwoKinds(), nullptr);
    EXPECT_EQ(2u, b.AbsentKinds().size());
}

TEST(HexWorldAssetBundleConfig, DuplicateKindRefusedFirstStays)
{
    FakeParticipant first("terrain"), second("terrain");
    Testing::FakeParticipantProvider a, b;
    a.Add(&first);
    b.Add(&second);
    const auto cfg = ParseBundleModuleConfig(
        R"({"participants":[{"kind":"terrain","module":"A"},{"kind":"terrain","module":"B"}]})");
    ParticipantWiring wiring;
    wiring.Register(cfg, [&](const std::string& m) -> IWorldAssetParticipantProvider* {
        return m == "A" ? static_cast<IWorldAssetParticipantProvider*>(&a) : &b;
    });
    EXPECT_EQ(1u, wiring.PresentKinds().size());
    ASSERT_EQ(1u, wiring.RefusedKinds().size());
    EXPECT_EQ(&first, wiring.Registry().Find(Dia::Core::StringCRC("terrain")));
}
