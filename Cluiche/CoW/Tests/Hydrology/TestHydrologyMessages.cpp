#include <gtest/gtest.h>
#include <type_traits>
#include <World/Hydrology/HydrologyMessages.h>
#include <DiaMessageBus/Bus.h>
#include <DiaCore/CRC/StringCRC.h>

namespace {
using Dia::Core::StringCRC;
}

// AC 63: header compiles standalone; publish/subscribe round trip carries week
TEST(HydrologyMessages, HydrologyUpdatedIsTriviallyCopyableWithTypeId)
{
    static_assert(std::is_trivially_copyable<CoW::HydrologyUpdated>::value, "bus messages must be trivially copyable");
    EXPECT_EQ(StringCRC("CoW.HydrologyUpdated"), CoW::HydrologyUpdated::kTypeId);
}

TEST(HydrologyMessages, HydrologyUpdatedRoundTripsThroughTheBus)
{
    Dia::MessageBus::Bus bus;
    bus.Initialize();
    bus.RegisterType<CoW::HydrologyUpdated, 4>();
    CoW::HydrologyUpdated received;
    bool got = false;
    auto sub = bus.Subscribe<CoW::HydrologyUpdated>(StringCRC("HydrologyTest"), [&](const CoW::HydrologyUpdated& m) {
        received = m;
        got = true;
    });
    ASSERT_TRUE(sub.IsValid());

    CoW::HydrologyUpdated sent;
    sent.week = 42;
    ASSERT_TRUE(bus.Broadcast(sent));
    bus.Update();

    ASSERT_TRUE(got);
    EXPECT_EQ(42u, received.week);
}
