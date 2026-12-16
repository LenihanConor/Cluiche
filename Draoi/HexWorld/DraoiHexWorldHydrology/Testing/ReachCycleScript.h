// F6 R-Reach support: navigation profile decorator treating Passability::Deep as water (impassable).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-presets-and-regression.md (D8, AC 26/26a)
#pragma once

#include <DraoiHexWorldHydrology/HydrologyTypes.h>
#include <DraoiHexWorldTerrain/ValidationTypes.h>

#include <cstdint>
#include <memory>

namespace Draoi::HexWorld::Hydrology {

class HydrologySimulation;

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
