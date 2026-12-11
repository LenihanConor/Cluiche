// TestCellFieldBakeScalars.cpp - Tests for the internal texel kernel (weights and smooth scalars)

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TexelKernel.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/RingTable.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>
#include <cmath>
#include <vector>

using namespace Dia::CellFieldBake;
using Dia::CellFieldBake::Detail::RingTable;
using Dia::CellFieldBake::Detail::RingWeights;
using Dia::CellFieldBake::Testing::HexTestGrid;

namespace
{
    constexpr uint32_t kW = 9;
    constexpr uint32_t kH = 9;
    constexpr float kSigma2 = 0.7f;

    struct Fixture
    {
        HexTestGrid grid{ kW, kH };
        HexFlatTopOddQOwner owner{ kW, kH };
        RingTable ring;
        Fixture() { EXPECT_TRUE(ring.Build(grid.desc)); }
    };
}

TEST(CellFieldBakeScalars, WeightsAreInUnitIntervalAndCentreIsMaxAtItsCentre)
{
    Fixture f;
    const uint16_t cell = 4 * kW + 4;
    float cx, cy;
    f.owner.CellCentre(cell, cx, cy);
    RingWeights rw;
    Detail::ComputeWeights(f.owner, f.ring, cell, cx, cy, kSigma2, rw);
    ASSERT_EQ(rw.count, 19u);
    EXPECT_EQ(rw.cells[0], cell);
    EXPECT_FLOAT_EQ(rw.w[0], 1.0f);
    float sum = 0;
    for (uint32_t i = 0; i < rw.count; ++i)
    {
        EXPECT_GT(rw.w[i], 0.0f);
        EXPECT_LE(rw.w[i], 1.0f);
        EXPECT_LE(rw.w[i], rw.w[0]);
        sum += rw.w[i];
    }
    EXPECT_NEAR(rw.sum, sum, 1e-5f);
}

TEST(CellFieldBakeScalars, WeightMatchesHandComputedValueAtNeighbourCentre)
{
    Fixture f;
    const uint16_t cell = 4 * kW + 4;
    float nx, ny;
    f.owner.CellCentre(static_cast<uint16_t>(cell - 1), nx, ny);   // adjacent column, centre distance sqrt(3)
    RingWeights rw;
    Detail::ComputeWeights(f.owner, f.ring, cell, nx, ny, kSigma2, rw);
    bool found = false;
    for (uint32_t i = 0; i < rw.count; ++i)
    {
        if (rw.cells[i] == cell - 1) { EXPECT_NEAR(rw.w[i], 1.0f, 1e-6f); found = true; }
        if (rw.cells[i] == cell)     { EXPECT_NEAR(rw.w[i], std::exp(-3.0f / kSigma2), 1e-6f); }
    }
    EXPECT_TRUE(found);
}

TEST(CellFieldBakeScalars, ConstantLayerIsExactAtEverySampledInteriorPoint)
{
    Fixture f;
    std::vector<float> layer(kW * kH, 3.25f);
    uint32_t samples = 0;
    for (float y = 4.0f; y < 12.0f; y += 0.37f)
    {
        for (float x = 4.0f; x < 10.0f; x += 0.41f)
        {
            const uint16_t c = f.owner.OwnerOf(x, y);
            ASSERT_NE(c, kNoOwner);
            RingWeights rw;
            Detail::ComputeWeights(f.owner, f.ring, c, x, y, kSigma2, rw);
            EXPECT_NEAR(Detail::SmoothScalar(rw, layer.data()), 3.25f, 1e-5f);
            ++samples;
        }
    }
    EXPECT_GT(samples, 100u);
}

TEST(CellFieldBakeScalars, OutsideScalarReturnsValueOrZeroWhenNull)
{
    const float outs[3] = { 0.5f, -2.0f, 7.0f };
    BakeInputs in;
    in.outsideScalars = outs;
    in.scalarCount = 3;
    EXPECT_FLOAT_EQ(Detail::OutsideScalar(in, 0), 0.5f);
    EXPECT_FLOAT_EQ(Detail::OutsideScalar(in, 1), -2.0f);
    EXPECT_FLOAT_EQ(Detail::OutsideScalar(in, 2), 7.0f);
    in.outsideScalars = nullptr;
    EXPECT_FLOAT_EQ(Detail::OutsideScalar(in, 1), 0.0f);
}

TEST(CellFieldBakeScalars, ColumnRampIsMonotonicWithoutStaircase)
{
    Fixture f;
    std::vector<float> layer(kW * kH);
    for (uint32_t r = 0; r < kH; ++r)
        for (uint32_t c = 0; c < kW; ++c)
            layer[r * kW + c] = static_cast<float>(c);

    const float y = 7.3f;
    const float step = 1.0f / 14.0f;
    float prev = 0;
    bool first = true;
    uint32_t n = 0;
    for (float x = 4.0f; x < 10.0f; x += step)
    {
        const uint16_t c = f.owner.OwnerOf(x, y);
        ASSERT_NE(c, kNoOwner);
        RingWeights rw;
        Detail::ComputeWeights(f.owner, f.ring, c, x, y, kSigma2, rw);
        const float v = Detail::SmoothScalar(rw, layer.data());
        if (!first)
        {
            EXPECT_GE(v, prev - 1e-5f) << "x=" << x;
            EXPECT_LT(v - prev, 0.25f) << "x=" << x;
        }
        prev = v;
        first = false;
        ++n;
    }
    EXPECT_GT(n, 80u);
}

TEST(CellFieldBakeScalars, TinySigmaApproachesNearestCellValue)
{
    Fixture f;
    std::vector<float> layer(kW * kH);
    for (uint32_t i = 0; i < kW * kH; ++i) layer[i] = static_cast<float>(i) * 0.5f;
    for (float y = 4.0f; y < 12.0f; y += 0.53f)
    {
        for (float x = 4.0f; x < 10.0f; x += 0.47f)
        {
            const uint16_t c = f.owner.OwnerOf(x, y);
            ASSERT_NE(c, kNoOwner);
            RingWeights rw;
            Detail::ComputeWeights(f.owner, f.ring, c, x, y, 1e-3f, rw);
            EXPECT_NEAR(Detail::SmoothScalar(rw, layer.data()), layer[c], 1e-3f);
        }
    }
}
