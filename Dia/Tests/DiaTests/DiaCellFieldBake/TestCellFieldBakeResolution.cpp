// TestCellFieldBakeResolution.cpp - Tests for ResolutionPolicy and ChooseTexelsPerUnit

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/ResolutionPolicy.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>

#include <cmath>
#include <vector>

using namespace Dia::CellFieldBake;
using Dia::CellFieldBake::Testing::HexTestGrid;

namespace
{
    // World generation sizes from spec:
    // Small: 66×42 (2,772 cells)
    // Standard: 80×52 (4,160 cells)
    // Large: 104×64 (6,656 cells)
    //
    // Hex grid extents (flat-top odd-q):
    // extentX = (width - 1) * 1.5 + 2
    // extentY = height * sqrt(3) + sqrt(3)/2
    //
    // Small: 66×42: extentX = 65*1.5 + 2 = 99.5, extentY = 42*1.732... + 0.866 = 73.6
    // Standard: 80×52: extentX = 79*1.5 + 2 = 120.5, extentY = 52*1.732... + 0.866 = 90.5
    // Large: 104×64: extentX = 103*1.5 + 2 = 156.5, extentY = 64*1.732... + 0.866 = 111.9

    constexpr float kSqrt3 = 1.7320508075688772f;

    class CellFieldBakeResolution : public ::testing::Test
    {
    protected:
        ResolutionPolicy kDefaultPolicy;

        float ComputeHexExtentX(uint32_t width)
        {
            return (width - 1) * 1.5f + 2.0f;
        }

        float ComputeHexExtentY(uint32_t height)
        {
            return height * kSqrt3 + kSqrt3 * 0.5f;
        }

        // Test grid owners for Small, Standard, Large
        HexFlatTopOddQOwner small_owner{ 66, 42 };
        HexFlatTopOddQOwner standard_owner{ 80, 52 };
        HexFlatTopOddQOwner large_owner{ 104, 64 };
    };

    // AC 6a: result is clamped to [tMin, tMax] (and hits the bounds exactly when the formula is outside them)
    TEST_F(CellFieldBakeResolution, ClampsToRange)
    {
        // Very small grid => wants T > tMax
        EXPECT_EQ(ChooseTexelsPerUnit(0.1f, 0.1f, 1, 0, kDefaultPolicy), kDefaultPolicy.tMax);
        // Very large grid => wants T < tMin
        EXPECT_EQ(ChooseTexelsPerUnit(100000.0f, 100000.0f, 1, 0, kDefaultPolicy), kDefaultPolicy.tMin);
        // In between: the formula, strictly inside the bounds
        const float t = ChooseTexelsPerUnit(400.0f, 400.0f, 2, 0, kDefaultPolicy);
        const double expected = std::sqrt(static_cast<double>(kDefaultPolicy.budgetBytes) / (13.0 * 400.0 * 400.0));
        EXPECT_GT(t, kDefaultPolicy.tMin);
        EXPECT_LT(t, kDefaultPolicy.tMax);
        EXPECT_NEAR(t, static_cast<float>(expected), 1e-4f);
    }

    // AC 6b: strictly decreases as the grid grows (all values chosen unclamped, so this is not vacuous)
    TEST_F(CellFieldBakeResolution, DecreaseWithGridGrowth)
    {
        // Same extent, increasing scalars decreases T
        const float t1 = ChooseTexelsPerUnit(400.0f, 400.0f, 1, 0, kDefaultPolicy);
        const float t2 = ChooseTexelsPerUnit(400.0f, 400.0f, 2, 0, kDefaultPolicy);
        const float t4 = ChooseTexelsPerUnit(400.0f, 400.0f, 4, 0, kDefaultPolicy);
        EXPECT_GT(t1, t2);
        EXPECT_GT(t2, t4);
        EXPECT_GT(t4, kDefaultPolicy.tMin);
        EXPECT_LT(t1, kDefaultPolicy.tMax);

        // Same scalars, increasing extents decreases T
        const float t_small = ChooseTexelsPerUnit(300.0f, 300.0f, 2, 0, kDefaultPolicy);
        const float t_med = ChooseTexelsPerUnit(400.0f, 400.0f, 2, 0, kDefaultPolicy);
        const float t_large = ChooseTexelsPerUnit(500.0f, 500.0f, 2, 0, kDefaultPolicy);
        EXPECT_GT(t_small, t_med);
        EXPECT_GT(t_med, t_large);
        EXPECT_GT(t_large, kDefaultPolicy.tMin);
        EXPECT_LT(t_small, kDefaultPolicy.tMax);

        // Extra bytes count like scalars
        EXPECT_GT(t2, ChooseTexelsPerUnit(400.0f, 400.0f, 2, 8, kDefaultPolicy));
    }

    // AC 6c: strictly increasing with budget (unclamped values)
    TEST_F(CellFieldBakeResolution, IncreaseWithBudget)
    {
        ResolutionPolicy smallBudget;
        smallBudget.budgetBytes = 40u << 20;  // 40 MiB

        ResolutionPolicy largeBudget;
        largeBudget.budgetBytes = 160u << 20;  // 160 MiB

        const float tSmall = ChooseTexelsPerUnit(400.0f, 400.0f, 2, 0, smallBudget);
        const float tDefault = ChooseTexelsPerUnit(400.0f, 400.0f, 2, 0, kDefaultPolicy);
        const float tLarge = ChooseTexelsPerUnit(400.0f, 400.0f, 2, 0, largeBudget);

        EXPECT_GT(tSmall, kDefaultPolicy.tMin);
        EXPECT_LT(tLarge, kDefaultPolicy.tMax);
        EXPECT_LT(tSmall, tDefault);
        EXPECT_LT(tDefault, tLarge);
    }

    // AC 6d: for an unclamped case, a real bake at the chosen T has ByteSize() within the budget (the
    // texel grid is ceil'd, so allow 2% slack) and the policy's bytes-per-texel matches BakedFields::ByteSize().
    TEST_F(CellFieldBakeResolution, ByteSizeFitsWithinBudgetUnclamped)
    {
        const uint32_t w = 20, h = 14, scalarCount = 2;
        HexTestGrid grid(w, h);
        HexFlatTopOddQOwner owner(w, h);
        std::vector<uint8_t> prim(w * h, 0), sec(w * h, 0);
        std::vector<float> layerA(w * h, 1.0f), layerB(w * h, 2.0f);
        const float* layers[2] = { layerA.data(), layerB.data() };
        BakeInputs inputs;
        inputs.grid = &grid.desc;
        inputs.primaryClass = prim.data();
        inputs.secondaryClass = sec.data();
        inputs.scalarLayers = layers;
        inputs.scalarCount = scalarCount;

        ResolutionPolicy policy;
        policy.budgetBytes = 400u << 10;
        const float t = ChooseTexelsPerUnit(ComputeHexExtentX(w), ComputeHexExtentY(h), scalarCount, 0, policy);
        ASSERT_GT(t, policy.tMin);
        ASSERT_LT(t, policy.tMax);

        BakeParams params;
        params.texelsPerUnit = t;
        BakedFields out;
        ASSERT_TRUE(Bake(inputs, owner, params, out));

        const size_t texels = static_cast<size_t>(out.rect.w) * out.rect.h;
        EXPECT_EQ(out.ByteSize(), texels * (2 * scalarCount + 4 + 3 + 2));
        EXPECT_LE(out.ByteSize(), static_cast<size_t>(policy.budgetBytes * 1.02));
    }

    // AC 6e: at default budget, Small/Standard/Large with 5 scalars and 4 extra bytes all get tMax
    TEST_F(CellFieldBakeResolution, DefaultBudgetGivesMaxForWorldSizes)
    {
        const uint32_t scalarCount = 5;      // 4 fields + 1 DraoiHexWorldRelief weight
        const uint32_t extraBytes = 4;       // river field

        float extentXSmall = ComputeHexExtentX(66);
        float extentYSmall = ComputeHexExtentY(42);
        float tSmall = ChooseTexelsPerUnit(extentXSmall, extentYSmall, scalarCount, extraBytes, kDefaultPolicy);

        float extentXStd = ComputeHexExtentX(80);
        float extentYStd = ComputeHexExtentY(52);
        float tStd = ChooseTexelsPerUnit(extentXStd, extentYStd, scalarCount, extraBytes, kDefaultPolicy);

        float extentXLarge = ComputeHexExtentX(104);
        float extentYLarge = ComputeHexExtentY(64);
        float tLarge = ChooseTexelsPerUnit(extentXLarge, extentYLarge, scalarCount, extraBytes, kDefaultPolicy);

        // All should be tMax (the most demanding is Large)
        EXPECT_FLOAT_EQ(tSmall, kDefaultPolicy.tMax);
        EXPECT_FLOAT_EQ(tStd, kDefaultPolicy.tMax);
        EXPECT_FLOAT_EQ(tLarge, kDefaultPolicy.tMax);

        // Verify that at Large, the byte size fits or is very close to budget
        // (may exceed by a small amount due to ceil on texel grid)
        uint32_t tw = static_cast<uint32_t>(std::ceil(extentXLarge * kDefaultPolicy.tMax));
        uint32_t th = static_cast<uint32_t>(std::ceil(extentYLarge * kDefaultPolicy.tMax));
        uint64_t texelCount = static_cast<uint64_t>(tw) * th;
        uint32_t bytesPerTexel = 2 * scalarCount + 4 + 3 + 2 + extraBytes;  // 23 bytes
        uint64_t totalBytes = texelCount * bytesPerTexel;

        // 23 bytes/texel * 3.4M texels ~ 78.2 MB, should fit in 80 MB budget
        EXPECT_LE(totalBytes, kDefaultPolicy.budgetBytes);
        EXPECT_GE(totalBytes, kDefaultPolicy.budgetBytes * 0.90);  // should be close
    }

    // Non-positive extents should return tMax
    TEST_F(CellFieldBakeResolution, NonPositiveExtentsReturnTMax)
    {
        float t0 = ChooseTexelsPerUnit(0.0f, 100.0f, 2, 0, kDefaultPolicy);
        EXPECT_EQ(t0, kDefaultPolicy.tMax);

        float tNeg = ChooseTexelsPerUnit(-5.0f, 100.0f, 2, 0, kDefaultPolicy);
        EXPECT_EQ(tNeg, kDefaultPolicy.tMax);

        float t0_0 = ChooseTexelsPerUnit(100.0f, 0.0f, 2, 0, kDefaultPolicy);
        EXPECT_EQ(t0_0, kDefaultPolicy.tMax);
    }

    // Test with custom policy (smaller budget): unclamped result follows the formula, the custom bounds clamp
    TEST_F(CellFieldBakeResolution, CustomPolicy)
    {
        ResolutionPolicy custom;
        custom.tMin = 2.0f;
        custom.tMax = 10.0f;
        custom.budgetBytes = 20u << 20;  // 20 MiB

        // 400x400, 13 B/texel: sqrt(20 MiB / 2.08e6) = 3.17, inside [2, 10]
        const float t = ChooseTexelsPerUnit(400.0f, 400.0f, 2, 0, custom);
        const double expected = std::sqrt(static_cast<double>(custom.budgetBytes) / (13.0 * 400.0 * 400.0));
        EXPECT_NEAR(t, static_cast<float>(expected), 1e-4f);
        // 100x100 wants 12.7: clamped to the custom tMax; 3000x3000 wants 0.4: clamped to the custom tMin
        EXPECT_EQ(ChooseTexelsPerUnit(100.0f, 100.0f, 2, 0, custom), custom.tMax);
        EXPECT_EQ(ChooseTexelsPerUnit(3000.0f, 3000.0f, 2, 0, custom), custom.tMin);
    }

    // Edge case: zero budget
    TEST_F(CellFieldBakeResolution, ZeroBudgetReturnsTMax)
    {
        ResolutionPolicy zeroBudget;
        zeroBudget.budgetBytes = 0;

        float t = ChooseTexelsPerUnit(100.0f, 100.0f, 2, 0, zeroBudget);
        EXPECT_EQ(t, zeroBudget.tMax);
    }
}
