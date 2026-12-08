#include "Modules/DebugSections/HealthSection.h"

#ifdef DIA_DEBUG

#include "Modules/WorldStep/WorldStepModule.h"

namespace CoW { namespace DebugSections {

HealthSection::HealthSection(HealthSource source, const Dia::VisualDebugger::DebugSectionRegistry& registry)
    : mSource(std::move(source))
    , mRegistry(registry)
{
}

HealthSection::HealthSection(const WorldStepModule& worldStep, std::function<std::string()> sizeName,
                             std::function<double()> budgetMs, const Dia::VisualDebugger::DebugSectionRegistry& registry)
    : mRegistry(registry)
{
    const WorldStepModule* step = &worldStep;
    mSource.stepMs = [step]() { return step->LastStepMs(); };
    mSource.health = [step]() { return step->GetHealthReporter().Report(); };
    mSource.sizeName = std::move(sizeName);
    mSource.budgetMs = std::move(budgetMs);
}

void HealthSection::GetJSONState(Json::Value& out)
{
    out = Json::Value(Json::objectValue);

    const double stepMs = mSource.stepMs ? mSource.stepMs() : 0.0;
    out["step_ms"] = stepMs;

    const double budget = mSource.budgetMs ? mSource.budgetMs() : 0.0;
    if (budget > 0.0)
    {
        out["budget_ms"] = budget;
        out["over_budget"] = stepMs > budget;
    }
    else
    {
        out["budget_ms"] = Json::Value(Json::nullValue);
        out["over_budget"] = false;
    }

    out["size"] = mSource.sizeName ? mSource.sizeName() : std::string();

    if (mSource.health)
    {
        const Dia::Observation::Health::Health h = mSource.health();
        out["state"] = Dia::Observation::Health::HealthStatusToString(h.status);
        out["reason"] = std::string(h.reason.AsChar());
        out["errors"] = h.errors;
        out["warnings"] = h.warnings;
    }
    else
    {
        out["state"] = "unknown";
        out["reason"] = "";
        out["errors"] = 0;
        out["warnings"] = 0;
    }

    Json::Value& rows = out["rows"] = Json::Value(Json::arrayValue);
    for (const Dia::VisualDebugger::SectionContribution& c : mRegistry.GetContributions(GetId()))
    {
        if (c.kind != Dia::VisualDebugger::ContributionKind::kCellRow)
        {
            continue;
        }
        Json::Value row(Json::objectValue);
        row["owner"] = std::string(c.owner.AsChar());
        row["id"] = std::string(c.id.AsChar());
        row["label"] = c.label;
        const auto it = mValues.find(MakeKey(c.owner, c.id));
        row["value"] = it != mValues.end() ? it->second : std::string();
        rows.append(row);
    }
}

void HealthSection::OnCommand(Dia::Core::StringCRC, const Json::Value&)
{
    // No commands: rows are added by systems through DebugSectionRegistry::Contribute.
}

void HealthSection::SetRowValue(Dia::Core::StringCRC owner, Dia::Core::StringCRC id, const std::string& value)
{
    mValues[MakeKey(owner, id)] = value;
}

void HealthSection::RemoveRowValues(Dia::Core::StringCRC owner)
{
    const unsigned int o = static_cast<unsigned int>(owner.Value());
    for (auto it = mValues.begin(); it != mValues.end();)
    {
        if (it->first.first == o) { it = mValues.erase(it); }
        else { ++it; }
    }
}

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
