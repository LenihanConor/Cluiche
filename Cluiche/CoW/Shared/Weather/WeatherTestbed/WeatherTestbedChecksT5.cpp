#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT5.h>

#include <Shared/Weather/WeatherTestbed/WeatherTestbedAggregates.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedReopen.h>

#include <DiaCore/Containers/Arrays/DynamicArray.h>

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

namespace CoW {
namespace WeatherTestbed {

namespace {

using namespace Draoi::HexWorld::SimRunner;
using Draoi::HexWorld::WaterSource;

CheckResult BaseResult(const ICheck& c)
{
    CheckResult r;
    r.id = c.Id();
    r.test = c.Test();
    r.kind = c.Kind();
    r.measured = std::numeric_limits<double>::quiet_NaN();
    return r;
}

CheckResult Finish(CheckResult r, CheckState state, const char* fmt, double a = 0.0, double b = 0.0, double c = 0.0, double d = 0.0, double e = 0.0)
{
    r.state = state;
    char buf[256];
    std::snprintf(buf, sizeof(buf), fmt, a, b, c, d, e);
    r.detail.SetText(buf);
    if (state == CheckState::Fail && r.kind == CheckKind::Hard) { r.reopenSection.SetText(Reopen::kA4S7); }
    return r;
}

CheckResult Text(CheckResult r, CheckState state, const std::string& text)
{
    r.state = state;
    r.detail.SetText(text.c_str());
    return r;
}

// Mountain = land (no water source) with elevation >= mountainElevation, ascending cell order.
struct Mountain
{
    Dia::Core::Containers::DynamicArray<uint32_t> cells;
    bool sizeMismatch = false;
};

void FindMountain(const IWeatherTrace& trace, float minElevation, Mountain& out)
{
    const auto& terrain = trace.Terrain();
    const uint32_t n = terrain.width * terrain.height;
    if (trace.World().CellCount() != n) { out.sizeMismatch = true; return; }
    out.cells.Reserve(n);
    for (uint32_t c = 0; c < n; ++c)
    {
        if (terrain.waterSource[c] != WaterSource::None) { continue; }
        if (terrain.elevation[c] >= minElevation) { out.cells.Add(c); }
    }
}

CheckRequirements SnowRequirements(const T5Thresholds& t, bool withWaterToGround, bool onlyWaterToGround)
{
    CheckRequirements r;
    if (!onlyWaterToGround) { r.layers.Add(IdOf(WeatherLayer::SnowPack)); }
    if (withWaterToGround) { r.layers.Add(IdOf(WeatherLayer::WaterToGround)); }
    r.minWeeks = t.springEndWeek;
    r.firstWeek = t.winterStartWeek;
    r.needsComparison = false;
    return r;
}

// Common preparation: weeks and mountain. Returns true when ready; otherwise `out` is the Pending / InvalidWorld result.
bool Prepare(const CheckResult& base, const IWeatherTrace& trace, const T5Thresholds& t, Mountain& m, CheckResult& out)
{
    if (trace.WeekCount() < t.springEndWeek)
    {
        out = Text(base, CheckState::Pending,
                   "trace has " + std::to_string(trace.WeekCount()) + " weeks, needs " + std::to_string(t.springEndWeek));
        return false;
    }
    FindMountain(trace, t.mountainElevation, m);
    if (m.sizeMismatch)
    {
        out = Text(base, CheckState::InvalidWorld, "terrain size does not match the trace");
        return false;
    }
    if (m.cells.Size() == 0)
    {
        out = Text(base, CheckState::InvalidWorld, "no mountain cells (land with elevation >= mountainElevation): the mountain band is empty");
        return false;
    }
    return true;
}

double MtnMean(const IWeatherTrace& trace, WeatherLayer layer, uint32_t week, const Mountain& m)
{
    return MeanOverCells(trace, IdOf(layer), week, m.cells);
}

// The melt peak: the first week with the highest mountain waterToGround mean over weeks winterStartWeek..springEndWeek.
uint32_t PeakWeek(const IWeatherTrace& trace, const T5Thresholds& t, const Mountain& m, double& peakValue)
{
    uint32_t best = t.winterStartWeek;
    peakValue = MtnMean(trace, WeatherLayer::WaterToGround, best, m);
    for (uint32_t w = t.winterStartWeek + 1; w <= t.springEndWeek; ++w)
    {
        const double v = MtnMean(trace, WeatherLayer::WaterToGround, w, m);
        if (v > peakValue) { peakValue = v; best = w; }
    }
    return best;
}

}  // namespace

// ---- snow_builds_winter ------------------------------------------------------------------------------------------

CheckRequirements T5SnowBuildsWinter::Requirements() const { return SnowRequirements(mT, false, false); }

CheckResult T5SnowBuildsWinter::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    const CheckResult base = BaseResult(*this);
    Mountain m;
    CheckResult early;
    if (!Prepare(base, primary, mT, m, early)) { return early; }
    const double a = MtnMean(primary, WeatherLayer::SnowPack, mT.winterStartWeek, m);
    const double b = MtnMean(primary, WeatherLayer::SnowPack, mT.winterEndWeek, m);
    CheckResult r = base;
    r.measured = b - a;
    r.threshold = 0.0;
    if (b > a)
    {
        return Finish(r, CheckState::Pass, "mountain snow built: %.4f at week %.0f vs %.4f at week %.0f", b, double(mT.winterEndWeek), a,
                      double(mT.winterStartWeek));
    }
    return Finish(r, CheckState::Fail, "mountain snow did not build: %.4f at week %.0f vs %.4f at week %.0f", b, double(mT.winterEndWeek), a,
                  double(mT.winterStartWeek));
}

// ---- snow_falls_spring -------------------------------------------------------------------------------------------

CheckRequirements T5SnowFallsSpring::Requirements() const { return SnowRequirements(mT, false, false); }

CheckResult T5SnowFallsSpring::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    const CheckResult base = BaseResult(*this);
    Mountain m;
    CheckResult early;
    if (!Prepare(base, primary, mT, m, early)) { return early; }
    const double a = MtnMean(primary, WeatherLayer::SnowPack, mT.winterEndWeek, m);
    const double b = MtnMean(primary, WeatherLayer::SnowPack, mT.springEndWeek, m);
    CheckResult r = base;
    r.measured = b - a;
    r.threshold = 0.0;
    if (b < a)
    {
        return Finish(r, CheckState::Pass, "mountain snow fell: %.4f at week %.0f vs %.4f at week %.0f", b, double(mT.springEndWeek), a,
                      double(mT.winterEndWeek));
    }
    return Finish(r, CheckState::Fail, "mountain snow did not fall: %.4f at week %.0f vs %.4f at week %.0f", b, double(mT.springEndWeek), a,
                  double(mT.winterEndWeek));
}

// ---- flood_follows_melt ------------------------------------------------------------------------------------------

CheckRequirements T5FloodFollowsMelt::Requirements() const { return SnowRequirements(mT, true, false); }

CheckResult T5FloodFollowsMelt::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    const CheckResult base = BaseResult(*this);
    Mountain m;
    CheckResult early;
    if (!Prepare(base, primary, mT, m, early)) { return early; }
    double peak = 0.0;
    const uint32_t week = PeakWeek(primary, mT, m, peak);
    CheckResult r = base;
    r.measured = double(week);
    r.threshold = double(mT.meltLastWeek);
    if (week < mT.meltFirstWeek || week > mT.meltLastWeek)
    {
        return Finish(r, CheckState::Fail, "mountain waterToGround peaks in week %.0f, outside the melt window %.0f-%.0f", double(week),
                      double(mT.meltFirstWeek), double(mT.meltLastWeek));
    }
    const double snowAtPeak = MtnMean(primary, WeatherLayer::SnowPack, week, m);
    const double snowAtEnd = MtnMean(primary, WeatherLayer::SnowPack, mT.winterEndWeek, m);
    const double wtgAtEnd = MtnMean(primary, WeatherLayer::WaterToGround, mT.winterEndWeek, m);
    if (!(snowAtPeak < snowAtEnd))
    {
        return Finish(r, CheckState::Fail, "peak week %.0f: mountain snow %.4f is not below week 52's %.4f", double(week), snowAtPeak,
                      snowAtEnd);
    }
    if (!(peak > wtgAtEnd))
    {
        return Finish(r, CheckState::Fail, "peak week %.0f: waterToGround %.4f does not exceed week 52's %.4f", double(week), peak, wtgAtEnd);
    }
    return Finish(r, CheckState::Pass, "peak week %.0f: waterToGround %.4f > week 52's %.4f, snow %.4f < week 52's %.4f", double(week), peak,
                  wtgAtEnd, snowAtPeak, snowAtEnd);
}

// ---- gw_peak_week ------------------------------------------------------------------------------------------------

CheckRequirements T5GwPeakWeek::Requirements() const { return SnowRequirements(mT, true, true); }

CheckResult T5GwPeakWeek::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    const CheckResult base = BaseResult(*this);
    Mountain m;
    CheckResult early;
    if (!Prepare(base, primary, mT, m, early)) { return early; }
    double peak = 0.0;
    const uint32_t week = PeakWeek(primary, mT, m, peak);
    CheckResult r = base;
    r.measured = double(week);
    r.threshold = double(mT.meltLastWeek);   // the window is [meltFirstWeek, meltLastWeek]; a week inside it passes
    if (week >= mT.meltFirstWeek && week <= mT.meltLastWeek)
    {
        return Finish(r, CheckState::Pass, "mountain waterToGround melt peak in week %.0f (value %.4f), inside Spring %.0f-%.0f", double(week),
                      peak, double(mT.meltFirstWeek), double(mT.meltLastWeek));
    }
    return Finish(r, CheckState::MagnitudeMiss, "mountain waterToGround melt peak in week %.0f (value %.4f), outside Spring %.0f-%.0f",
                  double(week), peak, double(mT.meltFirstWeek), double(mT.meltLastWeek));
}

namespace ChecksT5 {

const std::vector<const ICheck*>& All()
{
    static const T5SnowBuildsWinter builds;
    static const T5SnowFallsSpring falls;
    static const T5FloodFollowsMelt flood;
    static const T5GwPeakWeek gw;
    static const std::vector<const ICheck*> all = {&builds, &falls, &flood, &gw};
    return all;
}

}  // namespace ChecksT5
}  // namespace WeatherTestbed
}  // namespace CoW
