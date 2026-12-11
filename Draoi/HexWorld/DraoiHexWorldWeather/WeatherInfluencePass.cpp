#include <DraoiHexWorldWeather/WeatherInfluence.h>

namespace Draoi {
namespace HexWorld {
namespace Weather {

namespace
{
    float ClampAbs(float v, float cap)
    {
        return v > cap ? cap : (v < -cap ? -cap : v);
    }
}

InfluenceCellDelta EvaluateInfluenceCell(const InfluenceSnapshot& snapshot, uint32_t cell, uint32_t width,
                                         uint32_t height, const InfluenceRules& rules)
{
    float dPressure = 0.0f;
    float dTemperature = 0.0f;
    float dMoisture = 0.0f;
    float water = 0.0f;

    const uint32_t count = snapshot.Count();
    for (uint32_t i = 0; i < count; ++i)
    {
        const InfluenceSnapshotEntry& e = snapshot.Entry(i);
        const float w = InfluenceEntryWeight(e, snapshot.Cells(e), cell, width, height);
        if (w <= 0.0f) { continue; }

        if (e.mode == InfluenceMode::Impulse)
        {
            if (e.firesImpulse)
            {
                dPressure += w * e.pressure;
                dMoisture += w * e.moisture;
            }
        }
        else
        {
            dTemperature += w * e.temperature;
            dMoisture += w * e.moisture;
            water += w * e.water;
        }
    }

    InfluenceCellDelta out;
    out.dPressure = ClampAbs(dPressure, rules.maxDeltaPressure);
    out.dTemperature = ClampAbs(dTemperature, rules.maxDeltaTemperature);
    out.dMoisture = ClampAbs(dMoisture, rules.maxDeltaMoisture);
    out.waterWeight = ClampAbs(water, rules.capWater);
    return out;
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
