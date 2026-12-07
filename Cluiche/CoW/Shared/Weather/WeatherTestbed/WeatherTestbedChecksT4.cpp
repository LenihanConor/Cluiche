#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT4.h>

#include <Shared/Weather/WeatherTestbed/WeatherTestbedAggregates.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedHelpers.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedReopen.h>

#include <DiaCore/Containers/Arrays/DynamicArray.h>

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

namespace CoW {
namespace WeatherTestbed {

uint32_t CountDirectionChanges(const double* v, uint32_t n, double epsilon)
{
    int lastDir = 0;   // +1 rising, -1 falling, 0 none yet
    uint32_t changes = 0;
    for (uint32_t i = 1; i < n; ++i)
    {
        const double d = v[i] - v[i - 1];
        if (std::fabs(d) < epsilon) { continue; }   // below the hysteresis: not a step
        const int dir = (d > 0.0) ? 1 : -1;
        if (lastDir != 0 && dir != lastDir) { ++changes; }
        lastDir = dir;
    }
    return changes;
}

namespace {

using namespace Draoi::HexWorld::SimRunner;
using Draoi::HexWorld::WaterSource;
using Draoi::HexWorld::Weather::Season;

CheckResult BaseResult(const ICheck& c)
{
    CheckResult r;
    r.id = c.Id();
    r.test = c.Test();
    r.kind = c.Kind();
    r.measured = std::numeric_limits<double>::quiet_NaN();
    return r;
}

CheckResult Finish(CheckResult r, CheckState state, const char* fmt, double a = 0.0, double b = 0.0, double c = 0.0)
{
    r.state = state;
    char buf[256];
    std::snprintf(buf, sizeof(buf), fmt, a, b, c);
    r.detail.SetText(buf);
    if (state == CheckState::Fail && r.kind == CheckKind::Hard) { r.reopenSection.SetText(Reopen::kA4S3); }
    return r;
}

CheckResult Text(CheckResult r, CheckState state, const std::string& text)
{
    r.state = state;
    r.detail.SetText(text.c_str());
    return r;
}

CheckRequirements OneLayer(WeatherLayer layer, uint32_t minWeeks)
{
    CheckRequirements r;
    r.layers.Add(IdOf(layer));
    r.minWeeks = minWeeks;
    r.firstWeek = 1;
    r.needsComparison = false;
    return r;
}

// Pending when the trace is shorter than needed, InvalidWorld when the world has no cells. True when ready.
bool Ready(const CheckResult& base, const IWeatherTrace& trace, uint32_t weeks, CheckResult& out)
{
    if (trace.WeekCount() < weeks)
    {
        out = Text(base, CheckState::Pending, "trace has " + std::to_string(trace.WeekCount()) + " weeks, needs " + std::to_string(weeks));
        return false;
    }
    if (trace.World().CellCount() == 0)
    {
        out = Text(base, CheckState::InvalidWorld, "the world has no cells");
        return false;
    }
    return true;
}

// The 3-week (smoothWindow) centred moving mean of the global mean of `layer` over weeks 1..yearWeeks, windows truncated at the
// ends of the year. Index 0 = week 1.
std::vector<double> SmoothedGlobal(const IWeatherTrace& trace, WeatherLayer layer, const T4Thresholds& t)
{
    const uint32_t n = t.yearWeeks;
    std::vector<double> raw(n);
    for (uint32_t w = 1; w <= n; ++w) { raw[w - 1] = MeanGlobal(trace, IdOf(layer), w); }
    const uint32_t half = (t.smoothWindow > 0 ? t.smoothWindow - 1 : 0) / 2;
    std::vector<double> out(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        const uint32_t lo = (i >= half) ? i - half : 0;
        const uint32_t hi = (i + half < n) ? i + half : n - 1;
        double sum = 0.0;
        for (uint32_t k = lo; k <= hi; ++k) { sum += raw[k]; }
        out[i] = sum / double(hi - lo + 1);
    }
    return out;
}

// Mean over the weeks of `season` (weeks 1..yearWeeks) of the global mean of `layer`.
double SeasonMean(const IWeatherTrace& trace, WeatherLayer layer, Season season, const T4Thresholds& t)
{
    double sum = 0.0;
    uint32_t count = 0;
    for (uint32_t w = 1; w <= t.yearWeeks; ++w)
    {
        Season s;
        if (!SeasonOfWeek(w, s) || s != season) { continue; }
        sum += MeanGlobal(trace, IdOf(layer), w);
        ++count;
    }
    return count == 0 ? 0.0 : sum / double(count);
}

}  // namespace

// ---- temp_extremes -----------------------------------------------------------------------------------------------

CheckRequirements T4TempExtremes::Requirements() const { return OneLayer(WeatherLayer::Temperature, mT.yearWeeks); }

CheckResult T4TempExtremes::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    const CheckResult base = BaseResult(*this);
    CheckResult early;
    if (!Ready(base, primary, mT.yearWeeks, early)) { return early; }
    const std::vector<double> s = SmoothedGlobal(primary, WeatherLayer::Temperature, mT);
    uint32_t peak = 0, trough = 0;   // zero-based; first occurrence wins a tie
    for (uint32_t i = 1; i < s.size(); ++i)
    {
        if (s[i] > s[peak]) { peak = i; }
        if (s[i] < s[trough]) { trough = i; }
    }
    const double pw = double(peak + 1), tw = double(trough + 1);
    CheckResult r = base;
    r.measured = pw;
    r.threshold = double(mT.peakLastWeek);
    if (peak + 1 < mT.peakFirstWeek || peak + 1 > mT.peakLastWeek)
    {
        return Finish(r, CheckState::Fail, "smoothed temperature peaks in week %.0f, outside %.0f-%.0f", pw, double(mT.peakFirstWeek),
                      double(mT.peakLastWeek));
    }
    if (trough + 1 < mT.troughFirstWeek || trough + 1 > mT.troughLastWeek)
    {
        return Finish(r, CheckState::Fail, "smoothed temperature bottoms in week %.0f, outside %.0f-%.0f", tw, double(mT.troughFirstWeek),
                      double(mT.troughLastWeek));
    }
    return Finish(r, CheckState::Pass, "smoothed temperature peaks in week %.0f and bottoms in week %.0f", pw, tw);
}

// ---- temp_smooth -------------------------------------------------------------------------------------------------

CheckRequirements T4TempSmooth::Requirements() const { return OneLayer(WeatherLayer::Temperature, mT.yearWeeks); }

CheckResult T4TempSmooth::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    const CheckResult base = BaseResult(*this);
    CheckResult early;
    if (!Ready(base, primary, mT.yearWeeks, early)) { return early; }
    const std::vector<double> s = SmoothedGlobal(primary, WeatherLayer::Temperature, mT);
    // NaN steps compare false both ways and would count as zero direction changes: a non-finite curve is a sim fault, not smooth.
    for (uint32_t i = 0; i < s.size(); ++i)
    {
        if (!std::isfinite(s[i]))
        {
            return Finish(base, CheckState::Fail, "smoothed temperature is not finite in week %.0f", double(i + 1));
        }
    }
    const uint32_t changes = CountDirectionChanges(s.data(), static_cast<uint32_t>(s.size()), mT.directionEpsilon);
    CheckResult r = base;
    r.measured = double(changes);
    r.threshold = double(mT.maxDirectionChanges);
    if (changes <= mT.maxDirectionChanges)
    {
        return Finish(r, CheckState::Pass, "smoothed temperature has %.0f direction changes (at most %.0f)", double(changes),
                      double(mT.maxDirectionChanges));
    }
    return Finish(r, CheckState::Fail, "smoothed temperature has %.0f direction changes (at most %.0f)", double(changes),
                  double(mT.maxDirectionChanges));
}

// ---- winter_wetter -----------------------------------------------------------------------------------------------

CheckRequirements T4WinterWetter::Requirements() const { return OneLayer(WeatherLayer::Precipitation, mT.yearWeeks); }

CheckResult T4WinterWetter::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    const CheckResult base = BaseResult(*this);
    CheckResult early;
    if (!Ready(base, primary, mT.yearWeeks, early)) { return early; }
    const double winter = SeasonMean(primary, WeatherLayer::Precipitation, Season::Winter, mT);
    const double summer = SeasonMean(primary, WeatherLayer::Precipitation, Season::Summer, mT);
    CheckResult r = base;
    r.measured = winter - summer;
    r.threshold = 0.0;
    if (winter > summer)
    {
        return Finish(r, CheckState::Pass, "mean precipitation Winter %.5f > Summer %.5f", winter, summer);
    }
    return Finish(r, CheckState::Fail, "mean precipitation Winter %.5f is not above Summer %.5f", winter, summer);
}

// ---- melt_crossing -----------------------------------------------------------------------------------------------

CheckRequirements T4MeltCrossing::Requirements() const { return OneLayer(WeatherLayer::Temperature, mT.meltLastWeek); }

CheckResult T4MeltCrossing::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    const CheckResult base = BaseResult(*this);
    if (primary.WeekCount() < mT.meltLastWeek)
    {
        return Text(base, CheckState::Pending,
                    "trace has " + std::to_string(primary.WeekCount()) + " weeks, needs " + std::to_string(mT.meltLastWeek));
    }
    const auto& terrain = primary.Terrain();
    const uint32_t n = terrain.width * terrain.height;
    if (primary.World().CellCount() != n) { return Text(base, CheckState::InvalidWorld, "terrain size does not match the trace"); }
    Dia::Core::Containers::DynamicArray<uint32_t> mountain;
    mountain.Reserve(n);
    for (uint32_t c = 0; c < n; ++c)
    {
        if (terrain.waterSource[c] != WaterSource::None) { continue; }
        if (terrain.elevation[c] >= mT.mountainElevation) { mountain.Add(c); }
    }
    if (mountain.Size() == 0)
    {
        return Text(base, CheckState::InvalidWorld, "no mountain cells (land with elevation >= mountainElevation): the mountain band is empty");
    }
    const double threshold = double(primary.Parameters().meltThreshold);
    bool seenBelow = false;
    int crossedBelowWeek = 0, crossedAboveWeek = 0;
    double last = 0.0;
    for (uint32_t w = 1; w <= mT.meltLastWeek; ++w)
    {
        last = MeanOverCells(primary, IdOf(WeatherLayer::Temperature), w, mountain);
        if (last < threshold && !seenBelow) { seenBelow = true; crossedBelowWeek = int(w); }
        else if (last > threshold && seenBelow && crossedAboveWeek == 0) { crossedAboveWeek = int(w); }
    }
    CheckResult r = base;
    r.measured = last;
    r.threshold = threshold;
    if (crossedAboveWeek != 0)
    {
        return Finish(r, CheckState::Pass, "mountain mean temperature below the melt threshold %.4f in week %.0f and above it in week %.0f",
                      threshold, double(crossedBelowWeek), double(crossedAboveWeek));
    }
    return Finish(r, CheckState::Fail,
                  "mountain mean temperature never crosses the melt threshold %.4f from below to above in weeks 1-%.0f (last value %.4f)",
                  threshold, double(mT.meltLastWeek), last);
}

// ---- winter_summer_ratio -----------------------------------------------------------------------------------------

CheckRequirements T4WinterSummerRatio::Requirements() const { return OneLayer(WeatherLayer::Precipitation, mT.yearWeeks); }

CheckResult T4WinterSummerRatio::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    const CheckResult base = BaseResult(*this);
    CheckResult early;
    if (!Ready(base, primary, mT.yearWeeks, early)) { return early; }
    const double winter = SeasonMean(primary, WeatherLayer::Precipitation, Season::Winter, mT);
    const double summer = SeasonMean(primary, WeatherLayer::Precipitation, Season::Summer, mT);
    if (!(summer > 0.0))
    {
        return Text(base, CheckState::InvalidWorld, "Summer precipitation is zero: the Winter/Summer ratio is undefined");
    }
    CheckResult r = base;
    r.measured = winter / summer;
    r.threshold = mT.winterSummerRatio;
    if (r.measured >= mT.winterSummerRatio)
    {
        return Finish(r, CheckState::Pass, "Winter/Summer precipitation ratio %.3f (Winter %.5f, Summer %.5f)", r.measured, winter, summer);
    }
    return Finish(r, CheckState::MagnitudeMiss, "Winter/Summer precipitation ratio %.3f is below the default (Winter %.5f, Summer %.5f)",
                  r.measured, winter, summer);
}

namespace ChecksT4 {

const std::vector<const ICheck*>& All()
{
    static const T4TempExtremes extremes;
    static const T4TempSmooth smooth;
    static const T4WinterWetter wetter;
    static const T4MeltCrossing melt;
    static const T4WinterSummerRatio ratio;
    static const std::vector<const ICheck*> all = {&extremes, &smooth, &wetter, &melt, &ratio};
    return all;
}

}  // namespace ChecksT4
}  // namespace WeatherTestbed
}  // namespace CoW
