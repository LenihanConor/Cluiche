#include "Modules/DebugSections/CowToolRefResolver.h"

#ifdef DIA_DEBUG

#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/MetricRegistry.h>

namespace CoW { namespace DebugSections {

using Dia::VisualDebugger::ToolRefKind;

namespace {
const char* KindName(ToolRefKind kind)
{
    switch (kind)
    {
    case ToolRefKind::kLayer:   return "layer";
    case ToolRefKind::kParam:   return "param";
    case ToolRefKind::kCommand: return "command";
    case ToolRefKind::kMetric:  return "metric";
    }
    return "?";
}
}

bool CowToolRefResolver::Lookup(ToolRefKind kind, Dia::Core::StringCRC id) const
{
    switch (kind)
    {
    case ToolRefKind::kCommand:
        return Dia::API::GetCommand(id) != nullptr;
    case ToolRefKind::kMetric:
    {
        const Dia::Observation::Metric::MetricRegistry& reg = Dia::Observation::Metric::MetricRegistry::Instance();
        return reg.FindCounter(id) != nullptr || reg.FindGauge(id) != nullptr || reg.FindHistogram(id) != nullptr;
    }
    case ToolRefKind::kLayer:
    {
        const Dia::CellLayers::CellLayerRegistry* registry = mLayers ? mLayers() : nullptr;
        return registry != nullptr && registry->Find(id) != nullptr;
    }
    case ToolRefKind::kParam:
        return mParams ? mParams(id) : false;
    }
    return false;
}

bool CowToolRefResolver::IsResolved(ToolRefKind kind, Dia::Core::StringCRC id) const
{
    const bool resolved = Lookup(kind, id);
    const unsigned long long key = (static_cast<unsigned long long>(kind) << 32) | static_cast<unsigned long long>(id.Value());
    if (resolved)
    {
        mWarned.erase(key);   // re-arm: a ref that dies again warns again
    }
    else if (mWarned.insert(key).second)
    {
        DIA_LOG_WARNING("CoW", "debug sections: %s tool ref 0x%08x is unresolved (owner gone or never registered)",
                        KindName(kind), static_cast<unsigned>(id.Value()));
    }
    return resolved;
}

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
