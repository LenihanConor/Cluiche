// Weather testbed trace (Feature 2): the WeatherCheck downcast guard.
#include <Shared/Weather/WeatherTestbed/WeatherTestbedTrace.h>

#include <limits>

namespace CoW {
namespace WeatherTestbed {

Draoi::HexWorld::SimRunner::CheckResult WeatherCheck::Evaluate(const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const
{
    using namespace Draoi::HexWorld::SimRunner;
    const bool primaryOk = inputs.primary.SimKind() == WeatherSimKind();
    const bool comparisonOk = inputs.comparison == nullptr || inputs.comparison->SimKind() == WeatherSimKind();
    if (!primaryOk || !comparisonOk)
    {
        CheckResult r;
        r.id = Id();
        r.test = Test();
        r.kind = Kind();
        r.state = CheckState::InvalidWorld;
        r.measured = std::numeric_limits<double>::quiet_NaN();
        r.detail.SetText(primaryOk ? "comparison trace is not a weather trace" : "primary trace is not a weather trace");
        return r;
    }
    return EvaluateWeather(static_cast<const IWeatherTrace&>(inputs.primary),
                           static_cast<const IWeatherTrace*>(inputs.comparison), inputs);
}

}  // namespace WeatherTestbed
}  // namespace CoW
