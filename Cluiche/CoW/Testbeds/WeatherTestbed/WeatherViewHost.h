// WeatherTestbed view host (stage-and-world plan row 39, roadmap W2): hosts the shared Draoi HexWorldView over the weather.
// A thin CoW adapter, the weather counterpart of WorldGenViewHost. Two offers feed one view: the terrain package's
// TerrainFieldOffer (Relief + Elevation, the base and the "terrain under layer" shade) and WeatherFieldOffer (the ten weather
// layers). The view config is Global/Weather/weather_view.json (weather layers, terrain shade, tweakables); the terrain base
// layers are added here from the worldgen sidecar. The wind arrows are hosted as an overlay and the per-cell weather rows as
// a detail provider. Camera2D / InputStream port binding stays here (PD-012); registering DebugLayer() with the layer manager
// and Viewer() with the debug-domain registry is the caller's (WeatherTestbedModule).
// SimPU only. DIA_DEBUG only (the view is a debug facility, like the worldgen map).
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (2026-12-09 amendment, item a),
//       docs/specs/features/draoi/extract-hexworld-view.md
#pragma once

#ifdef DIA_DEBUG

#include <DraoiHexWorldView/HexWorldView.h>
#include <DraoiHexWorldTerrain/TerrainFieldOffer.h>
#include <DraoiHexWorldTerrain/WorldGenSession.h>
#include <DraoiHexWorld/SharedWorldHexGrid.h>

#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaCellLayers/CellLayerViewerDomain.h>
#include <DiaCellLayers/MirrorQueries.h>
#include <DiaCore/DebugDraw/IDebugDraw.h>
#include <DiaCore/DebugDraw/IVisualDebugger.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaCore/SimTime/SimTimeContext.h>
#include <DiaGraphics/CellField/CellFieldRegistry.h>

#include <World/Weather/Debug/WeatherFieldOffer.h>
#include <World/Weather/Debug/WeatherWindHexOverlay.h>
#include <Testbeds/WeatherTestbed/WeatherStormMarkerOverlay.h>

#include <functional>
#include <memory>
#include <string>

namespace Dia { namespace ValueSchema { class ValueSchemaService; } }
namespace Cluiche { namespace AppFlow { class Camera2DModule; class InputStreamModule; } }

namespace CoW {

class WeatherModule;

class WeatherViewHost
{
public:
    using InputSnapshot = Draoi::HexWorld::HexWorldView::InputSnapshot;

    struct Deps
    {
        // Required.
        Dia::CellLayers::CellLayerRegistry*         registry = nullptr;
        Dia::Graphics::CellFieldRegistry*           cellField = nullptr;
        Draoi::HexWorld::SharedWorldHexGrid*        sharedGrid = nullptr;   // WorldGenerationModule::HexGridOwner()
        // Optional.
        const Dia::ValueSchema::ValueSchemaService* schema = nullptr;
        Dia::CellLayers::IMirrorQueryRegistrar*     registrar = nullptr;    // sim-hosted cells.* commands
        std::string                                 viewConfigPath;         // empty = the catalogue alias kViewConfigAlias through PathStore
        // Application modules. When a port below is empty and the module is set, the host binds it.
        Cluiche::AppFlow::Camera2DModule*           camera = nullptr;
        Cluiche::AppFlow::InputStreamModule*        input = nullptr;
        // Ports (the unit-test seam).
        std::function<Dia::Maths::Vector2D()>        windowSize;
        std::function<void(float&, float&, float&)>  getCamera;
        std::function<void(float, float, float)>     setCamera;
        std::function<bool(InputSnapshot&)>          readInput;
    };

    WeatherViewHost(WeatherModule& weather, Draoi::HexWorld::WorldGenSession& session, const Deps& deps);
    ~WeatherViewHost();
    WeatherViewHost(const WeatherViewHost&)            = delete;
    WeatherViewHost& operator=(const WeatherViewHost&) = delete;

    // Hosts the wind overlay and the weather detail provider, builds the shared view and wires its observation.
    bool Build();
    // Once per Sim frame: dimensions, input -> camera -> pointer frame, first-ready switch to the start layer.
    void Update(const Dia::SimTime::SimTimeContext& ctx);
    // Once per draw (from DebugLayer()).
    void Draw(Dia::Core::IDebugDraw& draw);
    // Unregisters everything the view registered. Idempotent. Must run before the weather module stops.
    void Teardown();
    bool IsBuilt() const { return mView && mView->IsBuilt(); }

    Dia::Debug::IVisualDebugger&            DebugLayer() { return mDebugLayer; }
    Dia::CellLayers::CellLayerViewerDomain* Viewer() { return mView ? mView->Viewer() : nullptr; }
    Draoi::HexWorld::HexWorldView*          View() { return mView.get(); }

    // The stage's view status (E2E): built, active layer, layers with enabled flags, overlays, look numbers, upload counters.
    Json::Value Status() const;

    static const char* const kViewConfigAlias;   // "json.weather_view"
    static const char* const kStartLayer;        // "weather.precipitation": shown as soon as the weather is ready
    static const char* const kBaseLayer;         // "worldgen.relief": the default layer, fallback and terrain-shade layer

private:
    class DebugLayerImpl : public Dia::Debug::IVisualDebugger
    {
    public:
        explicit DebugLayerImpl(WeatherViewHost& host) : mHost(host) {}
        Dia::Core::StringCRC GetLayerName() const override { return Dia::Core::StringCRC("weather.view"); }
        void Draw(Dia::Core::IDebugDraw& draw) override { mHost.Draw(draw); }
    private:
        WeatherViewHost& mHost;
    };

    void RefreshPorts();
    Draoi::HexWorld::Availability WeatherAvailability() const;
    void SyncDimensions();
    void SyncOverlayGrid();
    bool WeatherReady() const;

    WeatherModule&                       mWeather;
    Draoi::HexWorld::WorldGenSession&    mSession;
    Deps                                 mDeps;
    Draoi::HexWorld::SharedWorldHexGrid& mGrid;
    Draoi::HexWorld::TerrainFieldOffer   mTerrain;
    mutable std::string                  mReason;   // backing text of the availability reason
    CoW::WeatherDebug::WeatherFieldOffer mOffer;
    DebugLayerImpl                       mDebugLayer{ *this };

    std::unique_ptr<CoW::WeatherDebug::WeatherWindHexOverlay> mWindOverlay;   // before mView: destroyed after it
    std::unique_ptr<CoW::WeatherTestbed::WeatherStormMarkerOverlay> mStormOverlay;   // same rule
    WeatherTestbed::StormMarkerConfig mStormConfig;   // from weather_view.json "storm_markers"; set before the overlay exists
    bool     mOverlayAdded = false;
    bool     mDetailAdded = false;
    bool     mObservationWired = false;
    bool     mStartApplied = false;
    uint32_t mSeenFallbacks = 0;   // view fallbacks already answered by re-arming the start layer
    uint32_t mBoundGeneration = 0;
    std::unique_ptr<Draoi::HexWorld::HexWorldView> mView;
};

} // namespace CoW

#endif // DIA_DEBUG
