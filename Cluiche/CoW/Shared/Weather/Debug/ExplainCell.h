// A4 weather-debug Task 7: ExplainCell. Pure explainer of one cell's committed weather values and the
// derived values the pipeline uses. Calls the pipeline's own helpers (PrevailingDirection, SnapWindDirection,
// PressureGradient); nothing is re-derived and no simulation state is touched.
#pragma once

#include <DraoiHexWorld/CellVocabulary.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldWeather/WeatherPipeline.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>
#include <DraoiHexWorldWeather/WindDirection.h>

#include <cstdint>

namespace CoW {
namespace Weather {

// Field names of the WorldCellFields slot 'weather' (slot token: CoW::World::kWeather). Defined once here; the
// WorldCellFields registration task (plan row 10) registers the same names.
namespace FieldName {
constexpr const char* kMoisture        = "moisture";
constexpr const char* kPressure        = "pressure";
constexpr const char* kTemperature     = "temperature";
constexpr const char* kPrecipitation   = "precipitation";
constexpr const char* kSnowPack        = "snow_pack";
constexpr const char* kCloudCover      = "cloud_cover";
constexpr const char* kWaterToGround   = "water_to_ground";
constexpr const char* kWindDirection   = "wind_direction";
constexpr const char* kWindSpeed       = "wind_speed";
constexpr const char* kPressureAnomaly = "pressure_anomaly";
// Not committed sim arrays: the latched climate-cycle offset (all zero until Feature 8) and the two wind components
// derived from the committed wind speed and direction (task 11; layers only, not WorldCellFields fields).
constexpr const char* kClimateOffset   = "climate_offset";
constexpr const char* kWindEast        = "wind_east";
constexpr const char* kWindNorth       = "wind_north";
}

// distanceToWater when no water cell is reachable.
constexpr uint32_t kDistanceUnknown = 0xFFFFFFFFu;

struct CellExplanation
{
    // Committed weather fields, read from WorldCellFields slot 'weather'.
    float moisture = 0.0f;
    float pressure = 0.0f;
    float temperature = 0.0f;
    float precipitation = 0.0f;
    float snowPack = 0.0f;
    float cloudCover = 0.0f;
    float waterToGround = 0.0f;
    float windDirection = 0.0f;     // radians [0, 2pi)
    float windSpeed = 0.0f;
    float pressureAnomaly = 0.0f;

    // Derived values the pipeline uses.
    Draoi::HexWorld::BiomeIndex biome = 0;
    float    seasonalBaselineTemp = 0.0f;      // the per-cell season baseline captured for the step (passed in)
    float    prevailingWindAngle = 0.0f;       // PrevailingDirection(latitude band), radians
    float    pressurePerturbMagnitude = 0.0f;  // |PressureGradient| on the committed pressure (unscaled)
    uint8_t  snappedDirectionIndex = 0;        // SnapWindDirection(committed windDirection, column): what pass 7 uses
    float    upwindElevationDiff = 0.0f;       // elevation[cell] - elevation[upwind] (signed); 0 when there is no upwind cell
    bool     orographicLiftApplies = false;    // windSpeed > 0, upwind exists and is lower
    float    orographicGain = 0.0f;            // diff * orographicFactor when lift applies, else 0
    uint32_t distanceToWater = kDistanceUnknown;  // hex steps; 0 if the cell is water

    // Influence ids, climate offsets and A5 inputs belong to Features 7-9 and are left out here.
};

class CellExplainer
{
public:
    // All pointers/references must outlive the explainer.
    //  cellFields        committed weather values, slot 'weather' (the explainer moves its cell cursor)
    //  terrain           read-only terrain
    //  committed         the committed WeatherFields (e.g. sim.Fields()); only pressure is read, for the gradient
    //  neighbours        cellCount*6 flat table (kNoCell past the edge); copied once
    //  seasonBaseline    per cell season baseline for the current season (what Capture resolved); required
    //  westerlyBand      the band the pipeline was captured with
    //  orographicFactor  per cell factor, or nullptr for 1 everywhere
    CellExplainer(Draoi::HexWorld::WorldCellFields& cellFields,
                  const Draoi::HexWorld::Weather::WeatherTerrain& terrain,
                  const Draoi::HexWorld::Weather::WeatherFields& committed,
                  const uint32_t* neighbours,
                  const float* seasonBaseline,
                  const Draoi::HexWorld::Weather::WesterlyBand& westerlyBand,
                  const float* orographicFactor = nullptr);

    // Explains one cell (cell < cellCount). Moves the WorldCellFields cursor to `cell`. Deterministic.
    CellExplanation Explain(uint32_t cell);

private:
    uint32_t DistanceToWater(uint32_t cell);

    Draoi::HexWorld::WorldCellFields&                 mCellFields;
    const Draoi::HexWorld::Weather::WeatherTerrain&   mTerrain;
    const Draoi::HexWorld::Weather::WeatherFields&    mCommitted;
    const float*                                      mSeasonBaseline;
    const float*                                      mOrographicFactor;
    Draoi::HexWorld::Weather::WesterlyBand            mWesterlyBand;
    Draoi::HexWorld::Weather::GridTables              mTables;     // neighbours + cellCount only
    uint32_t                                          mCellCount;
    // BFS scratch, reserved once; mStamp[c] == mStampValue marks visited this call.
    Dia::Core::Containers::DynamicArray<uint32_t>     mStamp;
    Dia::Core::Containers::DynamicArray<uint32_t>     mQueue;
    Dia::Core::Containers::DynamicArray<uint32_t>     mDist;
    uint32_t                                          mStampValue = 0;
};

}  // namespace Weather
}  // namespace CoW
