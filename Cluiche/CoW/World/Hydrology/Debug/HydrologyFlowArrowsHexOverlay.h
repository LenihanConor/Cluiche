// A5 hydrology-debug Task 21b: the flow arrows overlay hosted by the shared Draoi HexWorldView through IHexWorldOverlay.
// A thin adapter over FlowArrowsOverlayPlan (DIA_DEBUG only): one arrow (shaft + two head lines) per primitive from the cell
// centre toward the neighbour in `direction`, longer and darker for larger magnitude. The view owns the enabled toggle.
// All non-owning; the source, plan, grid, sim must outlive it. Spec: hydrology-debug.md ("Flow arrows overlay", AC 39 draw half).
#pragma once

#ifdef DIA_DEBUG

#include <DraoiHexWorld/IHexWorldOverlay.h>
#include <DiaCore/DebugDraw/IDebugDraw.h>
#include <DiaGraphics/CellField/CellGridDesc.h>
#include <World/Hydrology/Debug/FlowArrowsOverlayPlan.h>
#include <World/Hydrology/Debug/HydrologyLayerSource.h>

#include <cstdint>

namespace Draoi::HexWorld::Hydrology { class HydrologySimulation; }

namespace CoW::Hydrology {

// Deterministic blue ramp (pale blue -> dark blue); magnitude is clamped to [0,1]. Alpha is fixed.
Dia::Core::RGBA FlowArrowRamp(float magnitude);

// Shaft length in world units: from 0.4 to 1.2 cell sizes as magnitude goes 0..1 (clamped).
float FlowArrowLength(float cellSize, float magnitude);

// centre + HexTopology::DirectionVector(direction) * length (direction 0..5, flat-top odd-q, y-down).
Dia::Maths::Vector2D FlowArrowTip(const Dia::Maths::Vector2D& centre, uint32_t direction, float length);

class HydrologyFlowArrowsHexOverlay : public Draoi::HexWorld::IHexWorldOverlay
{
public:
    static constexpr const char* kOverlayId = "hydro.flow_arrows";

    // `plan` must have been built for grid->width x grid->height. `grid` supplies the cell centres and cell size.
    HydrologyFlowArrowsHexOverlay(const IHydrologyLayerSource& source, FlowArrowsOverlayPlan& plan,
                                  const Dia::Graphics::CellGridDesc* grid)
        : mSource(source), mPlan(plan), mGrid(grid) {}

    // The SimPU commit step hands over the committed sim; it stays valid until replaced, and its committed state must
    // change in the same commit that bumps Version().
    void SetSim(const Draoi::HexWorld::Hydrology::HydrologySimulation* sim) { mSim = sim; }

    // New world: re-arms the once-per-world truncation Warning and forces a recompute.
    void ResetWorld() { mPlan.ResetWorld(); }

    const char* Id() const override { return kOverlayId; }
    const char* Label() const override { return "Flow arrows"; }
    bool DefaultEnabled() const override { return false; }
    // A world is ready: grid bound with centres, an initialised sim set, source and sim terrain match the grid's cell count.
    bool Available() const override;
    // Draws nothing unless Available(). The selection is unused. Logs one Warning per world on truncation.
    void Draw(Dia::Core::IDebugDraw& draw, const Draoi::HexWorld::OverlaySelection& selection) override;

private:
    const IHydrologyLayerSource&                           mSource;
    FlowArrowsOverlayPlan&                                 mPlan;
    const Dia::Graphics::CellGridDesc*                     mGrid;
    const Draoi::HexWorld::Hydrology::HydrologySimulation* mSim = nullptr;
};

} // namespace CoW::Hydrology

#endif // DIA_DEBUG
