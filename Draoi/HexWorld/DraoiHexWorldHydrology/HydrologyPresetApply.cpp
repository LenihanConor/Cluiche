#include <DraoiHexWorldHydrology/HydrologyPresetApply.h>

#include <DraoiHexWorldHydrology/HydrologySimulation.h>

#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>

#include <algorithm>
#include <cstdio>

namespace Draoi::HexWorld::Hydrology {

namespace {

static constexpr Dia::Observation::Profile::ProfileCategory kHydrologyCategory = Dia::Observation::Profile::Category::kDiaDeferredStep;

void Fail(HydrologyPresetResult& r, const char* key, const char* reason)
{
    r.ok = false;
    r.error.key = Dia::Core::Containers::String128(key);
    r.error.reason = Dia::Core::Containers::String256(reason);
    DIA_LOG_WARNING("Hydrology", "ApplyPreset rejected at %s: %s", key, reason);
}

// True when `selector` resolves to at least one cell. On failure fills `r` naming `name`.
bool CheckSelector(HydrologyPresetResult& r, const CellSelectorSet& resolved, uint32_t selector, const char* name, const char* where)
{
    if (selector < resolved.SelectorCount() && resolved.ResolvedCount(selector) > 0) return true;
    char reason[256];
    std::snprintf(reason, sizeof(reason), "selector '%s' used by %s selects no cells", name, where);
    Fail(r, name, reason);
    return false;
}

bool CheckInput(HydrologyPresetResult& r, const CellSelectorSet& resolved, const PhaseInput& in, const char* where)
{
    for (uint32_t i = 0; i < in.whereCount; ++i)
        if (!CheckSelector(r, resolved, in.where[i].selector, in.where[i].selectorName.AsCStr(), where)) return false;
    return true;
}

} // namespace

HydrologyPresetResult ApplyHydrologyPreset(HydrologySimulation& sim, const HydrologyPreset& preset,
                                           const CellSelectorSet& resolved, const HydrologyTerrain& /*terrain*/,
                                           const HydrologyParameters& /*params*/)
{
    HydrologyPresetResult r;
    DIA_PROFILE_SCOPE("Hydrology.ApplyPreset", kHydrologyCategory);

    // In-flight guard: error in both configurations (deviation from the spec's Debug assertion), no mutation.
    if (sim.IsStepInFlight())
    {
        Fail(r, "simulation", "a step is in flight; apply a preset between steps");
        return r;
    }

    // Validate first: nothing below this block mutates the simulation until Tasks 12/13.
    for (unsigned int i = 0; i < preset.fills.Size(); ++i)
        if (!CheckSelector(r, resolved, preset.fills[i].selector, preset.fills[i].selectorName.AsCStr(), "a fill")) return r;
    for (unsigned int i = 0; i < preset.basinFills.Size(); ++i)
        if (!CheckSelector(r, resolved, preset.basinFills[i].selector, preset.basinFills[i].selectorName.AsCStr(), "a basinFill")) return r;
    for (unsigned int i = 0; i < preset.basinFills.Size(); ++i)
    {
        const PresetBasinFill& bf = preset.basinFills[i];
        const uint32_t count = resolved.ResolvedCount(bf.selector);
        const uint32_t* cells = resolved.ResolvedCells(bf.selector);
        bool touches = false;
        for (uint32_t k = 0; k < count && !touches; ++k) touches = sim.WorkingBasinOfCell(cells[k]) != 0xFFFFFFFFu;
        if (!touches)
        {
            char reason[256];
            std::snprintf(reason, sizeof(reason), "selector '%s' used by a basinFill selects no basin cell", bf.selectorName.AsCStr());
            Fail(r, bf.selectorName.AsCStr(), reason);
            return r;
        }
    }
    for (unsigned int i = 0; i < preset.phases.Size(); ++i)
    {
        const PresetPhase& ph = preset.phases[i];
        if (!CheckInput(r, resolved, ph.waterToGround, "a phase where (waterToGround)")) return r;
        if (!CheckInput(r, resolved, ph.temperature, "a phase where (temperature)")) return r;
        if (!CheckInput(r, resolved, ph.snowPack, "a phase where (snowPack)")) return r;
        if (!CheckInput(r, resolved, ph.glacierInput, "a phase where (glacierInput)")) return r;
        if (ph.melt.present && !CheckSelector(r, resolved, ph.melt.selector, ph.melt.selectorName.AsCStr(), "a melt")) return r;
    }

    // Reset to the Initialise seed (in place; same result whatever the simulation held), then the fills in file order.
    if (!sim.ReseedCommitted())
    {
        Fail(r, "simulation", "the simulation is not initialised");
        return r;
    }
    HydrologyFields& f = sim.EditCommittedFields();
    const Dia::Core::Containers::DynamicArray<float>& capacity = sim.EffectiveSoilCapacity();
    for (unsigned int i = 0; i < preset.fills.Size(); ++i)
    {
        const PresetFill& fill = preset.fills[i];
        const uint32_t count = resolved.ResolvedCount(fill.selector);
        const uint32_t* cells = resolved.ResolvedCells(fill.selector);
        for (uint32_t k = 0; k < count; ++k)
        {
            const uint32_t c = cells[k];
            if (c >= f.CellCount()) continue;
            const bool hasCapacity = fill.field == HydroFillField::SoilMoisture || fill.field == HydroFillField::GroundWater;
            float v = fill.isFraction ? fill.value * capacity[c] : fill.value;
            v = std::max(v, 0.0f);
            if (hasCapacity) v = std::min(v, capacity[c]);
            switch (fill.field)
            {
            case HydroFillField::SoilMoisture: f.soilMoisture[c] = v; break;
            case HydroFillField::GroundWater:  f.groundWater[c] = v; break;
            case HydroFillField::SurfaceWater: f.surfaceWater[c] = v; break;
            case HydroFillField::Glacier:      f.glacier[c] = v; break;
            case HydroFillField::Ice:          f.ice[c] = v; break;
            }
        }
    }
    // Basin fills, file order: every basin holding a selected cell goes to fraction x spill volume, clamped to [0, spill].
    BasinState& basins = sim.EditCommittedBasins();
    for (unsigned int i = 0; i < preset.basinFills.Size(); ++i)
    {
        const PresetBasinFill& bf = preset.basinFills[i];
        const uint32_t count = resolved.ResolvedCount(bf.selector);
        const uint32_t* cells = resolved.ResolvedCells(bf.selector);
        const float fraction = std::min(std::max(bf.fraction, 0.0f), 1.0f);
        for (uint32_t k = 0; k < count; ++k)
        {
            const uint32_t w = sim.WorkingBasinOfCell(cells[k]);
            if (w >= basins.volume.Size()) continue;
            const float spill = sim.WorkingBasinCapacity(w);
            basins.volume[w] = fraction >= 1.0f ? spill : std::min(std::max(fraction * spill, 0.0f), spill);
        }
    }
    sim.RederiveCommittedState();
    sim.RebaselineStorage();

    r.ok = true;
    r.startWeek = static_cast<uint8_t>(preset.startWeek);
    return r;
}

} // namespace Draoi::HexWorld::Hydrology
