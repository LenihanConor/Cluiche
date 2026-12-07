// Weather testbed Test 6 checks (Feature 2): droughts and the inland gradient.
// Spec: docs/specs/applications/cow/systems/weathertestbed/weather-checks.md ("The nine tests as checks").
// All three read weather.precipitation. "Dry" is the one shared definition: precipitation strictly below kDryThreshold.
#pragma once

#include <Shared/Weather/WeatherTestbed/WeatherTestbedTrace.h>

#include <vector>

namespace CoW {
namespace WeatherTestbed {

// Thresholds as data; defaults are the spec table's.
struct T6Thresholds
{
    uint32_t droughtWeeks = 2;       // droughts_found: DroughtDetector window
    uint32_t bandRadius = 2;         // inland_drier: coastal band = water distance <= this; inland band = within this of the maximum
    uint32_t dryWeeksMin = 4;        // dry_spell_4w: consecutive dry weeks needed (Default)
    uint32_t spellStartFirst = 14;   // ... the spell must START in weeks [first, last]
    uint32_t spellStartLast = 39;
    uint32_t minWeeks = 52;
};

class T6DroughtsFound final : public WeatherCheck
{
public:
    explicit T6DroughtsFound(const T6Thresholds& t = T6Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("weather_testbed.t6.droughts_found"); }
    uint8_t Test() const override { return 6; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T6Thresholds mT;
};

class T6InlandDrier final : public WeatherCheck
{
public:
    explicit T6InlandDrier(const T6Thresholds& t = T6Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("weather_testbed.t6.inland_drier"); }
    uint8_t Test() const override { return 6; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T6Thresholds mT;
};

class T6DrySpell4w final : public WeatherCheck
{
public:
    explicit T6DrySpell4w(const T6Thresholds& t = T6Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("weather_testbed.t6.dry_spell_4w"); }
    uint8_t Test() const override { return 6; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Default; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T6Thresholds mT;
};

namespace ChecksT6 {

// The three Test 6 checks with default thresholds. Function-local statics, valid for the process lifetime.
const std::vector<const Draoi::HexWorld::SimRunner::ICheck*>& All();

}  // namespace ChecksT6
}  // namespace WeatherTestbed
}  // namespace CoW
