#pragma once
// ScenarioValidator: the HexWorldEditor rule table over one parsed scenario file. Pure; never throws; the same input gives
// the same findings in the same order (table order, then array index). Adds no rule beyond the table.
// Placement note: the spec puts this in CoWWorldAssetsCore; that project does not exist yet, so it lives here and moves
// with a file move when the editor (HexWorldEditor Feature 5) needs it.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (ScenarioValidator, AC 2, 3, 16).
#include "Catalogue.h"

#include <DiaCore/Json/external/json/json.h>

#include <cstdint>
#include <string>
#include <vector>

namespace CoW {
namespace Scenarios {

enum class Severity { Warning, Error };

struct Finding
{
    Severity    severity = Severity::Error;
    std::string rule;        // stable id, one per table row
    std::string jsonPath;    // e.g. "setup[1]", "walkthrough[0].overlays[2]"
    uint32_t    line = 0;    // setup entries: the 1-based entry index; 0 elsewhere (no JSON line map yet)
    std::string message;
};

using Findings = std::vector<Finding>;

bool HasErrors(const Findings& findings);

// What the scenario vocabulary (vocabulary.json) offers.
class IScenarioVocabulary
{
public:
    virtual ~IScenarioVocabulary() = default;
    virtual bool HasCheck(const std::string& id) const = 0;
    virtual bool HasOverlay(const std::string& id) const = 0;
    virtual bool HasMode(const std::string& id) const = 0;
};

class IWorldIds
{
public:
    virtual ~IWorldIds() = default;
    virtual bool HasWorld(const std::string& id) const = 0;
};

struct ValidateContext
{
    std::string                    fileStem;      // file name without ".scenario.json"
    std::vector<std::string>       siblingIds;    // ids already accepted from the same folder
    const ICommandCatalogue*       catalogue = nullptr;    // null: the setup rules are skipped with one Warning
    const IScenarioVocabulary*     vocabulary = nullptr;   // null: the vocabulary rules are skipped with one Warning
    const IWorldIds*               worlds = nullptr;       // null: the world rule is skipped with one Warning
};

Findings Validate(const Json::Value& scenario, const ValidateContext& context);

} // namespace Scenarios
} // namespace CoW
