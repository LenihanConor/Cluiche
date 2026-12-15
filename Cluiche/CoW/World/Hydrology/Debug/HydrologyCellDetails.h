// A5 Hydrology-Debug task 22: the per-cell detail provider for the shared HexWorldView's selection block. Drives the pure
// ExplainHydroCell and turns its result into builder rows: committed values through RowValue (schema key
// cow.hydro.layers/<field>, so the view formats them with the sidecar's units and labels), the explain text rows through Row.
// Gating ("exactly one cell selected") is the view's; Build emits nothing for an out-of-range cell or a source that is not
// ready. SimPU only.
// Spec: hydrology-debug.md "Per-cell detail rows", AC 8, AC 22.
#pragma once

#include <DiaCellLayers/CellDetailRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <World/Hydrology/Debug/ExplainHydroCell.h>

#include <cstdint>

namespace Draoi { namespace HexWorld { class HexWorldView; } }

namespace CoW::Hydrology {

// Borrowed; valid until the next commit / world change (SimPU).
struct HydrologyExplainInputs
{
    const Draoi::HexWorld::Hydrology::HydrologySimulation* sim = nullptr;
    const Draoi::HexWorld::Hydrology::HydrologyParameters* params = nullptr;
};

class IHydrologyExplainSource
{
public:
    virtual ~IHydrologyExplainSource() {}
    // False when there is no readable simulation yet: the provider then adds no rows.
    virtual bool Inputs(HydrologyExplainInputs& out) const = 0;
};

class HydrologyCellDetails
{
public:
    // The view already registers a provider named after the offering system ("Hydrology"), so this one differs.
    static constexpr const char* kViewProviderName = "Hydrology detail";

    // `source` must outlive this object.
    explicit HydrologyCellDetails(const IHydrologyExplainSource& source) : mSource(source) {}
    HydrologyCellDetails(const HydrologyCellDetails&) = delete;
    HydrologyCellDetails& operator=(const HydrologyCellDetails&) = delete;

#ifdef DIA_DEBUG
    // Hands the provider to the view. False when the view rejects it. This object must outlive the view's Teardown.
    bool AddTo(Draoi::HexWorld::HexWorldView& view);
#endif

    // The provider callback (CellDetailProviderFn). At most CellDetailBuilder::kMaxRowsPerProvider rows.
    void Build(uint32_t cell, Dia::CellLayers::CellDetailBuilder& builder);

    // Pure: the rows for one explanation.
    static void BuildRows(const HydroCellExplanation& e, Dia::CellLayers::CellDetailBuilder& builder);

private:
    const IHydrologyExplainSource& mSource;
};

} // namespace CoW::Hydrology
