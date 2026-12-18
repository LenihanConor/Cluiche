#include "Debug/DebugSections/StepBudget.h"

#ifdef DIA_DEBUG

#include <DiaCore/FilePath/Path.h>
#include <DiaCore/FilePath/PathStore.h>
#include <DiaObservation/Log/DiaLog.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace CoW { namespace DebugSections {

bool StepBudget::Load(const std::string& sidecarText)
{
    if (mFile.IsLoaded()) { return true; }
    Dia::Attribute::ParamError err;
    if (!mFile.Load(sidecarText.c_str(), "cow.world_step_budget", nullptr, err))
    {
        DIA_LOG_ERROR("CoW", "StepBudget: sidecar rejected at '%s': %s", err.key.AsCStr(), err.reason.AsCStr());
        return false;
    }
    return true;
}

bool StepBudget::LoadFromAlias()
{
    const Dia::Core::Path::Alias alias(kSidecarAlias);
    if (!Dia::Core::PathStore::IsPathAliasRegistered(alias))
    {
        DIA_LOG_WARNING("CoW", "StepBudget: alias '%s' is not registered, health budget_ms stays null", kSidecarAlias);
        return false;
    }
    std::ifstream in(Dia::Core::PathStore::ResolvePathToCString(alias), std::ios::binary);
    if (!in.good())
    {
        DIA_LOG_WARNING("CoW", "StepBudget: cannot read '%s', health budget_ms stays null", kSidecarAlias);
        return false;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    return Load(ss.str());
}

double StepBudget::BudgetMs(const std::string& sizeName) const
{
    if (!mFile.IsLoaded()) { return 0.0; }
    std::string s = sizeName;
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const char* key = nullptr;
    if (s == "small") { key = "stepBudgetSmallMs"; }
    else if (s == "standard") { key = "stepBudgetStandardMs"; }
    else if (s == "large") { key = "stepBudgetLargeMs"; }
    if (key == nullptr) { return 0.0; }
    return static_cast<double>(mFile.Values().GetValue(Dia::Core::StringCRC(key)));
}

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
