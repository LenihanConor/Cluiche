#include <DraoiHexWorldHydrology/ScriptedWaterInput.h>

#include <DiaCore/CRC/StringCRC.h>
#include <DiaObservation/Profile/DiaProfile.h>

#include <cstdio>

namespace Draoi::HexWorld::Hydrology {

using Dia::Core::Containers::DynamicArray;

static constexpr Dia::Observation::Profile::ProfileCategory kHydrologyCategory = Dia::Observation::Profile::Category::kDiaDeferredStep;

namespace
{
// Selector index for a (name, index) pair: by name when given, else the stored index. -1 when unresolvable.
int FindSel(const CellSelectorSet& set, const Dia::Core::Containers::String64& name, uint32_t index)
{
    if (name.AsCStr()[0] != '\0') return set.FindSelector(Dia::Core::StringCRC(name.AsCStr()));
    return index < set.SelectorCount() ? static_cast<int>(index) : -1;
}

void Fail(Dia::Core::Containers::String256& err, const char* what, const char* name, uint32_t phase)
{
    char buf[256];
    std::snprintf(buf, sizeof(buf), "phase %u: unresolvable selector '%s' in %s", phase, name, what);
    err = Dia::Core::Containers::String256(buf);
}
}

void ScriptedWaterInput::Size(DynamicArray<float>& a, uint32_t n)
{
    if (a.Size() == n) return;
    a.RemoveAll();
    if (n > 0) a.Reserve(n);
    for (uint32_t i = 0; i < n; ++i) a.Add(0.0f);
}

bool ScriptedWaterInput::Build(const HydrologyPreset& preset, const CellSelectorSet& selectors, const WorldCellFields&,
                               Dia::Core::Containers::String256& err)
{
    DynamicArray<ResolvedPhase> phases;
    if (preset.phases.Size() > 0) phases.Reserve(preset.phases.Size());
    bool used[CellSelectorSet::kMaxSelectors + 1] = {};
    for (uint32_t p = 0; p < preset.phases.Size(); ++p)
    {
        ResolvedPhase rp;
        rp.phase = preset.phases[p];
        const PhaseInput* ins[kInputs] = { &rp.phase.waterToGround, &rp.phase.temperature, &rp.phase.snowPack, &rp.phase.glacierInput };
        static const char* kNames[kInputs] = { "waterToGround", "temperature", "snowPack", "glacierInput" };
        for (uint32_t i = 0; i < kInputs; ++i)
        {
            for (uint32_t w = 0; w < ins[i]->whereCount; ++w)
            {
                const int s = FindSel(selectors, ins[i]->where[w].selectorName, ins[i]->where[w].selector);
                if (s < 0) { Fail(err, kNames[i], ins[i]->where[w].selectorName.AsCStr(), p); return false; }
                rp.whereSel[i][w] = static_cast<uint32_t>(s);
                used[s] = true;
            }
        }
        if (rp.phase.melt.present)
        {
            const int s = FindSel(selectors, rp.phase.melt.selectorName, rp.phase.melt.selector);
            if (s < 0) { Fail(err, "melt", rp.phase.melt.selectorName.AsCStr(), p); return false; }
            rp.meltSel = static_cast<uint32_t>(s);
            used[s] = true;
        }
        phases.Add(rp);
    }

    mPhases.RemoveAll();
    if (phases.Size() > 0) mPhases.Reserve(phases.Size());
    for (uint32_t p = 0; p < phases.Size(); ++p) mPhases.Add(phases[p]);
    for (uint32_t s = 0; s <= static_cast<uint32_t>(CellSelectorSet::kMaxSelectors); ++s)
    {
        mSelectorCells[s].RemoveAll();
        if (!used[s] || s >= selectors.SelectorCount() || selectors.IsAll(s)) continue;
        const uint32_t n = selectors.ResolvedCount(s);
        if (n > 0) mSelectorCells[s].Reserve(n);
        const uint32_t* cells = selectors.ResolvedCells(s);
        for (uint32_t i = 0; i < n; ++i) mSelectorCells[s].Add(cells[i]);
    }
    mTotalWeeks = preset.TotalWeeks();
    return true;
}

void ScriptedWaterInput::ApplySelector(uint32_t selector, float value, bool add, uint32_t cells, DynamicArray<float>& out) const
{
    if (selector == 0)
    {
        for (uint32_t c = 0; c < cells; ++c) out[c] = add ? out[c] + value : value;
        return;
    }
    const DynamicArray<uint32_t>& list = mSelectorCells[selector];
    for (uint32_t i = 0; i < list.Size(); ++i)
    {
        const uint32_t c = list[i];
        if (c < cells) out[c] = add ? out[c] + value : value;
    }
}

void ScriptedWaterInput::Apply(const ResolvedPhase& rp, uint32_t input, uint32_t clampedWeek, uint32_t cells, DynamicArray<float>& out) const
{
    const PhaseInput* ins[kInputs] = { &rp.phase.waterToGround, &rp.phase.temperature, &rp.phase.snowPack, &rp.phase.glacierInput };
    const PhaseInput& in = *ins[input];
    for (uint32_t c = 0; c < cells; ++c) out[c] = 0.0f;
    if (!in.present) return;
    float base = in.base;
    if (in.hasSeasonAmplitude && input <= 1) base += in.seasonAmplitude * kSeasonTable[clampedWeek % 52];
    for (uint32_t c = 0; c < cells; ++c) out[c] = base;
    for (uint32_t w = 0; w < in.whereCount; ++w) ApplySelector(rp.whereSel[input][w], in.where[w].value, false, cells, out);
}

WaterInput ScriptedWaterInput::ForWeek(uint32_t week, const HydrologySimulation& sim)
{
    DIA_PROFILE_SCOPE("Hydrology.ScriptedWaterInput.ForWeek", kHydrologyCategory);

    const uint32_t cells = sim.Fields().glacierEligible.Size();
    Size(mWater, cells); Size(mTemp, cells); Size(mSnow, cells); Size(mGlacier, cells);

    WaterInput in;
    if (mPhases.Size() == 0 || cells == 0) return in;
    const uint32_t w = week < mTotalWeeks ? week : mTotalWeeks - 1;
    uint32_t start = 0, p = 0;
    while (p + 1 < mPhases.Size() && w >= start + mPhases[p].phase.weeks) { start += mPhases[p].phase.weeks; ++p; }
    const ResolvedPhase& rp = mPhases[p];
    const uint32_t inPhase = w - start;

    Apply(rp, 0, w, cells, mWater);
    Apply(rp, 1, w, cells, mTemp);
    Apply(rp, 2, w, cells, mSnow);
    Apply(rp, 3, w, cells, mGlacier);
    if (rp.phase.melt.present && inPhase < rp.phase.melt.weeks) ApplySelector(rp.meltSel, rp.phase.melt.perWeek, true, cells, mWater);
    for (uint32_t c = 0; c < cells; ++c)
        if (sim.Fields().glacierEligible[c] == 0) mGlacier[c] = 0.0f;

    in.waterToGround = &mWater[0];
    in.temperature = &mTemp[0];
    in.snowPack = &mSnow[0];
    in.glacierInput = &mGlacier[0];
    in.week = static_cast<uint8_t>(w % 52);
    return in;
}

}  // namespace Draoi::HexWorld::Hydrology
