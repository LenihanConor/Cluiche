// A4 Living Weather: the smooth seasonal baseline curve. One pure helper that says which two seasons a week lies between
// and how far along it is; Capture and every host that supplies a per-cell baseline use it, so the math lives once.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/living-weather.md (section 1)
#pragma once

#include <DraoiHexWorldWeather/WeatherParameters.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <cstdint>

namespace Draoi {
namespace HexWorld {
namespace Weather {

// The baseline at a step is `a + (b - a) * t`. t == 0 means exactly season `a` (no arithmetic on `b`).
struct SeasonBlend
{
    Season a = Season::Spring;
    Season b = Season::Spring;
    float  t = 0.0f;
};

namespace SeasonBlendDetail
{
    constexpr int32_t kWeeksPerSeason = 13;
    constexpr int32_t kCentreWeek = 6;   // a week's mid-day is weekOfYear * 7 + 3.5; week 6 is day 45.5, the centre of spring

    inline int32_t FloorDiv(int32_t a, int32_t b)
    {
        int32_t q = a / b;
        return ((a % b != 0) && ((a < 0) != (b < 0))) ? q - 1 : q;
    }
}

// `step`: the season itself, never blended. `smooth`: the season centres sit on weeks 6, 19, 32 and 45 (day-of-year 45.5 +
// 91k on the 364-day year); between two centres the weight is smoothstep(distance / 13 weeks), and winter wraps to spring.
inline SeasonBlend SeasonBlendFor(const WeatherParameters& params, Season season, uint32_t weekOfYear)
{
    SeasonBlend out;
    if (params.seasonCurve != SeasonCurve::Smooth)
    {
        out.a = season;
        out.b = season;
        return out;
    }
    const int32_t rel = static_cast<int32_t>(weekOfYear % 52u) - SeasonBlendDetail::kCentreWeek;
    const int32_t k = SeasonBlendDetail::FloorDiv(rel, SeasonBlendDetail::kWeeksPerSeason);
    const int32_t r = rel - k * SeasonBlendDetail::kWeeksPerSeason;   // 0..12 weeks past the centre of season k
    out.a = static_cast<Season>(static_cast<uint32_t>((k % 4) + 4) % 4u);
    out.b = static_cast<Season>((static_cast<uint32_t>(out.a) + 1u) % 4u);
    const float u = static_cast<float>(r) / static_cast<float>(SeasonBlendDetail::kWeeksPerSeason);
    out.t = u * u * (3.0f - 2.0f * u);
    return out;
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
