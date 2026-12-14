#pragma once
// Test vocabulary and world list for the scenario validator and loader.
#include <Shared/Scenarios/ScenarioValidator.h>

#include <set>
#include <string>

namespace CoW {
namespace Scenarios {
namespace Testing {

class FakeVocabulary : public IScenarioVocabulary
{
public:
    std::set<std::string> checks;
    std::set<std::string> overlays;
    std::set<std::string> modes;

    bool HasCheck(const std::string& id) const override { return checks.count(id) != 0; }
    bool HasOverlay(const std::string& id) const override { return overlays.count(id) != 0; }
    bool HasMode(const std::string& id) const override { return modes.count(id) != 0; }
};

class FakeWorldIds : public IWorldIds
{
public:
    std::set<std::string> worlds;
    bool HasWorld(const std::string& id) const override { return worlds.count(id) != 0; }
};

} // namespace Testing
} // namespace Scenarios
} // namespace CoW
