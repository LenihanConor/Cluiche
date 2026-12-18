#ifdef DIA_DEBUG

#include "WeatherViewHost.h"

#include <World/Weather/WeatherModule.h>
#include <World/WorldGen/WorldGenPointerFrame.h>
#include <Modules/Camera2DModule.h>
#include <Modules/InputStreamModule.h>

#include <DiaCore/FilePath/Path.h>
#include <DiaCore/FilePath/PathStore.h>
#include <DiaInput/EKey.h>
#include <DiaObservation/Health/HealthRegistry.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DiaValueSchema/ValueSchemaService.h>

#include <fstream>

namespace CoW {

using Dia::Maths::Vector2D;
using namespace Draoi::HexWorld;

namespace
{
const char* const kLog          = "WeatherTestbed";
const char* const kTerrainOwner = "World Generation";
const char* const kWeatherOwner = "Weather";
const char* const kTerrainSidecar = "cow.worldgen.layers";

bool SameDims(GridDimensions a, GridDimensions b) { return a.width == b.width && a.height == b.height; }

std::string ResolveAlias(const char* alias)
{
    const Dia::Core::Path::Alias a(alias);
    return Dia::Core::PathStore::IsPathAliasRegistered(a) ? std::string(Dia::Core::PathStore::ResolvePathToCString(a)) : std::string();
}

// The weather view config lists the weather layers; the terrain base (Relief, and Elevation for its hillshade) is added here
// from the worldgen sidecar so the "terrain under layer" shade and the fallback layer exist. Terrain layers carry no hotkey.
HexWorldViewConfigResult LoadWeatherViewConfig(const std::string& configuredPath, const HexWorldOfferSource* sources,
                                               const Dia::ValueSchema::ValueSchemaService* schema,
                                               WeatherTestbed::StormMarkerConfig& stormConfig)
{
    const std::string path = configuredPath.empty() ? ResolveAlias(WeatherViewHost::kViewConfigAlias) : configuredPath;
    HexWorldViewConfigResult failed;
    if (path.empty())
    {
        DIA_LOG_ERROR(kLog, "WeatherViewHost: no view config (alias '%s' is not registered)", WeatherViewHost::kViewConfigAlias);
        return failed;
    }
    std::ifstream in(path);
    Json::Value root;
    Json::CharReaderBuilder builder;
    std::string errs;
    if (!in.good() || !Json::parseFromStream(builder, in, &root, &errs))
    {
        DIA_LOG_ERROR(kLog, "WeatherViewHost: view config '%s' unreadable or invalid (%s)", path.c_str(), errs.c_str());
        return failed;
    }
    std::vector<std::string> stormProblems;
    stormConfig = WeatherTestbed::ParseStormMarkerConfig(root, &stormProblems);
    for (const std::string& p : stormProblems)
        DIA_LOG_WARNING(kLog, "WeatherViewHost: view config '%s': %s (default kept)", path.c_str(), p.c_str());
    HexWorldViewConfigResult result = HexWorldViewConfig::LoadFromJson(root, path.c_str(), sources, 2, schema,
                                                                       HexWorldViewConfig::DefaultReservedKeys());
    if (!result.loaded)
    {
        DIA_LOG_ERROR(kLog, "WeatherViewHost: the weather view config '%s' resolved to no layers", path.c_str());
        return failed;
    }

    Json::Value terrain(Json::objectValue);
    terrain["sidecar"] = kTerrainSidecar;
    Json::Value fields(Json::arrayValue);
    for (const char* key : { "relief", "elevation" })
    {
        Json::Value e(Json::objectValue);
        e["id"] = std::string("worldgen.") + key;
        e["key"] = key;
        fields.append(e);
    }
    terrain["fields"] = fields;
    HexWorldViewConfigResult base = HexWorldViewConfig::LoadFromJson(terrain, "weather view (terrain base layers)", sources, 2, schema,
                                                                     HexWorldViewConfig::DefaultReservedKeys());
    if (base.layers.empty())
    {
        DIA_LOG_ERROR(kLog, "WeatherViewHost: the terrain base layers (Relief, Elevation) are not offered; no terrain under the weather");
        return failed;
    }
    for (HexWorldViewLayer& l : base.layers) { l.hotkey.clear(); }
    result.layers.insert(result.layers.begin(), base.layers.begin(), base.layers.end());
    result.diagnostics.insert(result.diagnostics.end(), base.diagnostics.begin(), base.diagnostics.end());
    return result;
}
} // namespace

const char* const WeatherViewHost::kViewConfigAlias = "json.weather_view";
const char* const WeatherViewHost::kStartLayer      = "weather.precipitation";
const char* const WeatherViewHost::kBaseLayer       = "worldgen.relief";

WeatherViewHost::WeatherViewHost(WeatherModule& weather, WorldGenSession& session, const Deps& deps)
    : mWeather(weather)
    , mSession(session)
    , mDeps(deps)
    , mGrid(*deps.sharedGrid)
    , mTerrain(session)
    , mOffer(weather.GetLayerSource(), [this]() { return WeatherAvailability(); })
{
    RefreshPorts();
    mGrid.SetDriven(true);   // this host choreographs size changes (the view unregisters, flushes, rebuilds, re-registers)
    GridDimensions dims = mTerrain.Dimensions();
    dims.width = (std::max)(dims.width, 1);
    dims.height = (std::max)(dims.height, 1);
    if (!mGrid || !SameDims(mGrid->Dimensions(), dims))
        mGrid.emplace(dims);
    mOffer.SetDimensions(mTerrain.Dimensions());

    HexWorldView::Deps vd;
    vd.registry = mDeps.registry;
    vd.cellField = mDeps.cellField;
    vd.schema = mDeps.schema;
    vd.sharedGrid = &mGrid;
    vd.registrar = mDeps.registrar;
    vd.sources.push_back(HexWorldOfferSource{ &mTerrain, kTerrainOwner });
    vd.sources.push_back(HexWorldOfferSource{ &mOffer, kWeatherOwner });
    vd.config = LoadWeatherViewConfig(mDeps.viewConfigPath, vd.sources.data(), mDeps.schema, mStormConfig);
    vd.defaultLayerId = kBaseLayer;
    vd.windowSize = mDeps.windowSize;
    vd.getCamera = mDeps.getCamera;
    vd.setCamera = mDeps.setCamera;
    vd.readInput = mDeps.readInput;
    if (vd.config.loaded)
        mView = std::make_unique<HexWorldView>(vd);
}

WeatherViewHost::~WeatherViewHost()
{
    Teardown();
    mView.reset();
    mGrid.SetDriven(false);   // the owner resumes keeping the shared grid in step
}

void WeatherViewHost::RefreshPorts()
{
    using Cluiche::AppFlow::Camera2DModule;
    using Cluiche::AppFlow::InputStreamModule;
    if (Camera2DModule* cam = mDeps.camera)
    {
        if (!mDeps.windowSize)
            mDeps.windowSize = [cam]() { return cam->GetWindowSize(); };
        if (!mDeps.getCamera)
            mDeps.getCamera = [cam](float& x, float& y, float& z)
            {
                x = cam->GetActiveCamera().GetPosition().x;
                y = cam->GetActiveCamera().GetPosition().y;
                z = cam->GetActiveCamera().GetZoom();
            };
        if (!mDeps.setCamera)
            mDeps.setCamera = [cam](float x, float y, float z)
            {
                cam->GetActiveCamera().SetPosition(Vector2D(x, y));
                cam->GetActiveCamera().SetZoom(z);
            };
    }
    if (InputStreamModule* in = mDeps.input)
    {
        if (!mDeps.readInput)
            mDeps.readInput = [in](InputSnapshot& snap)
            {
                using Dia::Input::EKey;
                snap.pointer = BuildWorldGenPointerFrame(*in);
                CameraInput& c = snap.camera;
                c.keyW = in->IsKeyDown(EKey::W);
                c.keyA = in->IsKeyDown(EKey::A);
                c.keyS = in->IsKeyDown(EKey::S);
                c.keyD = in->IsKeyDown(EKey::D);
                c.keyUp = in->IsKeyDown(EKey::Up);
                c.keyDown = in->IsKeyDown(EKey::Down);
                c.keyLeft = in->IsKeyDown(EKey::Left);
                c.keyRight = in->IsKeyDown(EKey::Right);
                c.keyPlus = in->IsKeyDown(EKey::Add) || in->IsKeyDown(EKey::Equal);
                c.keyMinus = in->IsKeyDown(EKey::Subtract) || in->IsKeyDown(EKey::Dash);
                c.keyQ = in->IsKeyDown(EKey::Q);
                c.keyE = in->IsKeyDown(EKey::E);
                c.keyHome = in->WasKeyPressed(EKey::Home);
                c.wheelDelta = in->GetMouseWheelDelta();
                return true;
            };
    }
}

// Ready: the weather module is not Failing, has cells, and they match the grid the view shows (a bundle switch rebuilds the
// grid a frame before the stage has the new cell count; the view's own size guard would read zeros for that frame).
Availability WeatherViewHost::WeatherAvailability() const
{
    const Dia::Observation::Health::Health h = mWeather.GetStage().GetHealth();
    if (h.status == Dia::Observation::Health::HealthStatus::kFailing)
    {
        const char* cause = h.reason.AsChar();
        mReason = std::string("weather failing") + ((cause != nullptr && cause[0] != '\0') ? std::string(": ") + cause : std::string());
        return Availability{ false, mReason.c_str() };
    }
    const uint32_t cells = mWeather.GetLayerSource().CellCount();
    if (cells == 0)
        return Availability{ false, "weather spinning up" };
    const GridDimensions d = mOffer.Dimensions();
    if (static_cast<uint32_t>(d.width) * static_cast<uint32_t>(d.height) != cells)
        return Availability{ false, "weather world loading" };
    return Availability{ true, "" };
}

bool WeatherViewHost::WeatherReady() const { return mOffer.GetAvailability().ready; }

void WeatherViewHost::SyncDimensions() { mOffer.SetDimensions(mTerrain.Dimensions()); }

// The wind overlay's plan is built from the grid geometry; re-bind it whenever the shared grid was rebuilt.
void WeatherViewHost::SyncOverlayGrid()
{
    if (!mOverlayAdded || !mGrid)
        return;
    if (mBoundGeneration == mGrid.Generation())
        return;
    mWeather.GetWindOverlay().Bind(&mGrid->Desc(), mWeather.GetWindOverlayConfig());
    if (mStormOverlay)
        mStormOverlay->Bind(&mGrid->Desc());
    mBoundGeneration = mGrid.Generation();
}

bool WeatherViewHost::Build()
{
    if (IsBuilt())
        return true;
    if (mDeps.registry == nullptr || mDeps.cellField == nullptr || mDeps.sharedGrid == nullptr)
    {
        DIA_LOG_ERROR(kLog, "WeatherViewHost: CellLayerRegistry, CellFieldRegistry or the shared grid is unavailable");
        return false;
    }
    if (!mView)
    {
        DIA_LOG_ERROR(kLog, "WeatherViewHost: the view config produced no layers; the weather view is unavailable");
        return false;
    }
    if (!mOverlayAdded)
    {
        mWeather.GetWindOverlay().SetSchema(mDeps.schema);
        mWindOverlay = std::make_unique<WeatherDebug::WeatherWindHexOverlay>(mWeather.GetWindOverlay());
        if (!mView->AddOverlay(mWindOverlay.get()))
        {
            DIA_LOG_ERROR(kLog, "WeatherViewHost: hosting the wind overlay failed");
            return false;
        }
        mStormOverlay = std::make_unique<WeatherTestbed::WeatherStormMarkerOverlay>(mWeather.GetLayerSource());
        mStormOverlay->SetConfig(mStormConfig);
        if (!mView->AddOverlay(mStormOverlay.get()))
            DIA_LOG_WARNING(kLog, "WeatherViewHost: hosting the storm-marker overlay failed; the view runs without storm markers");
        mOverlayAdded = true;
    }
    SyncDimensions();
    if (!mView->Build())
        return false;
    SyncOverlayGrid();
    if (!mObservationWired)
    {
        // Wiring is application code (PD-012): the view neither registers its metrics nor its health reporter itself.
        mView->RegisterMetrics(Dia::Observation::Metric::MetricRegistry::Instance());
        Dia::Observation::Health::HealthRegistry::Instance().Register(mView.get());
        mObservationWired = true;
    }
    if (!mDetailAdded)
    {
        mDetailAdded = mWeather.GetCellDetails().AddTo(*mView);
        if (!mDetailAdded)
            DIA_LOG_WARNING(kLog, "WeatherViewHost: the weather cell detail provider was not added");
    }
    mStartApplied = false;
    mSeenFallbacks = mView->FallbackCount();
    DIA_LOG_INFO(kLog, "WeatherViewHost: view built (%u layers, %u overlays)", mView->LayerCount(), mView->OverlayCount());
    return true;
}

void WeatherViewHost::Update(const Dia::SimTime::SimTimeContext& ctx)
{
    if (!IsBuilt())
        return;
    SyncDimensions();
    mView->Update(ctx);
    SyncOverlayGrid();
    // A world swap makes the weather unavailable for a while; the view then falls back to its default layer and does not
    // return by itself. Re-arm the start layer so the weather comes back once it has cells again (a bundle that loads slowly
    // lets the view show weather before the swap). Fallbacks only happen off the weather layer, so the user's own choice
    // of another layer is not overridden by this.
    const uint32_t fallbacks = mView->FallbackCount();
    if (fallbacks != mSeenFallbacks)
    {
        mSeenFallbacks = fallbacks;
        mStartApplied = false;
    }
    if (!mStartApplied && WeatherReady())
    {
        // The view starts on the terrain base; the weather layer takes over once the weather has cells (once: the user's choice stands).
        if (mView->SetLayer(kStartLayer))
        {
            mStartApplied = true;
            DIA_LOG_INFO(kLog, "WeatherViewHost: showing '%s'", kStartLayer);
        }
    }
}

void WeatherViewHost::Draw(Dia::Core::IDebugDraw& draw)
{
    if (!IsBuilt())
        return;
    SyncDimensions();
    mView->OnSizeChanged();   // a Tick may have changed the size since the last Update
    SyncOverlayGrid();
    mView->Draw(draw);
}

void WeatherViewHost::Teardown()
{
    if (mView && mObservationWired)
    {
        Dia::Observation::Health::HealthRegistry::Instance().Unregister(mView.get());
        mView->UnregisterMetrics(Dia::Observation::Metric::MetricRegistry::Instance());
        mObservationWired = false;
    }
    if (mView)
        mView->Teardown();
}

Json::Value WeatherViewHost::Status() const
{
    Json::Value r(Json::objectValue);
    const bool built = mView && mView->IsBuilt();
    r["built"] = built;
    if (!built)
        return r;
    r["activeLayer"] = mView->ActiveLayer();
    r["weatherReady"] = WeatherReady();
    r["gridWidth"] = mGrid->Dimensions().width;
    r["gridHeight"] = mGrid->Dimensions().height;
    r["uploadCount"] = mView->UploadCount();
    r["readFailures"] = static_cast<Json::UInt64>(mView->ReadFailures());
    r["droppedCount"] = mView->DroppedCount();
    r["terrainShade"] = mView->TerrainShade();
    r["shadeStrength"] = mView->ShadeStrength();
    Json::Value layers(Json::arrayValue);
    mView->ListLayers([&layers](const HexWorldView::LayerInfo& l)
    {
        Json::Value e(Json::objectValue);
        e["id"] = l.id;
        e["enabled"] = l.enabled;
        e["active"] = l.active;
        if (!l.enabled)
            e["reason"] = l.reason;
        layers.append(e);
    });
    r["layers"] = layers;
    Json::Value overlays(Json::arrayValue);
    mView->ListOverlays([&overlays](const HexWorldView::OverlayInfo& o)
    {
        Json::Value e(Json::objectValue);
        e["id"] = o.id;
        e["enabled"] = o.enabled;
        e["available"] = o.available;
        overlays.append(e);
    });
    r["overlays"] = overlays;
    if (mStormOverlay)
    {
        const WeatherTestbed::StormMarkerConfig& s = mStormOverlay->Config();
        Json::Value storm(Json::objectValue);
        storm["minDepth"] = s.minDepth;
        storm["ringScale"] = s.ringScale;
        storm["ringMinScale"] = s.ringMinScale;
        r["stormMarkers"] = storm;
    }
    return r;
}

} // namespace CoW

#endif // DIA_DEBUG
