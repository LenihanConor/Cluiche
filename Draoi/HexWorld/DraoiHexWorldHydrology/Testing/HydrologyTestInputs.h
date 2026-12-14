// A5 hydrology test input: an owning, defaulted-array WaterInput builder. Ships with the library (no gtest dependency).
// The shape every world-sim package follows: `<Package>/Testing/<Package>TestInputs.h` owns the per-cell arrays, every
// setter fills one array uniformly (an untouched array stays null = neutral), and ForWeek hands out the package's input
// struct pointing into them. Arrays stay valid until the next setter call. Per-cell edits go through the *Cells accessors.
// FixedWaterInput (WaterInput.h) is the production scalar driver; this is the test one with every field reachable.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/water-pipeline.md
#pragma once

#include <DraoiHexWorldHydrology/WaterInput.h>

#include <cstdint>
#include <vector>

namespace Draoi::HexWorld::Hydrology::Testing {

class OwnedWaterInput
{
public:
    // water and temperature always exist (0 and 0); the rest are null until set.
    explicit OwnedWaterInput(uint32_t cellCount) : mWater(cellCount, 0.0f), mTemperature(cellCount, 0.0f) {}

    OwnedWaterInput& Water(float v)       { mWater.assign(mWater.size(), v); return *this; }
    OwnedWaterInput& Temperature(float v) { mTemperature.assign(mTemperature.size(), v); return *this; }
    OwnedWaterInput& SnowPack(float v)    { return Fill(mSnowPack, v); }
    OwnedWaterInput& Glacier(float v)     { return Fill(mGlacier, v); }
    OwnedWaterInput& Extra(float v)       { return Fill(mExtra, v); }
    OwnedWaterInput& GroundInfluence(float v) { return Fill(mGroundInfluence, v); }
    OwnedWaterInput& EtMultiplier(float v)    { return Fill(mEtMultiplier, v); }
    OwnedWaterInput& Draw(float v)        { return Fill(mDraw, v); }

    std::vector<float>& WaterCells()       { return mWater; }
    std::vector<float>& TemperatureCells() { return mTemperature; }

    uint32_t CellCount() const { return static_cast<uint32_t>(mWater.size()); }

    WaterInput ForWeek(uint32_t week) const
    {
        WaterInput in;
        in.waterToGround = mWater.data();
        in.temperature = mTemperature.data();
        in.snowPack = Ptr(mSnowPack);
        in.glacierInput = Ptr(mGlacier);
        in.extraWater = Ptr(mExtra);
        in.groundWaterInfluence = Ptr(mGroundInfluence);
        in.sinks.etMultiplier = Ptr(mEtMultiplier);
        in.sinks.draw = Ptr(mDraw);
        in.week = static_cast<uint8_t>(week % 52);
        return in;
    }

private:
    OwnedWaterInput& Fill(std::vector<float>& a, float v) { a.assign(mWater.size(), v); return *this; }
    static const float* Ptr(const std::vector<float>& a) { return a.empty() ? nullptr : a.data(); }

    std::vector<float> mWater, mTemperature, mSnowPack, mGlacier, mExtra, mGroundInfluence, mEtMultiplier, mDraw;
};

} // Draoi::HexWorld::Hydrology::Testing
