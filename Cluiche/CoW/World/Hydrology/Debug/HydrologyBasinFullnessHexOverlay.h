// A5 hydrology-debug Task 21a: the basin fullness overlay hosted by the shared Draoi HexWorldView through IHexWorldOverlay.
// A thin adapter over BasinFullnessOverlayPlan (DIA_DEBUG only): one rect per footprint cell, coloured from a low-to-high
// heat ramp by fullness (0..1). The view owns the enabled toggle. All non-owning; the source, plan, grid, sim and params
// must outlive it. Spec: hydrology-debug.md ("Basin fullness overlay", AC 37, AC 39 draw half).
#pragma once

#ifdef DIA_DEBUG

#include <DraoiHexWorld/IHexWorldOverlay.h>
#include <DiaCore/DebugDraw/IDebugDraw.h>
#include <DiaGraphics/CellField/CellGridDesc.h>
#include <World/Hydrology/Debug/BasinFullnessOverlayPlan.h>
#include <World/Hydrology/Debug/HydrologyLayerSource.h>

#include <cstdint>

namespace Draoi::HexWorld::Hydrology { class HydrologySimulation; struct HydrologyParameters; }

namespace CoW::Hydrology {

// Deterministic heat ramp (pale yellow -> orange -> dark red); fullness is clamped to [0,1]. Alpha is fixed.
Dia::Core::RGBA BasinFullnessRamp(float fullness);

class HydrologyBasinFullnessHexOverlay : public Draoi::HexWorld::IHexWorldOverlay
{
public:
    static constexpr const char* kOverlayId = "hydro.basin_fullness";

    // `plan` must have been built for grid->width x grid->height. `grid` supplies the cell centres and cell size.
    HydrologyBasinFullnessHexOverlay(const IHydrologyLayerSource& source, BasinFullnessOverlayPlan& plan,
                                     const Dia::Graphics::CellGridDesc* grid)
        : mSource(source), mPlan(plan), mGrid(grid) {}

    // The SimPU commit step hands over the committed sim and the parameters it was stepped with (the sim exposes none).
    // Both stay valid until replaced; the sim's committed state must change in the same commit that bumps Version().
    void SetSim(const Draoi::HexWorld::Hydrology::HydrologySimulation* sim,
                const Draoi::HexWorld::Hydrology::HydrologyParameters* params)
    {
        mSim = sim;
        mParams = params;
    }

    // New world: re-arms the once-per-world truncation Warning and forces a recompute.
    void ResetWorld() { mPlan.ResetWorld(); }

    const char* Id() const override { return kOverlayId; }
    const char* Label() const override { return "Basin fullness"; }
    bool DefaultEnabled() const override { return false; }
    // A world is ready: grid bound with centres, an initialised sim set, source and sim terrain match the grid's cell count.
    bool Available() const override;
    // Draws nothing unless Available(). The selection is unused. Logs one Warning per world on truncation.
    void Draw(Dia::Core::IDebugDraw& draw, const Draoi::HexWorld::OverlaySelection& selection) override;

private:
    const IHydrologyLayerSource&                          mSource;
    BasinFullnessOverlayPlan&                             mPlan;
    const Dia::Graphics::CellGridDesc*                    mGrid;
    const Draoi::HexWorld::Hydrology::HydrologySimulation* mSim = nullptr;
    const Draoi::HexWorld::Hydrology::HydrologyParameters* mParams = nullptr;
};

} // namespace CoW::Hydrology

#endif // DIA_DEBUG
