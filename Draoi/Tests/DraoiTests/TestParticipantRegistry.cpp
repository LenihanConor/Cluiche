#include <gtest/gtest.h>
#include <DraoiHexWorldAssetBundle/IWorldAssetParticipant.h>
#include <DraoiHexWorldAssetBundle/ParticipantRegistry.h>
#include <DraoiHexWorldAssetBundle/Testing/FakeParticipant.h>

using namespace Draoi::HexWorld::AssetBundle;
using Dia::Core::StringCRC;

TEST(DraoiHexWorldAssetBundleParticipantRegistry, RegisterThenFindReturnsSamePointer)
{
    ParticipantRegistry registry;
    Testing::FakeParticipant a("weather");
    EXPECT_TRUE(registry.Register(&a));
    EXPECT_EQ(registry.Find(StringCRC("weather")), &a);
}

TEST(DraoiHexWorldAssetBundleParticipantRegistry, UnknownKindReturnsNull)
{
    ParticipantRegistry registry;
    Testing::FakeParticipant a("weather");
    registry.Register(&a);
    EXPECT_EQ(registry.Find(StringCRC("ecology")), nullptr);
}

TEST(DraoiHexWorldAssetBundleParticipantRegistry, EmptyRegistryFindsNothing)
{
    ParticipantRegistry registry;
    EXPECT_EQ(registry.Find(StringCRC("weather")), nullptr);
}

TEST(DraoiHexWorldAssetBundleParticipantRegistry, DuplicateKindRefusedFirstStays)
{
    ParticipantRegistry registry;
    Testing::FakeParticipant first("weather");
    Testing::FakeParticipant second("weather");
    EXPECT_TRUE(registry.Register(&first));
    EXPECT_FALSE(registry.Register(&second));
    EXPECT_EQ(registry.Find(StringCRC("weather")), &first);
}

TEST(DraoiHexWorldAssetBundleParticipantRegistry, NullParticipantRefused)
{
    ParticipantRegistry registry;
    EXPECT_FALSE(registry.Register(nullptr));
}

TEST(DraoiHexWorldAssetBundleParticipantRegistry, MultipleKindsCoexist)
{
    ParticipantRegistry registry;
    Testing::FakeParticipant a("weather");
    Testing::FakeParticipant b("ecology");
    EXPECT_TRUE(registry.Register(&a));
    EXPECT_TRUE(registry.Register(&b));
    EXPECT_EQ(registry.Find(StringCRC("weather")), &a);
    EXPECT_EQ(registry.Find(StringCRC("ecology")), &b);
}
