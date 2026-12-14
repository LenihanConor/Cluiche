// Hydrology pipeline: lifecycle and state management tests.
#include <gtest/gtest.h>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorldHydrology/HydrologyPipeline.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyDerive.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestAccess.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestExecutors.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

#include <vector>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Hydrology;
    namespace HT = Draoi::HexWorld::Hydrology::Testing;
    namespace T = Draoi::HexWorld::Testing;

    struct Rig
    {
        HydrologySimulation sim;
        HydrologyParameters params = MakeTestParameters(T::ShippedBiomeRegistry());
        Dia::Core::Containers::String256 err;
        bool Init(const HydrologyTerrain& t) { return sim.Initialise(t, params, T::ShippedBiomeRegistry(), err); }
    };

    // The F1 rule: lowest bed elevation in the footprint, ties by lowest cell index.
    uint32_t ExpectedPit(const HydrologyTerrain& t, const BasinRecord& r)
    {
        uint32_t pit = t.basinCells[r.firstCell];
        for (uint32_t k = 1; k < r.cellCount; ++k)
        {
            const uint32_t c = t.basinCells[r.firstCell + k];
            if (t.bedElevation[c] < t.bedElevation[pit] || (t.bedElevation[c] == t.bedElevation[pit] && c < pit)) pit = c;
        }
        return pit;
    }

    // Working-basin position owning `cell`, or kNoBasin.
    uint32_t WorkingBasinOf(const HydrologySimulation& sim, uint32_t cell)
    {
        const HydrologyTerrain& t = sim.Terrain();
        for (uint32_t w = 0; w < sim.WorkingBasins().Size(); ++w)
        {
            const BasinRecord& b = t.basins[sim.WorkingBasins()[w]];
            for (uint32_t k = 0; k < b.cellCount; ++k)
                if (t.basinCells[b.firstCell + k] == cell) return w;
        }
        return kNoBasin;
    }

    void ExpectPitsMatchRule(const HydrologyTerrain& t)
    {
        Rig r;
        ASSERT_TRUE(r.Init(t)) << r.err.AsCStr();
        const auto& pits = r.sim.BasinPitCells();
        const auto& working = r.sim.WorkingBasins();
        ASSERT_EQ(pits.Size(), working.Size());
        ASSERT_GT(pits.Size(), 0u);
        for (uint32_t w = 0; w < working.Size(); ++w)
            EXPECT_EQ(pits[w], ExpectedPit(t, t.basins[working[w]])) << "working basin " << w;
    }
}

TEST(HydrologyPipelineLifecycle, ExecutorsVisitEveryIndexOnce)
{
    // Test FixedRangeExecutor with various n values and counts
    for (uint32_t n : {1u, 2u, 7u, 16u})
    {
        for (uint32_t count : {1u, 2u, 7u, 16u, 100u, 256u, 1000u})
        {
            HT::FixedRangeExecutor executor(n);
            std::vector<int> hits(count, 0);
            executor.ParallelFor(count, 0, [&hits](uint32_t b, uint32_t e) {
                for (uint32_t i = b; i < e; ++i)
                {
                    hits[i]++;
                }
            });
            for (int h : hits)
            {
                EXPECT_EQ(h, 1) << "FixedRangeExecutor(n=" << n << ") with count=" << count
                                 << " did not visit every index exactly once";
            }
        }
    }

    // Test ReverseRangeExecutor with count > 256 (above the minimum range)
    {
        const uint32_t count = 1000u;
        HT::ReverseRangeExecutor executor(0);
        std::vector<int> hits(count, 0);
        executor.ParallelFor(count, 256, [&hits](uint32_t b, uint32_t e) {
            for (uint32_t i = b; i < e; ++i)
            {
                hits[i]++;
            }
        });
        for (int h : hits)
        {
            EXPECT_EQ(h, 1) << "ReverseRangeExecutor with count=1000 did not visit every index exactly once";
        }
    }
}

// AC (water-pipeline task 4): stored pit equals the F1 rule on the two-lakes grid (beds tie at rows 2 and 3).
TEST(HydrologyPipelineLifecycle, PitCellsMatchRuleOnTwoLakesGrid)
{
    ExpectPitsMatchRule(MakeTwoLakesDryBasinRiver());
}

// AC (water-pipeline task 4): tie grid, tied lowest beds listed in descending cell order; lowest index wins.
TEST(HydrologyPipelineLifecycle, PitCellTieBreaksToLowestCellIndex)
{
    const HydrologyTerrain t = MakeTiedPitBasin();
    ExpectPitsMatchRule(t);
    Rig r;
    ASSERT_TRUE(r.Init(t));
    EXPECT_EQ(r.sim.BasinPitCells()[0], 2u * t.width + 3u);
}

TEST(HydrologyPipelineLifecycle, LakeBiomeEqualsRegistryLakeRole)
{
    Rig r;
    ASSERT_TRUE(r.Init(MakeTwoLakesDryBasinRiver()));
    EXPECT_EQ(r.sim.LakeBiome(), T::ShippedBiomeRegistry().Role(BiomeRole::Lake));
    EXPECT_NE(r.sim.LakeBiome(), kNoBiome);
}

TEST(HydrologyPipelineLifecycle, InundatedMatchesIsInundatedAtSeveralLevels)
{
    const HydrologyTerrain t = MakeTwoLakesDryBasinRiver();
    Rig r;
    ASSERT_TRUE(r.Init(t));
    const uint32_t n = t.width * t.height;
    ASSERT_EQ(r.sim.Inundated().Size(), n);
    const float levels[] = { 0.0f, 7.5f, 7.6f, 8.2f, 9.0f };
    for (float level : levels)
    {
        BasinState& b = HT::MutableBasins(r.sim);
        for (uint32_t w = 0; w < b.level.Size(); ++w) b.level[w] = level;
        HT::SimulationAccess::BuildInundated(r.sim);
        uint32_t wet = 0;
        for (uint32_t c = 0; c < n; ++c)
        {
            const uint32_t w = WorkingBasinOf(r.sim, c);
            const uint8_t expect = IsInundated(r.sim.Terrain(), r.sim.Basins(), c, w) ? 1 : 0;
            EXPECT_EQ(r.sim.Inundated()[c], expect) << "level " << level << " cell " << c;
            if (w == kNoBasin) EXPECT_EQ(r.sim.Inundated()[c], 0) << "cell without basin must be 0";
            wet += expect;
        }
        if (level == 0.0f) EXPECT_EQ(wet, 0u);
        if (level == 9.0f) EXPECT_GT(wet, 0u);
    }
}

TEST(HydrologyPipelineLifecycle, MutableFieldsEditsAreVisibleThroughFields)
{
    Rig r;
    ASSERT_TRUE(r.Init(MakeTwoLakesDryBasinRiver()));
    HT::MutableFields(r.sim).riverFlow[5] = 3.25f;
    EXPECT_FLOAT_EQ(r.sim.Fields().riverFlow[5], 3.25f);
    EXPECT_EQ(&HT::MutableFields(r.sim), &r.sim.Fields());
    HT::MutableBasins(r.sim).volume[0] = 1.5f;
    EXPECT_FLOAT_EQ(r.sim.Basins().volume[0], 1.5f);
}
