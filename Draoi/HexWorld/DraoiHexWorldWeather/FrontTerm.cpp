#include <DraoiHexWorldWeather/FrontTerm.h>

#include <DraoiHexWorldWeather/WeatherHash.h>

#include <math.h>

namespace Draoi {
namespace HexWorld {
namespace Weather {

namespace
{
    constexpr double kTwoPi = 6.283185307179586;
    constexpr uint64_t kFrontSalt = 0xF2017ull;
    constexpr double kColumnSpacing = 0.8660254037844386;   // flat-top hexes: column pitch against a row pitch of 1
}

FrontWaves MakeFrontWaves(const WeatherParameters& p, uint64_t worldSeed)
{
    FrontWaves w;
    if (!p.frontsEnabled || p.frontsCount <= 0 || !(p.frontsAmplitude > 0.0f) || !(p.frontsWavelengthCells > 0.0f)
        || !(p.frontsPeriodDays > 0.0f))
        return w;
    w.count = static_cast<uint32_t>(p.frontsCount) < kMaxFronts ? static_cast<uint32_t>(p.frontsCount) : kMaxFronts;
    w.amplitude = p.frontsAmplitude;
    for (uint32_t k = 0; k < w.count; ++k)
    {
        const float scale = 1.0f + 0.35f * static_cast<float>(k);
        w.wavelength[k] = p.frontsWavelengthCells * scale;
        w.period[k] = p.frontsPeriodDays * scale;
        w.phase[k] = static_cast<float>(kTwoPi * WeatherHashUnit(worldSeed, k, kFrontSalt));
    }
    return w;
}

float FrontValue(const FrontWaves& w, uint32_t col, uint32_t row, float windAngle, uint64_t stepDay)
{
    if (w.count == 0) return 0.0f;
    // On-screen counter-clockwise angle in y-down space: direction (cos a, -sin a).
    const double px = static_cast<double>(col) * kColumnSpacing;
    const double py = static_cast<double>(row) + ((col & 1u) ? 0.5 : 0.0);
    const double along = px * cos(static_cast<double>(windAngle)) - py * sin(static_cast<double>(windAngle));
    double sum = 0.0;
    for (uint32_t k = 0; k < w.count; ++k)
    {
        const double arg = kTwoPi * (along / static_cast<double>(w.wavelength[k])
                                     - static_cast<double>(stepDay) / static_cast<double>(w.period[k]))
                         + static_cast<double>(w.phase[k]);
        sum += sin(arg);
    }
    return static_cast<float>(static_cast<double>(w.amplitude) * sum / static_cast<double>(w.count));
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
