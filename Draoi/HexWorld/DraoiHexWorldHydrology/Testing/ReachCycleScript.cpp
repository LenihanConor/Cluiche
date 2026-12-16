#include <DraoiHexWorldHydrology/Testing/ReachCycleScript.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>

namespace Draoi::HexWorld::Hydrology {

namespace {

class DeepBlockingCosts : public Dia::Pathfinding::IPathCostProvider
{
public:
    DeepBlockingCosts(std::unique_ptr<Dia::Pathfinding::IPathCostProvider> base, const WorldStructure& world,
                      const uint8_t* passability, uint32_t count)
        : mBase(std::move(base)), mWidth(world.dimensions.width), mHeight(world.dimensions.height),
          mPassability(passability), mCount(count) {}

    float GetCost(Dia::Geometry2D::CellCoord from, Dia::Geometry2D::CellCoord to) const override
    {
        if (to.x >= 0 && to.y >= 0 && to.x < mWidth && to.y < mHeight)
        {
            const uint32_t cell = static_cast<uint32_t>(to.y * mWidth + to.x);
            if (cell < mCount && mPassability[cell] == static_cast<uint8_t>(Passability::Deep)) { return kImpassableCost; }
        }
        return mBase->GetCost(from, to);
    }

private:
    std::unique_ptr<Dia::Pathfinding::IPathCostProvider> mBase;
    int mWidth, mHeight;
    const uint8_t* mPassability;
    uint32_t mCount;
};

}  // namespace

DeepBlockingProfile::DeepBlockingProfile(const INavigationProfile* base, const Passability* passability, uint32_t count)
    : mBase(base), mPassability(reinterpret_cast<const uint8_t*>(passability)), mCount(count) {}

DeepBlockingProfile::DeepBlockingProfile(const INavigationProfile* base, const uint8_t* passability, uint32_t count)
    : mBase(base), mPassability(passability), mCount(count) {}

DeepBlockingProfile::DeepBlockingProfile(const INavigationProfile* base, const HydrologySimulation& sim)
    : mBase(base), mPassability(&sim.Fields().passability[0]), mCount(static_cast<uint32_t>(sim.Fields().passability.Size())) {}

Dia::Core::StringCRC DeepBlockingProfile::GetId() const { return mBase->GetId(); }

std::unique_ptr<Dia::Pathfinding::IPathCostProvider> DeepBlockingProfile::CreateCostProvider(const WorldStructure& world) const
{
    return std::make_unique<DeepBlockingCosts>(mBase->CreateCostProvider(world), world, mPassability, mCount);
}

}  // namespace Draoi::HexWorld::Hydrology
