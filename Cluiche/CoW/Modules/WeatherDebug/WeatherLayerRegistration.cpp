#include <Modules/WeatherDebug/WeatherLayerRegistration.h>

#include <DiaObservation/Log/DiaLog.h>
#include <Shared/World/WorldSimNames.h>

#include <cstdio>
#include <cstring>

namespace CoW {
namespace WeatherDebug {

namespace {
// Registration order. The first layer of a grid is its default base only when no schema entry says otherwise; S-1's
// layers register first, so the weather set never becomes the default.
constexpr WeatherField kLayerFields[WeatherLayerRegistration::kLayerCount] = {
    WeatherField::Moisture, WeatherField::Precipitation, WeatherField::Temperature, WeatherField::Pressure,
    WeatherField::CloudCover, WeatherField::SnowPack, WeatherField::WaterToGround, WeatherField::ClimateOffset,
    WeatherField::WindEast, WeatherField::WindNorth,
};
constexpr const char* kGroup = "Weather";
}

const char* WeatherLayerRegistration::LayerName(uint32_t index)
{
    return index < kLayerCount ? WeatherFieldName(kLayerFields[index]) : "";
}

WeatherField WeatherLayerRegistration::LayerField(uint32_t index)
{
    return index < kLayerCount ? kLayerFields[index] : WeatherField::Count;
}

WeatherLayerRegistration::WeatherLayerRegistration()
{
    mFailedId[0] = '\0';
    for (uint32_t i = 0; i < kLayerCount; ++i)
    {
        mBindings[i].owner = this;
        mBindings[i].field = kLayerFields[i];
    }
}

WeatherLayerRegistration::~WeatherLayerRegistration()
{
    Unregister();
}

// A pull callback: copies the committed array. A count that is not the active cell count writes zeros, logging once
// per registration; before the first world is ready (no cells) it writes zeros silently, nothing to log.
void WeatherLayerRegistration::Binding::Read(float* dest, uint32_t count)
{
    if (dest == nullptr || count == 0) { return; }
    const IWeatherLayerSource& src = *owner->mSource;
    const uint32_t active = src.CellCount();
    const float* data = src.Field(field);
    if (active == 0 || data == nullptr)
    {
        std::memset(dest, 0, sizeof(float) * count);
        return;
    }
    if (active != count)
    {
        std::memset(dest, 0, sizeof(float) * count);
        if (!owner->mMismatchLogged)
        {
            owner->mMismatchLogged = true;
            DIA_LOG_WARNING(Weather::kLogChannel,
                            "WTH: weather layer read asked for %u cells but the weather has %u; writing zeros (logged once)",
                            static_cast<unsigned>(count), static_cast<unsigned>(active));
        }
        return;
    }
    std::memcpy(dest, data, sizeof(float) * count);
}

uint64_t WeatherLayerRegistration::Binding::Version()
{
    return owner->mSource->Version();
}

bool WeatherLayerRegistration::Register(Dia::CellLayers::CellLayerRegistry& registry,
                                        const Dia::Graphics::CellGridDesc* grid, const IWeatherLayerSource& source)
{
    using Dia::CellLayers::CellRegisterResult;
    Unregister();
    mFailedId[0] = '\0';
    mFailedResult = CellRegisterResult::Ok;
    mMismatchLogged = false;
    mSource = &source;
    mRegistry = &registry;

    for (uint32_t i = 0; i < kLayerCount; ++i)
    {
        const char* name = WeatherFieldName(kLayerFields[i]);
        const World::Name id = World::LayerId(World::kWeather, name);
        const World::Name schemaKey = World::LayerSchemaKey(World::kWeather, name);
        Dia::CellLayers::CellLayerDesc d;
        d.id = Dia::Core::StringCRC(id.c_str());
        d.schemaKey = Dia::Core::StringCRC(schemaKey.c_str());
        d.group.Append(kGroup);
        d.kind = Dia::CellLayers::CellValueKind::Float;
        d.grid = grid;
        d.read = fastdelegate::MakeDelegate(&mBindings[i], &Binding::Read);
        d.version = fastdelegate::MakeDelegate(&mBindings[i], &Binding::Version);
        const CellRegisterResult r = registry.Register(d);
        if (r != CellRegisterResult::Ok)
        {
            std::snprintf(mFailedId, sizeof(mFailedId), "%s", id.c_str());
            mFailedResult = r;
            DIA_LOG_ERROR(Weather::kLogChannel, "WTH: registering weather layer '%s' failed (result %d)", id.c_str(),
                          static_cast<int>(r));
            // Unregister every layer that is ours. A layer that failed as a Duplicate is someone else's, so it must not
            // be removed: only ids registered by this call before i.
            for (uint32_t j = 0; j < i; ++j)
            {
                registry.Unregister(Dia::Core::StringCRC(World::LayerId(World::kWeather, WeatherFieldName(kLayerFields[j])).c_str()));
            }
            mRegistry = nullptr;
            mSource = nullptr;
            return false;
        }
    }
    return true;
}

void WeatherLayerRegistration::Unregister()
{
    if (mRegistry == nullptr) { return; }
    for (uint32_t i = 0; i < kLayerCount; ++i)
    {
        mRegistry->Unregister(Dia::Core::StringCRC(World::LayerId(World::kWeather, WeatherFieldName(kLayerFields[i])).c_str()));
    }
    mRegistry = nullptr;
}

} // namespace WeatherDebug
} // namespace CoW
