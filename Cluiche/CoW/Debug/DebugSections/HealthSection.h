#pragma once

#ifdef DIA_DEBUG

#include <DiaObservation/Health/IHealthReporter.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <DiaVisualDebugger/Domain/ISection.h>

#include <functional>
#include <map>
#include <string>
#include <utility>

namespace CoW {
class WorldStepModule;
}

namespace CoW { namespace DebugSections {

// Receives the text value of a row a system contributed to the health section. The contribution itself
// (owner, kCellRow, id, label) lives in DebugSectionRegistry; the value lives here, keyed by (owner, id).
class IHealthRowSink
{
public:
    virtual ~IHealthRowSink() = default;
    virtual void SetRowValue(Dia::Core::StringCRC owner, Dia::Core::StringCRC id, const std::string& value) = 0;
    virtual void RemoveRowValues(Dia::Core::StringCRC owner) = 0;
};

// Plain read interface for the base rows (no Application needed). Any empty function reads as "unknown".
struct HealthSource
{
    std::function<double()>      stepMs;       // wall ms of the last world step
    std::function<double()>      budgetMs;     // step budget for the loaded size; <= 0 means none known
    std::function<std::string()> sizeName;     // loaded world size label ("" = none loaded)
    std::function<Dia::Observation::Health::Health()> health;   // owner health state
};

// "health" section (AC 8). State JSON (flat):
//   step_ms, budget_ms (number or null), over_budget (bool), size (string), state ("ok"|"degraded"|"failing"|"unknown"),
//   reason (string), errors, warnings,
//   rows: [{owner, id, label, value}]  one per kCellRow contribution registry holds for "health", in contributed order.
// No commands: systems add rows through DebugSectionRegistry::Contribute.
class HealthSection : public Dia::VisualDebugger::ISection, public IHealthRowSink
{
public:
    static constexpr const char* kId = "health";

    // `registry` is read for contributions targeted at this section; it must outlive the section.
    HealthSection(HealthSource source, const Dia::VisualDebugger::DebugSectionRegistry& registry);
    // Real owner: step_ms and health state from WorldStepModule. `sizeName` / `budgetMs` come from the caller
    // (no module exposes a per-size step budget today; may be empty).
    HealthSection(const WorldStepModule& worldStep, std::function<std::string()> sizeName,
                  std::function<double()> budgetMs, const Dia::VisualDebugger::DebugSectionRegistry& registry);

    Dia::Core::StringCRC GetId() const override { return Dia::Core::StringCRC(kId); }
    const char* GetDisplayName() const override { return "Health"; }
    void GetJSONState(Json::Value& out) override;
    void OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args) override;

    void SetRowValue(Dia::Core::StringCRC owner, Dia::Core::StringCRC id, const std::string& value) override;
    void RemoveRowValues(Dia::Core::StringCRC owner) override;

private:
    using Key = std::pair<unsigned int, unsigned int>;
    static Key MakeKey(Dia::Core::StringCRC owner, Dia::Core::StringCRC id)
    {
        return Key(static_cast<unsigned int>(owner.Value()), static_cast<unsigned int>(id.Value()));
    }

    HealthSource mSource;
    const Dia::VisualDebugger::DebugSectionRegistry& mRegistry;
    std::map<Key, std::string> mValues;
};

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
