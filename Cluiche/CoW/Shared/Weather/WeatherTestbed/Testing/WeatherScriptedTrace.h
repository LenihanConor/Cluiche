// Test utility (Feature 2): a scripted weather trace. Composes Draoi's ScriptedTrace keyed with the ten weather layers and
// adds an editable hand-built WeatherTerrain, WeatherParameters and WeatherSetupInfo. STL is fine here (Testing helper).
#pragma once

#include <Shared/Weather/WeatherTestbed/WeatherTestbedTrace.h>

#include <DraoiHexWorldSimRunner/Testing/ScriptedTrace.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>

namespace CoW {
namespace WeatherTestbed {
namespace Testing {

// Flat land terrain: elevation 0.5, latitude 0.5, no water, no biome.
inline Draoi::HexWorld::Weather::WeatherTerrain MakeFlatTerrain(uint32_t width, uint32_t height)
{
    Draoi::HexWorld::Weather::WeatherTerrain t;
    t.width = width;
    t.height = height;
    const uint32_t n = width * height;
    t.elevation.Reserve(n);
    t.latitude.Reserve(n);
    t.waterSource.Reserve(n);
    t.biome.Reserve(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        t.elevation.Add(0.5f);
        t.latitude.Add(0.5f);
        t.waterSource.Add(Draoi::HexWorld::WaterSource::None);
        t.biome.Add(Draoi::HexWorld::BiomeIndex());
    }
    return t;
}

inline void SetWaterSource(Draoi::HexWorld::Weather::WeatherTerrain& t, uint32_t x, uint32_t y, Draoi::HexWorld::WaterSource s)
{
    t.waterSource[y * t.width + x] = s;
}
inline void SetOcean(Draoi::HexWorld::Weather::WeatherTerrain& t, uint32_t x, uint32_t y) { SetWaterSource(t, x, y, Draoi::HexWorld::WaterSource::Ocean); }
inline void SetLake(Draoi::HexWorld::Weather::WeatherTerrain& t, uint32_t x, uint32_t y) { SetWaterSource(t, x, y, Draoi::HexWorld::WaterSource::Lake); }
inline void SetRiver(Draoi::HexWorld::Weather::WeatherTerrain& t, uint32_t x, uint32_t y) { SetWaterSource(t, x, y, Draoi::HexWorld::WaterSource::River); }
inline void SetLand(Draoi::HexWorld::Weather::WeatherTerrain& t, uint32_t x, uint32_t y) { SetWaterSource(t, x, y, Draoi::HexWorld::WaterSource::None); }
inline void SetElevation(Draoi::HexWorld::Weather::WeatherTerrain& t, uint32_t x, uint32_t y, float e) { t.elevation[y * t.width + x] = e; }

class WeatherScriptedTrace final : public IWeatherTrace
{
public:
    using Script_ = Draoi::HexWorld::SimRunner::Testing::ScriptedTrace;

    WeatherScriptedTrace(Draoi::HexWorld::Weather::WeatherTerrain terrain, uint32_t weeks)
        : mTerrain(std::move(terrain)),
          mScript(mTerrain.width * mTerrain.height, weeks,
                  {kWeatherLayerNames[0], kWeatherLayerNames[1], kWeatherLayerNames[2], kWeatherLayerNames[3],
                   kWeatherLayerNames[4], kWeatherLayerNames[5], kWeatherLayerNames[6], kWeatherLayerNames[7],
                   kWeatherLayerNames[8], kWeatherLayerNames[9]}),
          mParameters(Draoi::HexWorld::Weather::Testing::MakeTestParams())
    {
    }

    // The inner scripted trace: Set/SetRange/Ramp/DefineCells/RemoveLayer/RemoveWeek/Truncate/Perturb/SetRegion.
    Script_& Script() { return mScript; }
    Draoi::HexWorld::Weather::WeatherTerrain&    MutableTerrain() { return mTerrain; }
    Draoi::HexWorld::Weather::WeatherParameters& MutableParameters() { return mParameters; }
    WeatherSetupInfo&                            MutableSetup() { return mSetup; }

    // IWeatherTrace
    const Draoi::HexWorld::Weather::WeatherTerrain&    Terrain() const override { return mTerrain; }
    const Draoi::HexWorld::Weather::WeatherParameters& Parameters() const override { return mParameters; }
    const WeatherSetupInfo&                            Setup() const override { return mSetup; }

    // IWorldSimTrace (forwarded)
    uint32_t WeekCount() const override { return mScript.WeekCount(); }
    bool Has(Draoi::HexWorld::SimRunner::LayerId l, uint32_t w) const override { return mScript.Has(l, w); }
    float Cell(Draoi::HexWorld::SimRunner::LayerId l, uint32_t w, uint32_t c) const override { return mScript.Cell(l, w, c); }
    const char* LayerName(Draoi::HexWorld::SimRunner::LayerId l) const override { return mScript.LayerName(l); }
    const Draoi::HexWorld::SimRunner::IWorldView&  World() const override { return mScript.World(); }
    const Draoi::HexWorld::SimRunner::IRegionMap&  Regions() const override { return mScript.Regions(); }

private:
    Draoi::HexWorld::Weather::WeatherTerrain mTerrain;
    Script_                                  mScript;
    Draoi::HexWorld::Weather::WeatherParameters mParameters;
    WeatherSetupInfo                         mSetup;
};

}  // namespace Testing
}  // namespace WeatherTestbed
}  // namespace CoW
