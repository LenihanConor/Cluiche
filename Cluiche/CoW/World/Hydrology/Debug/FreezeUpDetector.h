// A5 Hydrology debug: river freeze-up detection, one event per upward crossing (pure, SimPU).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-debug.md ("History events", AC 15).
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>

#include <cstdint>

namespace CoW {
namespace Hydrology {

// Thresholds come from the event config (HydroEventConfig, task 13); none are constants here.
struct FreezeUpConfig
{
    float freezeUpFraction = 0.5f;  // `freeze_up_fraction`: river-frozen fraction that counts as a freeze-up
    float iceCrossingMin = 0.5f;    // `freeze.ice_crossing_min`: a river cell is frozen when ice >= this
    float floodMinFlow = 0.0f;      // `flood.min_flow`: cells with meanFlow <= this are not rivers
};

// Payload of `hydro.freeze_up`.
struct FreezeUp
{
    float    riverFraction = 0.0f;  // frozen river cells / river cells, the week it fired
    uint32_t week = 0;              // Detect calls since Reset(), 1-based
};

// Fires once when the frozen fraction of river cells reaches `freezeUpFraction` (fraction >= threshold) while armed.
// Disarmed after firing; re-arms only when the fraction falls below half of `freezeUpFraction`.
class FreezeUpDetector
{
public:
    // `ice` and `meanFlow` have `cellCount` entries. `events` is cleared and filled (0 or 1 entries). Advances the week.
    void Detect(Dia::Core::Containers::DynamicArray<FreezeUp>& events, const float* ice, const float* meanFlow,
                uint32_t cellCount, const FreezeUpConfig& config);

    // World change or state import: armed again, week counter restarts.
    void Reset();

    uint32_t WeeksSeen() const { return mWeeksSeen; }
    bool     Armed() const { return mArmed; }

private:
    uint32_t mWeeksSeen = 0;
    bool     mArmed = true;
};

}  // namespace Hydrology
}  // namespace CoW
