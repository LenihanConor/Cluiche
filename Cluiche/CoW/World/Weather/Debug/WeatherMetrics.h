// A4 weather debug (Feature 5, task 20): the weather metrics written once per applied step on SimPU (SD-PERF-7).
// cow.weather.raining_cells (gauge), cow.weather.mean_moisture (gauge), cow.weather.storm_tracks_dropped (counter).
// cow.weather.preview_active (gauge, smoothing) is the influence previews being drawn.
// cow.weather.influences_active (gauge) and cow.weather.influences_rejected (counter) and cow.weather.influence_pass_ms (gauge) come from weather-influence.
// cow.weather.step_ms and cow.weather.discarded_steps belong to the stage base and are not registered here.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md ("Instrumentation", AC 25, 29).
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

    // Once per applied commit (weather-influence AC 52): the live book size and the stage's running rejected count; the
    // counter is advanced by the delta since the last call.
    // `passMs` is the wall time of pass 0 for the applied step (0 when it was skipped).
    // Once per applied commit (smoothing row 16): influence previews currently tracked by the module's InfluencePreview.
    void RecordPreview(uint32_t active);

    void RecordInfluences(uint32_t active, uint32_t rejectedTotal, double passMs = 0.0);

private:
    Dia::Observation::Metric::Gauge* mRaining = nullptr;
    Dia::Observation::Metric::Gauge* mMoisture = nullptr;
    Dia::Observation::Metric::Counter* mDropped = nullptr;
    Dia::Observation::Metric::Gauge* mInfluencesActive = nullptr;
    Dia::Observation::Metric::Counter* mInfluencesRejected = nullptr;
    Dia::Observation::Metric::Gauge* mInfluencePassMs = nullptr;
    Dia::Observation::Metric::Gauge* mPreviewActive = nullptr;
    uint32_t mRejectedPublished = 0;
};

}  // namespace WeatherDebug
}  // namespace CoW
