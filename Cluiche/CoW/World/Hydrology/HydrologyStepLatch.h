// Everything one hydrology step needs, latched by the stage on SimPU at Capture so Run reads only this (DFS-002).
#pragma once

#include <DraoiHexWorldHydrology/HydrologyLatch.h>
#include <World/Hydrology/HydrologyInputResolver.h>

#include <stdint.h>

namespace CoW {
namespace Hydrology {

struct HydrologyStepLatch
{
    Draoi::HexWorld::Hydrology::HydrologyLatch simLatch;   // parameter snapshot + pending biome edits (sim.Capture)
    ResolvedWaterInput resolved;                           // the step's WaterInput (sinks included); owns the influence storage
    uint32_t weekOfYear = 0;                               // WeekOf(day) % (kWeeksPerSeason * kSeasonsPerYear)
};

} // namespace Hydrology
} // namespace CoW
