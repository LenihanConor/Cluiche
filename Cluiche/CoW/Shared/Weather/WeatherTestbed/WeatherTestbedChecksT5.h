// Weather testbed Test 5 checks (Feature 2): snow builds in winter and melts in the following Spring.
// Spec: docs/specs/applications/cow/systems/weathertestbed/weather-checks.md ("The nine tests as checks", amendment 4;
// aligned to GDD CHANGE-048: the MOUNTAIN waterToGround melt pulse, not lowland and not groundWater).
// Run of 65 weeks (52 + the following Spring), weeks 40 / 52 / 65 are used exactly.
#pragma once

#include <Shared/Weather/WeatherTestbed/WeatherTestbedTrace.h>

#include <vector>

namespace CoW {
namespace WeatherTestbed {

// Thresholds as data; defaults are the spec's.
struct T5Thresholds
{
    uint32_t winterStartWeek = 40;       // snow_builds_winter compares winterEndWeek against this week
    uint32_t winterEndWeek = 52;
    uint32_t springEndWeek = 65;         // snow_falls_spring compares this week against winterEndWeek
    uint32_t meltFirstWeek = 53;         // the melt peak window (first Spring after the winter), inclusive
    uint32_t meltLastWeek = 65;
    float    mountainElevation = 0.6f;   // land cells at or above this are mountain
};

#define CHECK_T5_CLASS(Name, IdText, KindValue)                                                                           \
    class Name final : public WeatherCheck                                                                                \
    {                                                                                                                     \
    public:                                                                                                               \
        explicit Name(const T5Thresholds& t = T5Thresholds()) : mT(t) {}                                                  \
        Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC(IdText); }                                 \
        uint8_t Test() const override { return 5; }                                                                       \
        Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::KindValue; } \
        Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;                                      \
    protected:                                                                                                            \
        Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary,                             \
            const IWeatherTrace* comparison, const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;       \
    private:                                                                                                              \
        T5Thresholds mT;                                                                                                  \
    };

CHECK_T5_CLASS(T5SnowBuildsWinter, "weather_testbed.t5.snow_builds_winter", Hard)
CHECK_T5_CLASS(T5SnowFallsSpring, "weather_testbed.t5.snow_falls_spring", Hard)
CHECK_T5_CLASS(T5FloodFollowsMelt, "weather_testbed.t5.flood_follows_melt", Hard)
// Default check: measured = the week number of the mountain waterToGround peak, threshold = meltLastWeek (the window is
// [meltFirstWeek, meltLastWeek]; a measured week inside it passes). "The first run records it" is the baseline store's job.
CHECK_T5_CLASS(T5GwPeakWeek, "weather_testbed.t5.gw_peak_week", Default)

#undef CHECK_T5_CLASS

namespace ChecksT5 {

// The four Test 5 checks with default thresholds. Function-local statics, valid for the process lifetime.
const std::vector<const Draoi::HexWorld::SimRunner::ICheck*>& All();

}  // namespace ChecksT5
}  // namespace WeatherTestbed
}  // namespace CoW
