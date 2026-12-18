#pragma once
// The scenario vocabulary (`cow.scenario_vocabulary` v1): the checks a scenario may list, the ids a walkthrough step may
// show, and the modes. A walkthrough id maps to what the shared world view does: switch to a map layer, or turn an overlay
// on. The view-layer / overlay ids are the game's (weather_view.json, the wind overlay); the scenario format keeps its short
// ids.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (vocabulary.json, AC 7).
#include "ScenarioValidator.h"

#include <DiaCore/Json/external/json/json.h>

#include <map>
#include <set>
#include <string>
#include <vector>

namespace CoW {
namespace Scenarios {

enum class ViewTargetKind { Layer, Overlay };

struct ViewTarget
{
    ViewTargetKind kind = ViewTargetKind::Layer;
    std::string    viewId;    // a layer id ("weather.precipitation") or an overlay id of the shared view
};

// What the walkthrough needs to turn a step into view actions.
class IWalkTargets
{
public:
    virtual ~IWalkTargets() = default;
    virtual bool Resolve(const std::string& id, ViewTarget& out) const = 0;
    virtual std::vector<std::string> OverlayViewIds() const = 0;   // every overlay the walkthrough may switch (to turn the others off)
};

class ScenarioVocabulary : public IScenarioVocabulary, public IWalkTargets
{
public:
    // False with `error` for a wrong envelope, a wrong type, a duplicate id or an unknown kind. A failed load leaves it empty.
    bool LoadFromJson(const Json::Value& root, std::string& error);
    bool LoadFromFile(const char* path, std::string& error);

    bool HasCheck(const std::string& id) const override { return mChecks.count(id) != 0; }
    bool HasOverlay(const std::string& id) const override { return mTargets.count(id) != 0; }
    bool HasMode(const std::string& id) const override { return mModes.count(id) != 0; }
    bool Resolve(const std::string& id, ViewTarget& out) const override;
    std::vector<std::string> OverlayViewIds() const override;

    const std::set<std::string>& Checks() const { return mChecks; }
    const std::map<std::string, ViewTarget>& Targets() const { return mTargets; }

private:
    std::set<std::string>             mChecks;
    std::set<std::string>             mModes;
    std::map<std::string, ViewTarget> mTargets;
};

} // namespace Scenarios
} // namespace CoW
