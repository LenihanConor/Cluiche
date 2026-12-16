// F6 R-Reach support: navigation profile decorator treating Passability::Deep as water (impassable).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-presets-and-regression.md (D8, AC 26/26a)
#pragma once

#include <DraoiHexWorldHydrology/HydrologyPreset.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>
#include <DraoiHexWorldTerrain/ValidationTypes.h>

#include <cstdint>
#include <memory>
#include <string>

namespace Draoi::HexWorld::Hydrology {

class HydrologySimulation;

// The R-Reach 100-year scripted cycle (5,200 weeks, 11 phases): 52 wet, 520 dry, 520 normal, 2,080 cold (four decades; low
// temperature, persistent snow on the `highlands` selector, reduced rain), a 260-week warm ramp (5 x 52), a 26-week melt pulse
// on `highlands`, then normal to week 5,200. Temperature is set explicitly in every phase. Selector `highlands` is
// terrain.elevation >= kReachHighlandsElevation (elevation is 0-1). Returns false (error filled) if the load fails.
constexpr uint32_t kReachCycleWeeks = 5200;
constexpr uint32_t kReachCyclePhases = 11;
constexpr float    kReachHighlandsElevation = 0.3f;
bool BuildReachCyclePreset(HydrologyPreset& out, std::string* error = nullptr);

// Wraps a base profile's cost provider; edges entering a Deep cell are impassable, all else defers to the base.
// Frozen, Wet, Fordable and Dry stay passable. Non-owning: base, passability array and simulation must outlive it.
class DeepBlockingProfile : public INavigationProfile
{
public:
    DeepBlockingProfile(const INavigationProfile* base, const Passability* passability, uint32_t count);
    DeepBlockingProfile(const INavigationProfile* base, const uint8_t* passability, uint32_t count);
    DeepBlockingProfile(const INavigationProfile* base, const HydrologySimulation& sim);

    Dia::Core::StringCRC GetId() const override;
    std::unique_ptr<Dia::Pathfinding::IPathCostProvider> CreateCostProvider(const WorldStructure& world) const override;

private:
    const INavigationProfile* mBase;
    const uint8_t*            mPassability;
    uint32_t                  mCount;
};

}  // namespace Draoi::HexWorld::Hydrology
