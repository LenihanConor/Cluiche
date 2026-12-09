#pragma once
// WeatherTestbedSelectors: the stage-owned named cell selectors (plan row 14b). `cow.weather.wind set_region` resolves its
// selector through WeatherTestbedModule::SetSelectorSource; this is the production source. The definitions live in the stage
// asset selectors.json (same op/slot/field/value forms as the shipped weather presets, plus the derived dist_water field).
// They are resolved over the committed sim's terrain slot plus the 'weather' slot, on the Sim PU between steps, once per
// bundle Ready. SimPU only.
#include <DraoiHexWorld/CellSelector.h>
#include <DiaCore/Json/external/json/json.h>

#include <string>

namespace CoW {

namespace Weather { class WeatherStage; }

class WeatherTestbedSelectors
{
public:
    static constexpr const char* kDefaultPath = "Cluiche/Assets/CoW/Stages/WeatherTestbed/selectors.json";

    // Parses the block ({"derived":{...},"selectors":{...}}). False with `error` on unreadable or invalid JSON; the previous
    // block is kept. A good block does not resolve anything until Resolve.
    bool LoadBlock(const Json::Value& block, std::string& error);
    bool LoadFile(const char* path, std::string& error);

    // Resolves the block over the stage's committed sim. False (set cleared, `error` names the cause) when there is no block,
    // no committed sim, or the block does not load or resolve against it.
    bool Resolve(const Weather::WeatherStage& stage, std::string& error);

    // The resolved set; null until a Resolve succeeded (and after Clear or a failed Resolve).
    const Draoi::HexWorld::CellSelectorSet* Set() const { return mResolved ? &mSet : nullptr; }
    void Clear();

private:
    Json::Value mBlock;
    bool mHasBlock = false;
    Draoi::HexWorld::CellSelectorSet mSet;
    bool mResolved = false;
};

} // namespace CoW
