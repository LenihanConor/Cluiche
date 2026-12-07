// Weather testbed Test 9 check (Feature 2): determinism. Primary = run A, comparison = run B (different range count /
// executor). The committed fields must be byte-identical at the sampled weeks.
#pragma once

#include <Shared/Weather/WeatherTestbed/WeatherTestbedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedReopen.h>

#include <DraoiHexWorldSimRunner/CheckTypes.h>

#include <cstdint>
#include <vector>

namespace CoW {
namespace WeatherTestbed {
namespace ChecksT9 {

constexpr const char* kReopen = Reopen::kIterationOrder;

struct T9Thresholds
{
    uint32_t weeks[4] = {13, 26, 39, 52};   // compared weeks, ascending
};

class Determinism final : public WeatherCheck
{
public:
    explicit Determinism(const T9Thresholds& t = T9Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override;
    uint8_t Test() const override { return 9; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
                                                            const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T9Thresholds mT;
};

const std::vector<const Draoi::HexWorld::SimRunner::ICheck*>& All();

}  // namespace ChecksT9
}  // namespace WeatherTestbed
}  // namespace CoW
