// A4 weather-debug Task 11: fills the WorldCellFields slot 'weather' (typed readers over a cell index, committed state
// only). Names are Weather::FieldName; the same fields serve Feature 6's preset selectors and condition expressions.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md (Feature 5, WorldCellFields)
#pragma once

#include <DraoiHexWorld/WorldCellFields.h>
#include <Modules/WeatherDebug/WeatherLayerSource.h>

#include <cstdint>

namespace CoW {
namespace WeatherDebug {

class WeatherCellFields
{
public:
    // The ten committed arrays plus climate_offset.
    static constexpr uint32_t kFieldCount = 11;

    // `source` must outlive this object and every WorldCellFields it registered into.
    explicit WeatherCellFields(const IWeatherLayerSource& source);
    WeatherCellFields(const WeatherCellFields&) = delete;
    WeatherCellFields& operator=(const WeatherCellFields&) = delete;

    // Registers the eleven readers under slot 'weather' (last registration wins, so calling again is a rebuild).
    // Readers for a cell past the active count read 0. This object must outlive the registration.
    void Register(Draoi::HexWorld::WorldCellFields& fields) const;

    // The slot token (CoW::World::kWeather).
    static Dia::Core::StringCRC Slot();
    // The eleven field names in registration order.
    static const char* FieldNameAt(uint32_t index);

private:
    struct Ctx
    {
        const IWeatherLayerSource* source = nullptr;
        WeatherField field = WeatherField::Moisture;
    };
    static float ReadFloat(const void* ctx, uint32_t cell);

    Ctx mCtx[kFieldCount];
};

} // namespace WeatherDebug
} // namespace CoW
