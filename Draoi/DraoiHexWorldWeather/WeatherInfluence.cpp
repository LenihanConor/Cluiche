#include <DraoiHexWorldWeather/WeatherInfluence.h>

#include <DraoiHexWorldWeather/WeatherParameters.h>

namespace Draoi {
namespace HexWorld {
namespace Weather {

const char* InfluenceRejectReasonName(InfluenceRejectReason reason)
{
    switch (reason)
    {
    case InfluenceRejectReason::None:              return "None";
    case InfluenceRejectReason::NotReady:          return "NotReady";
    case InfluenceRejectReason::BadKind:           return "BadKind";
    case InfluenceRejectReason::BadStrength:       return "BadStrength";
    case InfluenceRejectReason::BadLifetime:       return "BadLifetime";
    case InfluenceRejectReason::EmptyRegion:       return "EmptyRegion";
    case InfluenceRejectReason::CellOutOfRange:    return "CellOutOfRange";
    case InfluenceRejectReason::RadiusTooLarge:    return "RadiusTooLarge";
    case InfluenceRejectReason::FalloffOnCellSet:  return "FalloffOnCellSet";
    case InfluenceRejectReason::RegionStorageFull: return "RegionStorageFull";
    case InfluenceRejectReason::ActiveCapReached:  return "ActiveCapReached";
    }
    return "Unknown";
}

namespace
{
    uint32_t NonNeg(int32_t v) { return v > 0 ? static_cast<uint32_t>(v) : 0u; }
}

InfluenceRules RulesFrom(const WeatherParameters& p)
{
    InfluenceRules r;
    r.maxStrength         = p.influenceMaxStrength;
    r.maxLifetimeWeeks    = NonNeg(p.influenceMaxLifetimeWeeks);
    r.maxActive           = NonNeg(p.influenceMaxActive);
    r.maxDeltaPressure    = p.influenceMaxDeltaPressure;
    r.maxDeltaMoisture    = p.influenceMaxDeltaMoisture;
    r.maxDeltaTemperature = p.influenceMaxDeltaTemperature;
    r.capWater            = p.influenceCapWater;
    r.maxRadius           = NonNeg(p.influenceMaxRadius);
    r.maxSetCells         = NonNeg(p.influenceMaxSetCells);
    r.groundWaterFactor   = p.influenceGroundWaterFactor;
    r.pressureAnomalyMax  = p.pressureAnomalyMax;
    return r;
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
