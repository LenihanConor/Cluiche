// Weather testbed Test 8 checks (Feature 2): boundary inflow toggle. Primary = run with boundary.edge_inflow ON,
// comparison = run with it OFF. Upwind-edge cells are computed from the ON run and used for both.
#pragma once

#include <Shared/Weather/WeatherTestbed/WeatherTestbedTrace.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedReopen.h>

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorldSimRunner/CheckTypes.h>

#include <cstdint>
#include <vector>

namespace CoW {
namespace WeatherTestbed {
namespace ChecksT8 {

constexpr const char* kReopen = Reopen::kBoundary;

// Thresholds are data (spec table defaults).
struct T8Thresholds
{
    uint32_t edgeBand = 2;               // upwind-edge cells lie within this many steps of the map edge
    uint32_t interiorMinDistance = 8;    // interior cells are at least this far from the map edge
    double   toggleMinDifference = 0.01; // t8.toggle_effective: |on - off| >= this
    double   interiorTolerance = 0.05;   // t8.interior_tolerance: mean abs difference <= this
    uint32_t firstWeek = 27;             // moisture is averaged over [firstWeek, lastWeek]
    uint32_t lastWeek = 52;
};

// Cells within `edgeBand` of the map edge whose wind-snapped upwind neighbour is off-map in the final week of `onRun`
// (final week = its last week). Ascending. Returns false (and empty) when the terrain is inconsistent or the final week
// has no weather.wind_direction layer.
bool FindUpwindEdgeCells(const IWeatherTrace& onRun, uint32_t edgeBand, Dia::Core::Containers::DynamicArray<uint32_t>& out);

class ToggleEffective final : public WeatherCheck
{
public:
    explicit ToggleEffective(const T8Thresholds& t = T8Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override;
    uint8_t Test() const override { return 8; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
                                                            const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T8Thresholds mT;
};

class EdgeOnGtOff final : public WeatherCheck
{
public:
    explicit EdgeOnGtOff(const T8Thresholds& t = T8Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override;
    uint8_t Test() const override { return 8; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
                                                            const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T8Thresholds mT;
};

class InteriorTolerance final : public WeatherCheck
{
public:
    explicit InteriorTolerance(const T8Thresholds& t = T8Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override;
    uint8_t Test() const override { return 8; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Default; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
                                                            const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T8Thresholds mT;
};

// The three Test 8 checks with default thresholds; valid for the process lifetime.
const std::vector<const Draoi::HexWorld::SimRunner::ICheck*>& All();

}  // namespace ChecksT8
}  // namespace WeatherTestbed
}  // namespace CoW
