// PerformanceBlock: per-run timing numbers and their Within / Over / NotMeasured label. Informational only.
#pragma once

#include <DraoiHexWorldSimRunner/RunPlan.h>
#include <DraoiHexWorldSimRunner/RunReport.h>
#include <DraoiHexWorldSimRunner/WorldSimAdapter.h>

#include <cstdint>

namespace Draoi::HexWorld::SimRunner
{
    struct RunPerformance
    {
        double           spinUpWallMs = 0.0;
        double           steppingWallMs = 0.0;
        double           maxStepCpuMs = 0.0;
        double           meanStepCpuMs = 0.0;
        double           p95StepCpuMs = 0.0;     // nearest rank over the per-step samples
        uint32_t         rangeCount = 0;
        ExecutorKind     executor = ExecutorKind::Capped;
        PerformanceLabel label = PerformanceLabel::NotMeasured;
    };

    // True in Debug builds (DIA_DEBUG / _DEBUG), where timings are never judged.
    bool IsDebugBuild();

    // NotMeasured in a Debug build or when the budget has no limit; Over when wall time exceeds wallMsLimit or the p95 step
    // CPU exceeds stepCpuMsLimit (limits <= 0 are ignored); Within otherwise.
    PerformanceLabel LabelPerformance(const PerfBudget& budget, double wallMs, double p95StepCpuMs, bool debugBuild);

    // stepCpuMs holds one sample per stepped week (may be empty).
    RunPerformance ComputeRunPerformance(double spinUpWallMs, double steppingWallMs, const double* stepCpuMs, unsigned int sampleCount,
                                         uint32_t rangeCount, ExecutorKind executor, const PerfBudget& budget, bool debugBuild);

    // Nearest-rank percentile (fraction in 0..1) of the samples; 0 for none.
    double Percentile(const double* samples, unsigned int count, double fraction);

    // Combines the per-run labels: Over if any is Over, else Within if any is Within, else NotMeasured.
    PerformanceLabel CombineLabels(PerformanceLabel a, PerformanceLabel b);
}
