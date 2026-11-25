#include <DraoiHexWorldWeather/ClimateCycles.h>

#include <cmath>

namespace Draoi {
namespace HexWorld {
namespace Weather {

double PhaseAt(const ClimateCycleDef& def, uint64_t day)
{
    if (def.periodDays == 0) { return 0.0; }
    const uint64_t period = def.periodDays;
    const uint64_t pos = ((def.hasPinned ? static_cast<uint64_t>(def.pinnedPhaseDays) : day) + def.phaseDays) % period;
    return static_cast<double>(pos) / static_cast<double>(period);
}

double WaveAtPhase(const ClimateCycleDef& def, double u)
{
    if (def.shape == CycleShape::Sine)
    {
        return std::cos(2.0 * 3.14159265358979323846 * u);
    }

    const unsigned int n = def.keyframes.Size();
    if (n == 0) { return 0.0; }
    if (u <= static_cast<double>(def.keyframes[0u].u)) { return static_cast<double>(def.keyframes[0u].value); }
    for (unsigned int i = 0; i + 1 < n; ++i)
    {
        const double u0 = static_cast<double>(def.keyframes[i].u);
        const double u1 = static_cast<double>(def.keyframes[i + 1].u);
        if (u <= u1)
        {
            const double v0 = static_cast<double>(def.keyframes[i].value);
            const double v1 = static_cast<double>(def.keyframes[i + 1].value);
            if (u == u1) { return v1; }
            return v0 + (v1 - v0) * ((u - u0) / (u1 - u0));
        }
    }
    return static_cast<double>(def.keyframes[n - 1].value);
}

double WaveAt(const ClimateCycleDef& def, uint64_t day)
{
    return WaveAtPhase(def, PhaseAt(def, day));
}

}  // namespace Weather
}  // namespace HexWorld
}  // namespace Draoi
