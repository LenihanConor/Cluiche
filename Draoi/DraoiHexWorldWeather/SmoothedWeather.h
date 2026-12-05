#pragma once
// A4 Smoothing (Feature 9): the blend of the previous and committed weekly states, computed on demand per read.
// Pure logic: no module, no allocation, no lock, no logging. Const views of two WeatherFields, owns no field data.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-smoothing.md (Public API, Field rules)

#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <cstdint>

namespace Draoi {
namespace HexWorld {
namespace Weather {

enum class PrecipitationType : uint8_t { None, Rain, Snow };

constexpr float kCalmSpeed          = 0.02f;   // provisional; a wind speed below this has no meaningful direction
constexpr float kPrecipEpsilon      = 1e-4f;   // provisional; an intensity at or below this counts as none
constexpr float kSnowCoverThreshold = 0.1f;    // SnowCover is the smoothed snow pack above this
constexpr float kSmoothWeekDays     = 7.0f;    // days per blend week (the application calendar week)

struct SmoothedSample
{
    float temperature = 0.0f, cloudCover = 0.0f, precipitationIntensity = 0.0f;
    float windDirection = 0.0f, windSpeed = 0.0f, snowPack = 0.0f, waterToGround = 0.0f;
    PrecipitationType precipitationType = PrecipitationType::None;
    bool SnowCover() const { return snowPack > kSnowCoverThreshold; }
};

// Pure helpers, shared by the CPU path, the tests and the V-1 shader reference.
// clamp(((day - commitDay) + dayFraction) / 7, 0, 1); the day difference is signed, so a day before the commit gives 0.
float WeekFraction(uint64_t day, float dayFraction, uint64_t commitDay);
// Shortest arc on the circle. Angles in [0, 2pi); an exact reversal goes counter-clockwise; t = 0 gives prev and
// t = 1 gives curr exactly; the result is in [0, 2pi).
float BlendAngle(float prev, float curr, float t);
// The spec rules 1 to 3. Rule 4 (smoothed intensity at or below epsilon gives None) is applied by the caller after
// the lerp, because the helper does not see the lerped value.
PrecipitationType BlendPrecipType(PrecipitationType prevType, float prevIntensity,
                                  PrecipitationType currType, float currIntensity, float t);

class SmoothedWeather
{
public:
    // Const views; previous and current must stay alive and unchanged while bound. previous == current is valid.
    // Both must hold the same cell count, otherwise the object stays unbound. snowThreshold is the temperature below
    // which precipitation is snow (the sim snowThreshold).
    void BindFields(const WeatherFields& previous, const WeatherFields& current, float snowThreshold, uint64_t commitDay);
    bool IsBound() const { return mPrevious != nullptr; }
    uint64_t GetCommitDay() const { return mCommitDay; }

    float WeekFraction(uint64_t day, float dayFraction) const;
    // Leaf, const. cell must be below the bound cell count; t is clamped to [0, 1]. Valid only while IsBound().
    SmoothedSample Sample(uint32_t cell, float t) const;
    // Bulk read: out holds count entries owned by the caller; only [0, count) is written. Equals a loop of Sample.
    void SampleRange(uint32_t firstCell, uint32_t count, float t, SmoothedSample* out) const;

private:
    const WeatherFields* mPrevious = nullptr;
    const WeatherFields* mCurrent = nullptr;
    uint64_t mCommitDay = 0;
    float mSnowThreshold = 0.0f;
};

}
}
}
