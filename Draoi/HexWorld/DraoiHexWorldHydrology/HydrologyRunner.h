// A5 hydrology runner: the one week loop over a caller-owned HydrologySimulation (synchronous oracle and spin-up body).
// Plain library class: no module, no scheduler, state in / state out. The caller picks the thread and the executor.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md (HydrologyRunner, AC 10, 13a, 13b)
#pragma once

#include <DiaParallelExecutor/IParallelExecutor.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/WaterInput.h>

#include <cstdint>

namespace Draoi::HexWorld::Hydrology {

class HydrologyRunner
{
public:
    // Called with the number of weeks completed before each week (0 before the first). Return true to cancel.
    // Checked only between weeks, so a cancelled run leaves whole committed weeks. A null function never cancels.
    typedef bool (*CancelFn)(void* context, uint32_t weeksDone);

    // `sim` is caller-owned, already Initialised (and phase-seeded if wanted), and must outlive the runner.
    explicit HydrologyRunner(HydrologySimulation& sim) : mSim(&sim) {}

    // One week: input.week is set to weekIndex % 52, then HydrologySimulation::Step runs and the committed week is set to
    // weekIndex. False (nothing runs) when the simulation is not initialised.
    bool StepWeek(uint32_t weekIndex, const HydrologyParameters& params, const WaterInput& input,
                  Dia::ParallelExecutor::IParallelExecutor& executor);

    // Runs weeks 0 .. weeks-1 on the fixed driver. 0 weeks is a no-op (cancel is not consulted). False if cancelled.
    bool RunFixed(const FixedWaterInput& driver, uint32_t weeks, const HydrologyParameters& params,
                  Dia::ParallelExecutor::IParallelExecutor& executor, CancelFn cancelled = nullptr, void* cancelContext = nullptr);

    HydrologySimulation&       Sim()       { return *mSim; }
    const HydrologySimulation& Sim() const { return *mSim; }

private:
    HydrologySimulation* mSim;
};

} // namespace Draoi::HexWorld::Hydrology
