// Hydrology pipeline: BasinCurve edge tests (water-pipeline task 7, AC 13 curve half). The curve itself is Feature 1's.
#include <gtest/gtest.h>

#include <DraoiHexWorldHydrology/BasinCurve.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>

#include <algorithm>
#include <vector>

namespace
{
    using namespace Draoi::HexWorld::Hydrology;

    constexpr float kSpill = 9.0f;

    // A dry column basin with the given beds and spill height 9, plus its curve at `depthScale`.
    struct CurveRig
    {
        HydrologyTerrain terrain;
        BasinCurve curve;
        std::vector<float> beds;
        float depthScale = 0.0f;
        CurveRig(std::vector<float> bedList, float scale) : beds(std::move(bedList)), depthScale(scale)
        {
            terrain = TestGridDetail::Blank();
            TestGridDetail::AddColumnBasin(terrain, 3, 1, static_cast<uint32_t>(beds.size()), beds.data(), kSpill, false);
            curve.Build(terrain, terrain.basins[0], depthScale);
        }
        // Independent hand sum: sum over cells with bed < spill of (spill - bed) * depthScale.
        float HandCapacity() const
        {
            float sum = 0.0f;
            for (float b : beds) if (b < kSpill) sum += (kSpill - b) * depthScale;
            return sum;
        }
    };
}

TEST(HydrologyPipelineBasin, CapacityEqualsHandSumWithDepthScale)
{
    for (float scale : { 20.0f, 3.0f, 0.5f })
    {
        CurveRig rig({ 8.0f, 7.5f, 7.5f, 8.5f }, scale);
        EXPECT_NEAR(rig.curve.Capacity(), rig.HandCapacity(), 1e-4f * std::max(1.0f, rig.HandCapacity())) << "scale " << scale;
        EXPECT_NEAR(rig.curve.Capacity(), 4.5f * scale, 1e-4f * std::max(1.0f, 4.5f * scale));   // (1 + 1.5 + 1.5 + 0.5) * scale
        EXPECT_FLOAT_EQ(rig.curve.SpillHeight(), kSpill);
        EXPECT_FLOAT_EQ(rig.curve.LowestBed(), 7.5f);
    }
}

TEST(HydrologyPipelineBasin, LevelForVolumeIsMonotoneAndBounded)
{
    CurveRig rig({ 8.0f, 7.0f, 7.5f, 8.5f, 8.0f }, 20.0f);
    const float cap = rig.curve.Capacity();
    float prev = rig.curve.LevelForVolume(-5.0f);
    EXPECT_FLOAT_EQ(prev, rig.curve.LowestBed());
    for (int i = 0; i <= 240; ++i)
    {
        const float v = cap * 1.2f * static_cast<float>(i) / 240.0f;
        const float level = rig.curve.LevelForVolume(v);
        EXPECT_GE(level, prev) << "volume " << v;
        EXPECT_GE(level, rig.curve.LowestBed());
        EXPECT_LE(level, kSpill);
        prev = level;
    }
}

TEST(HydrologyPipelineBasin, LevelInterpolatesBetweenSortedBeds)
{
    // Sorted beds 7, 7.5, 8, 8.5, 8 -> 7, 7.5, 8, 8, 8.5. Scale 2 keeps the hand arithmetic exact.
    const float s = 2.0f;
    CurveRig rig({ 8.0f, 7.0f, 7.5f, 8.5f, 8.0f }, s);
    // Segment 7..7.5 has 1 cell wet: volume = (L - 7) * s.
    EXPECT_NEAR(rig.curve.LevelForVolume(0.25f * s), 7.25f, 1e-5f);
    // Segment 7.5..8 has 2 cells wet: volume = 0.5 * s + 2 * s * (L - 7.5).
    EXPECT_NEAR(rig.curve.LevelForVolume(0.5f * s + 2.0f * s * 0.1f), 7.6f, 1e-5f);
    // Segment 8..8.5 has 4 cells wet (two beds at 8): volume = 0.5 s + 2 s * 0.5 + 4 s (L - 8)... = 1.5 s + 4 s x.
    EXPECT_NEAR(rig.curve.LevelForVolume(1.5f * s + 4.0f * s * 0.125f), 8.125f, 1e-5f);
    // Segment 8.5..9 has 5 cells wet: volume = 1.5 s + 4 s * 0.5 + 5 s x.
    EXPECT_NEAR(rig.curve.LevelForVolume(3.5f * s + 5.0f * s * 0.2f), 8.7f, 1e-5f);
    // Round trip with VolumeForLevel across the whole curve.
    for (float level : { 7.1f, 7.5f, 7.9f, 8.0f, 8.3f, 8.5f, 8.9f })
        EXPECT_NEAR(rig.curve.LevelForVolume(rig.curve.VolumeForLevel(level)), level, 1e-4f) << "level " << level;
}

TEST(HydrologyPipelineBasin, EqualBedsGiveOneLinearSegment)
{
    CurveRig rig({ 8.0f, 8.0f, 8.0f, 8.0f }, 5.0f);
    EXPECT_NEAR(rig.curve.Capacity(), 4.0f * 1.0f * 5.0f, 1e-4f);
    EXPECT_NEAR(rig.curve.LevelForVolume(rig.curve.Capacity() * 0.5f), 8.5f, 1e-5f);
    EXPECT_NEAR(rig.curve.LevelForVolume(rig.curve.Capacity() * 0.25f), 8.25f, 1e-5f);
    EXPECT_NEAR(rig.curve.VolumeForLevel(8.5f), rig.curve.Capacity() * 0.5f, 1e-4f);
    EXPECT_FLOAT_EQ(rig.curve.LevelForVolume(0.0f), 8.0f);
    float prev = 0.0f;
    for (int i = 0; i <= 40; ++i)
    {
        const float level = rig.curve.LevelForVolume(rig.curve.Capacity() * static_cast<float>(i) / 40.0f);
        EXPECT_GE(level, prev);
        prev = level;
    }
}

TEST(HydrologyPipelineBasin, OneCellBasin)
{
    CurveRig rig({ 8.0f }, 20.0f);
    EXPECT_NEAR(rig.curve.Capacity(), 20.0f, 1e-4f);
    EXPECT_FLOAT_EQ(rig.curve.LowestBed(), 8.0f);
    EXPECT_NEAR(rig.curve.LevelForVolume(5.0f), 8.25f, 1e-5f);
    EXPECT_NEAR(rig.curve.LevelForVolume(20.0f), kSpill, 1e-5f);
    EXPECT_NEAR(rig.curve.VolumeForLevel(8.5f), 10.0f, 1e-4f);
}

TEST(HydrologyPipelineBasin, VolumeAboveCapacityClampsAtSpillHeight)
{
    CurveRig rig({ 8.0f, 7.5f, 7.5f, 8.5f }, 20.0f);
    const float cap = rig.curve.Capacity();
    EXPECT_FLOAT_EQ(rig.curve.LevelForVolume(cap), kSpill);
    EXPECT_FLOAT_EQ(rig.curve.LevelForVolume(cap * 1.0001f + 1.0f), kSpill);
    EXPECT_FLOAT_EQ(rig.curve.LevelForVolume(cap * 100.0f), kSpill);
    EXPECT_FLOAT_EQ(rig.curve.VolumeForLevel(kSpill + 3.0f), cap);
    EXPECT_FLOAT_EQ(rig.curve.VolumeForLevel(rig.curve.LowestBed() - 3.0f), 0.0f);
    EXPECT_FLOAT_EQ(rig.curve.LevelForVolume(0.0f), rig.curve.LowestBed());
}

TEST(HydrologyPipelineBasin, BedsAboveSpillHeightContributeNothing)
{
    // Beds 9.5 and 9.0 are at or above the spill height 9: only the 8.0 cell holds water.
    CurveRig rig({ 9.5f, 8.0f, 9.0f }, 4.0f);
    EXPECT_NEAR(rig.curve.Capacity(), 1.0f * 4.0f, 1e-5f);
    EXPECT_NEAR(rig.curve.Capacity(), rig.HandCapacity(), 1e-5f);
    EXPECT_NEAR(rig.curve.LevelForVolume(2.0f), 8.5f, 1e-5f);
    EXPECT_FLOAT_EQ(rig.curve.LevelForVolume(rig.curve.Capacity() * 2.0f), kSpill);
}
