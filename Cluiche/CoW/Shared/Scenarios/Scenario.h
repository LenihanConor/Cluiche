#pragma once
// A loaded `cow.scenario` file. Parse is lenient (reads what is there); ScenarioValidator decides what is valid.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (File format).
#include <DiaCore/Json/external/json/json.h>

#include <string>
#include <vector>

namespace CoW {
namespace Scenarios {

struct WalkStep
{
    std::vector<std::string> overlays;   // vocabulary ids (a map layer or an overlay; the vocabulary says which)
    std::string              text;
    std::string              check;      // optional; kept for the validator rule, no longer pinned in a panel (PD-015)
};

struct Scenario
{
    std::string              id;
    std::string              world;      // a baked bundle id
    std::string              mode;       // EcologyTestbed only
    std::string              watch;
    std::vector<std::string> setup;      // command lines
    std::vector<std::string> checks;     // the set the SLOW_ GoogleTest evaluates
    std::vector<WalkStep>    walkthrough;
};

void ParseScenario(const Json::Value& root, Scenario& out);

} // namespace Scenarios
} // namespace CoW
