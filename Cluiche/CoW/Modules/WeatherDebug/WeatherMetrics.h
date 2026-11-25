// A4 weather debug (Feature 5, task 20): the weather metrics written once per applied step on SimPU (SD-PERF-7).
// cow.weather.raining_cells (gauge), cow.weather.mean_moisture (gauge), cow.weather.storm_tracks_dropped (counter).
// cow.weather.step_ms and cow.weather.discarded_steps belong to the stage base and are not registered here.
// Spec: docs/specs/applications/cow/systems/a4-weather/weather-debug.md ("Instrumentation", AC 25, 29).
#pragma once

#include <cstdint>

namespace Dia { namespace Observation { namespace Metric { class Gauge; class Counter; } } }
namespace Draoi { namespace HexWorld { namespace Weather { struct WeatherGridTotals; } } }

namespace CoW {
namespace WeatherDebug {

class WeatherMetrics
{
public:
    // Registers the three metrics with MetricInfo (re-registering returns the existing metrics).
    WeatherMetrics();

    // Once per applied commit: the committed totals and the tracks the event cap dropped this week.
    void Record(const Draoi::HexWorld::Weather::WeatherGridTotals& totals, uint32_t tracksDropped);

private:
    Dia::Observation::Metric::Gauge* mRaining = nullptr;
    Dia::Observation::Metric::Gauge* mMoisture = nullptr;
    Dia::Observation::Metric::Counter* mDropped = nullptr;
};

}  // namespace WeatherDebug
}  // namespace CoW
