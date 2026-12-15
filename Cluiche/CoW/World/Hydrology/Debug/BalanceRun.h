// A5 Hydrology-Debug task 17: BalanceRun. Pure synchronous balance check behind `cow.hydro.balance weeks=N`.
// Spec: hydrology-debug.md AC 20, AC 25, D8c (weeks 1 to 4, synchronous, on a copy, no async, no larger cap).
// Copies the committed simulation (value copy, so the original is never touched), steps the COPY `weeks` times under a
// constant fixed-input driver on a SerialExecutor and reports the worst |WaterTotals::error|.
#pragma once

#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <World/Hydrology/Debug/WaterByStore.h>

#include <cstdint>

namespace CoW::Hydrology {

constexpr uint32_t kBalanceRunMinWeeks = 1;
constexpr uint32_t kBalanceRunMaxWeeks = 4;

struct BalanceRunInput
{
    float waterToGround = 0.0f;   // constant weekly water per cell (the caller passes the last applied week's mean)
    float temperature = 0.5f;     // constant temperature in [0, 1]
};

struct BalanceRunResult
{
    bool ok = false;
    const char* field = "";       // names the offending field on failure ("weeks", "input", "simulation")
    const char* error = "";       // static text
    uint32_t weeks = 0;
    double weekError[kBalanceRunMaxWeeks] = {0, 0, 0, 0};   // signed pipeline error per week
    double worstError = 0.0;      // max of |error| over the weeks
    WaterByStore finalStores;     // totals of the last stepped week
};

BalanceRunResult RunBalance(const Draoi::HexWorld::Hydrology::HydrologySimulation& sim,
                            const Draoi::HexWorld::Hydrology::HydrologyParameters& params,
                            uint32_t weeks, const BalanceRunInput& input);

} // namespace CoW::Hydrology
