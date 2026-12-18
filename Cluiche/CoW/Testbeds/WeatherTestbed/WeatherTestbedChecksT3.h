// Weather testbed Test 3 checks (Feature 2): the storm after release.
// Spec: docs/specs/applications/cow/systems/weathertestbed/weather-checks.md ("The nine tests as checks", "Test 3 timing").
// Every check measures only weeks AFTER release (WeatherSetupInfo::stormReleaseWeek), from the cluster containing or
// nearest the spawn cell (WeatherSetupInfo::stormSpawnCell). Weeks are 1-based.
#pragma once

#include <Testbeds/WeatherTestbed/WeatherTestbedTrace.h>

#include <vector>

namespace CoW {
namespace WeatherTestbed {

// Thresholds as data; defaults are the spec table's.
struct T3Thresholds
{
    uint32_t moveWeeks = 6;              // centre_moves: weeks after release compared
    uint32_t convergeMinNeighbours = 4;  // wind_converges: neighbours (of 6) that must point at the centre
    float    convergeHalfAngleDeg = 60.0f;
    uint32_t stationaryWeeks = 10;       // not_stationary: consecutive weeks after release
    uint32_t stationaryRadius = 1;       // ... within this many cells of the release centre counts as stationary
    uint32_t travelWeeks = 5;            // travel_5_cells: at most this many weeks after release (the storm's own life if shorter)
    uint32_t travelCells = 5;            // ... needing this hex distance over travelWeeks, scaled down pro rata for a shorter life (Default)
    uint32_t minWeeks = 23;              // Requirements().minWeeks: run R4, 3 hold + 20 (release week is per run data)
};

class T3CentreMoves final : public WeatherCheck
{
public:
    explicit T3CentreMoves(const T3Thresholds& t = T3Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("weather_testbed.t3.centre_moves"); }
    uint8_t Test() const override { return 3; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T3Thresholds mT;
};

class T3WindConverges final : public WeatherCheck
{
public:
    explicit T3WindConverges(const T3Thresholds& t = T3Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("weather_testbed.t3.wind_converges"); }
    uint8_t Test() const override { return 3; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T3Thresholds mT;
};

class T3NotStationary final : public WeatherCheck
{
public:
    explicit T3NotStationary(const T3Thresholds& t = T3Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("weather_testbed.t3.not_stationary"); }
    uint8_t Test() const override { return 3; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T3Thresholds mT;
};

class T3EndsOrIntensifies final : public WeatherCheck
{
public:
    explicit T3EndsOrIntensifies(const T3Thresholds& t = T3Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("weather_testbed.t3.ends_or_intensifies"); }
    uint8_t Test() const override { return 3; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T3Thresholds mT;
};

class T3Travel5Cells final : public WeatherCheck
{
public:
    explicit T3Travel5Cells(const T3Thresholds& t = T3Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("weather_testbed.t3.travel_5_cells"); }
    uint8_t Test() const override { return 3; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Default; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T3Thresholds mT;
};

namespace ChecksT3 {

// The five Test 3 checks with default thresholds. Function-local statics, valid for the process lifetime.
const std::vector<const Draoi::HexWorld::SimRunner::ICheck*>& All();

}  // namespace ChecksT3
}  // namespace WeatherTestbed
}  // namespace CoW
