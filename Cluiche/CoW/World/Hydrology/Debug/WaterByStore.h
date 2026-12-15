// A5 Hydrology-Debug task 14: water by store, plain numbers (replaces the cut WeekTotalsRecord; no hydro.totals event).
// Spec: hydrology-debug.md D8a, AC 11, AC 22. Builds no JSON; the `state` reply builder (task 16) serialises it.
#pragma once

#include <cstdint>
#include <DraoiHexWorldHydrology/WaterInput.h>

namespace CoW::Hydrology {

struct WaterByStore
{
    // Per-store storage at the end of the week (double, same units as WaterTotals).
    double surface = 0, soil = 0, ground = 0, riverStore = 0, ice = 0, glacier = 0, basins = 0;
    double storage = 0;                 // WaterTotals::storage (the pipeline's own total)

    // Named flows of the week.
    double in = 0, seaOut = 0, etOut = 0, drawOut = 0, drawUnmet = 0, basinEvapOut = 0, fixedLakeMakeup = 0;
    double error = 0;                   // the pipeline's balance error

    uint32_t floodedCells = 0, deepCells = 0, glacierCells = 0;
    uint32_t largestTreeNodes = 0;
    bool     largestTreeNodesKnown = false;   // false on a default record; FromTotals sets it (the sim exposes it)

    double StoreSum() const { return surface + soil + ground + riverStore + ice + glacier + basins; }
    double OutSum() const   { return seaOut + etOut + drawOut + basinEvapOut; }

    static WaterByStore FromTotals(const Draoi::HexWorld::Hydrology::WaterTotals& totals);
};

} // namespace CoW::Hydrology
