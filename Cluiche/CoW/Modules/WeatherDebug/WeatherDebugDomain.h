// A4 weather-debug Task 22: the Weather debug domain (IDebugDomain card for DiaDebugPanel). DIA_DEBUG builds only: in a
// Release build this file is empty and the module neither owns nor registers a domain (spec AC 26).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md ("Debug domain and card"; AC 24)
//
// THREADING: the domain lives ON the SimPU, owned by WeatherModule, and is exposed to Main by
// Cluiche::AppFlow::DomainStateRelayModule::Attach(domain) (wired by the host stage, as for WorldGenDebugDomain). It never
// reads the stage or the sim: GetJSONState renders ONLY from the WeatherDebugStats copy the module refreshes on SimPU once
// per applied commit (and when a registration changes). The panel therefore sees the stats through the relay's published
// snapshot, never through a cross-thread read of module state.
//
// Commands (SimPU, arrive through the relay adapter; unknown commands are ignored with a DIA_LOG_WARNING on channel "WTH"):
//   toggle_wind_overlay {}                       -> flips the wind overlay
//   set_wind_overlay    {enabled: bool}          -> sets it
//   toggle              {drawer: "Wind overlay"} -> the IDebugDomain-required alias of toggle_wind_overlay
//
// State JSON (one frame, always complete; about 0.5 KB):
//   drawers : [{name: "Wind overlay", enabled}]
//   stats   : {week, season (0..3), seasonName, cellCount, meanMoisture, totalSnowPack, rainingCells, parameterSource
//              ("file" or "fallback"), baselineProvider ("A1" or "table"), lastStepMs, slackDays (number or null),
//              slackText (formatted or "n/a"), overlayEnabled, layersRegistered, commandsRegistered,
//              degraded (bool), degradedReason (string, "" when healthy)}
// Rows for influences, climate cycles and smoothing (Features 7-9) are NOT here: those features are not built.
#pragma once
#ifdef DIA_DEBUG

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Colour/RGBA.h>
#include <DiaVisualDebugger/Domain/IDebugDomain.h>

#include <cstdint>
#include <functional>
#include <string>

namespace CoW {
namespace WeatherDebug {

// Everything the card shows. Plain values: copied on SimPU by the module, rendered by the domain.
struct WeatherDebugStats
{
    uint64_t    week = 0;
    uint32_t    season = 0;                     // 0..3 Spring..Winter
    uint32_t    cellCount = 0;
    double      meanMoisture = 0.0;
    double      totalSnowPack = 0.0;
    uint32_t    rainingCells = 0;
    std::string parameterSource = "fallback";   // "file" or "fallback"
    std::string baselineProvider = "table";     // "A1" or "table"
    double      lastStepMs = 0.0;               // CPU of the last applied step (sum of the pass CPU times)
    double      slackDays = 0.0;                // the coordinator's slack, read from WorldStepModule (never recomputed)
    bool        slackKnown = false;             // false: no coordinator reachable, the card shows "n/a"
    bool        overlayEnabled = true;
    bool        layersRegistered = false;
    bool        commandsRegistered = false;
    std::string worldBundle;                    // launch bundle id, read-only on the card (empty: none requested)
    std::string degradedReason;                 // empty when healthy
};

class WeatherDebugDomain : public Dia::VisualDebugger::IDebugDomain
{
public:
    static constexpr const char* kOverlayDrawerName = "Wind overlay";

    WeatherDebugDomain();

    Dia::Core::StringCRC GetDomainId()     const override;
    const char*          GetDisplayName()  const override;
    const char*          GetDescription()  const override;
    Dia::Core::StringCRC GetGroup()        const override;
    Dia::Core::RGBA      GetAccentColour() const override;
    bool                 HasWorldDrawers() const override { return false; }

    // SimPU. The module's refresh: replaces the copy the JSON renders from.
    void SetStats(const WeatherDebugStats& stats) { mStats = stats; }
    const WeatherDebugStats& Stats() const { return mStats; }

    // SimPU. Called with the new state when a command changes the overlay (the module applies it to the overlay).
    void SetOverlayHandler(std::function<void(bool)> handler) { mOverlayHandler = std::move(handler); }

    void GetJSONState(Json::Value& out) override;
    void OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args) override;

private:
    void SetOverlay(bool enabled);

    WeatherDebugStats mStats;
    std::function<void(bool)> mOverlayHandler;
};

} // namespace WeatherDebug
} // namespace CoW

#endif // DIA_DEBUG
