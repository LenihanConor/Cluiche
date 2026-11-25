#include "WeatherQueries.h"

#include "DroughtDetector.h"
#include "StormDetector.h"

#include <Shared/CoWCalendar.h>
#include <Shared/Weather/WeatherStage.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldWeather/WeatherPipeline.h>
#include <DraoiHexWorldWeather/WindDirection.h>

#include <algorithm>
#include <cstdio>
#include <vector>

namespace CoW {
namespace Weather {

namespace HW = Draoi::HexWorld::Weather;

namespace
{
    constexpr uint32_t kShadowSteps = 3;       // neighbour steps walked each way
    constexpr uint32_t kWeatherFieldCount = 10;

    // Walks up to kShadowSteps cells from `cell` in direction `dir` and accumulates the precipitation.
    void WalkMean(const HW::WeatherFields& committed, const uint32_t* neighbours, uint32_t cell, uint32_t dir,
                  uint32_t& count, double& sum)
    {
        count = 0;
        sum = 0.0;
        const uint32_t cellCount = committed.precipitation.Size();
        uint32_t cur = cell;
        for (uint32_t step = 0; step < kShadowSteps; ++step)
        {
            const uint32_t next = neighbours[cur * 6 + dir];
            if (next == Dia::Geometry2D::kNoCell || next >= cellCount) { break; }
            sum += static_cast<double>(committed.precipitation[next]);
            ++count;
            cur = next;
        }
    }
}

Json::Value QueryErrorReply(const char* message)
{
    Json::Value reply(Json::objectValue);
    reply["error"] = message;
    return reply;
}

Json::Value FindStormsReply(const float* pressure, const uint32_t* neighbours, uint32_t cellCount, uint32_t width,
                            float stormPressure)
{
    std::vector<StormRegion> regions;
    StormDetector::FindRegions(regions, pressure, neighbours, cellCount, width, stormPressure);

    Json::Value reply(Json::objectValue);
    reply["count"] = static_cast<Json::UInt>(regions.size());
    Json::Value list(Json::arrayValue);
    const size_t shown = regions.size() < kMaxStormsListed ? regions.size() : kMaxStormsListed;
    for (size_t i = 0; i < shown; ++i)
    {
        Json::Value s(Json::objectValue);
        s["size"] = regions[i].size;
        s["anchor"] = regions[i].anchor;
        s["min_pressure"] = static_cast<double>(regions[i].minPressure);
        Json::Value centroid(Json::arrayValue);
        centroid.append(static_cast<double>(regions[i].centroidCol));
        centroid.append(static_cast<double>(regions[i].centroidRow));
        s["centroid"] = centroid;
        list.append(s);
    }
    reply["storms"] = list;
    if (regions.size() > shown) { reply["truncated"] = true; }
    return reply;
}

Json::Value FindDroughtsReply(const IPrecipitationHistory& history, const Draoi::HexWorld::RegionId* regionIds,
                              uint32_t weeks, float dryThreshold)
{
    if (!history.IsTracked())
    {
        return QueryErrorReply("weather.precipitation is not tracked by the history recorder; track it to find droughts");
    }
    const uint32_t retained = history.RetainedWeeks();
    if (weeks == 0) { return QueryErrorReply("weeks must be at least 1"); }
    if (retained < weeks)
    {
        char text[160];
        snprintf(text, sizeof(text), "the history retains only %u week(s) of weather.precipitation, fewer than the %u asked for",
                 static_cast<unsigned>(retained), static_cast<unsigned>(weeks));
        Json::Value reply = QueryErrorReply(text);
        reply["retained_weeks"] = retained;
        return reply;
    }
    if (regionIds == nullptr) { return QueryErrorReply("region ids unavailable: no world regions to group droughts by"); }

    DroughtDetector detector(history.CellCount());
    const DroughtError status = detector.Detect(history, regionIds, weeks, dryThreshold);
    if (status != DroughtError::None) { return QueryErrorReply(DroughtDetector::ErrorText(status)); }

    Json::Value reply(Json::objectValue);
    reply["weeks"] = weeks;
    reply["dry_threshold"] = static_cast<double>(dryThreshold);
    reply["retained_weeks"] = detector.RetainedWeeks();
    Json::Value regions(Json::arrayValue);
    for (uint32_t r = 0; r < detector.RegionCount(); ++r)
    {
        const DroughtRegion& region = detector.Region(r);
        Json::Value entry(Json::objectValue);
        entry["region"] = static_cast<uint32_t>(region.region);
        entry["cell_count"] = region.count;
        Json::Value cells(Json::arrayValue);
        const uint32_t* list = detector.RegionCells(r);
        const uint32_t shown = region.count < kMaxDroughtCellsListed ? region.count : kMaxDroughtCellsListed;
        for (uint32_t i = 0; i < shown; ++i) { cells.append(list[i]); }
        entry["cells"] = cells;
        regions.append(entry);
    }
    reply["regions"] = regions;
    return reply;
}

Json::Value FindRainShadowReply(const HW::WeatherFields& committed, const uint32_t* neighbours, uint32_t width,
                                uint32_t cell)
{
    const uint32_t cellCount = committed.precipitation.Size();
    if (cell >= cellCount || committed.windDirection.Size() != cellCount || width == 0)
    {
        return QueryErrorReply("cell is outside the weather grid");
    }
    const uint32_t dir = HW::SnapWindDirection(committed.windDirection[cell], cell % width);
    uint32_t windCount = 0, leeCount = 0;
    double windSum = 0.0, leeSum = 0.0;
    WalkMean(committed, neighbours, cell, (dir + 3) % 6, windCount, windSum);   // upwind
    WalkMean(committed, neighbours, cell, dir, leeCount, leeSum);              // downwind

    Json::Value reply(Json::objectValue);
    reply["cell"] = cell;
    reply["direction_index"] = dir;
    reply["windward_mean"] = windCount > 0 ? Json::Value(windSum / windCount) : Json::Value(Json::nullValue);
    reply["leeward_mean"] = leeCount > 0 ? Json::Value(leeSum / leeCount) : Json::Value(Json::nullValue);
    reply["windward_cells"] = windCount;
    reply["leeward_cells"] = leeCount;
    return reply;
}

Json::Value InfoProfileReply(const HW::WeatherStepProfile& profile)
{
    Json::Value reply(Json::objectValue);
    Json::Value passes(Json::arrayValue);
    for (uint32_t i = 0; i < HW::WeatherStepProfile::kPassCount; ++i)
    {
        Json::Value p(Json::objectValue);
        p["name"] = HW::PassName(i);
        p["wall_us"] = static_cast<Json::UInt64>(profile.wallMicros[i]);
        p["cpu_us"] = static_cast<Json::UInt64>(profile.cpuMicros[i]);
        passes.append(p);
    }
    reply["passes"] = passes;
    reply["range_count"] = profile.lastRangeCount;
    reply["total_cpu_us"] = static_cast<Json::UInt64>(profile.totalCpuMicros);
    return reply;
}

Json::Value InfoMemoryReply(const WeatherMemoryInfo& info)
{
    Json::Value reply(Json::objectValue);
    reply["cell_count"] = info.cellCount;
    reply["committed_bytes"] = static_cast<Json::UInt64>(info.committedBytes);
    reply["working_bytes"] = static_cast<Json::UInt64>(info.workingBytes);
    reply["queue_depth"] = info.queueDepth;
    reply["queue_capacity"] = info.queueCapacity;
    reply["parameter_source"] = info.parameterSource;
    reply["baseline_provider"] = info.baselineProvider;
    reply["week"] = static_cast<Json::UInt64>(info.week);
    reply["season"] = info.season;
    reply["influence_count"] = info.influenceCount;
    reply["influence_capacity"] = info.influenceCapacity;
    reply["pooled_cells"] = info.pooledCells;
    reply["pooled_cell_capacity"] = info.pooledCellCapacity;
    reply["layers_registered"] = info.layersRegistered;
    return reply;
}

WeatherMemoryInfo GatherMemoryInfo(const WeatherStage& stage, bool layersRegistered)
{
    WeatherMemoryInfo info;
    const WeatherSnapshot snap = stage.GetSnapshot();
    info.cellCount = snap.cellCount;
    // Two buffers (committed, working) of ten float arrays per cell; the working set exists from Initialise.
    info.committedBytes = static_cast<uint64_t>(snap.cellCount) * kWeatherFieldCount * sizeof(float);
    info.workingBytes = info.committedBytes;
    info.queueDepth = stage.QueueCount();
    info.queueCapacity = WeatherStage::kQueueCapacity;
    info.parameterSource = stage.Parameters().IsLoaded() ? "file" : "fallback";
    info.baselineProvider = stage.HasBaselineProvider() ? "A1" : "table";
    info.week = snap.week;
    info.season = static_cast<uint32_t>((snap.week / kWeeksPerSeason) % kSeasonsPerYear);
    info.influenceCount = stage.InfluenceCount();
    info.influenceCapacity = std::min<uint32_t>(stage.GetInfluenceRules().maxActive, HW::InfluenceBook::kMaxEntries);
    info.pooledCells = stage.InfluencePooledCells();
    info.pooledCellCapacity = HW::InfluenceBook::kMaxPooledCells;
    info.layersRegistered = layersRegistered;
    return info;
}

}  // namespace Weather
}  // namespace CoW
