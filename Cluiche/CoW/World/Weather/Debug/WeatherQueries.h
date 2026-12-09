// A4 weather debug: the logic behind the `cow.weather.find` and `cow.weather.info` queries (Feature 5, task 15b).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md ("Commands": find, info; AC 18, AC 21).
// Pure reads: every function takes its inputs by const reference and returns a reply object; an object with an
// "error" string is a failure (the same convention as the other command handlers). The command registration (15a)
// calls these from SimPU handlers.
#pragma once

#include <DiaCore/Json/external/json/json.h>
#include <DraoiHexWorld/CellVocabulary.h>
#include <DraoiHexWorldWeather/WeatherStepProfile.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>

#include "IPrecipitationHistory.h"

#include <cstdint>
#include <string>

namespace CoW {
namespace Weather {

class WeatherStage;

constexpr uint32_t kMaxStormsListed = 32;       // find storms list cap (then "truncated": true)
constexpr uint32_t kMaxDroughtCellsListed = 16; // find droughts: cells listed per region

// { "error": message }
Json::Value QueryErrorReply(const char* message);

// find storms: connected regions with pressure < stormPressure, largest first. Does not advance any storm-id tracker.
// { "count", "storms": [ { "size", "anchor", "min_pressure", "centroid": [col,row] } ], "truncated"? }
Json::Value FindStormsReply(const float* pressure, const uint32_t* neighbours, uint32_t cellCount, uint32_t width,
                            float stormPressure = 0.3f);

// find droughts: reads only committed, sampled weeks. `regionIds` (cellCount entries) may be null -> error reply.
// { "weeks", "dry_threshold", "retained_weeks", "regions": [ { "region", "cell_count", "cells": [..up to 16] } ] }
Json::Value FindDroughtsReply(const IPrecipitationHistory& history, const Draoi::HexWorld::RegionId* regionIds,
                              uint32_t weeks, float dryThreshold = 0.02f);

// find rain_shadow: mean committed precipitation over the cell's upwind and downwind neighbours within 3 steps, along the
// snapped wind direction the orographic pass uses. `neighbours` is cellCount * 6 (kNoCell past the edge).
// { "cell", "direction_index", "windward_mean", "leeward_mean", "windward_cells", "leeward_cells" } (null mean = no cells)
Json::Value FindRainShadowReply(const Draoi::HexWorld::Weather::WeatherFields& committed, const uint32_t* neighbours,
                                uint32_t width, uint32_t cell);

// info profile: { "passes": [ { "name", "wall_us", "cpu_us" } x kPassCount ], "range_count", "total_cpu_us" }
Json::Value InfoProfileReply(const Draoi::HexWorld::Weather::WeatherStepProfile& profile);

// Plain values for `info memory`, so the reply is testable without a stage.
struct WeatherMemoryInfo
{
    uint32_t cellCount = 0;
    uint64_t committedBytes = 0;   // the ten committed field arrays
    uint64_t workingBytes = 0;     // the ten working field arrays
    uint32_t queueDepth = 0;
    uint32_t queueCapacity = 0;
    std::string parameterSource;   // "file" (sidecar loaded) or "fallback" (struct handed to the stage)
    std::string baselineProvider;  // "A1" (a provider is wired) or "table"
    uint64_t week = 0;
    uint32_t season = 0;           // 0..3 Spring..Winter
    uint32_t influenceCount = 0;   // live influences in the book
    uint32_t influenceCapacity = 0;   // effective max_active (parameter, capped by the book's fixed storage)
    uint32_t pooledCells = 0;         // region cells held by live influences
    uint32_t pooledCellCapacity = 0;
    bool layersRegistered = false;
};

// info memory: { "cell_count", "committed_bytes", "working_bytes", "queue_depth", "queue_capacity", "parameter_source",
//                "baseline_provider", "week", "season", "influence_count", "influence_capacity",
//                "pooled_cells", "pooled_cell_capacity", "layers_registered" }
Json::Value InfoMemoryReply(const WeatherMemoryInfo& info);

// Reads the values from the stage (SimPU). `layersRegistered` is the module's knowledge, passed through.
WeatherMemoryInfo GatherMemoryInfo(const WeatherStage& stage, bool layersRegistered);

}  // namespace Weather
}  // namespace CoW
