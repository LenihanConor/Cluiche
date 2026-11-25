#include <Modules/WeatherDebug/WeatherCellFields.h>

#include <Shared/World/WorldSimNames.h>

namespace CoW {
namespace WeatherDebug {

namespace {
// Registration order: the ten committed arrays, then climate_offset.
constexpr WeatherField kFields[WeatherCellFields::kFieldCount] = {
    WeatherField::Moisture, WeatherField::Pressure, WeatherField::Temperature, WeatherField::Precipitation,
    WeatherField::SnowPack, WeatherField::CloudCover, WeatherField::WaterToGround, WeatherField::WindDirection,
    WeatherField::WindSpeed, WeatherField::PressureAnomaly, WeatherField::ClimateOffset,
};
}

WeatherCellFields::WeatherCellFields(const IWeatherLayerSource& source)
{
    for (uint32_t i = 0; i < kFieldCount; ++i)
    {
        mCtx[i].source = &source;
        mCtx[i].field = kFields[i];
    }
}

Dia::Core::StringCRC WeatherCellFields::Slot()
{
    return Dia::Core::StringCRC(World::kWeather);
}

const char* WeatherCellFields::FieldNameAt(uint32_t index)
{
    return index < kFieldCount ? WeatherFieldName(kFields[index]) : "";
}

float WeatherCellFields::ReadFloat(const void* ctx, uint32_t cell)
{
    const Ctx* c = static_cast<const Ctx*>(ctx);
    const float* data = c->source->Field(c->field);
    return (data != nullptr && cell < c->source->CellCount()) ? data[cell] : 0.0f;
}

void WeatherCellFields::Register(Draoi::HexWorld::WorldCellFields& fields) const
{
    const Dia::Core::StringCRC slot = Slot();
    for (uint32_t i = 0; i < kFieldCount; ++i)
    {
        Draoi::HexWorld::FieldReader reader;
        reader.ctx = &mCtx[i];
        reader.getFloat = &WeatherCellFields::ReadFloat;
        fields.Register(slot, Dia::Core::StringCRC(WeatherFieldName(kFields[i])), reader);
    }
}

} // namespace WeatherDebug
} // namespace CoW
