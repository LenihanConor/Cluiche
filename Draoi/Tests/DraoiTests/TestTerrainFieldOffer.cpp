// Spec: docs/specs/features/draoi/extract-hexworld-view.md (AD-001, AC 2 terrain parity), plan task 7 part A.
// TerrainFieldOffer adapts WorldLayerSource over a WorldGenSession; expected values come from the descriptor table.
#include <gtest/gtest.h>

#include <DiaCore/Json/external/json/json.h>
#include <DiaMaths/Core/RandomStream.h>
#include <DraoiHexWorld/IHexWorldFieldOffer.h>
#include <DraoiHexWorldTerrain/TerrainFieldOffer.h>
#include <DraoiHexWorldTerrain/Testing/SessionDrive.h>
#include <DraoiHexWorldTerrain/Testing/TerrainTestHost.h>
#include <DraoiHexWorldTerrain/Testing/TestNodeKinds.h>
#include <DraoiHexWorldTerrain/WorldLayerSource.h>

#include <cstring>
#include <set>
#include <string>
#include <vector>

using namespace Draoi::HexWorld;

namespace
{
struct Gen
{
    Draoi::HexWorld::Testing::TestSession session;
    Dia::Maths::RandomStream              rng{ 1 };

    void Regenerate(uint32_t seed)
    {
        Json::Value args(Json::objectValue);
        args["seed"] = seed;
        session.Regenerate(args);
        EXPECT_TRUE(Testing::TickUntilIdle(session, rng));
        EXPECT_EQ(session.State(), WorldGenState::Complete);
    }
};

FieldKind KindOf(WorldLayerKind k) { return k == WorldLayerKind::Category ? FieldKind::Categorical : FieldKind::Continuous; }
}

TEST(TerrainFieldOffer, ListEqualsTheDescriptorTableThenTheExtraStrataLayersInOrder)
{
    Gen g;
    TerrainFieldOffer offer(g.session);
    const std::vector<ExtraStrataLayerDesc> extras = WorldLayerSource::ExtraStrataLayers(g.session.BiomeRegistryPtr());
    ASSERT_EQ(offer.OfferCount(), WorldLayerSource::Count() + extras.size());
    ASSERT_GT(WorldLayerSource::Count(), 0u);

    for (uint32_t i = 0; i < WorldLayerSource::Count(); ++i)
    {
        const WorldLayerDesc& d = WorldLayerSource::At(i);
        const FieldOffer o = offer.OfferAt(i);
        EXPECT_STREQ(o.id, d.id) << i;
        EXPECT_STREQ(o.group, d.group) << i;
        EXPECT_EQ(o.kind, KindOf(d.kind)) << d.id;
        const uint32_t expectedCount = d.kind == WorldLayerKind::Category
                                           ? WorldLayerSource::CategoryCount(d, *g.session.BiomeRegistryPtr())
                                           : 0u;
        EXPECT_EQ(o.categoryCount, expectedCount) << d.id;
    }
    for (size_t i = 0; i < extras.size(); ++i)
    {
        const FieldOffer o = offer.OfferAt(WorldLayerSource::Count() + static_cast<uint32_t>(i));
        EXPECT_EQ(std::string(o.id), extras[i].id);
        EXPECT_STREQ(o.group, kExtraStrataGroup);
        EXPECT_EQ(o.kind, FieldKind::Categorical);
        EXPECT_EQ(o.categoryCount, extras[i].categoryCount);
    }
}

TEST(TerrainFieldOffer, BiomeIndexLayerCategoryCountIsTheRegistryRowCountAndIdsAreUnique)
{
    Gen g;
    TerrainFieldOffer offer(g.session);
    std::set<std::string> ids;
    bool sawBiomeIndex = false;
    for (uint32_t i = 0; i < offer.OfferCount(); ++i)
    {
        const FieldOffer o = offer.OfferAt(i);
        EXPECT_TRUE(ids.insert(o.id).second) << "duplicate id " << o.id;
        if (const WorldLayerDesc* d = WorldLayerSource::Find(o.id))
            if (d->kind == WorldLayerKind::Category && d->categoryCount == kCategoriesFromBiomeRegistry)
            {
                sawBiomeIndex = true;
                EXPECT_EQ(o.categoryCount, g.session.BiomeRegistryPtr()->Count());
                EXPECT_GT(o.categoryCount, 0u);
            }
        if (o.kind == FieldKind::Continuous)
            EXPECT_EQ(o.categoryCount, 0u) << o.id;
    }
    EXPECT_TRUE(sawBiomeIndex);
}

TEST(TerrainFieldOffer, ReadsMatchTheDescriptorReadersOnAGeneratedSession)
{
    Gen g;
    g.Regenerate(1);
    TerrainFieldOffer offer(g.session);
    const uint32_t count = static_cast<uint32_t>(g.session.World().CellCount());
    ASSERT_GT(count, 0u);
    bool anyNonZero = false;

    std::vector<float> got(count), want(count);
    for (uint32_t i = 0; i < WorldLayerSource::Count(); ++i)
    {
        const FieldOffer o = offer.OfferAt(i);
        std::fill(got.begin(), got.end(), -7.0f);
        std::fill(want.begin(), want.end(), -9.0f);
        o.read(o.ctx, got.data(), count);
        WorldLayerSource::At(i).read(g.session, want.data(), count);
        EXPECT_EQ(got, want) << o.id;
        for (float v : got) anyNonZero = anyNonZero || v != 0.0f;
    }
    EXPECT_TRUE(anyNonZero);

    const std::vector<ExtraStrataLayerDesc> extras = WorldLayerSource::ExtraStrataLayers(g.session.BiomeRegistryPtr());
    for (size_t i = 0; i < extras.size(); ++i)
    {
        const FieldOffer o = offer.OfferAt(WorldLayerSource::Count() + static_cast<uint32_t>(i));
        std::fill(got.begin(), got.end(), -7.0f);
        std::fill(want.begin(), want.end(), -9.0f);
        o.read(o.ctx, got.data(), count);
        WorldLayerSource::ReadExtraStrata(g.session, extras[i].setId.c_str(), want.data(), count);
        EXPECT_EQ(got, want) << o.id;
    }
}

TEST(TerrainFieldOffer, ReadBeforeAnyWorldIsZeroAndACountMismatchZeroFillsWithoutOverrunning)
{
    Gen g;
    TerrainFieldOffer offer(g.session);
    const GridDimensions d = offer.Dimensions();
    const uint32_t cells = static_cast<uint32_t>(d.width) * static_cast<uint32_t>(d.height);
    ASSERT_GT(cells, 0u);
    std::vector<float> buf(cells, 5.0f);
    for (uint32_t i = 0; i < offer.OfferCount(); ++i)
    {
        std::fill(buf.begin(), buf.end(), 5.0f);
        const FieldOffer o = offer.OfferAt(i);
        o.read(o.ctx, buf.data(), cells);
        for (float v : buf) ASSERT_EQ(v, 0.0f) << o.id;
    }

    g.Regenerate(1);
    const uint32_t wrong = static_cast<uint32_t>(g.session.World().CellCount()) + 3u;
    std::vector<float> big(wrong + 4u, 5.0f);
    const FieldOffer o = offer.OfferAt(0);
    o.read(o.ctx, big.data(), wrong);
    for (uint32_t i = 0; i < wrong; ++i) ASSERT_EQ(big[i], 0.0f);
    for (uint32_t i = wrong; i < big.size(); ++i) ASSERT_EQ(big[i], 5.0f) << "guard band untouched";
}

TEST(TerrainFieldOffer, RevisionAndPerFieldVersionFollowTheSessionRevision)
{
    Gen g;
    TerrainFieldOffer offer(g.session);
    const FieldOffer before = offer.OfferAt(0);
    EXPECT_EQ(offer.Revision(), 0u);
    EXPECT_EQ(before.version(before.ctx), 0u);

    g.Regenerate(1);
    const uint64_t r1 = offer.Revision();
    EXPECT_EQ(r1, static_cast<uint64_t>(g.session.Revision()));
    EXPECT_GT(r1, 0u);
    for (uint32_t i = 0; i < offer.OfferCount(); ++i)
    {
        const FieldOffer o = offer.OfferAt(i);
        EXPECT_EQ(o.version(o.ctx), r1) << o.id;
    }

    g.Regenerate(2);
    EXPECT_GT(offer.Revision(), r1);
    const FieldOffer after = offer.OfferAt(0);
    EXPECT_EQ(after.version(after.ctx), offer.Revision());
}

TEST(TerrainFieldOffer, IsAlwaysReadyBecauseTheHostListsLayersBeforeAWorldExists)
{
    Gen g;
    TerrainFieldOffer offer(g.session);
    EXPECT_TRUE(offer.GetAvailability().ready);
    g.Regenerate(1);
    EXPECT_TRUE(offer.GetAvailability().ready);
    ASSERT_NE(offer.GetAvailability().reason, nullptr);
    EXPECT_EQ(std::strlen(offer.GetAvailability().reason), 0u);
}

TEST(TerrainFieldOffer, DimensionsAreThePendingSizeUntilAWorldExistsThenTheWorldSize)
{
    Gen g;
    TerrainFieldOffer offer(g.session);
    EXPECT_EQ(offer.Dimensions().width, g.session.Dimensions().width);
    EXPECT_EQ(offer.Dimensions().height, g.session.Dimensions().height);
    g.Regenerate(1);
    EXPECT_EQ(offer.Dimensions().width, g.session.World().dimensions.width);
    EXPECT_EQ(offer.Dimensions().height, g.session.World().dimensions.height);
    EXPECT_EQ(offer.Dimensions().width, 66);
    EXPECT_EQ(offer.Dimensions().height, 42);
}
