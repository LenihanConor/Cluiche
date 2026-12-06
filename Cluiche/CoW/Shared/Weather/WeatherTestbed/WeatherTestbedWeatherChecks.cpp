// Weather testbed weather checks (Feature 2).
#include <Shared/Weather/WeatherTestbed/WeatherTestbedWeatherChecks.h>

#include <cstdio>
#include <limits>

namespace CoW {
namespace WeatherTestbed {

namespace {
const char* LayerName(uint32_t layer)
{
    static const char* const kNames[kWeatherLayerCount] = {
        "Moisture", "Temperature", "Pressure", "WindDirection", "WindSpeed", "Precipitation", "CloudCover",
        "WaterToGround", "SnowPack", "PressureAnomaly"};
    return layer < kWeatherLayerCount ? kNames[layer] : "?";
}

CheckResult MakePending(const ICheck& check, const char* reason)
{
    CheckResult r;
    r.id = check.Id();
    r.test = check.Test();
    r.kind = check.Kind();
    r.state = CheckState::Pending;
    r.measured = std::numeric_limits<double>::quiet_NaN();
    r.detail.SetText(reason);
    return r;
}
}  // namespace

CheckResult EvaluateWithGuards(const ICheck& check, const CheckInputs& inputs)
{
    const CheckRequirements req = check.Requirements();
    char buf[200];

    if (inputs.primary.WeekCount() < req.minWeeks)
    {
        std::snprintf(buf, sizeof buf, "needs weeks %u..%u, have %u", req.firstWeek, req.minWeeks, inputs.primary.WeekCount());
        return MakePending(check, buf);
    }
    for (uint32_t l = 0; l < kWeatherLayerCount; ++l)
    {
        if ((req.layers & (1u << l)) == 0) continue;
        for (uint32_t w = req.firstWeek; w <= req.minWeeks; ++w)
        {
            if (!inputs.primary.Has(static_cast<WeatherLayer>(l), w))
            {
                std::snprintf(buf, sizeof buf, "needs layer %s in week %u", LayerName(l), w);
                return MakePending(check, buf);
            }
        }
    }
    if (req.needsComparison && inputs.comparison == nullptr)
        return MakePending(check, "needs a comparison run");

    return check.Evaluate(inputs);
}

namespace WeatherTestbedWeatherChecks {

const std::vector<const ICheck*>& AllChecks()
{
    static const std::vector<const ICheck*> sChecks;   // checks arrive in plan tasks 7-15
    return sChecks;
}

}  // namespace WeatherTestbedWeatherChecks

}  // namespace WeatherTestbed
}  // namespace CoW
