#pragma once

#include <cstdint>
#include <DiaCore/Containers/Arrays/DynamicArray.h>

namespace Draoi::HexWorld::Hydrology {

    // Per-cell sink inputs. Null arrays are neutral.
    struct WaterSinkInputs {
        const float* etMultiplier = nullptr;    // N, product over providers, 1.0 neutral
        const float* draw         = nullptr;    // N, sum over providers, cell-depth units, 0 neutral

        float EtMultiplierAt(uint32_t i) const { return etMultiplier ? etMultiplier[i] : 1.0f; }
        float DrawAt(uint32_t i) const         { return draw ? draw[i] : 0.0f; }
    };

    struct WaterInput {
        const float* waterToGround = nullptr;
        const float* temperature   = nullptr;
        const float* snowPack      = nullptr;
        const float* glacierInput  = nullptr;   // above-cap snowfall + the yearly firn hand-off (DraoiHexWorldWeather)
        const float* extraWater    = nullptr;   // signed; null = zero
        const float* groundWaterInfluence = nullptr;  // signed; null = zero
        WaterSinkInputs sinks;                  // null arrays = neutral
        uint8_t      week = 0;                  // 0..51

        float ExtraWaterAt(uint32_t i) const           { return extraWater ? extraWater[i] : 0.0f; }
        float GroundWaterInfluenceAt(uint32_t i) const { return groundWaterInfluence ? groundWaterInfluence[i] : 0.0f; }
        float EtMultiplierAt(uint32_t i) const         { return sinks.EtMultiplierAt(i); }
        float DrawAt(uint32_t i) const                 { return sinks.DrawAt(i); }
    };

    struct WaterTotals {                    // double, one week
        double in = 0, seaOut = 0, etOut = 0, drawOut = 0, drawUnmet = 0, basinEvapOut = 0, fixedLakeMakeup = 0;
        double storage = 0, error = 0;
        double soilStore = 0, groundStore = 0, surfaceStore = 0, riverStore = 0, basinStore = 0, iceStore = 0, glacierStore = 0;
        uint32_t floodedCells = 0, deepCells = 0, glacierCells = 0, largestTreeNodes = 0;
    };

    // Uniform-per-week input driver. Owns N-long per-cell arrays; the WaterInput returned by ForWeek points into them
    // and is valid until the next ForWeek / SetConstant / SetScript call on the same object.
    // Defaults to a constant 0 water / 0 temperature input.
    class FixedWaterInput {
    public:
        explicit FixedWaterInput(uint32_t cellCount);

        // Returns false (state unchanged) if water is negative or non-finite, or temperature is non-finite or outside [0, 1].
        bool SetConstant(float waterToGround, float temperature);
        // Returns false (state unchanged) if either script is empty, the lengths differ, or any entry is rejected as above.
        // The script loops: week L reads entry 0 (L = script length).
        bool SetScript(const Dia::Core::Containers::DynamicArray<float>& weeklyWater,
                       const Dia::Core::Containers::DynamicArray<float>& weeklyTemp);
        WaterInput ForWeek(uint32_t week) const;

    private:
        uint32_t mCellCount;
        Dia::Core::Containers::DynamicArray<float> mWater;   // script entries (length 1 for constant)
        Dia::Core::Containers::DynamicArray<float> mTemp;
        mutable Dia::Core::Containers::DynamicArray<float> mWaterCells, mTempCells, mZeroCells;
    };
}
