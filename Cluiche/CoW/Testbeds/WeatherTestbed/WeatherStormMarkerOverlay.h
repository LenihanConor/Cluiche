// WeatherTestbed storm markers (stage-and-world plan row 41): one ring per live storm low, drawn over the shared view.
// CoW only (user decision 2026-12-11): move to Draoi when a second system needs an anomaly-marker overlay.
// Spec: docs/specs/applications/cow/systems/weathertestbed/stage-and-world.md (2026-12-09 amendment, item a, "storm markers").
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/Colour/RGBA.h>
#include <DiaCore/Json/external/json/json.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#ifdef DIA_DEBUG
#include <DiaGraphics/CellField/CellFieldRegistry.h>
#include <DraoiHexWorld/IHexWorldOverlay.h>
#include <World/Weather/Debug/WeatherLayerSource.h>
#endif

namespace CoW {
namespace WeatherTestbed {

// Look numbers. Each has a default and a range; SetConfig clamps into the ranges.
struct StormMarkerConfig
{
    float    minDepth = 0.15f;       // a cell is stormy when pressureAnomaly < -minDepth
    float    ringScale = 1.6f;       // ring radius at full depth, in cell sizes
    float    ringMinScale = 0.8f;    // ring radius at minimum depth, in cell sizes
    uint8_t  red = 255, green = 80, blue = 220, alpha = 255;
};

constexpr float kStormMarkerMinDepthMin = 0.02f;
constexpr float kStormMarkerMinDepthMax = 0.45f;
constexpr float kStormMarkerScaleMin = 0.3f;
constexpr float kStormMarkerScaleMax = 4.0f;
constexpr float kStormMarkerFullDepth = 0.5f;   // the pressureAnomaly clamp: a low this deep gets the full-size ring

StormMarkerConfig ClampStormMarkerConfig(const StormMarkerConfig& config);

// Reads the "storm_markers" block of weather_view.json:
//   "storm_markers": { "min_depth": {"value":0.15,"min":0.02,"max":0.45}, "ring_scale": {...}, "ring_min_scale": {...},
//                      "colour": [r, g, b, a] }
// A missing block, key or field keeps the default. Each value is clamped to its own min/max (when given), then to the hard
// ranges above. Anything malformed keeps the default for that key and appends a line to `problems` (may be null).
StormMarkerConfig ParseStormMarkerConfig(const Json::Value& viewConfigRoot, std::vector<std::string>* problems);

struct StormMarker
{
    uint32_t cell = 0;        // depth-weighted centre of one connected low, snapped to a cell
    uint32_t cellCount = 0;   // size of the low
    float    depth = 0.0f;    // |deepest pressureAnomaly| of the low
};

// Pure: one marker per connected low (hex neighbours) of cells with pressureAnomaly < -minDepth, largest low first
// (CoW::Weather::StormDetector::FindRegions order). Clusters and centres reuse StormDetector and StormCentroidCell.
class StormMarkerFinder
{
public:
    StormMarkerFinder(uint32_t width, uint32_t height);
    // `anomaly` has width*height entries. `out` is cleared first.
    void Find(const float* anomaly, float minDepth, std::vector<StormMarker>& out) const;

private:
    uint32_t mWidth;
    uint32_t mHeight;
    Dia::Core::Containers::DynamicArray<uint32_t> mNeighbours;   // cellCount * 6
};

#ifdef DIA_DEBUG

// IHexWorldOverlay over the committed pressureAnomaly. SimPU only. Markers are recomputed once per commit (source Version).
class WeatherStormMarkerOverlay : public Draoi::HexWorld::IHexWorldOverlay
{
public:
    // `source` must outlive this object.
    explicit WeatherStormMarkerOverlay(const CoW::WeatherDebug::IWeatherLayerSource& source) : mSource(source) {}

    // The grid the cell centres come from (borrowed; null detaches). Call again when the shared grid is rebuilt.
    void Bind(const Dia::Graphics::CellGridDesc* grid);
    void SetConfig(const StormMarkerConfig& config) { mConfig = ClampStormMarkerConfig(config); mFresh = false; }
    const StormMarkerConfig& Config() const { return mConfig; }
    const std::vector<StormMarker>& Markers() const { return mMarkers; }

    const char* Id() const override { return "weather.storms"; }
    const char* Label() const override { return "Storms"; }
    bool DefaultEnabled() const override { return true; }
    bool Available() const override;
    void Draw(Dia::Core::IDebugDraw& draw, const Draoi::HexWorld::OverlaySelection&) override;

private:
    const CoW::WeatherDebug::IWeatherLayerSource& mSource;
    const Dia::Graphics::CellGridDesc* mGrid = nullptr;
    StormMarkerConfig mConfig;
    std::unique_ptr<StormMarkerFinder> mFinder;
    std::vector<StormMarker> mMarkers;
    uint64_t mLastVersion = 0;
    bool mFresh = false;
};

#endif // DIA_DEBUG

}  // namespace WeatherTestbed
}  // namespace CoW
