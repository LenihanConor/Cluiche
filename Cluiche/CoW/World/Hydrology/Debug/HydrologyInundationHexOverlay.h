// A5 hydrology-debug Task 21: the inundation overlay hosted by the shared Draoi HexWorldView through IHexWorldOverlay.
// A thin adapter over InundationOverlayPlan (DIA_DEBUG only): the view owns the enabled toggle (this is the viewer's flag,
// not a card toggle) and the draw-drop count. All non-owning; the source, plan, grid and openWater array must outlive it.
// Spec: hydrology-debug.md ("Inundation overlay", AC 5 draw half, AC 6).
#pragma once

#ifdef DIA_DEBUG

#include <DraoiHexWorld/IHexWorldOverlay.h>
#include <DiaGraphics/CellField/CellGridDesc.h>
#include <World/Hydrology/Debug/HydrologyLayerSource.h>
#include <World/Hydrology/Debug/InundationOverlayPlan.h>

#include <cstdint>

namespace CoW::Hydrology {

class HydrologyInundationHexOverlay : public Draoi::HexWorld::IHexWorldOverlay
{
public:
    static constexpr const char* kOverlayId = "hydro.inundation";

    // `plan` must have been built for grid->width x grid->height. `grid` supplies the cell centres and cell size.
    HydrologyInundationHexOverlay(const IHydrologyLayerSource& source, InundationOverlayPlan& plan,
                                  const Dia::Graphics::CellGridDesc* grid)
        : mSource(source), mPlan(plan), mGrid(grid) {}

    // openWater is not one of the eight layer-source fields (the offer keeps eight layers), so the SimPU commit step
    // hands the committed array over here: `openWater` has `cellCount` entries and stays valid until replaced. The
    // array must be updated in the same commit that bumps the layer source's Version() (the plan recomputes on that).
    void SetOpenWater(const float* openWater, uint32_t cellCount) { mOpenWater = openWater; mOpenWaterCount = cellCount; }

    // New world: re-arms the once-per-world truncation Warning and forces a recompute.
    void ResetWorld() { mPlan.ResetWorld(); }

    const char* Id() const override { return kOverlayId; }
    const char* Label() const override { return "Inundation"; }
    bool DefaultEnabled() const override { return false; }
    // A world is ready: grid bound with centres, source and openWater array both match the grid's cell count.
    bool Available() const override;
    // Draws nothing unless Available(). The selection is unused. Logs one Warning per world on truncation.
    void Draw(Dia::Core::IDebugDraw& draw, const Draoi::HexWorld::OverlaySelection& selection) override;

private:
    const IHydrologyLayerSource&         mSource;
    InundationOverlayPlan&               mPlan;
    const Dia::Graphics::CellGridDesc*   mGrid;
    const float*                         mOpenWater = nullptr;
    uint32_t                             mOpenWaterCount = 0;
};

} // namespace CoW::Hydrology

#endif // DIA_DEBUG
