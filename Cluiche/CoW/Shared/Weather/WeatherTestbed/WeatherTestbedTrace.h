// Weather testbed trace (Feature 2): the weather flavour of the SimRunner trace, the terrain view, and the guard
// the weather checks use to downcast safely.
#pragma once

#include <Shared/Weather/WeatherTestbed/WeatherLayerIds.h>

#include <DiaCore/CRC/StringCRC.h>
#include <DraoiHexWorldSimRunner/CheckTypes.h>
#include <DraoiHexWorldWeather/WeatherParameters.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <cstdint>

namespace CoW {
namespace WeatherTestbed {

// Storm setup of a run. Used by Test 3 only and 0 elsewhere.
struct WeatherSetupInfo
{
    uint32_t stormReleaseWeek = 0;
    uint32_t stormSpawnCell = 0;
    uint32_t holdWeeks = 0;
};

inline Dia::Core::StringCRC WeatherSimKind() { return Dia::Core::StringCRC("sim.weather"); }

// Weather traces (RecordedTrace, HistoryTrace) implement this; SimKind() must return WeatherSimKind().
class IWeatherTrace : public Draoi::HexWorld::SimRunner::IWorldSimTrace
{
public:
    Dia::Core::StringCRC SimKind() const override { return WeatherSimKind(); }
    virtual const Draoi::HexWorld::Weather::WeatherTerrain&    Terrain() const = 0;
    virtual const Draoi::HexWorld::Weather::WeatherParameters& Parameters() const = 0;
    virtual const WeatherSetupInfo&                            Setup() const = 0;
};

class WeatherTerrainView final : public Draoi::HexWorld::SimRunner::IWorldView
{
public:
    explicit WeatherTerrainView(const Draoi::HexWorld::Weather::WeatherTerrain& terrain) : mTerrain(terrain) {}
    uint32_t CellCount() const override { return mTerrain.width * mTerrain.height; }
private:
    const Draoi::HexWorld::Weather::WeatherTerrain& mTerrain;
};

// Base for weather checks. Evaluate() verifies the primary (and comparison, if present) is a weather trace, then calls
// EvaluateWeather(). A non-weather trace returns InvalidWorld with a clear detail. No RTTI: SimKind() gates a static_cast.
class WeatherCheck : public Draoi::HexWorld::SimRunner::ICheck
{
public:
    Draoi::HexWorld::SimRunner::CheckResult Evaluate(const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const final;

protected:
    virtual Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(
        const IWeatherTrace& primary, const IWeatherTrace* comparison,
        const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const = 0;
};

}  // namespace WeatherTestbed
}  // namespace CoW
