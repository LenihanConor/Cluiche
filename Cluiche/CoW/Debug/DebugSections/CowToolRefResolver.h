#pragma once

#ifdef DIA_DEBUG

#include <DiaCore/CRC/StringCRC.h>
#include <DiaVisualDebugger/Domain/DebugSectionJson.h>

#include <functional>
#include <unordered_set>

namespace Dia { namespace CellLayers { class CellLayerRegistry; } }

namespace CoW { namespace DebugSections {

// Answers "does this tool reference still exist?" for the shared debug sections' tool descriptors (Sim PU only).
//   kCommand: Dia::API::GetCommand            kMetric: MetricRegistry Find{Counter,Gauge,Histogram}
//   kLayer:   the CellLayerRegistry returned by the layer provider (null provider result = every layer unresolved)
//   kParam:   the param provider (no provider = every param unresolved; see CowDebugSectionsModule notes)
// A dead ref logs one warning per ref (re-armed when the ref resolves again). Sim thread only (not thread-safe).
class CowToolRefResolver : public Dia::VisualDebugger::IToolRefResolver
{
public:
    using LayerRegistryProvider = std::function<const Dia::CellLayers::CellLayerRegistry*()>;
    using ParamProvider         = std::function<bool(Dia::Core::StringCRC)>;

    void SetLayerRegistryProvider(LayerRegistryProvider provider) { mLayers = std::move(provider); }
    void SetParamProvider(ParamProvider provider)                 { mParams = std::move(provider); }

    bool IsResolved(Dia::VisualDebugger::ToolRefKind kind, Dia::Core::StringCRC id) const override;

    // Distinct dead refs warned about so far (for tests / health).
    size_t WarnedDeadRefCount() const { return mWarned.size(); }

private:
    bool Lookup(Dia::VisualDebugger::ToolRefKind kind, Dia::Core::StringCRC id) const;

    LayerRegistryProvider mLayers;
    ParamProvider         mParams;
    mutable std::unordered_set<unsigned long long> mWarned;   // (kind << 32) | id
};

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
