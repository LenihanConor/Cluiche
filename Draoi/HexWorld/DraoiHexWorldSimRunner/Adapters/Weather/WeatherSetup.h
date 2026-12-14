// Weather run setup: the typed steps a weather run plan carries (as Feature 3 SetupCommands), the parsed form, and the
// validator. Pure: validates a whole setup list before anything is simulated or mutated.
#pragma once

#include <DraoiHexWorldSimRunner/WorldSimAdapter.h>

#include <DraoiHexWorldWeather/WeatherParameters.h>

#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Strings/String64.h>

#include <cstdint>

namespace Draoi::HexWorld::SimRunner::Weather
{
    // SetupCommand names (the weather setup vocabulary).
    constexpr const char* kSetupStartWeekOffset = "weather.start_week_offset";   // args: weeks            (week 0)
    constexpr const char* kSetupApplyPreset = "weather.apply_preset";            // args: preset (text)    (week 0, no spin-up)
    constexpr const char* kSetupSetParameter = "weather.set_parameter";          // args: key (text), value (week 0)
    constexpr const char* kSetupStormForcing = "weather.storm_forcing";          // args: cell, intensity, hold_weeks (week >= 1)
    constexpr const char* kSetupStormInfluence = "weather.storm_influence";      // args: cell, strength, radius (week >= 1)

    // Builders for the four steps. The result is a plain SetupCommand; add it to RunSpec::setup.
    SetupCommand MakeStartWeekOffset(uint32_t weeks);
    SetupCommand MakeApplyPreset(const char* presetId);
    SetupCommand MakeSetParameter(const char* key, double value);
    // A PressureHold at `intensity` (the pressure value, [0, 1]) on `cell`, added before published week `week` and held
    // `holdWeeks` weeks. The hold is signed so a bad plan can be expressed (and rejected).
    SetupCommand MakeStormForcing(uint32_t cell, double intensity, int32_t holdWeeks, uint32_t week = 1);
    // The real storm path: a one-week "storm" influence (the catalogue's impulse kind) of `strength` ([0, 1]) in a circle of
    // `radius` cells around `cell`, added before published week `week`. It seeds the carried pressure anomaly, which is then
    // advected and decays on its own. Needs the adapter's influence catalogue (SetInfluenceCatalogue).
    SetupCommand MakeStormInfluence(uint32_t cell, double strength, uint32_t radius, uint32_t week = 1);

    // What a run's setup resolved to; the adapter reports it back so checks read it from the run, not from constants.
    struct WeatherSetupInfo
    {
        uint32_t startWeekOffset = 0;      // calendar week the run starts at (offset of spin-up week 0)
        bool     hasStartWeekOffset = false;
        uint32_t spinUpWeeks = 0;
        bool     hasPreset = false;
        Dia::Core::StringCRC presetId;
        bool     hasStorm = false;
        uint32_t stormSpawnCell = 0;
        float    stormIntensity = 0.0f;
        uint32_t stormStartWeek = 0;       // published week the forcing is added before
        uint32_t holdWeeks = 0;
        uint32_t stormReleaseWeek = 0;     // committed week at which the forcing has expired: spinUp + (stormStartWeek - 1) + hold
        bool     stormIsInfluence = false; // weather.storm_influence: stormIntensity is the strength, holdWeeks is 1
        uint32_t stormRadius = 0;          // influence storm: circle radius in cells
    };

    constexpr unsigned int kMaxWeatherParamSets = kMaxSetupCommands;

    struct WeatherParamSet
    {
        Dia::Core::Containers::String64 key;
        double                          value = 0.0;
    };

    // Validated setup: the info, plus the parameter overrides in list order.
    struct WeatherSetupPlan
    {
        WeatherSetupInfo info;
        Dia::Core::Containers::DynamicArrayC<WeatherParamSet, kMaxWeatherParamSets> params;
        Dia::Core::StringCRC presetId;     // valid when info.hasPreset
    };

    // True when `key` is a scalar sim parameter of the weather sidecar (solar.* .. boundary.edge_inflow); the influence.*
    // and baseline.* keys are not run-setup parameters.
    bool IsWeatherSetupParameter(const char* key);

    // Sets one named parameter on `params` (edge_inflow is a bool: non-zero is true). False, nothing changed, for an unknown key.
    bool ApplyWeatherSetupParameter(const char* key, double value, ::Draoi::HexWorld::Weather::WeatherParameters& params);

    // Validates the whole list against the run config and the world's cell count, and fills `out`. On failure `err` names the
    // offending entry ("setup[i] <command>: ...") and `out` is unspecified; nothing has run.
    bool ParseWeatherSetup(const SetupList& setup, const RunConfig& config, uint32_t cellCount, WeatherSetupPlan& out, AdapterError& err);
}
