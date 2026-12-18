// Weather -> Hydrology coupled spin-up seam (HexWorldHydrology coupled spin-up spec). Weather owns the seam: its spin-up
// job steps the host week by week while it runs its own weeks. Standalone on purpose: the Hydrology stage implements it
// without including the weather stage. Includes only the Draoi weather types and the executor interface.
#pragma once

#include <DiaParallelExecutor/IParallelExecutor.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

#include <cstdint>

namespace CoW {
namespace Weather {

// The per-cell start values of the spin-up, from WeatherRunner (all 0 with no climate cycles). Valid for the duration of
// the BeginSpinUp call only: copy what you keep.
struct HydrologySpinUpStart
{
    const float* coldness = nullptr;
    const uint8_t* snowSurvivesSummer = nullptr;
    uint32_t cellCount = 0;
};

// Implemented by the Hydrology stage. All calls come from Weather's spin-up job thread except CompleteSpinUp and Destroy,
// which may come from SimPU (accept / drop poll) or from the job thread (a job that ends without a result).
// Per ticket exactly one of CompleteSpinUp / Destroy is called, once.
class IHydrologySpinUpHost
{
public:
    virtual ~IHydrologySpinUpHost() {}
    // Called once at the start of a spin-up. Returns a ticket, or null = Weather spins up alone (no further calls).
    virtual void* BeginSpinUp(uint32_t revision, const HydrologySpinUpStart& start) = 0;
    // After each Weather week (weekIndex 0..N-1), with the committed weather. false = the host abandons the coupling:
    // no more Step calls, and the ticket is Destroyed.
    virtual bool Step(void* ticket, const Draoi::HexWorld::Weather::WeatherSimulation& weather, uint32_t weekIndex,
                      Dia::ParallelExecutor::IParallelExecutor& executor) = 0;
    // Weather's result for `revision` was accepted.
    virtual void CompleteSpinUp(void* ticket, uint32_t revision) = 0;
    // The spin-up ended without an accepted result (superseded, cancelled, failed, abandoned).
    virtual void Destroy(void* ticket) = 0;
};

} // namespace Weather
} // namespace CoW
