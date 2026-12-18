// A5 hydrology debug (Feature 5, task 27): the two metrics this feature owns, written once per applied step on SimPU (SD-PERF-7).
//   cow.hydro.balance_error (gauge)  |WaterTotals.error| of the committed week
//   cow.hydro.events_dropped (counter) history events beyond the per-type weekly cap
// cow.hydro.step_ms and cow.hydro.discarded_steps belong to the stage base; largest_tree_nodes is not a metric (it stays in the
// `state` reply and the card). None of those three is registered here.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-debug.md ("Instrumentation", AC 29, D8b).
#pragma once

#include <cstdint>

namespace Dia { namespace Observation { namespace Metric { class Gauge; class Counter; } } }

namespace CoW {
namespace Hydrology {

class HydrologyMetrics
{
public:
    // Registers both metrics with MetricInfo (re-registering returns the existing metrics).
    HydrologyMetrics();

    // Once per applied commit: the committed week's balance error (the gauge holds its absolute value).
    void RecordBalance(double error);

    // Once per applied commit: the history events' running dropped total; the counter advances by the delta since the last call.
    void RecordEventsDropped(uint64_t droppedTotal);

private:
    Dia::Observation::Metric::Gauge* mBalanceError = nullptr;
    Dia::Observation::Metric::Counter* mEventsDropped = nullptr;
    uint64_t mDroppedPublished = 0;
};

}  // namespace Hydrology
}  // namespace CoW
