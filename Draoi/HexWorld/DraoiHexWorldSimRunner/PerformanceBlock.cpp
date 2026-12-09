#include <DraoiHexWorldSimRunner/PerformanceBlock.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace Draoi::HexWorld::SimRunner
{
    bool IsDebugBuild()
    {
#if defined(DIA_DEBUG) || defined(_DEBUG)
        return true;
#else
        return false;
#endif
    }

    PerformanceLabel LabelPerformance(const PerfBudget& budget, double wallMs, double p95StepCpuMs, bool debugBuild)
    {
        if (debugBuild)
        {
            return PerformanceLabel::NotMeasured;
        }
        const bool hasWall = budget.wallMsLimit > 0.0;
        const bool hasStep = budget.stepCpuMsLimit > 0.0;
        if (!hasWall && !hasStep)
        {
            return PerformanceLabel::NotMeasured;
        }
        if ((hasWall && wallMs > budget.wallMsLimit) || (hasStep && p95StepCpuMs > budget.stepCpuMsLimit))
        {
            return PerformanceLabel::Over;
        }
        return PerformanceLabel::Within;
    }

    double Percentile(const double* samples, unsigned int count, double fraction)
    {
        if (samples == nullptr || count == 0)
        {
            return 0.0;
        }
        std::vector<double> sorted(samples, samples + count);
        std::sort(sorted.begin(), sorted.end());
        double rank = std::ceil(fraction * static_cast<double>(count));
        rank = std::max(1.0, std::min(rank, static_cast<double>(count)));
        return sorted[static_cast<size_t>(rank) - 1];
    }

    RunPerformance ComputeRunPerformance(double spinUpWallMs, double steppingWallMs, const double* stepCpuMs, unsigned int sampleCount,
                                         uint32_t rangeCount, ExecutorKind executor, const PerfBudget& budget, bool debugBuild)
    {
        RunPerformance p;
        p.spinUpWallMs = spinUpWallMs;
        p.steppingWallMs = steppingWallMs;
        p.rangeCount = rangeCount;
        p.executor = executor;
        double sum = 0.0;
        for (unsigned int i = 0; i < sampleCount; ++i)
        {
            sum += stepCpuMs[i];
            p.maxStepCpuMs = std::max(p.maxStepCpuMs, stepCpuMs[i]);
        }
        p.meanStepCpuMs = sampleCount > 0 ? sum / static_cast<double>(sampleCount) : 0.0;
        p.p95StepCpuMs = Percentile(stepCpuMs, sampleCount, 0.95);
        p.label = LabelPerformance(budget, spinUpWallMs + steppingWallMs, p.p95StepCpuMs, debugBuild);
        return p;
    }

    PerformanceLabel CombineLabels(PerformanceLabel a, PerformanceLabel b)
    {
        if (a == PerformanceLabel::Over || b == PerformanceLabel::Over) { return PerformanceLabel::Over; }
        if (a == PerformanceLabel::Within || b == PerformanceLabel::Within) { return PerformanceLabel::Within; }
        return PerformanceLabel::NotMeasured;
    }
}
