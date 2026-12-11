// TestCellFieldBakeSecondary.cpp - Tests for secondary class, margin and owner cell decision

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TexelKernel.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/RingTable.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>
#include <vector>

using namespace Dia::CellFieldBake;
using Dia::CellFieldBake::Detail::RingTable;
using Dia::CellFieldBake::Detail::RingWeights;
using Dia::CellFieldBake::Detail::SecondaryResult;
using Dia::CellFieldBake::Testing::HexTestGrid;

namespace
{
    constexpr uint32_t kW = 11;
    constexpr uint32_t kH = 11;

    RingWeights MakeWeights(std::initializer_list<float> ws)
    {
        RingWeights rw;
        rw.count = 0;
        rw.sum = 0.0f;
        for (float w : ws)
        {
            rw.cells[rw.count] = static_cast<uint16_t>(rw.count);
            rw.w[rw.count] = w;
            rw.sum += w;
            ++rw.count;
        }
        return rw;
    }

    struct Fixture
    {
        HexTestGrid grid{ kW, kH };
        HexFlatTopOddQOwner owner{ kW, kH };
        RingTable ring;
        std::vector<uint8_t> primary = std::vector<uint8_t>(kW * kH, 0);
        std::vector<uint8_t> secondary = std::vector<uint8_t>(kW * kH, 0);
        BakeParams params;

        Fixture() { ring.Build(grid.desc); }

        void Weights(float x, float y, uint16_t& centre, RingWeights& rw) const
        {
            centre = owner.OwnerOf(x, y);
            Detail::ComputeWeights(owner, ring, centre, x, y, params.sigma2, rw);
        }

        SecondaryResult Classify(float x, float y, uint8_t& winner, RingWeights& rw) const
        {
            uint16_t c;
            Weights(x, y, c, rw);
            winner = Detail::ClassifyPrimary(rw, primary.data(), params).winner;
            return Detail::ClassifySecondary(rw, primary.data(), secondary.data(), winner, c);
        }
    };
}

TEST(CellFieldBakeSecondary, SecondaryComesFromRingCellWithWinningPrimaryAndNeverLeaksAcrossCoast)
{
    Fixture f;
    for (uint32_t y = 0; y < kH; ++y)
        for (uint32_t x = 0; x < kW; ++x)
        {
            const bool land = x < 5;
            f.primary[y * kW + x] = land ? 0 : 1;
            f.secondary[y * kW + x] = land ? static_cast<uint8_t>((x + y * 3) % 3) : static_cast<uint8_t>(10 + (x + y) % 4);
        }

    uint32_t samples = 0;
    for (float y = 5.0f; y < 14.0f; y += 0.23f)
        for (float x = 3.0f; x < 13.0f; x += 0.19f)
        {
            uint8_t winner;
            RingWeights rw;
            const SecondaryResult r = f.Classify(x, y, winner, rw);
            bool found = false;
            for (uint32_t i = 0; i < rw.count; ++i)
                if (f.primary[rw.cells[i]] == winner && f.secondary[rw.cells[i]] == r.secondary) found = true;
            EXPECT_TRUE(found) << x << "," << y;
            if (winner == 0) EXPECT_LT(r.secondary, 3) << x << "," << y;
            else             EXPECT_GE(r.secondary, 10) << x << "," << y;
            ++samples;
        }
    EXPECT_GT(samples, 1000u);
}

TEST(CellFieldBakeSecondary, MarginIs255DeepInsideAndSmallAtBorderAndMonotonic)
{
    Fixture f;
    for (uint32_t y = 0; y < kH; ++y)
        for (uint32_t x = 0; x < kW; ++x)
            f.secondary[y * kW + x] = (x < 5) ? 3 : 5;

    // Deep inside either region
    for (float y = 6.0f; y < 12.0f; y += 0.37f)
    {
        for (float x = 3.0f; x < 4.0f; x += 0.25f)
        {
            uint8_t w; RingWeights rw;
            SecondaryResult r = f.Classify(x, y, w, rw);
            EXPECT_EQ(r.margin, 255) << x << "," << y;
            EXPECT_EQ(r.secondary, 3);
        }
        for (float x = 12.0f; x < 14.0f; x += 0.25f)
        {
            uint8_t w; RingWeights rw;
            SecondaryResult r = f.Classify(x, y, w, rw);
            EXPECT_EQ(r.margin, 255) << x << "," << y;
            EXPECT_EQ(r.secondary, 5);
        }
    }

    // Line between cell (4,5) [id 3] and cell (5,5) [id 5]
    float ax, ay, bx, by;
    f.owner.CellCentre(static_cast<uint16_t>(5 * kW + 4), ax, ay);
    f.owner.CellCentre(static_cast<uint16_t>(5 * kW + 5), bx, by);
    const float mx = (ax + bx) * 0.5f, my = (ay + by) * 0.5f;
    {
        uint8_t w; RingWeights rw;
        const SecondaryResult r = f.Classify(mx, my, w, rw);
        EXPECT_LT(r.margin, 40);
    }
    const float tx[2] = { ax, bx }, ty[2] = { ay, by };
    for (int side = 0; side < 2; ++side)
    {
        int prev = -1;
        for (int i = 4; i <= 100; ++i)   // skip the exact tie region right at the midpoint
        {
            const float t = static_cast<float>(i) / 100.0f;
            const float x = mx + (tx[side] - mx) * t;
            const float y = my + (ty[side] - my) * t;
            uint8_t w; RingWeights rw;
            const SecondaryResult r = f.Classify(x, y, w, rw);
            EXPECT_EQ(r.secondary, side == 0 ? 3 : 5) << "t=" << t;
            if (prev >= 0) EXPECT_GE(static_cast<int>(r.margin), prev - 1) << "side " << side << " t=" << t;
            prev = r.margin;
        }
        EXPECT_GT(prev, 200);
    }
}

TEST(CellFieldBakeSecondary, OwnerIsRingEntryWithWinningClassesWhenAvailable)
{
    Fixture f;
    for (uint32_t i = 0; i < kW * kH; ++i)
    {
        f.primary[i] = static_cast<uint8_t>((i * 5 + i / 7) % 3 == 0 ? 1 : 0);
        f.secondary[i] = static_cast<uint8_t>((i * 11 + i / 5) % 4);
    }
    for (float y = 5.0f; y < 14.0f; y += 0.27f)
        for (float x = 3.0f; x < 13.0f; x += 0.31f)
        {
            uint8_t winner; RingWeights rw;
            const SecondaryResult r = f.Classify(x, y, winner, rw);
            bool inRing = false, exists = false;
            for (uint32_t i = 0; i < rw.count; ++i)
            {
                if (rw.cells[i] == r.owner) inRing = true;
                if (f.primary[rw.cells[i]] == winner && f.secondary[rw.cells[i]] == r.secondary) exists = true;
            }
            EXPECT_TRUE(inRing) << x << "," << y;
            if (exists)
            {
                EXPECT_EQ(f.primary[r.owner], winner) << x << "," << y;
                EXPECT_EQ(f.secondary[r.owner], r.secondary) << x << "," << y;
            }
        }
}

TEST(CellFieldBakeSecondary, OwnerIsHighestWeightThenEarlierEntryThenCentreFallback)
{
    const uint8_t prim[] = { 0, 0, 0, 0 };
    const uint8_t sec[]  = { 1, 2, 2, 2 };
    // winner secondary 2: weights 3 (cells 1), 1... tie between cells 1 and 2 broken to earlier
    SecondaryResult r = Detail::ClassifySecondary(MakeWeights({ 1.0f, 2.0f, 2.0f, 1.0f }), prim, sec, 0, 3);
    EXPECT_EQ(r.secondary, 2);
    EXPECT_EQ(r.owner, 1);
    r = Detail::ClassifySecondary(MakeWeights({ 1.0f, 2.0f, 3.0f, 1.0f }), prim, sec, 0, 3);
    EXPECT_EQ(r.owner, 2);
}

TEST(CellFieldBakeSecondary, OutsideSecondaryValues)
{
    const SecondaryResult r = Detail::OutsideSecondary();
    EXPECT_EQ(r.secondary, 0);
    EXPECT_EQ(r.margin, 255);
    EXPECT_EQ(r.owner, kNoOwner);
}

TEST(CellFieldBakeSecondary, TieGoesToLowerId)
{
    const uint8_t prim[] = { 0, 0 };
    const uint8_t sec[]  = { 7, 4 };
    SecondaryResult r = Detail::ClassifySecondary(MakeWeights({ 1.0f, 1.0f }), prim, sec, 0, 0);
    EXPECT_EQ(r.secondary, 4);
    EXPECT_EQ(r.margin, 0);
    EXPECT_EQ(r.owner, 1);
}

TEST(CellFieldBakeSecondary, SingleClassRingHasMargin255)
{
    const uint8_t prim[] = { 0, 0, 0 };
    const uint8_t sec[]  = { 6, 6, 6 };
    const SecondaryResult r = Detail::ClassifySecondary(MakeWeights({ 0.3f, 0.2f, 0.1f }), prim, sec, 0, 0);
    EXPECT_EQ(r.secondary, 6);
    EXPECT_EQ(r.margin, 255);
}

TEST(CellFieldBakeSecondary, MarginFormulaAndQuantisation)
{
    const uint8_t prim[] = { 0, 0 };
    const uint8_t sec[]  = { 1, 2 };
    // best 3, second 1: 2.5 * 2 / 4 = 1.25 -> clamped 1 -> 255
    EXPECT_EQ(Detail::ClassifySecondary(MakeWeights({ 3.0f, 1.0f }), prim, sec, 0, 0).margin, 255);
    // best 1.2, second 1: 2.5 * 0.2 / 2.2 = 0.22727 -> 58
    EXPECT_EQ(Detail::ClassifySecondary(MakeWeights({ 1.2f, 1.0f }), prim, sec, 0, 0).margin, 58);
}

TEST(CellFieldBakeSecondary, OnlyCellsWithWinningPrimaryCount)
{
    const uint8_t prim[] = { 0, 1, 1 };
    const uint8_t sec[]  = { 5, 9, 9 };
    SecondaryResult r = Detail::ClassifySecondary(MakeWeights({ 0.1f, 5.0f, 5.0f }), prim, sec, 0, 1);
    EXPECT_EQ(r.secondary, 5);
    EXPECT_EQ(r.margin, 255);
    EXPECT_EQ(r.owner, 0);
}

TEST(CellFieldBakeSecondary, NoRingCellWithWinningPrimaryUsesCentre)
{
    const uint8_t prim[] = { 1, 1, 1 };
    const uint8_t sec[]  = { 4, 5, 6 };
    const SecondaryResult r = Detail::ClassifySecondary(MakeWeights({ 1.0f, 1.0f, 1.0f }), prim, sec, 0, 2);
    EXPECT_EQ(r.secondary, 6);
    EXPECT_EQ(r.margin, 255);
    EXPECT_EQ(r.owner, 2);
}

TEST(CellFieldBakeSecondary, SecondaryIdBeyondMaxIsIgnoredAndDoesNotCrash)
{
    const uint8_t prim[] = { 0, 0, 0 };
    const uint8_t sec[]  = { 200, 255, 2 };
    const SecondaryResult r = Detail::ClassifySecondary(MakeWeights({ 5.0f, 5.0f, 1.0f }), prim, sec, 0, 0);
    EXPECT_EQ(r.secondary, 2);
    const uint8_t sec2[] = { 200, 255, 255 };
    const SecondaryResult r2 = Detail::ClassifySecondary(MakeWeights({ 1.0f, 1.0f, 1.0f }), prim, sec2, 0, 1);
    EXPECT_LT(r2.secondary, kMaxSecondary);
}
