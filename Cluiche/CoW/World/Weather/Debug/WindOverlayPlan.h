// A4 weather debug: wind overlay sampling plan and config validation (pure, no drawing).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-debug.md ("Wind overlay", "Sampling plan", AC 4-9).
#pragma once

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaCore/Strings/String64.h>
#include <DiaCore/Strings/String256.h>

#include <cstdint>

namespace CoW {
namespace Weather {

// Overlay config: the `wind_overlay` block of the .diaapp config.
struct WindOverlayConfig
{
    static constexpr uint32_t kMaxArrowsCeiling = 2700;

    uint32_t baseStride = 4;      // block edge in cells; one base arrow per block
    float    refineLow = 0.25f;   // variation >= this -> stride baseStride/2
    float    refineHigh = 0.50f;  // variation >= this -> stride 1
    float    stormPressure = 0.3f;
    uint32_t maxArrows = 2000;
};

struct ConfigError
{
    Dia::Core::Containers::String64  key;
    Dia::Core::Containers::String256 message;

    void Set(const char* k, const char* m) { key.SetText(k); message.SetText(m); }
    bool IsSet() const { return !key.IsEmpty(); }
};

// Reads `wind_overlay` keys: base_stride, refine_low, refine_high, storm_pressure, max_arrows. Missing keys keep the
// defaults; a null/absent block is valid defaults. On any invalid key returns false, names the key in `err` and leaves
// `out` at the DEFAULTS. Rejected: stride < 1, thresholds outside [0,1], refine_low > refine_high, max_arrows 0 or
// above 2,700, non-numeric (or non-integral for the integer keys) values.
bool ValidateWindOverlayConfig(const Json::Value& block, WindOverlayConfig& out, ConfigError& err);

struct WindArrow
{
    uint32_t cell = 0;
    float    speed = 0.0f;
    float    direction = 0.0f;  // radians, as stored (counter-clockwise on screen, 0 = east)
};

class WindOverlayPlan
{
public:
    static constexpr uint32_t kMaxArrows = WindOverlayConfig::kMaxArrowsCeiling;
    static constexpr uint32_t kPrimitivesPerArrow = 3;  // shaft + two head lines
    static constexpr float    kMinSpeed = 0.02f;        // below this a cell draws no arrow

    // Grid is width x height (cell = row * width + col). Reserves the arrow array once.
    WindOverlayPlan(uint32_t width, uint32_t height, const WindOverlayConfig& config);

    // Recomputes only when `version` differs from the last computed one (or nothing was computed yet).
    // Inputs have width * height entries. Returns true when it recomputed.
    bool Update(uint64_t version, const float* windDirection, const float* windSpeed, const float* pressure);

    const Dia::Core::Containers::DynamicArray<WindArrow>& Plan() const { return mArrows; }
    uint32_t ArrowCount() const { return static_cast<uint32_t>(mArrows.Size()); }
    uint32_t BlockCount() const { return mBlocksX * mBlocksY; }

    // True when refinements were dropped to honour maxArrows; droppedRefinements counts the arrows removed.
    // If the base arrows alone exceed maxArrows they are all kept and truncated stays true (log candidate).
    bool     Truncated() const { return mTruncated; }
    uint32_t DroppedRefinements() const { return mDropped; }

private:
    uint32_t mWidth;
    uint32_t mHeight;
    WindOverlayConfig mConfig;
    uint32_t mBlocksX;
    uint32_t mBlocksY;
    uint64_t mVersion = 0;
    bool     mComputed = false;
    bool     mTruncated = false;
    uint32_t mDropped = 0;

    Dia::Core::Containers::DynamicArray<WindArrow> mArrows;
    Dia::Core::Containers::DynamicArray<float>     mScore;    // per block
    Dia::Core::Containers::DynamicArray<uint32_t>  mStride;   // per block (current, after truncation)
    Dia::Core::Containers::DynamicArray<uint32_t>  mExtra;    // per block: refinement arrows beyond the base arrow
    Dia::Core::Containers::DynamicArray<uint32_t>  mOrder;    // scratch: blocks with refinements
};

}  // namespace Weather
}  // namespace CoW
