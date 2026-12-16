#include <DraoiHexWorldHydrology/Testing/ReachCycleScript.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>

#include <DiaCore/Json/external/json/json.h>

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

void AddPhase(Json::Value& phases, uint32_t weeks, double temperature, double rain, bool snow)
{
    Json::Value p(Json::objectValue);
    p["weeks"] = weeks;
    p["temperature"]["base"] = temperature;
    p["waterToGround"]["base"] = rain;
    if (snow)
    {
        Json::Value where(Json::objectValue);
        where["selector"] = "highlands";
        where["value"] = 0.8;
        p["snowPack"]["base"] = 0.0;
        p["snowPack"]["where"].append(where);
    }
    phases.append(p);
}

}  // namespace

bool BuildReachCyclePreset(HydrologyPreset& out, std::string* error)
{
    Json::Value doc(Json::objectValue);
    doc["format"] = kHydrologyPresetFormat;
    doc["version"] = kHydrologyPresetVersion;
    doc["name"] = "reach_cycle";
    doc["startWeek"] = 0;
    doc["selectors"]["highlands"]["op"] = ">=";
    doc["selectors"]["highlands"]["slot"] = "terrain";
    doc["selectors"]["highlands"]["field"] = "elevation";
    doc["selectors"]["highlands"]["value"] = kReachHighlandsElevation;

    Json::Value phases(Json::arrayValue);
    AddPhase(phases, 52, 0.5, 0.035, false);       // wet year
    AddPhase(phases, 520, 0.6, 0.004, false);      // decade-scale drought
    AddPhase(phases, 520, 0.4, 0.02, false);       // normal
    AddPhase(phases, 2080, 0.05, 0.012, true);     // four cold decades: persistent snow on the highlands, reduced rain
    for (int i = 0; i < 5; ++i)                    // 260-week warm ramp
        AddPhase(phases, 52, 0.2 + 0.1 * i, 0.015 + 0.001 * i, false);
    {
        AddPhase(phases, 26, 0.7, 0.03, false);
        Json::Value& last = phases[phases.size() - 1];
        last["melt"]["where"] = "highlands";
        last["melt"]["perWeek"] = 0.15;
        last["melt"]["weeks"] = 6;
    }
    AddPhase(phases, kReachCycleWeeks - 52 - 520 - 520 - 2080 - 260 - 26, 0.4, 0.02, false);   // normal to the end
    doc["phases"] = phases;

    PresetError err;
    if (!LoadHydrologyPreset(doc, out, err))
    {
        if (error) *error = std::string(err.key.AsCStr()) + ": " + err.reason.AsCStr();
        return false;
    }
    return true;
}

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
