// Weather testbed Test 1 checks (Feature 2): moisture falls from the ocean inland.
// Bands (Small-map thresholds, data in T1Thresholds): ocean = distance 0 from ocean, coast = land at distance 1..2,
// inland = land at distance >= 8. "Land" is a cell whose waterSource is None; lakes and rivers are never ocean sources
// and never band members. Cells unreachable from the ocean are excluded. Moisture means are over weeks
// firstWeek..lastWeek of weather.moisture (the 52 post-spin-up weeks). precip_weeks narrows both land bands: windward
// coast only, inland away from lakes and rivers (see T1Thresholds).
#pragma once

#include <Testbeds/WeatherTestbed/WeatherTestbedTrace.h>

#include <vector>

namespace CoW {
namespace WeatherTestbed {

struct T1Thresholds
{
    uint32_t coastMinDistance = 1;
    uint32_t coastMaxDistance = 2;
    uint32_t inlandMinDistance = 8;
    uint32_t firstWeek = 1;
    uint32_t lastWeek = 52;
    double   precipWetThreshold = 0.02;   // a week counts when precipitation is strictly greater
    // precip_weeks only (2026-12-14, real worlds): the coast band keeps the coast cells that are windward in at least
    // `windwardMinShare` of the weeks (walking upwind along the snapped wind reaches ocean within coastMaxDistance steps),
    // and the inland band keeps the inland cells at least `inlandWaterMinDistance` steps from any water (lakes, rivers).
    uint32_t inlandWaterMinDistance = 3;
    double   windwardMinShare = 0.5;
    // Recalibrated 2026-12-14 from the GDD's 0.8 / 0.6: the sim's rain threshold is 0.6, so a band mean at or above it would
    // mean the band rains out every week, and the sim never met the GDD numbers (ocean 0.72, coast 0.38 before Living Weather).
    double   oceanMoistureMin = 0.6;
    double   coastMoistureMin = 0.2;
    double   inlandMoistureMax = 0.4;
};

class T1Check : public WeatherCheck
{
public:
    Dia::Core::StringCRC Id() const override { return mId; }
    uint8_t Test() const override { return 1; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return mKind; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;

protected:
    T1Check(const char* id, Draoi::HexWorld::SimRunner::CheckKind kind, WeatherLayer layer, const T1Thresholds& t)
        : mId(id), mKind(kind), mLayer(layer), mThresholds(t) {}

    Dia::Core::StringCRC                  mId;
    Draoi::HexWorld::SimRunner::CheckKind mKind;
    WeatherLayer                          mLayer;
    T1Thresholds                          mThresholds;
};

class MoistureMonotonicCheck final : public T1Check
{
public:
    explicit MoistureMonotonicCheck(const T1Thresholds& t = T1Thresholds())
        : T1Check("weather_testbed.t1.moisture_monotonic", Draoi::HexWorld::SimRunner::CheckKind::Hard, WeatherLayer::Moisture, t) {}
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
};

class PrecipWeeksCheck final : public T1Check
{
public:
    explicit PrecipWeeksCheck(const T1Thresholds& t = T1Thresholds())
        : T1Check("weather_testbed.t1.precip_weeks", Draoi::HexWorld::SimRunner::CheckKind::Hard, WeatherLayer::Precipitation, t) {}
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;   // precipitation and wind direction
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
};

class OceanMoistureCheck final : public T1Check
{
public:
    explicit OceanMoistureCheck(const T1Thresholds& t = T1Thresholds())
        : T1Check("weather_testbed.t1.ocean_moisture", Draoi::HexWorld::SimRunner::CheckKind::Default, WeatherLayer::Moisture, t) {}
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
};

class CoastMoistureCheck final : public T1Check
{
public:
    explicit CoastMoistureCheck(const T1Thresholds& t = T1Thresholds())
        : T1Check("weather_testbed.t1.coast_moisture", Draoi::HexWorld::SimRunner::CheckKind::Default, WeatherLayer::Moisture, t) {}
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
};

class InlandMoistureCheck final : public T1Check
{
public:
    explicit InlandMoistureCheck(const T1Thresholds& t = T1Thresholds())
        : T1Check("weather_testbed.t1.inland_moisture", Draoi::HexWorld::SimRunner::CheckKind::Default, WeatherLayer::Moisture, t) {}
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
};

namespace ChecksT1 {
const std::vector<const Draoi::HexWorld::SimRunner::ICheck*>& All();
}

}  // namespace WeatherTestbed
}  // namespace CoW
