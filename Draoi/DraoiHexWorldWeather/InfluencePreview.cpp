#include <DraoiHexWorldWeather/InfluencePreview.h>

#include <DiaObservation/Profile/DiaProfile.h>

#include <algorithm>
#include <utility>

namespace Draoi {
namespace HexWorld {
namespace Weather {

namespace
{
    constexpr Dia::Observation::Profile::ProfileCategory kWeatherCategory = Dia::Observation::Profile::Category::kDiaDeferredStep;

    float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

    float StrengthOf(uint32_t requestDay, uint32_t landedDay, float t, double fractionalDay, float fadeInDays)
    {
        if (landedDay != kNotLanded) { return PreviewStrengthLanded(t); }
        if (!(fadeInDays > 0.0f)) { return 1.0f; }
        const double s = (fractionalDay - static_cast<double>(requestDay)) / static_cast<double>(fadeInDays);
        return s <= 0.0 ? 0.0f : (s >= 1.0 ? 1.0f : static_cast<float>(s));
    }
}

float PreviewStrengthLanded(float t)
{
    return 1.0f - Clamp01(t);
}

float PreviewStrength(const InfluencePreviewInfo& info, float t, double fractionalDay, float fadeInDays)
{
    return StrengthOf(info.requestDay, info.landedDay, t, fractionalDay, fadeInDays);
}

void InfluencePreview::Reset(uint32_t cellCount)
{
    mEntries.clear();
    mTouched.clear();
    mScratch.clear();
    mCloudAdd.assign(cellCount, 0.0f);
    mPrecipAdd.assign(cellCount, 0.0f);
    mTempAdd.assign(cellCount, 0.0f);
    mCloudScale.assign(cellCount, 1.0f);
    mFlag.assign(cellCount, 0);
    mLastWork = 0;
    mRestart = false;
}

void InfluencePreview::ResetTouched()
{
    for (uint32_t cell : mTouched)
    {
        mCloudAdd[cell] = 0.0f; mPrecipAdd[cell] = 0.0f; mTempAdd[cell] = 0.0f; mCloudScale[cell] = 1.0f; mFlag[cell] = 0;
    }
    mTouched.clear();
}

void InfluencePreview::Clear()
{
    ResetTouched();
    mEntries.clear();
    mLastWork = 0;
    mRestart = true;
}

void InfluencePreview::Rebuild(const IInfluencePreviewSource& source, const InfluenceKindCatalogue& catalogue,
                               double fractionalDay, float t, float fadeInDays)
{
    DIA_PROFILE_SCOPE("Weather.InfluencePreview.Rebuild", kWeatherCategory);
    mLastWork = 0;
    const uint32_t cellCount = GetCellCount();
    const uint32_t count = source.GetCount();
    const bool restart = mRestart;
    mRestart = false;
    if (count == 0 && mEntries.empty() && mTouched.empty()) { return; }

    for (Entry& e : mEntries) { e.seen = false; }
    for (uint32_t i = 0; i < count; ++i)
    {
        const InfluencePreviewInfo info = source.GetHeader(i);
        Entry* found = nullptr;
        for (Entry& e : mEntries) { if (e.id == info.id) { found = &e; break; } }
        if (found == nullptr)
        {
            const InfluencePreviewInfo full = source.Get(i);   // the weight list: read once, for a new id only
            mEntries.push_back(Entry());
            found = &mEntries.back();
            found->id = info.id;
            found->noFade = restart;
            const InfluenceKindRow* row = catalogue.Find(info.kindId);
            if (row != nullptr)
            {
                found->cloudAdd = row->previewCloudAdd;     found->precipAdd = row->previewPrecipAdd;
                found->cloudScale = row->previewCloudScale; found->tempAdd = row->previewTempAdd;
            }
            else if (mLog != nullptr)
            {
                mLog->Warning("InfluencePreview: unknown influence kind, no preview look");
            }
            found->weights.reserve(full.weights.Size());
            for (uint32_t w = 0; w < full.weights.Size(); ++w)
            {
                const PreviewWeight& pw = full.weights[w];
                if (pw.cell < cellCount && pw.weight > 0.0f) { found->weights.push_back(pw); }
            }
        }
        found->requestDay = info.requestDay;
        found->landedDay = info.landedDay;
        found->seen = true;
    }

    for (size_t i = mEntries.size(); i-- > 0;)
    {
        if (mEntries[i].seen) { continue; }
        if (mEntries[i].landedDay == kNotLanded && mLog != nullptr)
        {
            mLog->Info("InfluencePreview: pending influence expired, preview dropped");
        }
        mEntries.erase(mEntries.begin() + i);
    }

    // Clear the previously touched cells, then recompute only the cells the live previews touch.
    std::swap(mTouched, mScratch);
    mTouched.clear();
    for (uint32_t cell : mScratch)
    {
        mCloudAdd[cell] = 0.0f; mPrecipAdd[cell] = 0.0f; mTempAdd[cell] = 0.0f; mCloudScale[cell] = 1.0f; mFlag[cell] = 0;
    }
    for (const Entry& e : mEntries)
    {
        const float s = e.noFade && e.landedDay == kNotLanded ? 1.0f
                                                              : StrengthOf(e.requestDay, e.landedDay, t, fractionalDay, fadeInDays);
        for (const PreviewWeight& pw : e.weights)
        {
            const float k = s * pw.weight;
            if (mFlag[pw.cell] == 0) { mFlag[pw.cell] = 1; mTouched.push_back(pw.cell); }
            mCloudAdd[pw.cell] += k * e.cloudAdd;
            mPrecipAdd[pw.cell] += k * e.precipAdd;
            mTempAdd[pw.cell] += k * e.tempAdd;
            if (e.cloudScale != 0.0f) { mCloudScale[pw.cell] *= 1.0f - (1.0f - e.cloudScale) * k; }
        }
    }
    std::sort(mTouched.begin(), mTouched.end());

    uint32_t work = static_cast<uint32_t>(mTouched.size());
    for (uint32_t cell : mScratch) { if (mFlag[cell] == 0) { ++work; } }   // cleared and not touched again
    mLastWork = work;
}

void InfluencePreview::Update(const IInfluencePreviewSource& source, uint64_t day, float dayFraction, float t)
{
    static const InfluenceKindCatalogue kNoKinds;
    const float frac = dayFraction > 0.0f ? (dayFraction < 1.0f ? dayFraction : 1.0f) : 0.0f;   // NaN gives 0
    Rebuild(source, mCatalogue != nullptr ? *mCatalogue : kNoKinds, static_cast<double>(day) + static_cast<double>(frac), t,
            mFadeInDays);
}

SmoothedSample InfluencePreview::SampleWithPreview(const SmoothedWeather& smoothed, uint32_t cell, float t) const
{
    SmoothedSample s = smoothed.Sample(cell, t);
    if (cell >= mFlag.size() || mFlag[cell] == 0) { return s; }
    s.cloudCover = Clamp01(s.cloudCover * mCloudScale[cell] + mCloudAdd[cell]);
    s.precipitationIntensity = Clamp01(s.precipitationIntensity + mPrecipAdd[cell]);
    s.temperature = Clamp01(s.temperature + mTempAdd[cell]);
    return s;
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
