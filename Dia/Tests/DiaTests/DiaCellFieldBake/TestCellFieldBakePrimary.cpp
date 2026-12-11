// TestCellFieldBakePrimary.cpp - Tests for primary class decision (majority threshold, other-class winner, 8-bit fractions)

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
using Dia::CellFieldBake::Detail::PrimaryResult;
using Dia::CellFieldBake::Testing::HexTestGrid;

namespace
{
    constexpr uint32_t kW = 9;
    constexpr uint32_t kH = 9;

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

    uint32_t Sum8(const PrimaryResult& r)
    {
        uint32_t s = 0;
        for (uint32_t i = 0; i < kMaxPrimary; ++i) s += r.fraction8[i];
        return s;
    }
}

TEST(CellFieldBakePrimary, MajorityAtOrAboveHalfWins)
{
    const uint8_t cls[] = { 0, 1 };
    BakeParams p;
    EXPECT_EQ(Detail::ClassifyPrimary(MakeWeights({ 1.0f, 1.0f }), cls, p).winner, 0);   // exactly 0.5
    EXPECT_EQ(Detail::ClassifyPrimary(MakeWeights({ 3.0f, 1.0f }), cls, p).winner, 0);
    EXPECT_EQ(Detail::ClassifyPrimary(MakeWeights({ 1.0f, 1.001f }), cls, p).winner, 1); // just below
}

TEST(CellFieldBakePrimary, BelowHalfLargerOtherClassWins)
{
    const uint8_t cls[] = { 0, 1, 2 };
    BakeParams p;
    EXPECT_EQ(Detail::ClassifyPrimary(MakeWeights({ 0.2f, 0.5f, 0.3f }), cls, p).winner, 1);
    EXPECT_EQ(Detail::ClassifyPrimary(MakeWeights({ 0.2f, 0.3f, 0.5f }), cls, p).winner, 2);
}

TEST(CellFieldBakePrimary, ExactTieGoesToLowerId)
{
    const uint8_t cls[] = { 0, 1, 2 };
    BakeParams p;
    EXPECT_EQ(Detail::ClassifyPrimary(MakeWeights({ 1.0f, 1.0f, 1.0f }), cls, p).winner, 1);
    const uint8_t cls2[] = { 0, 2, 1 };
    EXPECT_EQ(Detail::ClassifyPrimary(MakeWeights({ 1.0f, 1.0f, 1.0f }), cls2, p).winner, 1);
}

TEST(CellFieldBakePrimary, AllOthersZeroFallsBackToMajorityClass)
{
    const uint8_t cls[] = { 200, 255 };   // no valid class at all
    BakeParams p;
    p.primaryMajorityClass = 2;
    PrimaryResult r = Detail::ClassifyPrimary(MakeWeights({ 1.0f, 1.0f }), cls, p);
    EXPECT_EQ(r.winner, 2);
}

TEST(CellFieldBakePrimary, MajorityClassNotZero)
{
    const uint8_t cls[] = { 2, 0, 1 };
    BakeParams p;
    p.primaryMajorityClass = 2;
    PrimaryResult r = Detail::ClassifyPrimary(MakeWeights({ 0.6f, 0.3f, 0.1f }), cls, p);
    EXPECT_EQ(r.winner, 2);
    EXPECT_NEAR(r.fraction[2], 0.6f, 1e-5f);
    r = Detail::ClassifyPrimary(MakeWeights({ 0.4f, 0.1f, 0.5f }), cls, p);
    EXPECT_EQ(r.winner, 1);   // majority 0.4 < 0.5, class 1 beats class 0
}

TEST(CellFieldBakePrimary, FractionsAreWeightShares)
{
    const uint8_t cls[] = { 0, 1, 2, 0 };
    BakeParams p;
    PrimaryResult r = Detail::ClassifyPrimary(MakeWeights({ 1.0f, 2.0f, 1.0f, 4.0f }), cls, p);
    EXPECT_NEAR(r.fraction[0], 5.0f / 8.0f, 1e-6f);
    EXPECT_NEAR(r.fraction[1], 2.0f / 8.0f, 1e-6f);
    EXPECT_NEAR(r.fraction[2], 1.0f / 8.0f, 1e-6f);
    EXPECT_NEAR(r.fraction[3], 0.0f, 1e-6f);
    EXPECT_EQ(Sum8(r), 255u);
}

TEST(CellFieldBakePrimary, SweepAcrossBorderFlipsWhereLandFractionCrossesHalf)
{
    HexTestGrid grid{ kW, kH };
    HexFlatTopOddQOwner owner{ kW, kH };
    RingTable ring;
    ASSERT_TRUE(ring.Build(grid.desc));
    std::vector<uint8_t> cls(kW * kH);
    for (uint32_t y = 0; y < kH; ++y)
        for (uint32_t x = 0; x < kW; ++x)
            cls[y * kW + x] = (x < 4) ? 0 : ((y < 4) ? 1 : 2);   // land | ocean/lake

    BakeParams p;
    uint32_t flips = 0;
    int prev = -1;
    for (float x = 3.0f; x < 12.0f; x += 0.01f)
    {
        const float y = 6.0f;
        const uint16_t c = owner.OwnerOf(x, y);
        RingWeights rw;
        Detail::ComputeWeights(owner, ring, c, x, y, p.sigma2, rw);
        float land = 0.0f;
        for (uint32_t i = 0; i < rw.count; ++i)
            if (cls[rw.cells[i]] == 0) land += rw.w[i];
        const float frac = land / rw.sum;
        const PrimaryResult r = Detail::ClassifyPrimary(rw, cls.data(), p);
        if (frac >= 0.5f) EXPECT_EQ(r.winner, 0) << "x=" << x;
        else              EXPECT_NE(r.winner, 0) << "x=" << x;
        if (prev != -1 && prev != r.winner) ++flips;
        prev = r.winner;
    }
    EXPECT_GE(flips, 1u);
}

TEST(CellFieldBakePrimary, Fraction8SumsTo255AndOrdersWithFraction)
{
    HexTestGrid grid{ kW, kH };
    HexFlatTopOddQOwner owner{ kW, kH };
    RingTable ring;
    ASSERT_TRUE(ring.Build(grid.desc));
    std::vector<uint8_t> cls(kW * kH);
    for (uint32_t i = 0; i < cls.size(); ++i) cls[i] = static_cast<uint8_t>((i * 7 + i / 3) % 3);

    BakeParams p;
    uint32_t samples = 0;
    for (float y = 4.0f; y < 12.0f; y += 0.29f)
    {
        for (float x = 4.0f; x < 10.0f; x += 0.31f)
        {
            const uint16_t c = owner.OwnerOf(x, y);
            RingWeights rw;
            Detail::ComputeWeights(owner, ring, c, x, y, p.sigma2, rw);
            const PrimaryResult r = Detail::ClassifyPrimary(rw, cls.data(), p);
            EXPECT_EQ(Sum8(r), 255u);
            float fs = 0.0f;
            for (uint32_t k = 0; k < kMaxPrimary; ++k)
            {
                fs += r.fraction[k];
                EXPECT_NEAR(r.fraction8[k] / 255.0f, r.fraction[k], 1.0f / 255.0f + 1e-5f);
                for (uint32_t j = 0; j < kMaxPrimary; ++j)
                    if (r.fraction[k] > r.fraction[j])
                        EXPECT_GE(r.fraction8[k], r.fraction8[j]);
            }
            EXPECT_NEAR(fs, 1.0f, 1e-4f);
            ++samples;
        }
    }
    EXPECT_GT(samples, 200u);
}

TEST(CellFieldBakePrimary, OutsidePrimaryValues)
{
    BakeParams p;
    p.outsidePrimary = 1;
    PrimaryResult r = Detail::OutsidePrimary(p);
    EXPECT_EQ(r.winner, 1);
    EXPECT_FLOAT_EQ(r.fraction[1], 1.0f);
    EXPECT_EQ(r.fraction8[1], 255);
    EXPECT_EQ(Sum8(r), 255u);
    p.outsidePrimary = 3;
    r = Detail::OutsidePrimary(p);
    EXPECT_EQ(r.winner, 3);
    EXPECT_EQ(r.fraction8[3], 255);
    EXPECT_EQ(r.fraction8[0], 0);
}

TEST(CellFieldBakePrimary, OutOfRangeClassIdDoesNotCrash)
{
    const uint8_t cls[] = { 0, 200, 255, 1 };
    BakeParams p;
    PrimaryResult r = Detail::ClassifyPrimary(MakeWeights({ 1.0f, 1.0f, 1.0f, 1.0f }), cls, p);
    EXPECT_LT(r.winner, kMaxPrimary);
    EXPECT_EQ(Sum8(r), 255u);
    p.outsidePrimary = 200;
    r = Detail::OutsidePrimary(p);
    EXPECT_LT(r.winner, kMaxPrimary);
    EXPECT_EQ(Sum8(r), 255u);
}
