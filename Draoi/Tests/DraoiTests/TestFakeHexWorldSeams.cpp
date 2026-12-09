// Spec: docs/specs/features/draoi/extract-hexworld-view.md (AD-001 seams)
#include <gtest/gtest.h>
#include <DraoiHexWorld/Testing/FakeHexWorldFieldOffer.h>
#include <DraoiHexWorld/Testing/FakeHexWorldOverlay.h>

#include <cstring>

using namespace Draoi::HexWorld;

TEST(FakeHexWorldFieldOffer, ReportsTwoOffersWithMetadata)
{
    FakeHexWorldFieldOffer sim({ 4, 3 });
    ASSERT_EQ(sim.OfferCount(), 2u);
    EXPECT_EQ(sim.Dimensions().width, 4);
    EXPECT_EQ(sim.Dimensions().height, 3);

    const FieldOffer a = sim.OfferAt(0);
    EXPECT_STREQ(a.id, "fake.height");
    EXPECT_STREQ(a.group, "Terrain");
    EXPECT_EQ(a.kind, FieldKind::Continuous);
    EXPECT_EQ(a.categoryCount, 0u);

    const FieldOffer b = sim.OfferAt(1);
    EXPECT_STREQ(b.id, "fake.biome");
    EXPECT_STREQ(b.group, "Ecology");
    EXPECT_EQ(b.kind, FieldKind::Categorical);
    EXPECT_EQ(b.categoryCount, 5u);
}

TEST(FakeHexWorldFieldOffer, ReadFillsBufferAndCountsReads)
{
    FakeHexWorldFieldOffer sim({ 4, 3 });
    float buf[12] = {};
    const FieldOffer a = sim.OfferAt(0);
    a.read(a.ctx, buf, 12);
    EXPECT_FLOAT_EQ(buf[0], 0.0f);
    EXPECT_FLOAT_EQ(buf[11], 11.0f);
    EXPECT_EQ(sim.ReadCount(0), 1u);
    EXPECT_EQ(sim.ReadCount(1), 0u);

    const FieldOffer b = sim.OfferAt(1);
    b.read(b.ctx, buf, 12);
    EXPECT_FLOAT_EQ(buf[7], 2.0f); // 7 % 5
    EXPECT_EQ(sim.ReadCount(1), 1u);
}

TEST(FakeHexWorldFieldOffer, VersionBumpsWithRevision)
{
    FakeHexWorldFieldOffer sim({ 2, 2 });
    const FieldOffer a = sim.OfferAt(0);
    const uint64_t v0 = a.version(a.ctx);
    EXPECT_EQ(sim.Revision(), 0u);
    sim.SetRevision(7);
    EXPECT_EQ(sim.Revision(), 7u);
    EXPECT_NE(a.version(a.ctx), v0);
    EXPECT_EQ(a.version(a.ctx), 7u);
}

TEST(FakeHexWorldFieldOffer, AvailabilityTogglesWithReason)
{
    FakeHexWorldFieldOffer sim({ 2, 2 });
    EXPECT_TRUE(sim.GetAvailability().ready);
    sim.SetAvailability(false, "generating");
    EXPECT_FALSE(sim.GetAvailability().ready);
    EXPECT_STREQ(sim.GetAvailability().reason, "generating");
    sim.SetAvailability(true, "");
    EXPECT_TRUE(sim.GetAvailability().ready);
}

TEST(FakeHexWorldFieldOffer, UsableThroughInterface)
{
    FakeHexWorldFieldOffer sim({ 2, 2 });
    const IHexWorldFieldOffer& i = sim;
    EXPECT_EQ(i.OfferCount(), 2u);
}

TEST(FakeHexWorldOverlay, ReflectsConfiguredState)
{
    FakeHexWorldOverlay o("fake.overlay", "Fake Overlay", true, false);
    EXPECT_STREQ(o.Id(), "fake.overlay");
    EXPECT_STREQ(o.Label(), "Fake Overlay");
    EXPECT_TRUE(o.DefaultEnabled());
    EXPECT_FALSE(o.Available());
    o.SetAvailable(true);
    EXPECT_TRUE(o.Available());
}

TEST(FakeHexWorldOverlay, RecordsDrawCalls)
{
    FakeHexWorldOverlay o("o", "O", false, true);
    EXPECT_EQ(o.DrawCount(), 0u);
    OverlaySelection none{ false, 0 };
    OverlaySelection sel{ true, 42 };
    o.Draw(FakeHexWorldOverlay::NullDraw(), none);
    o.Draw(FakeHexWorldOverlay::NullDraw(), sel);
    ASSERT_EQ(o.DrawCount(), 2u);
    
    EXPECT_TRUE(o.LastSelection().hasSelection);
    EXPECT_EQ(o.LastSelection().cellIndex, 42u);
}
