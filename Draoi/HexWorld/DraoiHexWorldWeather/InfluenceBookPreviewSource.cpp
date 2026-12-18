#include <DraoiHexWorldWeather/InfluenceBookPreviewSource.h>

namespace Draoi {
namespace HexWorld {
namespace Weather {

InfluenceBookPreviewSource::InfluenceBookPreviewSource()
    : mList(InfluenceBook::kMaxEntries)
{
}

InfluenceBookPreviewSource::InfluenceBookPreviewSource(const InfluenceBook& book, uint32_t width, uint32_t height)
    : mBook(&book), mWidth(width), mHeight(height), mList(InfluenceBook::kMaxEntries)
{
}

void InfluenceBookPreviewSource::Bind(const InfluenceBook* book, uint32_t width, uint32_t height)
{
    mBook = book;
    mWidth = width;
    mHeight = height;
    mCache.clear();
    mList.RemoveAll();
}

void InfluenceBookPreviewSource::SetGrid(uint32_t width, uint32_t height)
{
    if (width == mWidth && height == mHeight) { return; }
    mWidth = width;
    mHeight = height;
    mCache.clear();
}

uint32_t InfluenceBookPreviewSource::GetCount() const
{
    if (mBook == nullptr) { mList.RemoveAll(); mCache.clear(); return 0; }
    mBook->List(mList);
    // Drop the weight lists of influences that are gone.
    for (size_t i = mCache.size(); i-- > 0;)
    {
        bool live = false;
        for (uint32_t j = 0; j < mList.Size(); ++j) { if (mList[j].id == mCache[i].id) { live = true; break; } }
        if (!live) { mCache.erase(mCache.begin() + i); }
    }
    return mList.Size();
}

InfluencePreviewInfo InfluenceBookPreviewSource::Header(const InfluenceInfo& info) const
{
    InfluencePreviewInfo out;
    out.kindId = info.desc.kind;
    out.id = info.id;
    out.requestDay = info.addedDay;
    out.landedDay = info.landedDay;
    return out;
}

const std::vector<PreviewWeight>& InfluenceBookPreviewSource::WeightsFor(const InfluenceInfo& info) const
{
    for (const CachedWeights& c : mCache) { if (c.id == info.id) { return c.weights; } }
    CachedWeights built;
    built.id = info.id;
    const uint32_t cells = mWidth * mHeight;
    for (uint32_t cell = 0; cell < cells; ++cell)
    {
        const float w = InfluenceWeight(info.desc, cell, mWidth, mHeight);
        if (w > 0.0f) { built.weights.push_back(PreviewWeight{ cell, w }); }
    }
    ++mWeightBuilds;
    mCache.push_back(std::move(built));
    return mCache.back().weights;
}

InfluencePreviewInfo InfluenceBookPreviewSource::GetHeader(uint32_t index) const
{
    if (index >= mList.Size()) { return InfluencePreviewInfo(); }
    return Header(mList[index]);
}

InfluencePreviewInfo InfluenceBookPreviewSource::Get(uint32_t index) const
{
    if (index >= mList.Size()) { return InfluencePreviewInfo(); }
    const InfluenceInfo& info = mList[index];
    InfluencePreviewInfo out = Header(info);
    const std::vector<PreviewWeight>& weights = WeightsFor(info);
    out.weights.Reserve(static_cast<unsigned int>(weights.size()));
    for (const PreviewWeight& w : weights) { out.weights.Add(w); }
    return out;
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
