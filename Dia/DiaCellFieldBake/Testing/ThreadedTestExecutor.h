#pragma once

// Test helper: real multi-threaded IParallelExecutor. Spawns up to N threads per ParallelFor; ranges of
// minRange are claimed from a shared atomic cursor. Header-only, no dependency on DiaDeferredStep.

#include <DiaParallelExecutor/IParallelExecutor.h>

#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>

namespace Dia::CellFieldBake::Testing
{
    class ThreadedTestExecutor final : public Dia::ParallelExecutor::IParallelExecutor
    {
    public:
        explicit ThreadedTestExecutor(uint32_t workers) : mWorkers(workers == 0 ? 1 : workers) {}

        void ParallelFor(uint32_t count, uint32_t minRange, const Dia::ParallelExecutor::RangeFn& fn) override
        {
            const uint32_t step = minRange == 0 ? 1 : minRange;
            const uint32_t ranges = (count + step - 1) / step;
            mLastRangeCount = ranges;
            std::atomic<uint32_t> cursor{ 0 };
            auto work = [&]()
            {
                for (;;)
                {
                    const uint32_t r = cursor.fetch_add(1);
                    if (r >= ranges) return;
                    const uint32_t b = r * step;
                    fn(b, std::min(count, b + step));
                }
            };
            const uint32_t n = std::min(mWorkers, ranges);
            std::vector<std::thread> threads;
            for (uint32_t i = 1; i < n; ++i) threads.emplace_back(work);
            work();
            for (auto& t : threads) t.join();
        }

        uint32_t GetLastRangeCount() const override { return mLastRangeCount; }

    private:
        uint32_t mWorkers;
        uint32_t mLastRangeCount = 0;
    };
}
