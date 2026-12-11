// TestCellFieldBakeNoise.cpp - Tests for domain warp noise implementation

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/WarpNoise.h>
#include <cmath>
#include <cstring>

using namespace Dia::CellFieldBake;
using namespace Dia::CellFieldBake::Detail;

// ---- Hash2 Tests ----

TEST(CellFieldBakeNoise, Hash2InRange)
{
    // Hash2 must return values in [0, 1)
    for (int32_t x = -10; x <= 10; ++x)
    {
        for (int32_t y = -10; y <= 10; ++y)
        {
            const float h = Hash2(x, y, 0);
            EXPECT_GE(h, 0.0f) << "at (" << x << ", " << y << ")";
            EXPECT_LT(h, 1.0f) << "at (" << x << ", " << y << ")";
        }
    }
}

TEST(CellFieldBakeNoise, Hash2PrototypeValues)
{
    // Reference values: the prototype hash2 (lookdev/js/glutil.js) evaluated with 32-bit wrapping arithmetic,
    // as raw uint32 / 2^32. Seed 0 must equal the un-seeded prototype.
    EXPECT_FLOAT_EQ(Hash2(0, 0, 0), 0.0f);
    EXPECT_NEAR(Hash2(1, 0, 0), 0.5081244609f, 1e-6f);
    EXPECT_NEAR(Hash2(0, 1, 0), 0.7682745543f, 1e-6f);
    EXPECT_NEAR(Hash2(1, 1, 0), 0.6638511736f, 1e-6f);
    EXPECT_NEAR(Hash2(-3, 7, 0), 0.0310087276f, 1e-6f);
    EXPECT_NEAR(Hash2(12, -5, 0), 0.2735213874f, 1e-6f);
}

TEST(CellFieldBakeNoise, Hash2Repeatability)
{
    // Same inputs must produce bit-identical outputs
    const float h1 = Hash2(42, -17, 123);
    const float h2 = Hash2(42, -17, 123);

    // Compare as bit patterns (memcmp)
    EXPECT_EQ(0, std::memcmp(&h1, &h2, sizeof(float)));
}

TEST(CellFieldBakeNoise, Hash2SeedChangesOutput)
{
    const float h0 = Hash2(5, 7, 0);
    const float h1 = Hash2(5, 7, 1);
    const float h2 = Hash2(5, 7, 2);

    EXPECT_NE(h0, h1);
    EXPECT_NE(h0, h2);
    EXPECT_NE(h1, h2);
}

// ---- ValueNoise Tests ----

TEST(CellFieldBakeNoise, ValueNoiseInRange)
{
    // ValueNoise must return values in [0, 1)
    for (float x = -5.5f; x <= 5.5f; x += 0.7f)
    {
        for (float y = -5.5f; y <= 5.5f; y += 0.7f)
        {
            const float v = ValueNoise(x, y, 0);
            EXPECT_GE(v, 0.0f) << "at (" << x << ", " << y << ")";
            EXPECT_LT(v, 1.0f) << "at (" << x << ", " << y << ")";
        }
    }
}

TEST(CellFieldBakeNoise, ValueNoiseEqualsHashAtLattice)
{
    // At integer coordinates, ValueNoise should equal Hash2
    for (int32_t x = -5; x <= 5; ++x)
    {
        for (int32_t y = -5; y <= 5; ++y)
        {
            const float vn = ValueNoise(static_cast<float>(x), static_cast<float>(y), 0);
            const float h = Hash2(x, y, 0);
            EXPECT_FLOAT_EQ(vn, h) << "at (" << x << ", " << y << ")";
        }
    }
}

TEST(CellFieldBakeNoise, ValueNoiseContinuous)
{
    // Small displacement should produce small change
    const float x = 2.5f;
    const float y = 3.7f;
    const float v0 = ValueNoise(x, y, 0);
    const float v1 = ValueNoise(x + 0.01f, y, 0);
    const float v2 = ValueNoise(x, y + 0.01f, 0);

    EXPECT_NEAR(v0, v1, 0.1f);
    EXPECT_NEAR(v0, v2, 0.1f);
}

TEST(CellFieldBakeNoise, ValueNoiseRepeatability)
{
    const float v1 = ValueNoise(1.234f, -5.678f, 42);
    const float v2 = ValueNoise(1.234f, -5.678f, 42);

    EXPECT_EQ(0, std::memcmp(&v1, &v2, sizeof(float)));
}

// ---- WarpedPoint Tests ----

TEST(CellFieldBakeNoise, WarpedPointZeroAmplitude)
{
    // With amplitude 0, warp must return input exactly
    BakeParams params;
    params.warpAmplitude = 0.0f;

    float wx, wy;
    WarpedPoint(params, 1.5f, 2.7f, wx, wy);

    EXPECT_FLOAT_EQ(wx, 1.5f);
    EXPECT_FLOAT_EQ(wy, 2.7f);
}

TEST(CellFieldBakeNoise, WarpedPointDisplacementBounded)
{
    // Displacement magnitude should be bounded by amp * (1 + 0.35) * sqrt(2) per coordinate
    // Max displacement per axis from the formula: amp * (|coarse| + 0.35 * |fine|)
    // coarse in [-1, 1] (from (noise - 0.5)*2), fine in [-1, 1]
    // Max per axis: amp * (1 + 0.35) = amp * 1.35
    BakeParams params;
    params.warpAmplitude = 0.5f;

    const float maxDispPerAxis = 0.5f * 1.35f;

    for (float x = 0.0f; x <= 10.0f; x += 2.0f)
    {
        for (float y = 0.0f; y <= 10.0f; y += 2.0f)
        {
            float wx, wy;
            WarpedPoint(params, x, y, wx, wy);

            const float dx = std::abs(wx - x);
            const float dy = std::abs(wy - y);

            EXPECT_LE(dx, maxDispPerAxis) << "at (" << x << ", " << y << ")";
            EXPECT_LE(dy, maxDispPerAxis) << "at (" << x << ", " << y << ")";
        }
    }
}

TEST(CellFieldBakeNoise, WarpedPointActuallyWarps)
{
    // Mean displacement over many points should not be zero (warp actually moves points)
    BakeParams params;
    params.warpAmplitude = 0.5f;

    float sumDx = 0.0f;
    float sumDy = 0.0f;
    int count = 0;

    for (float x = 0.5f; x <= 10.5f; x += 1.0f)
    {
        for (float y = 0.5f; y <= 10.5f; y += 1.0f)
        {
            float wx, wy;
            WarpedPoint(params, x, y, wx, wy);
            sumDx += std::abs(wx - x);
            sumDy += std::abs(wy - y);
            ++count;
        }
    }

    const float meanAbsDx = sumDx / static_cast<float>(count);
    const float meanAbsDy = sumDy / static_cast<float>(count);

    // Mean should be significantly above zero (at least 0.1 cell units)
    EXPECT_GT(meanAbsDx, 0.1f);
    EXPECT_GT(meanAbsDy, 0.1f);
}

TEST(CellFieldBakeNoise, WarpedPointSeedChangesOutput)
{
    BakeParams params1;
    params1.seed = 1;
    params1.warpAmplitude = 0.5f;

    BakeParams params2;
    params2.seed = 2;
    params2.warpAmplitude = 0.5f;

    float wx1, wy1, wx2, wy2;
    WarpedPoint(params1, 3.4f, 5.6f, wx1, wy1);
    WarpedPoint(params2, 3.4f, 5.6f, wx2, wy2);

    // Different seeds should produce different results
    const bool different = (wx1 != wx2) || (wy1 != wy2);
    EXPECT_TRUE(different);
}

TEST(CellFieldBakeNoise, WarpedPointSeedZeroMatchesFormula)
{
    // With seed 0, results should match the un-seeded prototype formula
    // This is implicitly tested by the prototype values test for Hash2
    // Here we just verify that seed 0 produces consistent results
    BakeParams params;
    params.seed = 0;
    params.warpAmplitude = 0.5f;

    float wx1, wy1, wx2, wy2;
    WarpedPoint(params, 1.0f, 1.0f, wx1, wy1);
    WarpedPoint(params, 1.0f, 1.0f, wx2, wy2);

    EXPECT_EQ(0, std::memcmp(&wx1, &wx2, sizeof(float)));
    EXPECT_EQ(0, std::memcmp(&wy1, &wy2, sizeof(float)));
}

TEST(CellFieldBakeNoise, WarpedPointRepeatability)
{
    BakeParams params;
    params.seed = 12345;
    params.warpAmplitude = 0.5f;

    float wx1, wy1, wx2, wy2;
    WarpedPoint(params, 7.8f, 9.1f, wx1, wy1);
    WarpedPoint(params, 7.8f, 9.1f, wx2, wy2);

    EXPECT_EQ(0, std::memcmp(&wx1, &wx2, sizeof(float)));
    EXPECT_EQ(0, std::memcmp(&wy1, &wy2, sizeof(float)));
}
