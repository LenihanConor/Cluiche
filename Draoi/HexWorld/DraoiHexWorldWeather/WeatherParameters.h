// A4 weather tuning parameters as a plain struct, filled once per step by ParamBinding::Snapshot.
// The sidecar (weather_parameters.schema.json, CoW data) is the only place a parameter's kind, range, default and
// description live; this struct carries no defaults and there is no compiled fallback.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-data.md (Feature 1, world-sim review amendment 1)
#pragma once

#include <DiaAttribute/ParamBinding.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <cstdint>

namespace Draoi {
namespace HexWorld {
namespace Weather {

// Capacity of the per-biome baseline columns; equals BiomeRegistry::kMaxBiomes (checked in WeatherParameters.cpp).
constexpr uint32_t kMaxBaselineBiomes = 254;

// Living Weather (living-weather.md). Ordinals match the sidecar enum ids in file order (ParamBinding::BindEnum stores the ordinal).
enum class SeasonCurve : uint8_t { Step = 0, Smooth = 1 };                 // season.curve: step = one baseline per season, smooth = blended by day of year
enum class StormHemisphereMode : uint8_t { Flat = 0, Split = 1 };          // storm.hemisphere_mode: one global stormy season, or one per hemisphere

// Standard layout (ParamBinding offset arithmetic). Members are grouped as in the sidecar / GDD section 14.
struct WeatherParameters
{
    // solar
    float latitudeCoolingFactor = 0.0f, cloudAlbedo = 0.0f, waterHeatCapacity = 0.0f, landHeatCapacity = 0.0f, cloudDecay = 0.0f, lapseRate = 0.0f;
    // pressure
    float pressureSensitivity = 0.0f;
    // wind
    float prevailingStrength = 0.0f, pressureStrength = 0.0f;
    // evaporation
    float oceanEvapRate = 0.0f, groundEvapRate = 0.0f;
    // transport
    float moistureTransportRate = 0.0f, heatTransportRate = 0.0f, anomalyTransportRate = 0.0f;
    // orographic
    float orographicCoolingRate = 0.0f, condensationTemp = 0.0f, orographicPrecipRate = 0.0f;
    // precipitation
    float rainThreshold = 0.0f, snowThreshold = 0.0f, precipRate = 0.0f;
    float stormRainThreshold = 0.0f, stormRainGain = 0.0f;   // GDD CHANGE-058: precip x (1 + max(threshold - anomaly, 0) * gain)
    // snow
    float meltThreshold = 0.0f, meltRate = 0.0f, meltCooling = 0.0f;
    // init and boundary
    float initialMoistureWater = 0.0f, initialMoistureLand = 0.0f;
    bool  edgeInflow = false;
    // generic influence caps (per-kind values live in Feature 7's catalogue)
    float   influenceMaxStrength = 0.0f, influenceMaxDeltaPressure = 0.0f, influenceMaxDeltaMoisture = 0.0f,
            influenceMaxDeltaTemperature = 0.0f;
    int32_t influenceMaxLifetimeWeeks = 0, influenceMaxActive = 0;
    float   influencePreviewFadeDays = 0.0f, pressureAnomalyDecay = 0.0f, pressureAnomalyMax = 0.0f, influenceCapWater = 0.0f;
    int32_t influenceMaxRadius = 0, influenceMaxSetCells = 0;
    float   influenceGroundWaterFactor = 0.0f;
    // Living Weather (living-weather.md): the parameters only in row 1; the passes that read them arrive in rows 3 to 7.
    SeasonCurve         seasonCurve = SeasonCurve::Smooth;
    StormHemisphereMode stormHemisphereMode = StormHemisphereMode::Flat;
    bool    stormGenesisEnabled = false, frontsEnabled = false;
    float   stormRateCalm = 0.0f, stormRateStormy = 0.0f, stormEquatorLatitude = 0.0f, stormMinTemperature = 0.0f,
            stormMinMoisture = 0.0f, stormStrength = 0.0f;
    int32_t stormPeakDay = 0, stormMaxActive = 0, stormMinSpacing = 0, stormEdgeMargin = 0, stormRadius = 0, frontsCount = 0;
    float   windAnomalyPull = 0.0f, frontsAmplitude = 0.0f, frontsWavelengthCells = 0.0f, frontsPeriodDays = 0.0f, frontsRainShare = 0.0f;
    // debug (read by debug tools only, never by the pipeline)
    float   debugStepBudgetMs = 0.0f;
    // Fallback seasonal baseline temperature per biome, indexed by BiomeIndex; only the first registry Count() entries
    // of each row are meaningful. Used when no SeasonalBaselineInput is supplied. One member per season because
    // ParamBinding binds a 1D array member (capacity form); read through BaselineRow.
    float baselineSpring[kMaxBaselineBiomes] = {};
    float baselineSummer[kMaxBaselineBiomes] = {};
    float baselineAutumn[kMaxBaselineBiomes] = {};
    float baselineWinter[kMaxBaselineBiomes] = {};

    const float* BaselineRow(Season s) const
    {
        switch (s)
        {
        case Season::Spring: return baselineSpring;
        case Season::Summer: return baselineSummer;
        case Season::Autumn: return baselineAutumn;
        default:             return baselineWinter;
        }
    }
    float* BaselineRow(Season s) { return const_cast<float*>(static_cast<const WeatherParameters*>(this)->BaselineRow(s)); }
};

// Binds every sidecar parameter (draoi.weather_params) to its WeatherParameters member: scalars by their dotted key and
// the four baseline season columns (`baseline.<season>`, one value per registry biome) with a run-time count. Call
// once, then ParamBinding::Resolve against the loaded schema, then Snapshot once per step at Capture.
// `biomeCount` must equal the number of map keys the sidecar was loaded with (BiomeRegistry::Count()).
void BindWeatherParameters(Dia::Attribute::ParamBinding<WeatherParameters>& binding, uint32_t biomeCount);

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
