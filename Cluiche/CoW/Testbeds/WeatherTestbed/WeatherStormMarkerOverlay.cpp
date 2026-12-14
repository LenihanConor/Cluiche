#include <Testbeds/WeatherTestbed/WeatherStormMarkerOverlay.h>

#include <Testbeds/WeatherTestbed/WeatherTestbedStorms.h>
#include <World/Weather/Debug/StormDetector.h>

#include <DiaGeometry2D/Grid/HexTopology.h>

#include <algorithm>

#ifdef DIA_DEBUG
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaObservation/Trace/DiaTrace.h>
#endif

namespace CoW {
namespace WeatherTestbed {

using Dia::Geometry2D::HexTopology;
using Dia::Geometry2D::kNoCell;

StormMarkerConfig ClampStormMarkerConfig(const StormMarkerConfig& config)
{
    StormMarkerConfig c = config;
    c.minDepth = std::min(std::max(c.minDepth, kStormMarkerMinDepthMin), kStormMarkerMinDepthMax);
    c.ringScale = std::min(std::max(c.ringScale, kStormMarkerScaleMin), kStormMarkerScaleMax);
    c.ringMinScale = std::min(std::max(c.ringMinScale, kStormMarkerScaleMin), c.ringScale);
    return c;
}

namespace
{
// One tweakable: {"value", "min", "max"}. Keeps `inout` on any malformed field.
void ReadTweakable(const Json::Value& block, const char* key, float& inout, std::vector<std::string>* problems)
{
    if (!block.isMember(key)) { return; }
    const Json::Value& e = block[key];
    if (!e.isObject() || !e.isMember("value") || !e["value"].isNumeric())
    {
        if (problems) { problems->push_back(std::string("storm_markers.") + key + ": expected {\"value\": number, \"min\"?, \"max\"?}"); }
        return;
    }
    float value = e["value"].asFloat();
    const bool hasMin = e.isMember("min") && e["min"].isNumeric();
    const bool hasMax = e.isMember("max") && e["max"].isNumeric();
    const float lo = hasMin ? e["min"].asFloat() : value;
    const float hi = hasMax ? e["max"].asFloat() : value;
    if (hasMin && hasMax && lo > hi)
    {
        if (problems) { problems->push_back(std::string("storm_markers.") + key + ": min is greater than max"); }
        return;
    }
    if (hasMin) { value = std::max(value, lo); }
    if (hasMax) { value = std::min(value, hi); }
    inout = value;
}
}

StormMarkerConfig ParseStormMarkerConfig(const Json::Value& root, std::vector<std::string>* problems)
{
    StormMarkerConfig c;
    if (!root.isObject() || !root.isMember("storm_markers")) { return c; }
    const Json::Value& block = root["storm_markers"];
    if (!block.isObject())
    {
        if (problems) { problems->push_back("storm_markers: expected an object"); }
        return c;
    }
    ReadTweakable(block, "min_depth", c.minDepth, problems);
    ReadTweakable(block, "ring_scale", c.ringScale, problems);
    ReadTweakable(block, "ring_min_scale", c.ringMinScale, problems);
    if (block.isMember("colour"))
    {
        const Json::Value& col = block["colour"];
        bool ok = col.isArray() && col.size() == 4;
        for (Json::ArrayIndex i = 0; ok && i < 4; ++i) { ok = col[i].isNumeric() && col[i].asInt() >= 0 && col[i].asInt() <= 255; }
        if (ok)
        {
            c.red = static_cast<uint8_t>(col[0u].asInt());
            c.green = static_cast<uint8_t>(col[1u].asInt());
            c.blue = static_cast<uint8_t>(col[2u].asInt());
            c.alpha = static_cast<uint8_t>(col[3u].asInt());
        }
        else if (problems) { problems->push_back("storm_markers.colour: expected [r, g, b, a] with each 0-255"); }
    }
    return ClampStormMarkerConfig(c);
}

StormMarkerFinder::StormMarkerFinder(uint32_t width, uint32_t height) : mWidth(width), mHeight(height)
{
    const uint32_t n = width * height;
    HexTopology topo(static_cast<int>(width), static_cast<int>(height));
    mNeighbours.Reserve(n * 6u);
    for (uint32_t c = 0; c < n; ++c)
    {
        for (uint32_t d = 0; d < Dia::Geometry2D::kHexDirections; ++d) { mNeighbours.Add(topo.NeighbourAt(c, d)); }
    }
}

void StormMarkerFinder::Find(const float* anomaly, float minDepth, std::vector<StormMarker>& out) const
{
    out.clear();
    const uint32_t n = mWidth * mHeight;
    if (n == 0 || anomaly == nullptr) { return; }

    // The stormy cells are those below -minDepth: the detector and the centroid take the anomaly as "pressure" with that threshold.
    const float threshold = -minDepth;
    std::vector<CoW::Weather::StormRegion> regions;
    CoW::Weather::StormDetector::FindRegions(regions, anomaly, &mNeighbours[0u], n, mWidth, threshold);

    std::vector<uint8_t>  seen(n, 0);
    std::vector<uint32_t> cells, stack;
    for (const CoW::Weather::StormRegion& region : regions)
    {
        cells.clear();
        stack.clear();
        stack.push_back(region.anchor);
        seen[region.anchor] = 1;
        while (!stack.empty())
        {
            const uint32_t c = stack.back();
            stack.pop_back();
            cells.push_back(c);
            for (uint32_t d = 0; d < 6; ++d)
            {
                const uint32_t nb = mNeighbours[c * 6u + d];
                if (nb == kNoCell || seen[nb] || !(anomaly[nb] < threshold)) { continue; }
                seen[nb] = 1;
                stack.push_back(nb);
            }
        }
        StormMarker m;
        m.cell = StormCentroidCell(cells.data(), static_cast<uint32_t>(cells.size()), anomaly, mWidth, mHeight, threshold);
        m.cellCount = static_cast<uint32_t>(cells.size());
        m.depth = -region.minPressure;
        if (m.cell != kNoCell) { out.push_back(m); }
    }
}

#ifdef DIA_DEBUG

void WeatherStormMarkerOverlay::Bind(const Dia::Graphics::CellGridDesc* grid)
{
    mGrid = grid;
    mFinder.reset();
    mFresh = false;
}

bool WeatherStormMarkerOverlay::Available() const
{
    if (mGrid == nullptr || mGrid->centresXY == nullptr) { return false; }
    const uint32_t cells = static_cast<uint32_t>(mGrid->width) * static_cast<uint32_t>(mGrid->height);
    return cells != 0 && mSource.CellCount() == cells;
}

void WeatherStormMarkerOverlay::Draw(Dia::Core::IDebugDraw& draw, const Draoi::HexWorld::OverlaySelection&)
{
    if (!Available()) { return; }
    const float* anomaly = mSource.Field(CoW::WeatherDebug::WeatherField::PressureAnomaly);
    if (anomaly == nullptr) { return; }
    // Per-frame work: one ring per low; the clustering reruns only when the committed data changed (source version).
    DIA_PROFILE_SCOPE("WeatherStormMarkerOverlay::Draw", Dia::Observation::Profile::Category::kNone);
    const uint64_t version = mSource.Version();
    if (!mFresh || version != mLastVersion)
    {
        DIA_TRACE_ZONE("WeatherStormMarkerOverlay::Update", Dia::Observation::Trace::Category::kNone);
        if (!mFinder) { mFinder = std::make_unique<StormMarkerFinder>(mGrid->width, mGrid->height); }
        mFinder->Find(anomaly, mConfig.minDepth, mMarkers);
        mLastVersion = version;
        mFresh = true;
    }
    const Dia::Core::RGBA colour(mConfig.red, mConfig.green, mConfig.blue, mConfig.alpha);
    const uint32_t cells = static_cast<uint32_t>(mGrid->width) * static_cast<uint32_t>(mGrid->height);
    for (const StormMarker& m : mMarkers)
    {
        if (m.cell >= cells) { continue; }
        const float t = std::min(m.depth / kStormMarkerFullDepth, 1.0f);
        const float radius = mGrid->cellSize * (mConfig.ringMinScale + (mConfig.ringScale - mConfig.ringMinScale) * t);
        const Dia::Maths::Vector2D centre(mGrid->centresXY[2 * m.cell], mGrid->centresXY[2 * m.cell + 1]);
        draw.RequestDraw(centre, radius, colour);
    }
}

#endif // DIA_DEBUG

}  // namespace WeatherTestbed
}  // namespace CoW
