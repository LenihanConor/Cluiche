// Weather testbed Test 7 checks (Feature 2): four years, are they different and do they share the seasonal shape.
// Spec: docs/specs/applications/cow/systems/weathertestbed/weather-checks.md ("Test 7 thresholds").
// Both checks read weather.precipitation over years * weeksPerYear weeks (year y = weeks y*52+1 .. y*52+52).
#pragma once

#include <Shared/Weather/WeatherTestbed/WeatherTestbedTrace.h>

#include <vector>

namespace CoW {
namespace WeatherTestbed {

// Tunable thresholds (not GDD values), recorded in the baseline.
struct T7Thresholds
{
    double   minRelativeDifference = 0.005;  // years_differ: largest pairwise |a-b| / max(a,b) of annual global precipitation
    double   minSeasonCorrelation = 0.9;     // seasonal_shape: every year's Pearson r against the mean pattern
    uint32_t years = 4;
    uint32_t weeksPerYear = 52;              // minWeeks = years * weeksPerYear
};

class T7YearsDiffer final : public WeatherCheck
{
public:
    explicit T7YearsDiffer(const T7Thresholds& t = T7Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("weather_testbed.t7.years_differ"); }
    uint8_t Test() const override { return 7; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T7Thresholds mT;
};

class T7SeasonalShape final : public WeatherCheck
{
public:
    explicit T7SeasonalShape(const T7Thresholds& t = T7Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("weather_testbed.t7.seasonal_shape"); }
    uint8_t Test() const override { return 7; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T7Thresholds mT;
};

namespace ChecksT7 {

// The two Test 7 checks with default thresholds. Function-local statics, valid for the process lifetime.
const std::vector<const Draoi::HexWorld::SimRunner::ICheck*>& All();

}  // namespace ChecksT7
}  // namespace WeatherTestbed
}  // namespace CoW
