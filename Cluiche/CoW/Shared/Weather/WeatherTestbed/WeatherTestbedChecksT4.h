// Weather testbed Test 4 checks (Feature 2): the seasonal cycle.
// Spec: docs/specs/applications/cow/systems/weathertestbed/weather-checks.md ("The nine tests as checks", amendment 4).
// Weeks are 1-based; the year is weeks 1..52 (a longer trace is read for weeks 1..52 only).
#pragma once

#include <Shared/Weather/WeatherTestbed/WeatherTestbedTrace.h>

#include <vector>

namespace CoW {
namespace WeatherTestbed {

// Thresholds as data; defaults are the spec table's.
struct T4Thresholds
{
    uint32_t smoothWindow = 3;           // moving-mean window (weeks, centred, truncated at the year's ends)
    uint32_t peakFirstWeek = 14;         // temp_extremes: the smoothed peak lies in [peakFirstWeek, peakLastWeek]
    uint32_t peakLastWeek = 26;
    uint32_t troughFirstWeek = 40;       // ... and the trough in [troughFirstWeek, troughLastWeek]
    uint32_t troughLastWeek = 52;
    uint32_t maxDirectionChanges = 2;    // temp_smooth
    double   directionEpsilon = 1e-4;    // temp_smooth: steps smaller than this are ignored (hysteresis)
    float    mountainElevation = 0.6f;   // melt_crossing: land cells at or above this are mountain
    uint32_t meltLastWeek = 13;          // melt_crossing: weeks 1..meltLastWeek (the first Spring after spin-up)
    double   winterSummerRatio = 1.5;    // winter_summer_ratio (Default)
    uint32_t yearWeeks = 52;             // Requirements().minWeeks for all but melt_crossing
};

// Number of direction changes in v[0..n). A step smaller than epsilon (absolute) is ignored: the direction stays that of the
// last significant step. Exposed so the hysteresis can be tested directly.
uint32_t CountDirectionChanges(const double* v, uint32_t n, double epsilon);

#define CHECK_T4_CLASS(Name, IdText, KindValue)                                                                           \
    class Name final : public WeatherCheck                                                                                \
    {                                                                                                                     \
    public:                                                                                                               \
        explicit Name(const T4Thresholds& t = T4Thresholds()) : mT(t) {}                                                  \
        Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC(IdText); }                                 \
        uint8_t Test() const override { return 4; }                                                                       \
        Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::KindValue; } \
        Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;                                      \
    protected:                                                                                                            \
        Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary,                             \
            const IWeatherTrace* comparison, const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;       \
    private:                                                                                                              \
        T4Thresholds mT;                                                                                                  \
    };

CHECK_T4_CLASS(T4TempExtremes, "weather_testbed.t4.temp_extremes", Hard)
CHECK_T4_CLASS(T4TempSmooth, "weather_testbed.t4.temp_smooth", Hard)
CHECK_T4_CLASS(T4WinterWetter, "weather_testbed.t4.winter_wetter", Hard)
CHECK_T4_CLASS(T4MeltCrossing, "weather_testbed.t4.melt_crossing", Hard)
CHECK_T4_CLASS(T4WinterSummerRatio, "weather_testbed.t4.winter_summer_ratio", Default)

#undef CHECK_T4_CLASS

namespace ChecksT4 {

// The five Test 4 checks with default thresholds. Function-local statics, valid for the process lifetime.
const std::vector<const Draoi::HexWorld::SimRunner::ICheck*>& All();

}  // namespace ChecksT4
}  // namespace WeatherTestbed
}  // namespace CoW
