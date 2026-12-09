#include <DraoiHexWorldWeather/WeatherPresetApply.h>

#include <DiaAttribute/ParameterFile.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DraoiHexWorldWeather/ClimateCycles.h>
#include <DraoiHexWorldWeather/InlandDirection.h>

#include <cstdio>
#include <vector>

namespace Draoi {
namespace HexWorld {
namespace Weather {

namespace {

constexpr float kPi = 3.14159265358979323846f;

PresetResult Fail(const char* key, const char* fmt, const char* a = "", const char* b = "")
{
    PresetResult r;
    char text[256];
    snprintf(text, sizeof(text), fmt, a, b);
    r.error.key.SetText(key);
    r.error.reason.SetText(text);
    DIA_LOG_WARNING("Weather", "ApplyPreset rejected at %s: %s", key, text);
    return r;
}

Dia::Core::Containers::DynamicArray<float>& FieldArray(WeatherFields& f, WeatherField field)
{
    switch (field)
    {
    case WeatherField::Moisture:        return f.moisture;
    case WeatherField::Temperature:     return f.temperature;
    case WeatherField::Pressure:        return f.pressure;
    case WeatherField::WindDirection:   return f.windDirection;
    case WeatherField::WindSpeed:       return f.windSpeed;
    case WeatherField::Precipitation:   return f.precipitation;
    case WeatherField::CloudCover:      return f.cloudCover;
    case WeatherField::WaterToGround:   return f.waterToGround;
    case WeatherField::SnowPack:        return f.snowPack;
    default:                            return f.pressureAnomaly;
    }
}

} // namespace

PresetResult ApplyPreset(WeatherSimulation& sim, const WeatherPreset& preset, const WeatherParameters& params,
                         const BiomeRegistry& registry, const CellSelectorSet& resolved,
                         Dia::Attribute::ParameterFile* paramFile, InfluenceBook* /*book*/, ClimateCycles* climate,
                         const SeasonalBaselineInput* baseline, bool validateOnly)
{
    // 1. Preconditions.
    if (!sim.IsInitialised()) return Fail("simulation", "the weather simulation is not initialised");
    if (sim.StepInFlight()) return Fail("simulation", "a weather step is in flight; apply between steps");

    const WeatherTerrain& terrain = sim.Terrain();
    const uint32_t cellCount = terrain.width * terrain.height;
    if (baseline != nullptr && baseline->temperature.Size() != cellCount)
        return Fail("baseline", "the seasonal baseline does not have one entry per cell");

    // 2. Validate everything first.
    char key[64];
    for (uint32_t i = 0; i < preset.fills.Size(); ++i)
    {
        const PresetFill& fill = preset.fills[i];
        snprintf(key, sizeof(key), "fills[%u].where", i);
        if (fill.selector >= resolved.SelectorCount() || resolved.ResolvedCount(fill.selector) == 0)
            return Fail(key, "selector '%s' selects no cells", fill.selectorName.AsCStr());
    }

    if (preset.forcings.Size() > kMaxForcings)
        return Fail("forcings", "a preset holds at most %s forcings", "64");

    std::vector<uint32_t> usedSelectors;   // distinct forcing selectors, in first-use order
    std::vector<float>    windRadians(preset.forcings.Size(), 0.0f);
    std::vector<uint8_t>  water;
    for (uint32_t i = 0; i < preset.forcings.Size(); ++i)
    {
        const PresetForcing& f = preset.forcings[i];
        snprintf(key, sizeof(key), "forcings[%u].where", i);
        if (f.selector >= resolved.SelectorCount() || resolved.ResolvedCount(f.selector) == 0)
            return Fail(key, "selector '%s' selects no cells", f.selectorName.AsCStr());
        bool known = false;
        for (uint32_t s : usedSelectors) known = known || (s == f.selector);
        if (!known) usedSelectors.push_back(f.selector);

        if (f.kind != ForcingKind::WindOverride)
        {
            if (f.weeks == 0)
            {
                snprintf(key, sizeof(key), "forcings[%u].weeks", i);
                return Fail(key, "a %s forcing needs weeks of at least 1", "non-wind");
            }
            continue;
        }
        if (f.direction == WindDirectionSpec::Absolute)
        {
            windRadians[i] = f.angleRadians;
            continue;
        }
        if (water.empty())
        {
            water.resize(cellCount, 0);
            for (uint32_t c = 0; c < cellCount; ++c) water[c] = terrain.waterSource[c] != WaterSource::None ? 1 : 0;
        }
        const Dia::Geometry2D::HexTopology topo(static_cast<int>(terrain.width), static_cast<int>(terrain.height));
        uint8_t dir = 0;
        const InlandKind kind = f.direction == WindDirectionSpec::Inland ? InlandKind::Inland : InlandKind::Seaward;
        if (!ResolveInlandDirectionFromWater(topo, water.data(), resolved.ResolvedCells(f.selector),
                                             resolved.ResolvedCount(f.selector), kind, dir))
        {
            snprintf(key, sizeof(key), "forcings[%u].direction", i);
            return Fail(key, "no inland direction for selector '%s'", f.selectorName.AsCStr());
        }
        windRadians[i] = (30.0f + 60.0f * static_cast<float>(dir)) * kPi / 180.0f;
    }
    if (usedSelectors.size() > kMaxCellSets)
        return Fail("forcings", "a preset uses at most %s distinct forcing selectors (cell sets)", "16");

    // The climate block: every listed id must name a cycle of the loaded set (AC 33). A null `climate` ignores the block.
    if (climate != nullptr)
    {
        for (uint32_t i = 0; i < preset.cycles.Size(); ++i)
        {
            bool known = false;
            for (uint32_t c = 0; c < climate->GetCycleCount() && !known; ++c)
                known = climate->GetPhaseState(c).id == preset.cycles[i].id;
            if (known) continue;
            snprintf(key, sizeof(key), "climate.cycles.%s", preset.cycles[i].idText);
            return Fail(key, "no climate cycle named '%s' is loaded", preset.cycles[i].idText);
        }
    }

    if (validateOnly)
    {
        PresetResult v;
        v.ok = true;
        v.season = preset.season;
        return v;
    }

    // 3. The parameter pack: atomic, so a rejection changes nothing. Last step that can fail.
    if (paramFile != nullptr && !preset.parameters.isNull())
    {
        Dia::Attribute::ParamWarnings warnings;
        Dia::Attribute::ParamError    perr;
        if (!paramFile->ApplyPack(preset.parameters, warnings, perr))
            return Fail("parameters", "parameter pack rejected at '%s': %s", perr.key.AsCStr(), perr.reason.AsCStr());
        for (uint32_t i = 0; i < warnings.items.Size(); ++i)
            DIA_LOG_WARNING("Weather", "ApplyPreset pack warning at '%s': %s", warnings.items[i].key.AsCStr(),
                            warnings.items[i].reason.AsCStr());
    }

    // 4. Mutate.
    sim.ClearForcings();
    sim.ClearCellSets();
    if (!sim.Reseed(preset.season, params, registry, baseline)) return Fail("simulation", "reseed failed");

    WeatherFields& committed = sim.CommittedFieldsForWrite();
    for (uint32_t i = 0; i < preset.fills.Size(); ++i)
    {
        const PresetFill& fill = preset.fills[i];
        Dia::Core::Containers::DynamicArray<float>& arr = FieldArray(committed, fill.field);
        const uint32_t* cells = resolved.ResolvedCells(fill.selector);
        for (uint32_t k = 0; k < resolved.ResolvedCount(fill.selector); ++k) arr[cells[k]] = fill.value;
    }

    std::vector<CellSetHandle> handles(usedSelectors.size(), kNoCellSet);
    for (size_t u = 0; u < usedSelectors.size(); ++u)
    {
        const uint32_t* cells = resolved.ResolvedCells(usedSelectors[u]);
        const uint32_t  count = resolved.ResolvedCount(usedSelectors[u]);
        Dia::Core::Containers::DynamicArray<uint32_t> set;
        set.Reserve(count);
        for (uint32_t k = 0; k < count; ++k) set.Add(cells[k]);
        handles[u] = sim.RegisterCellSet(set);
        if (handles[u] == kNoCellSet) return Fail("forcings", "cell set registration failed for selector '%s'",
                                                  resolved.SelectorName(usedSelectors[u]));
    }
    for (uint32_t i = 0; i < preset.forcings.Size(); ++i)
    {
        const PresetForcing& f = preset.forcings[i];
        WeatherForcing wf;
        wf.kind = f.kind;
        for (size_t u = 0; u < usedSelectors.size(); ++u)
            if (usedSelectors[u] == f.selector) wf.cellSet = handles[u];
        wf.weeksRemaining = f.weeks;
        if (f.kind == ForcingKind::WindOverride) { wf.value = windRadians[i]; wf.value2 = f.speed; }
        else { wf.value = f.value; }
        if (!sim.AddForcing(wf)) return Fail("forcings", "the simulation refused forcing %s", "(AddForcing)");
    }

    // Cycles last: every cycle off first (AC 32), then the block as written. A listed cycle with no pin is unpinned, so
    // "as written" holds whatever pinned it before. Ids were validated above, so no mutator can fail.
    if (climate != nullptr)
    {
        climate->DisableAll();
        for (uint32_t i = 0; i < preset.cycles.Size(); ++i)
        {
            const PresetCycle& c = preset.cycles[i];
            climate->SetEnabled(c.id, c.enabled);
            if (c.hasPinned) climate->Pin(c.id, c.pinnedPhaseDays);
            else climate->Unpin(c.id);
        }
    }

    DIA_LOG_INFO("Weather", "ApplyPreset applied '%s' (%u fills, %u forcings)", preset.name.AsCStr(),
                 preset.fills.Size(), preset.forcings.Size());
    PresetResult r;
    r.ok = true;
    r.season = preset.season;
    return r;
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
