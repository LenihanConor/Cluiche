// A4 weather debug typed command model, parser, and forcing builders (Feature 5).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md ("Commands", "Queries", "Parsing", AC 14-15)
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaCore/Strings/String64.h>
#include <DiaCore/Strings/String256.h>
#include <DraoiHexWorldWeather/WeatherForcing.h>

#include <cstdint>
#include <functional>

namespace CoW {
namespace Weather {

// The 15 command kinds parsed by Feature 5 (Influence and InfoCycles owned by Features 7/8, not here).
enum class WeatherCommandKind : uint8_t
{
    ForceStorm,          // force action storm
    ForceHighPressure,   // force action high_pressure
    ForceRain,           // force action rain
    WindSet,             // wind action set
    WindSetRegion,       // wind action set_region
    WindClear,           // wind action clear
    ParamsCycle,         // params action cycle (others: kit ParamCommandHelper)
    StateExport,         // state action export
    StateImport,         // state action import
    LoadPreset,          // load_preset (name)
    FindStorms,          // find what storms
    FindDroughts,        // find what droughts
    FindRainShadow,      // find what rain_shadow
    InfoProfile,         // info what profile
    InfoMemory,          // info what memory
    InfoCycles           // info what cycles (Feature 8): optional day, optional cell
};

// A fully parsed command (kind + all fields). cell/selector/weeks/radius/etc. are only relevant for some kinds.
struct WeatherCommand
{
    WeatherCommandKind kind = WeatherCommandKind::ForceStorm;

    // Forcing and wind commands
    uint32_t cell = 0;
    float    intensity = 0.0f;         // storm, high_pressure: maps to forcing values
    float    amount = 0.0f;            // rain
    uint16_t weeks = 1;                // storm (1-13), high_pressure (1-52), other forcings
    uint16_t radius = 3;               // storm only
    float    degrees = 0.0f;           // wind set: 0-360 on-screen counter-clockwise
    float    radians = 0.0f;           // wind set: converted degrees
    float    speed = 0.0f;             // wind set, set_region: 0-1

    // Wind set_region
    Dia::Core::Containers::String64                    selectorName;      // selector or region field
    Dia::Core::Containers::DynamicArray<uint32_t>      resolvedCells;     // resolved by injected resolver

    // Params cycle
    Dia::Core::Containers::String64 cycleId;
    bool   cycleEnabled = false;      // cycle enabled field
    bool   cyclePin = false;          // cycle pin (a pinned_phase_days)
    bool   cycleUnpin = false;        // cycle unpin
    bool   cycleStart = false;        // cycle start (a phase_days)
    int32_t cycleDays = 0;            // the day value for pin/start

    // State/preset
    Dia::Core::Containers::String256 fileName;         // state export/import
    Dia::Core::Containers::String64  presetName;      // load_preset

    // Info cycles
    bool     hasInfoDay = false;      // `day` given (scrub); false = the stage's current day
    uint32_t infoDay = 0;
    bool     hasInfoCell = false;     // `cell` given
    uint32_t infoCell = 0;

    // Find
    uint32_t findWeeks = 0;          // find droughts weeks
    uint32_t findCell = 0;            // find rain_shadow cell
};

// First parse error (field that failed and why).
struct CommandError
{
    Dia::Core::Containers::String64  field;
    Dia::Core::Containers::String256 message;

    void Set(const char* f, const char* m) { field.SetText(f); message.SetText(m); }
    bool IsSet() const { return !field.IsEmpty(); }
};

// The 5 verb namespaces (each has an `action` or `what` or `name` field).
enum class WeatherVerb : uint8_t { Force, Wind, State, LoadPreset, Find, Info, ParamsCycle };

// Injected resolvers (pure: no mutation, can preview). The parser calls them to validate inputs without touching the
// stage/simulation. These are seams for testing (fake resolvers) and the real command handler (stage/selector bindings).
struct WeatherCommandContext
{
    uint32_t cellCount = 0;

    // Selector/region name -> resolved cell list (false = unknown or failed to resolve). `cells` arrives empty with
    // capacity cellCount (a default DynamicArray has capacity 0, so the parser reserves before calling).
    typedef std::function<bool(const char* name, Dia::Core::Containers::DynamicArray<uint32_t>& cells)> SelectorResolver;
    SelectorResolver resolveSelector;

    // Preset name exists? On failure (false), lists the available names in `availableNames` (empty, capacity
    // kMaxPresetNames).
    static constexpr uint32_t kMaxPresetNames = 32;
    typedef std::function<bool(const char* name, Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64>& availableNames)> PresetChecker;
    PresetChecker checkPreset;

    // Cycle id exists?
    typedef std::function<bool(const char* id)> CycleChecker;
    CycleChecker checkCycle;
};

// Parses a weather command from args (the JSON object given to the handler). verb: the namespace (cow.weather.<verb>).
// Returns true on success (out filled, err cleared), false on failure (err set, out unchanged). AC 14: validation.
bool ParseWeatherCommand(WeatherVerb verb, const Json::Value& args, const WeatherCommandContext& ctx,
                         WeatherCommand& out, CommandError& err);

// Builds WeatherForcings from a parsed command (high_pressure, rain, wind set/set_region). One forcing per cell
// (wind set) or the selector's cells (wind set_region) or one forcing + affected cells (storm with radius, etc.).
// Returns the count of forcings built (0-N). forcingsOut must have room for at least maxForcings entries.
// AC 15: mappings.
//
// Mappings (storm is not built here: `force storm` adds a book influence, not holds):
//  - high_pressure: PressureHold value=0.7+0.3*intensity + MoistureHold value=0.3*(1-intensity), weeks, cell
//  - rain: Rain value=amount, weeks=1, cell
//  - wind set: WindOverride value=radians value2=speed weeksRemaining=0 (until cleared), cell
//  - wind set_region: WindOverride for each resolved cell
uint32_t BuildForcingsFromCommand(const WeatherCommand& cmd, Draoi::HexWorld::Weather::WeatherForcing* forcingsOut,
                                   uint32_t maxForcings);

}  // namespace Weather
}  // namespace CoW
