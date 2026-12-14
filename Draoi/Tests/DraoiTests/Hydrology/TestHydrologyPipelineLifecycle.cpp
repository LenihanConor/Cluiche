// Hydrology pipeline: lifecycle and state management tests.
#include <gtest/gtest.h>

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorldHydrology/HydrologyPipeline.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestExecutors.h>

#include <vector>

namespace
{
    using namespace Draoi::HexWorld::Hydrology;
    namespace HT = Draoi::HexWorld::Hydrology::Testing;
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
