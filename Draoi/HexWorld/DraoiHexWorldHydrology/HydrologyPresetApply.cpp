#include <DraoiHexWorldHydrology/HydrologyPresetApply.h>

#include <DraoiHexWorldHydrology/HydrologySimulation.h>

#include <cstdio>

namespace Draoi::HexWorld::Hydrology {

namespace {

void Fail(HydrologyPresetResult& r, const char* key, const char* reason)
{
    r.ok = false;
    r.error.key = Dia::Core::Containers::String128(key);
    r.error.reason = Dia::Core::Containers::String256(reason);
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
    for (unsigned int i = 0; i < preset.phases.Size(); ++i)
    {
        const PresetPhase& ph = preset.phases[i];
        if (!CheckInput(r, resolved, ph.waterToGround, "a phase where (waterToGround)")) return r;
        if (!CheckInput(r, resolved, ph.temperature, "a phase where (temperature)")) return r;
        if (!CheckInput(r, resolved, ph.snowPack, "a phase where (snowPack)")) return r;
        if (!CheckInput(r, resolved, ph.glacierInput, "a phase where (glacierInput)")) return r;
        if (ph.melt.present && !CheckSelector(r, resolved, ph.melt.selector, ph.melt.selectorName.AsCStr(), "a melt")) return r;
    }

    // TASK 12/13 HOOK: reset path (RebaselineStorage etc.), fills and basin fills are applied here. Not implemented yet.

    r.ok = true;
    r.startWeek = static_cast<uint8_t>(preset.startWeek);
    return r;
}

} // namespace Draoi::HexWorld::Hydrology
