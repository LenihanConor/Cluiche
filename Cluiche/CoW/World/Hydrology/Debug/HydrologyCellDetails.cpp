#include <World/Hydrology/Debug/HydrologyCellDetails.h>

#include <Shared/WorldSimNames.h>
#include <World/Hydrology/Debug/HydrologyLayerSource.h>
#ifdef DIA_DEBUG
#include <DraoiHexWorldView/HexWorldView.h>
#endif

namespace CoW::Hydrology {

#ifdef DIA_DEBUG
bool HydrologyCellDetails::AddTo(Draoi::HexWorld::HexWorldView& view)
{
    return view.AddDetailProvider(kViewProviderName, fastdelegate::MakeDelegate(this, &HydrologyCellDetails::Build));
}
#endif

void HydrologyCellDetails::Build(uint32_t cell, Dia::CellLayers::CellDetailBuilder& builder)
{
    HydrologyExplainInputs in;
    if (!mSource.Inputs(in) || in.sim == nullptr || in.params == nullptr) { return; }
    const HydroCellExplanation e = ExplainHydroCell(*in.sim, *in.params, cell);
    if (!e.valid) { return; }
    BuildRows(e, builder);
}

void HydrologyCellDetails::BuildRows(const HydroCellExplanation& e, Dia::CellLayers::CellDetailBuilder& b)
{
    auto value = [&b](HydrologyField f, float v) {
        b.RowValue(Dia::Core::StringCRC(World::LayerSchemaKey(World::kHydro, HydrologyFieldName(f)).c_str()), v);
    };
    b.Section("Committed");
    value(HydrologyField::SoilMoisture, e.soilMoisture);
    value(HydrologyField::GroundWater, e.groundWater);
    value(HydrologyField::SurfaceWater, e.surfaceWater);
    value(HydrologyField::RiverFlow, e.riverFlow);
    value(HydrologyField::Ice, e.ice);
    value(HydrologyField::Glacier, e.glacier);

    b.Section("Explain");
    for (uint32_t i = 0; i < e.rowCount; ++i) { b.Row(e.rows[i].label, e.rows[i].text); }
}

} // namespace CoW::Hydrology
