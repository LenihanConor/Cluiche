// A4 Weather Feature 6: applying a loaded WeatherPreset to a WeatherSimulation.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/presets-and-regression.md ("ApplyPreset")
//
// Validate first, mutate after: any failure returns before the simulation (or the parameter file) changes.
#pragma once

#include <DraoiHexWorldWeather/WeatherPreset.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

namespace Dia { namespace Attribute { class ParameterFile; } }

namespace Draoi {
namespace HexWorld {

class BiomeRegistry;

namespace Weather {

class InfluenceBook;    // Feature 7; null-only seam until it is built
class ClimateCycles;    // Feature 8; null-only seam until it is built

struct PresetResult
{
    bool         ok = false;
    Season       season = Season::Spring;   // the preset season, valid when ok
    PresetError  error;                      // key + reason, valid when !ok
};

// `resolved` is preset.selectors after a successful Resolve over the sim's terrain (fill and forcing selector indices
// index into it). Order: precondition (no step in flight), validate everything (every used selector selects at least
// one cell, forcing and cell-set caps, inland/seaward direction, `baseline` length), apply the optional parameter pack
// (atomic; the caller re-snapshots `params` afterwards if it needs the pack's values), then ClearForcings,
// ClearCellSets, Reseed(season) (week 0), fills in file order, cell sets + forcings in file order.
// `paramFile` may be null (no pack applied). `book` is an unused seam. `climate` (null = ignored): every id in the preset's
// `climate` block must name a loaded cycle (validated first), then every cycle is disabled and the block applied as written.
// `validateOnly` runs the preconditions and the validation step and returns before anything (pack included) changes;
// a caller that applies the pack itself uses it to make the whole preset atomic (validate, apply pack, apply).
PresetResult ApplyPreset(WeatherSimulation& sim, const WeatherPreset& preset, const WeatherParameters& params,
                         const BiomeRegistry& registry, const CellSelectorSet& resolved,
                         Dia::Attribute::ParameterFile* paramFile = nullptr, InfluenceBook* book = nullptr,
                         ClimateCycles* climate = nullptr, const SeasonalBaselineInput* baseline = nullptr,
                         bool validateOnly = false);

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
