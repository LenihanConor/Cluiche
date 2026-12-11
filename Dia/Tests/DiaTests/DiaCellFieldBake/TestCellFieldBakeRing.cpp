// TestCellFieldBakeRing.cpp - Tests for the internal RingTable

#include <gtest/gtest.h>
#include <DiaCellFieldBake/RingTable.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>
#include <cmath>

using Dia::CellFieldBake::Detail::RingTable;
using Dia::CellFieldBake::Testing::HexTestGrid;

namespace
{
    // Graph distance <= 2 on a hex grid <=> centre distance <= 2*sqrt(3) = 3.464 (distance 3 is at least 4.5 apart).
    uint32_t ExpectedCount(const HexTestGrid& g, uint32_t cell)
    {
        const uint32_t n = g.desc.width * g.desc.height;
        uint32_t count = 0;
        for (uint32_t o = 0; o < n; ++o)
        {
            const float dx = g.centres[o * 2] - g.centres[cell * 2];
            const float dy = g.centres[o * 2 + 1] - g.centres[cell * 2 + 1];
            if (std::sqrt(dx * dx + dy * dy) <= 3.5f) ++count;
        }
        return count;
    }
}

TEST(CellFieldBakeRing, InteriorCellHasNineteenDistinctStartingWithItself)
{
    HexTestGrid g(7, 7);
    RingTable t;
    ASSERT_TRUE(t.Build(g.desc));
    for (uint32_t cell : { 3u * 7 + 3, 3u * 7 + 2 })   // even and odd column
    {
        ASSERT_EQ(t.Count(cell), 19u);
        EXPECT_EQ(t.Cells(cell)[0], cell);
    }
}

TEST(CellFieldBakeRing, CountsMatchBruteForceOnEveryCell)
{
    HexTestGrid g(7, 7);
    RingTable t;
    ASSERT_TRUE(t.Build(g.desc));
    for (uint32_t c = 0; c < 49; ++c)
        EXPECT_EQ(t.Count(c), ExpectedCount(g, c)) << "cell " << c;
    EXPECT_LT(t.Count(0), 19u);
    EXPECT_LT(t.Count(6), 19u);
    EXPECT_LT(t.Count(48), 19u);
}

TEST(CellFieldBakeRing, MembersMatchBruteForceSet)
{
    HexTestGrid g(7, 7);
    RingTable t;
    ASSERT_TRUE(t.Build(g.desc));
    for (uint32_t c = 0; c < 49; ++c)
    {
        for (uint32_t o = 0; o < 49; ++o)
        {
            const float dx = g.centres[o * 2] - g.centres[c * 2];
            const float dy = g.centres[o * 2 + 1] - g.centres[c * 2 + 1];
            const bool near = std::sqrt(dx * dx + dy * dy) <= 3.5f;
            bool found = false;
            for (uint32_t i = 0; i < t.Count(c); ++i) found = found || t.Cells(c)[i] == o;
            EXPECT_EQ(found, near) << "cell " << c << " other " << o;
        }
    }
}

TEST(CellFieldBakeRing, NoDuplicatesAndAllInRange)
{
    HexTestGrid g(7, 7);
    RingTable t;
    ASSERT_TRUE(t.Build(g.desc));
    for (uint32_t c = 0; c < 49; ++c)
    {
        const uint16_t* l = t.Cells(c);
        EXPECT_EQ(l[0], c);
        for (uint32_t i = 0; i < t.Count(c); ++i)
        {
            EXPECT_LT(l[i], 49u);
            for (uint32_t j = i + 1; j < t.Count(c); ++j) EXPECT_NE(l[i], l[j]) << "cell " << c;
        }
    }
}

TEST(CellFieldBakeRing, EveryNeighbourIsInTheListRightAfterItself)
{
    HexTestGrid g(7, 7);
    RingTable t;
    ASSERT_TRUE(t.Build(g.desc));
    for (uint32_t c = 0; c < 49; ++c)
    {
        uint32_t expectedPos = 1;
        for (uint32_t s = 0; s < 6; ++s)
        {
            const int32_t nb = g.neighbours[c * 6 + s];
            if (nb < 0) continue;
            ASSERT_LT(expectedPos, t.Count(c));
            EXPECT_EQ(t.Cells(c)[expectedPos++], static_cast<uint16_t>(nb)) << "cell " << c << " slot " << s;
        }
    }
}

TEST(CellFieldBakeRing, BuildIsDeterministic)
{
    HexTestGrid g(7, 7);
    RingTable a, b;
    ASSERT_TRUE(a.Build(g.desc));
    ASSERT_TRUE(b.Build(g.desc));
    for (uint32_t c = 0; c < 49; ++c)
    {
        ASSERT_EQ(a.Count(c), b.Count(c));
        for (uint32_t i = 0; i < a.Count(c); ++i) EXPECT_EQ(a.Cells(c)[i], b.Cells(c)[i]);
    }
}

TEST(CellFieldBakeRing, BuildFailsOnNullNeighboursOrZeroSize)
{
    HexTestGrid g(7, 7);
    RingTable t;
    Dia::Graphics::CellGridDesc d = g.desc;
    d.neighbours = nullptr;
    EXPECT_FALSE(t.Build(d));
    d = g.desc;
    d.width = 0;
    EXPECT_FALSE(t.Build(d));
    EXPECT_EQ(t.Count(0), 0u);
}

TEST(CellFieldBakeRing, SingleCellGridHasCountOne)
{
    HexTestGrid g(1, 1);
    RingTable t;
    ASSERT_TRUE(t.Build(g.desc));
    EXPECT_EQ(t.Count(0), 1u);
    EXPECT_EQ(t.Cells(0)[0], 0u);
}
