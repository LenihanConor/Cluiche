#pragma once

#ifdef DIA_DEBUG

#include <DiaAttribute/ParameterFile.h>

#include <string>

namespace CoW { namespace DebugSections {

// Per-size world-step budget (ms) for the health section. A Dia parameter file (sidecar `cow.world_step_budget`), so every
// value has a range and is live-tweakable through the shared param commands. Sim thread only.
class StepBudget
{
public:
    static constexpr const char* kSidecarAlias = "json.world_step_budget_schema";

    // Strict load from sidecar text. False (and unloaded) on a malformed sidecar.
    bool Load(const std::string& sidecarText);
    // Reads the file behind kSidecarAlias. False (logged) when the alias is unregistered or the file is unreadable.
    bool LoadFromAlias();

    // Budget for a size label ("Small" / "Standard" / "Large", case-insensitive). 0 = none known (unloaded, empty or
    // unrecognised size).
    double BudgetMs(const std::string& sizeName) const;

    const Dia::Attribute::ParameterFile* File() const { return mFile.IsLoaded() ? &mFile : nullptr; }

private:
    Dia::Attribute::ParameterFile mFile;
};

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
