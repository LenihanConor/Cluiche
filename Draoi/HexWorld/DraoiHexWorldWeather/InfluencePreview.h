#pragma once
// A4 Smoothing (Feature 9): the influence preview. A visual-only read-out delta for influences that are pending or have
// just landed, added to a SmoothedWeather sample. Pure logic: it never feeds the CA and never writes sim state.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-smoothing.md (Influence preview, ACs 24-31)

#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>
#include <DraoiHexWorldWeather/SmoothedWeather.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Containers/Arrays/DynamicArray.h>

#include <cstdint>
#include <vector>

namespace Draoi {
namespace HexWorld {
namespace Weather {

// One cell of an influence's footprint. The weight is the influence's own weight function (InfluenceWeight), supplied by
// the source; the preview keeps no private copy of that maths.
struct PreviewWeight
{
    uint32_t cell = 0;
    float    weight = 0.0f;
};

struct InfluencePreviewInfo
{
    Dia::Core::StringCRC kindId;                 // catalogue id
    InfluenceId          id = 0;
    uint32_t             requestDay = 0;
    uint32_t             landedDay = kNotLanded;
    Dia::Core::Containers::DynamicArray<PreviewWeight> weights;   // sparse; read only when the id is new to the preview
};

// Read-only view of Feature 7's active and pending influence list.
class IInfluencePreviewSource
{
public:
    virtual ~IInfluencePreviewSource() = default;
    virtual uint32_t GetCount() const = 0;
    virtual InfluencePreviewInfo Get(uint32_t index) const = 0;
    // Everything in Get except the weight list (left empty). Rebuild calls this every time and Get only for an id it has
    // not seen, so a source that overrides it avoids copying the weight list per call. The default forwards to Get.
    virtual InfluencePreviewInfo GetHeader(uint32_t index) const { return Get(index); }
};

// Log seam (the real WTH channel is wired later).
class IPreviewLog
{
public:
    virtual ~IPreviewLog() = default;
    virtual void Warning(const char* message) = 0;
    virtual void Info(const char* message) = 0;
};

// Pure strength. Landed: 1 - clamp(t) (full at t = 0, exactly 0 at t = 1). Pending: clamp((fractionalDay - requestDay) /
// fadeInDays, 0, 1), where fractionalDay is the day plus the day fraction; fadeInDays <= 0 gives 1.
float PreviewStrength(const InfluencePreviewInfo& info, float t, double fractionalDay, float fadeInDays);
float PreviewStrengthLanded(float t);

class InfluencePreview
{
public:
    // Sizes the four per-cell arrays to cellCount (neutral values) and drops every tracked influence.
    void Reset(uint32_t cellCount);
    void SetLog(IPreviewLog* log) { mLog = log; }

    // The kind catalogue Update reads (borrowed; null = an empty catalogue, so every kind is unknown). Set before Update.
    void SetCatalogue(const InfluenceKindCatalogue* catalogue) { mCatalogue = catalogue; }

    // The pending fade-in length in days: the latched influence.preview_fade_days snapshot value (default 1, sidecar range
    // 0.25 to 3). The divisor is clamped above 0 (a value at or below 0, or NaN, becomes kMinFadeInDays).
    static constexpr float kDefaultFadeInDays = 1.0f;
    static constexpr float kMinFadeInDays = 0.001f;
    void  SetFadeInDays(float days) { mFadeInDays = days > kMinFadeInDays ? days : kMinFadeInDays; }
    float GetFadeInDays() const { return mFadeInDays; }

    // Per frame: Rebuild at the fractional day day + dayFraction (dayFraction clamped to [0, 1]) with the catalogue and
    // fade length set above. No work, and the source is not read past GetCount, with no active preview. Doing it twice
    // in a frame does the work per call.
    void Update(const IInfluencePreviewSource& source, uint64_t day, float dayFraction, float t);

    // The work an Update does, with no cadence: syncs the tracked influences with `source` (the sparse weight list is
    // read only for an id not seen before), clears the cells previously touched (never a full-grid fill), recomputes
    // the deltas for the touched cells and rebuilds the sorted, de-duplicated touched-cell list. With nothing live and
    // nothing tracked it does no work. fractionalDay = day + dayFraction.
    void Rebuild(const IInfluencePreviewSource& source, const InfluenceKindCatalogue& catalogue,
                 double fractionalDay, float t, float fadeInDays);

    // Smoothed sample plus the preview delta, clamped to [0, 1] per field. Equals smoothed.Sample bit for bit for a cell
    // no preview touches. Const; allocates nothing.
    SmoothedSample SampleWithPreview(const SmoothedWeather& smoothed, uint32_t cell, float t) const;

    uint32_t GetActiveCount() const { return static_cast<uint32_t>(mEntries.size()); }
    // Cell updates done by the last Rebuild (cells cleared or recomputed); 0 on a no-work call.
    uint32_t GetLastUpdateWorkCount() const { return mLastWork; }
    uint32_t GetTouchedCount() const { return static_cast<uint32_t>(mTouched.size()); }
    uint32_t GetTouchedCell(uint32_t i) const { return mTouched[i]; }
    uint32_t GetCellCount() const { return static_cast<uint32_t>(mCloudScale.size()); }

    // Load or world change: drops everything and resets only the touched cells. Pending influences seen by the next
    // Rebuild appear at full strength with no fade-in.
    void Clear();

private:
    struct Entry
    {
        InfluenceId          id = 0;
        uint32_t             requestDay = 0;
        uint32_t             landedDay = kNotLanded;
        float                cloudAdd = 0.0f, precipAdd = 0.0f, cloudScale = 0.0f, tempAdd = 0.0f;   // the kind row's look
        bool                 noFade = false;     // first seen right after Clear
        bool                 seen = false;
        std::vector<PreviewWeight> weights;
    };

    void ResetTouched();

    std::vector<Entry>    mEntries;
    std::vector<float>    mCloudAdd, mPrecipAdd, mTempAdd, mCloudScale;
    std::vector<uint8_t>  mFlag;                 // 1 for a cell in mTouched
    std::vector<uint32_t> mTouched, mScratch;
    uint32_t              mLastWork = 0;
    bool                  mRestart = false;
    IPreviewLog*          mLog = nullptr;
    const InfluenceKindCatalogue* mCatalogue = nullptr;
    float                 mFadeInDays = kDefaultFadeInDays;
};

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
