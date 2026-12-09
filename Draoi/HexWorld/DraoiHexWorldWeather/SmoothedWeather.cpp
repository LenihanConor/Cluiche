#include <DraoiHexWorldWeather/SmoothedWeather.h>

namespace Draoi {
namespace HexWorld {
namespace Weather {

namespace {

constexpr float kPi    = 3.14159265358979323846f;
constexpr float kTwoPi = 2.0f * kPi;

// a + t * (b - a); t = 0 gives a and t = 1 gives b bit for bit.
inline float Lerp(float a, float b, float t)
{
    if (t <= 0.0f) { return a; }
    if (t >= 1.0f) { return b; }
    return a + t * (b - a);
}

inline float Clamp01(float t) { return t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t); }

// None at (near) zero intensity, else Snow below the snow threshold temperature, Rain otherwise.
inline PrecipitationType DeriveType(float intensity, float temperature, float snowThreshold)
{
    if (intensity <= kPrecipEpsilon) { return PrecipitationType::None; }
    return temperature < snowThreshold ? PrecipitationType::Snow : PrecipitationType::Rain;
}

}

float WeekFraction(uint64_t day, float dayFraction, uint64_t commitDay)
{
    const int64_t diff = static_cast<int64_t>(day) - static_cast<int64_t>(commitDay);
    const float t = (static_cast<float>(diff) + dayFraction) / kSmoothWeekDays;
    return Clamp01(t);
}

float BlendAngle(float prev, float curr, float t)
{
    if (t <= 0.0f) { return prev; }
    if (t >= 1.0f) { return curr; }
    float delta = curr - prev;
    if (delta > kPi)        { delta -= kTwoPi; }
    else if (delta <= -kPi) { delta += kTwoPi; }   // exactly -pi becomes +pi: the tie goes counter-clockwise
    float r = prev + t * delta;
    if (r >= kTwoPi)   { r -= kTwoPi; }
    else if (r < 0.0f) { r += kTwoPi; }
    if (r >= kTwoPi || r < 0.0f) { r = 0.0f; }   // a tiny negative can round up to 2pi
    return r;
}

PrecipitationType BlendPrecipType(PrecipitationType prevType, float prevIntensity,
                                  PrecipitationType currType, float currIntensity, float t)
{
    const bool prevOn = prevIntensity > kPrecipEpsilon;
    const bool currOn = currIntensity > kPrecipEpsilon;
    PrecipitationType result = PrecipitationType::None;
    if (prevOn && currOn)  { result = t < 0.5f ? prevType : currType; }
    else if (prevOn)       { result = prevType; }
    else if (currOn)       { result = currType; }
    // Never a value outside the three kinds.
    return (result == PrecipitationType::Rain || result == PrecipitationType::Snow) ? result : PrecipitationType::None;
}

void SmoothedWeather::BindFields(const WeatherFields& previous, const WeatherFields& current, float snowThreshold,
                                 uint64_t commitDay)
{
    mCommitDay = commitDay;
    mSnowThreshold = snowThreshold;
    if (previous.CellCount() != current.CellCount())
    {
        mPrevious = nullptr;
        mCurrent = nullptr;
        return;
    }
    mPrevious = &previous;
    mCurrent = &current;
}

float SmoothedWeather::WeekFraction(uint64_t day, float dayFraction) const
{
    return Weather::WeekFraction(day, dayFraction, mCommitDay);
}

SmoothedSample SmoothedWeather::Sample(uint32_t cell, float t) const
{
    t = Clamp01(t);
    const WeatherFields& p = *mPrevious;
    const WeatherFields& c = *mCurrent;

    SmoothedSample s;
    s.temperature            = Lerp(p.temperature[cell],   c.temperature[cell],   t);
    s.cloudCover             = Lerp(p.cloudCover[cell],    c.cloudCover[cell],    t);
    s.precipitationIntensity = Lerp(p.precipitation[cell], c.precipitation[cell], t);
    s.snowPack               = Lerp(p.snowPack[cell],      c.snowPack[cell],      t);
    s.waterToGround          = Lerp(p.waterToGround[cell], c.waterToGround[cell], t);
    s.windSpeed              = Lerp(p.windSpeed[cell],     c.windSpeed[cell],     t);

    // Calm rule: an end below kCalmSpeed has no direction, so the other end's is used for every t.
    // Both calm: the committed end's direction (spec leaves this open; plan open item 4).
    const bool prevCalm = p.windSpeed[cell] < kCalmSpeed;
    const bool currCalm = c.windSpeed[cell] < kCalmSpeed;
    if (currCalm && !prevCalm)  { s.windDirection = p.windDirection[cell]; }
    else if (currCalm || prevCalm) { s.windDirection = c.windDirection[cell]; }
    else                        { s.windDirection = BlendAngle(p.windDirection[cell], c.windDirection[cell], t); }

    const PrecipitationType pt = DeriveType(p.precipitation[cell], p.temperature[cell], mSnowThreshold);
    const PrecipitationType ct = DeriveType(c.precipitation[cell], c.temperature[cell], mSnowThreshold);
    s.precipitationType = BlendPrecipType(pt, p.precipitation[cell], ct, c.precipitation[cell], t);
    if (s.precipitationIntensity <= kPrecipEpsilon) { s.precipitationType = PrecipitationType::None; }
    return s;
}

void SmoothedWeather::SampleRange(uint32_t firstCell, uint32_t count, float t, SmoothedSample* out) const
{
    for (uint32_t i = 0; i < count; ++i)
    {
        out[i] = Sample(firstCell + i, t);
    }
}

}
}
}
