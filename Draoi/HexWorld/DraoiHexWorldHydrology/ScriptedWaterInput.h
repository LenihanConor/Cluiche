// Scripted per-cell water input played from a HydrologyPreset's phases. No RNG, no libm: the seasonal swing is the
// constant kSeasonTable. Spec: hydrology-presets-and-regression.md ("ScriptedWaterInput", AC 11-14).
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/Strings/String256.h>
#include <DraoiHexWorld/CellSelector.h>
#include <DraoiHexWorldHydrology/HydrologyPreset.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/WaterInput.h>

#include <cstdint>

namespace Draoi::HexWorld::Hydrology {

class ScriptedWaterInput
{
public:
    // Triangle swing in [-1, 1] over 52 weeks (k / 13): -1 at week 0, 0 at 13, +1 at 26, 0 at 39.
    static constexpr float kSeasonTable[52] = {
        -13 / 13.0f, -12 / 13.0f, -11 / 13.0f, -10 / 13.0f, -9 / 13.0f, -8 / 13.0f, -7 / 13.0f, -6 / 13.0f, -5 / 13.0f,
        -4 / 13.0f, -3 / 13.0f, -2 / 13.0f, -1 / 13.0f, 0 / 13.0f, 1 / 13.0f, 2 / 13.0f, 3 / 13.0f, 4 / 13.0f, 5 / 13.0f,
        6 / 13.0f, 7 / 13.0f, 8 / 13.0f, 9 / 13.0f, 10 / 13.0f, 11 / 13.0f, 12 / 13.0f, 13 / 13.0f,
        12 / 13.0f, 11 / 13.0f, 10 / 13.0f, 9 / 13.0f, 8 / 13.0f, 7 / 13.0f, 6 / 13.0f, 5 / 13.0f, 4 / 13.0f, 3 / 13.0f,
        2 / 13.0f, 1 / 13.0f, 0 / 13.0f, -1 / 13.0f, -2 / 13.0f, -3 / 13.0f, -4 / 13.0f, -5 / 13.0f, -6 / 13.0f,
        -7 / 13.0f, -8 / 13.0f, -9 / 13.0f, -10 / 13.0f, -11 / 13.0f, -12 / 13.0f };

    // Resolves the preset's selectors once. `selectors` must already be Resolve()d over the same world (the set is
    // const here); each where / melt selector is found by name (or by index when the name is empty) and its cell list
    // copied. An unknown selector returns false with err naming it and leaves this object unchanged. Inputs not
    // `present` in a phase are neutral (0), as in FixedWaterInput.
    bool Build(const HydrologyPreset& preset, const CellSelectorSet& selectors, const WorldCellFields& fields,
               Dia::Core::Containers::String256& err);

    // Rewrites the four owned buffers for `week` and returns a WaterInput over them (valid until the next ForWeek).
    // Past the last phase the last week repeats. glacierInput is written only where sim.Fields().glacierEligible != 0.
    WaterInput ForWeek(uint32_t week, const HydrologySimulation& sim);

    uint32_t TotalWeeks() const { return mTotalWeeks; }

private:
    static constexpr uint32_t kInputs = 4;   // waterToGround, temperature, snowPack, glacierInput
    struct ResolvedPhase
    {
        PresetPhase phase;
        uint32_t    whereSel[kInputs][kMaxInputWhere] = {};
        uint32_t    meltSel = 0;
    };

    void Apply(const ResolvedPhase& rp, uint32_t input, uint32_t clampedWeek, uint32_t cells,
               Dia::Core::Containers::DynamicArray<float>& out) const;
    void ApplySelector(uint32_t selector, float value, bool add, uint32_t cells,
                       Dia::Core::Containers::DynamicArray<float>& out) const;
    static void Size(Dia::Core::Containers::DynamicArray<float>& a, uint32_t n);

    Dia::Core::Containers::DynamicArray<ResolvedPhase> mPhases;
    Dia::Core::Containers::DynamicArray<uint32_t>      mSelectorCells[CellSelectorSet::kMaxSelectors + 1];
    uint32_t mTotalWeeks = 0;
    Dia::Core::Containers::DynamicArray<float> mWater, mTemp, mSnow, mGlacier;
};

}  // namespace Draoi::HexWorld::Hydrology
