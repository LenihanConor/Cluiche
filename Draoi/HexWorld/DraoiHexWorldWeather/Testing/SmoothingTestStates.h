#pragma once
// Hand-built WeatherFields states for the smoothing tests (tests ship with the library).

#include <DraoiHexWorldWeather/InfluencePreview.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <cstdint>
#include <initializer_list>
#include <limits>
#include <vector>

namespace Draoi {
namespace HexWorld {
namespace Weather {
namespace Testing {

// The seven smoothed values of one cell.
struct SmoothCell
{
    float temperature = 0.5f, cloudCover = 0.0f, precipitation = 0.0f;
    float windDirection = 0.0f, windSpeed = 0.5f, snowPack = 0.0f, waterToGround = 0.0f;
};

// n cells, every smoothed field set from `cell`; moisture, pressure and pressureAnomaly get a poison value (NaN) so a
// test sees any read of them.
inline WeatherFields MakeSmoothFields(uint32_t n, const SmoothCell& cell = SmoothCell())
{
    WeatherFields f;
    f.Resize(n);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    for (uint32_t i = 0; i < n; ++i)
    {
        f.temperature[i] = cell.temperature;      f.cloudCover[i] = cell.cloudCover;
        f.precipitation[i] = cell.precipitation;  f.windDirection[i] = cell.windDirection;
        f.windSpeed[i] = cell.windSpeed;          f.snowPack[i] = cell.snowPack;
        f.waterToGround[i] = cell.waterToGround;
        f.moisture[i] = nan; f.pressure[i] = nan; f.pressureAnomaly[i] = nan;
    }
    return f;
}

inline void SetSmoothCell(WeatherFields& f, uint32_t i, const SmoothCell& cell)
{
    f.temperature[i] = cell.temperature;      f.cloudCover[i] = cell.cloudCover;
    f.precipitation[i] = cell.precipitation;  f.windDirection[i] = cell.windDirection;
    f.windSpeed[i] = cell.windSpeed;          f.snowPack[i] = cell.snowPack;
    f.waterToGround[i] = cell.waterToGround;
}

// A hand-driven IInfluencePreviewSource: a list of entries the test edits between Rebuild calls.
class FakeInfluenceSource : public IInfluencePreviewSource
{
public:
    struct Item
    {
        Dia::Core::StringCRC kindId;
        InfluenceId          id = 0;
        uint32_t             requestDay = 0;
        uint32_t             landedDay = kNotLanded;
        std::vector<PreviewWeight> weights;
    };

    void Add(const char* kind, InfluenceId id, uint32_t requestDay, uint32_t landedDay,
             std::initializer_list<PreviewWeight> weights)
    {
        Item it;
        it.kindId = Dia::Core::StringCRC(kind);
        it.id = id; it.requestDay = requestDay; it.landedDay = landedDay;
        it.weights.assign(weights.begin(), weights.end());
        mItems.push_back(it);
    }
    void Remove(InfluenceId id)
    {
        for (size_t i = 0; i < mItems.size(); ++i) { if (mItems[i].id == id) { mItems.erase(mItems.begin() + i); return; } }
    }
    void Land(InfluenceId id, uint32_t day) { for (Item& it : mItems) { if (it.id == id) { it.landedDay = day; } } }
    void RemoveAll() { mItems.clear(); }

    uint32_t GetCount() const override { return static_cast<uint32_t>(mItems.size()); }
    InfluencePreviewInfo Get(uint32_t index) const override
    {
        const Item& it = mItems[index];
        InfluencePreviewInfo info;
        info.kindId = it.kindId; info.id = it.id; info.requestDay = it.requestDay; info.landedDay = it.landedDay;
        info.weights.Reserve(static_cast<unsigned int>(it.weights.size()));
        for (const PreviewWeight& w : it.weights) { info.weights.Add(w); }
        return info;
    }

private:
    std::vector<Item> mItems;
};

}
}
}
}
