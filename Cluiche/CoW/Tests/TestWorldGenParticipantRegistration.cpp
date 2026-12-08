// WorldGenerationModule exposes its TerrainParticipant through IWorldAssetParticipantProvider, and the asset-bundle
// wiring (F2) registers it from a {kind, module} config entry; a module that is absent means no participant.
#include <gtest/gtest.h>
#include <Modules/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include <Modules/WorldGen/TerrainParticipant.h>
#include <Modules/HexWorldAssetBundle/BundleModuleConfig.h>
#include <Modules/HexWorldAssetBundle/ParticipantWiring.h>
#include <Shared/HexWorldAssetBundle/IWorldAssetParticipantProvider.h>

#include <type_traits>

using namespace CoW;
using Dia::Core::StringCRC;

namespace
{
    BundleModuleConfig TerrainConfig()
    {
        return ParseBundleModuleConfig(R"({"participants":[{"kind":"terrain","module":"WorldGenerationModule"}]})");
    }

    // What HexWorldAssetBundleModule does: the module found by name, seen as a provider.
    IWorldAssetParticipantProvider* AsProvider(WorldGenerationModule& module)
    {
        return dynamic_cast<IWorldAssetParticipantProvider*>(static_cast<Dia::ApplicationFlow::Module*>(&module));
    }
}

static_assert(!std::is_base_of_v<Draoi::HexWorld::AssetBundle::IWorldAssetParticipant, WorldGenerationModule>,
              "the module must not inherit the participant interface");

TEST(WorldGenParticipantRegistration, ModuleIsAProviderOfTheTerrainKind)
{
    WorldGenerationModule module{ StringCRC("WorldGenerationModule") };
    IWorldAssetParticipantProvider* provider = AsProvider(module);
    ASSERT_NE(provider, nullptr);
    auto* participant = provider->GetParticipant(StringCRC("terrain"));
    ASSERT_NE(participant, nullptr);
    EXPECT_EQ(participant->Kind(), StringCRC("terrain"));
    EXPECT_EQ(provider->GetParticipant(StringCRC("terrain")), participant);   // the same object by reference
}

TEST(WorldGenParticipantRegistration, OtherKindsAreNotProvided)
{
    WorldGenerationModule module{ StringCRC("WorldGenerationModule") };
    IWorldAssetParticipantProvider* provider = AsProvider(module);
    ASSERT_NE(provider, nullptr);
    for (const char* kind : { "weather", "ecology", "hydro", "start", "" })
        EXPECT_EQ(provider->GetParticipant(StringCRC(kind)), nullptr) << kind;
}

TEST(WorldGenParticipantRegistration, TerrainKindIsRegistered)
{
    WorldGenerationModule module{ StringCRC("WorldGenerationModule") };
    ParticipantWiring wiring;
    wiring.Register(TerrainConfig(), [&](const std::string& name) -> IWorldAssetParticipantProvider* {
        return name == "WorldGenerationModule" ? AsProvider(module) : nullptr;
    });
    ASSERT_EQ(wiring.PresentKinds().size(), 1u);
    EXPECT_EQ(wiring.PresentKinds()[0], "terrain");
    EXPECT_TRUE(wiring.AbsentKinds().empty());
    EXPECT_TRUE(wiring.RefusedKinds().empty());
    auto* registered = wiring.Registry().Find(StringCRC("terrain"));
    ASSERT_NE(registered, nullptr);
    EXPECT_EQ(registered, AsProvider(module)->GetParticipant(StringCRC("terrain")));
}

TEST(WorldGenParticipantRegistration, AbsentModuleMeansNoParticipant)
{
    ParticipantWiring wiring;
    wiring.Register(TerrainConfig(), [](const std::string&) -> IWorldAssetParticipantProvider* { return nullptr; });
    EXPECT_TRUE(wiring.PresentKinds().empty());
    ASSERT_EQ(wiring.AbsentKinds().size(), 1u);
    EXPECT_EQ(wiring.AbsentKinds()[0], "terrain");
    EXPECT_EQ(wiring.Registry().Find(StringCRC("terrain")), nullptr);
}

TEST(WorldGenParticipantRegistration, ModuleNamedDifferentlyInConfigIsAbsent)
{
    WorldGenerationModule module{ StringCRC("WorldGenerationModule") };
    ParticipantWiring wiring;
    wiring.Register(ParseBundleModuleConfig(R"({"participants":[{"kind":"terrain","module":"SomeOtherModule"}]})"),
        [&](const std::string& name) -> IWorldAssetParticipantProvider* {
            return name == "WorldGenerationModule" ? AsProvider(module) : nullptr;
        });
    EXPECT_TRUE(wiring.PresentKinds().empty());
    EXPECT_EQ(wiring.AbsentKinds().size(), 1u);
}
