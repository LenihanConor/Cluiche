// A4 weather-debug Task 11: registers the ten weather cell layers (eight scalar sim fields plus the two wind
// components) with a CellLayerRegistry and owns their bindings. Registry owner PU only (SimPU).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md (Feature 5, Layers)
#pragma once

#include <DiaCellLayers/CellLayerRegistry.h>
#include <Modules/WeatherDebug/WeatherLayerSource.h>

#include <cstdint>

namespace CoW {
namespace WeatherDebug {

class WeatherLayerRegistration
{
public:
    static constexpr uint32_t kLayerCount = 10;

    WeatherLayerRegistration();
    ~WeatherLayerRegistration();
    WeatherLayerRegistration(const WeatherLayerRegistration&) = delete;
    WeatherLayerRegistration& operator=(const WeatherLayerRegistration&) = delete;

    // Registers every layer on `grid` (borrowed). Any previous registration made through this object is removed first
    // (re-entry never duplicates). Returns true when all ten were Ok. On the first non-Ok result an Error is logged
    // (channel WTH), the layers registered so far are removed again, FailedLayerId()/FailedResult() describe it and
    // false is returned. `registry`, `grid` and `source` must outlive the registration.
    bool Register(Dia::CellLayers::CellLayerRegistry& registry, const Dia::Graphics::CellGridDesc* grid,
                  const IWeatherLayerSource& source);
    // Removes every layer this object registered. Safe when nothing is registered.
    void Unregister();

    bool IsRegistered() const { return mRegistry != nullptr; }
    // Empty when the last Register succeeded.
    const char* FailedLayerId() const { return mFailedId; }
    Dia::CellLayers::CellRegisterResult FailedResult() const { return mFailedResult; }
    // The active cell count a read must match (0 before the first world is ready).
    uint32_t ActiveCellCount() const { return mSource != nullptr ? mSource->CellCount() : 0; }

    // The ten snake_case layer names (field names; the layer id is World::LayerId(kWeather, name)).
    static const char* LayerName(uint32_t index);
    static WeatherField LayerField(uint32_t index);

private:
    struct Binding
    {
        WeatherLayerRegistration* owner = nullptr;
        WeatherField field = WeatherField::Moisture;
        void Read(float* dest, uint32_t count);
        uint64_t Version();
    };

    Dia::CellLayers::CellLayerRegistry* mRegistry = nullptr;
    const IWeatherLayerSource* mSource = nullptr;
    Binding mBindings[kLayerCount];
    bool mMismatchLogged = false;
    char mFailedId[64];
    Dia::CellLayers::CellRegisterResult mFailedResult = Dia::CellLayers::CellRegisterResult::Ok;
};

} // namespace WeatherDebug
} // namespace CoW
