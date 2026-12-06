// Weather testbed weather checks (Feature 2): the requirement guard and the check list.
#pragma once

#include <Shared/Weather/WeatherTestbed/CheckTypes.h>

#include <vector>

namespace CoW {
namespace WeatherTestbed {

// Returns Pending (with the reason in detail) when the primary trace has fewer than Requirements().minWeeks weeks,
// lacks a required layer in any week firstWeek..minWeeks, or the check needs a comparison and none is supplied.
// Otherwise returns check.Evaluate(inputs). Never passes or fails on missing data.
CheckResult EvaluateWithGuards(const ICheck& check, const CheckInputs& inputs);

namespace WeatherTestbedWeatherChecks {

// Every registered check. Function-local statics, non-owning pointers valid for the process lifetime.
const std::vector<const ICheck*>& AllChecks();

}  // namespace WeatherTestbedWeatherChecks

}  // namespace WeatherTestbed
}  // namespace CoW
