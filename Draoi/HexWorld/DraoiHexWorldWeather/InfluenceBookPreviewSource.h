#pragma once
// A4 Smoothing (Feature 9) row 7b: the book-side IInfluencePreviewSource. A pure read adaptor over the influence book and
// the grid dimensions; it changes nothing in the book. Lists each live influence's catalogue kind id, InfluenceId,
// addedDay (as requestDay), landedDay (kNotLanded until the Commit that first includes it; not saved) and sparse per-cell
// weight (InfluenceWeight, built once per id).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-influence.md AC 51a

#include <DraoiHexWorldWeather/InfluencePreview.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>

#include <cstdint>
#include <vector>

namespace Draoi {
namespace HexWorld {
namespace Weather {

class InfluenceBookPreviewSource : public IInfluencePreviewSource
{
public:
    InfluenceBookPreviewSource();
    InfluenceBookPreviewSource(const InfluenceBook& book, uint32_t width, uint32_t height);

    // Points the source at a book and grid (borrowed). A new grid or book drops the cached weight lists.
    void Bind(const InfluenceBook* book, uint32_t width, uint32_t height);
    // A grid change (new world) drops the cached weight lists; the same grid is a no-op.
    void SetGrid(uint32_t width, uint32_t height);

    // Refreshes the live list from the book; Get and GetHeader index into it until the next GetCount.
    uint32_t GetCount() const override;
    InfluencePreviewInfo Get(uint32_t index) const override;
    InfluencePreviewInfo GetHeader(uint32_t index) const override;

    // Weight lists built so far (once per influence id; a test hook).
    uint32_t GetWeightBuildCount() const { return mWeightBuilds; }

private:
    struct CachedWeights
    {
        InfluenceId                id = 0;
        std::vector<PreviewWeight> weights;
    };

    InfluencePreviewInfo Header(const InfluenceInfo& info) const;
    const std::vector<PreviewWeight>& WeightsFor(const InfluenceInfo& info) const;

    const InfluenceBook* mBook = nullptr;
    uint32_t             mWidth = 0;
    uint32_t             mHeight = 0;
    mutable Dia::Core::Containers::DynamicArray<InfluenceInfo> mList;
    mutable std::vector<CachedWeights> mCache;
    mutable uint32_t     mWeightBuilds = 0;
};

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
