// WeatherWorldView: the IWorldView a weather world is handed to the runner as. Owns a copy of the WeatherTerrain and hands it
// to the weather adapter (and weather checks) through IWorldView::SimData(WeatherSimKind()).
#pragma once

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherLayerIds.h>
#include <DraoiHexWorldSimRunner/WorldSimTrace.h>

#include <DraoiHexWorldWeather/WeatherTypes.h>

namespace Draoi::HexWorld::SimRunner::Weather
{
    class WeatherWorldView final : public IWorldView
    {
    public:
        // Deep copy of `terrain` (arrays copied element by element; a DynamicArray assignment would truncate).
        explicit WeatherWorldView(const ::Draoi::HexWorld::Weather::WeatherTerrain& terrain)
        {
            mTerrain.width = terrain.width;
            mTerrain.height = terrain.height;
            Copy(mTerrain.elevation, terrain.elevation);
            Copy(mTerrain.latitude, terrain.latitude);
            Copy(mTerrain.waterSource, terrain.waterSource);
            Copy(mTerrain.biome, terrain.biome);
        }

        uint32_t CellCount() const override { return mTerrain.width * mTerrain.height; }

        // The terrain for the weather sim kind (a `const ::Draoi::HexWorld::Weather::WeatherTerrain*`), null for any other kind.
        const void* SimData(Dia::Core::StringCRC simKind) const override
        {
            return simKind == WeatherSimKind() ? static_cast<const void*>(&mTerrain) : nullptr;
        }

        const ::Draoi::HexWorld::Weather::WeatherTerrain& Terrain() const { return mTerrain; }

    private:
        template <class T>
        static void Copy(Dia::Core::Containers::DynamicArray<T>& dst, const Dia::Core::Containers::DynamicArray<T>& src)
        {
            dst.RemoveAll();
            if (src.Size() > 0)
            {
                dst.Reserve(src.Size());
            }
            for (unsigned int i = 0; i < src.Size(); ++i)
            {
                dst.Add(src[i]);
            }
        }

        ::Draoi::HexWorld::Weather::WeatherTerrain mTerrain;
    };
}
