#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/HexWorldAssetBundleMessages.h>
#include <DiaMessageBus/Bus.h>

#include <cstring>
#include <string>
#include <type_traits>

using namespace CoW;
using Dia::Core::StringCRC;

TEST(HexWorldAssetBundleEvents, MessagesAreTriviallyCopyableWithTypeIds)
{
    static_assert(std::is_trivially_copyable<WorldBundleLoaded>::value, "bus messages must be trivially copyable");
    static_assert(std::is_trivially_copyable<WorldBundleFailed>::value, "bus messages must be trivially copyable");
    EXPECT_EQ(StringCRC("CoW.WorldBundleLoaded"), WorldBundleLoaded::kTypeId);
    EXPECT_EQ(StringCRC("CoW.WorldBundleFailed"), WorldBundleFailed::kTypeId);
}

TEST(HexWorldAssetBundleEvents, LoadedRoundTripsThroughTheBus)
{
    Dia::MessageBus::Bus bus;
    bus.Initialize();
    bus.RegisterType<WorldBundleLoaded, 4>();
    WorldBundleLoaded received;
    bool got = false;
    auto sub = bus.Subscribe<WorldBundleLoaded>(StringCRC("BundleTest"), [&](const WorldBundleLoaded& m) { received = m; got = true; });
    ASSERT_TRUE(sub.IsValid());
    WorldBundleLoaded sent;
    sent.bundleId = StringCRC("default_world").Value();
    ASSERT_TRUE(bus.Broadcast(sent));
    bus.Update();
    ASSERT_TRUE(got);
    EXPECT_EQ(StringCRC("default_world").Value(), received.bundleId);
}

TEST(HexWorldAssetBundleEvents, FailedRoundTripsThroughTheBus)
{
    Dia::MessageBus::Bus bus;
    bus.Initialize();
    bus.RegisterType<WorldBundleFailed, 4>();
    WorldBundleFailed received;
    bool got = false;
    auto sub = bus.Subscribe<WorldBundleFailed>(StringCRC("BundleTest"), [&](const WorldBundleFailed& m) { received = m; got = true; });
    ASSERT_TRUE(sub.IsValid());
    ASSERT_TRUE(bus.Broadcast(MakeFailed(7u, 3u, "terrain timed out")));
    bus.Update();
    ASSERT_TRUE(got);
    EXPECT_EQ(7u, received.bundleId);
    EXPECT_EQ(3u, received.step);
    EXPECT_STREQ("terrain timed out", received.message);
}

TEST(HexWorldAssetBundleEvents, MakeFailedTruncatesTo95CharsAndNul)
{
    const std::string longText(200, 'x');
    const WorldBundleFailed m = MakeFailed(1u, 2u, longText.c_str());
    EXPECT_EQ(95u, std::strlen(m.message));
    EXPECT_EQ('\0', m.message[95]);
    EXPECT_EQ(0, std::strcmp(m.message, longText.substr(0, 95).c_str()));
    EXPECT_STREQ("", MakeFailed(1u, 2u, nullptr).message);
}
