#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT7.h>

#include <Shared/Weather/WeatherTestbed/WeatherTestbedAggregates.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedHelpers.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedReopen.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

namespace CoW {
namespace WeatherTestbed {

namespace {

using namespace Draoi::HexWorld::SimRunner;

constexpr double kVarianceEpsilon = 1e-18;   // a series whose sum of squared deviations is at or below this is constant

CheckResult BaseResult(const ICheck& c)
{
    CheckResult r;
    r.id = c.Id();
    r.test = c.Test();
    r.kind = c.Kind();
    r.measured = std::numeric_limits<double>::quiet_NaN();
    return r;
}

CheckResult Message(CheckResult r, CheckState state, const char* text)
{
    r.state = state;
    r.detail.SetText(text);
    return r;
}

CheckRequirements PrecipitationRequirements(const T7Thresholds& t)
{
    CheckRequirements r;
    r.layers.Add(IdOf(WeatherLayer::Precipitation));
    r.minWeeks = t.years * t.weeksPerYear;
    r.firstWeek = 1;
    r.needsComparison = false;
    return r;
}

// Null when ready; otherwise the Pending reason.
const char* NotReadyReason(const IWeatherTrace& t, uint32_t minWeeks)
{
    if (t.WeekCount() < minWeeks) { return "the trace is shorter than the years this check compares"; }
    const LayerId layer = IdOf(WeatherLayer::Precipitation);
    for (uint32_t w = 1; w <= minWeeks; ++w)
    {
        if (!t.Has(layer, w)) { return "weather.precipitation is missing in at least one week"; }
    }
    return nullptr;
}

// MeanGlobal precipitation per week of the first years*weeksPerYear weeks, ascending.
std::vector<double> WeeklyMeans(const IWeatherTrace& t, uint32_t weeks)
{
    std::vector<double> v;
    v.reserve(weeks);
    const LayerId layer = IdOf(WeatherLayer::Precipitation);
    for (uint32_t w = 1; w <= weeks; ++w) { v.push_back(MeanGlobal(t, layer, w)); }
    return v;
}

// True (and the 1-based week) when a weekly mean is NaN or infinite.
bool FirstNonFiniteWeek(const std::vector<double>& weekly, uint32_t& week)
{
    for (uint32_t i = 0; i < weekly.size(); ++i)
    {
        if (!std::isfinite(weekly[i])) { week = i + 1; return true; }
    }
    return false;
}

}  // namespace

// ---- years_differ ------------------------------------------------------------------------------------------------

CheckRequirements T7YearsDiffer::Requirements() const { return PrecipitationRequirements(mT); }

CheckResult T7YearsDiffer::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    CheckResult base = BaseResult(*this);
    base.threshold = mT.minRelativeDifference;
    const uint32_t weeks = mT.years * mT.weeksPerYear;
    if (const char* why = NotReadyReason(primary, weeks)) { return Message(base, CheckState::Pending, why); }
    if (primary.World().CellCount() == 0) { return Message(base, CheckState::InvalidWorld, "the world has no cells"); }
    const std::vector<double> weekly = WeeklyMeans(primary, weeks);
    uint32_t badWeek = 0;
    if (FirstNonFiniteWeek(weekly, badWeek))
    {
        char buf[96];
        std::snprintf(buf, sizeof(buf), "global mean precipitation is not finite in week %u", badWeek);
        return Message(base, CheckState::Fail, buf);   // reopenSection stays empty, as for every years_differ fail
    }
    std::vector<double> annual(mT.years, 0.0);
    for (uint32_t y = 0; y < mT.years; ++y)
    {
        for (uint32_t w = 0; w < mT.weeksPerYear; ++w) { annual[y] += weekly[y * mT.weeksPerYear + w]; }
    }
    // Relative difference of a pair is |a - b| / max(a, b); a pair whose larger value is zero differs by 0.
    double largest = 0.0;
    for (uint32_t i = 0; i < mT.years; ++i)
    {
        for (uint32_t j = i + 1; j < mT.years; ++j)
        {
            const double hi = std::max(annual[i], annual[j]);
            const double rel = hi > 0.0 ? std::fabs(annual[i] - annual[j]) / hi : 0.0;
            largest = std::max(largest, rel);
        }
    }
    base.measured = largest;
    char buf[256];
    if (largest >= mT.minRelativeDifference)
    {
        std::snprintf(buf, sizeof(buf), "the largest pairwise annual precipitation difference is %.4f%% (needs %.4f%%)", largest * 100.0,
                      mT.minRelativeDifference * 100.0);
        base.state = CheckState::Pass;
    }
    else
    {
        std::snprintf(buf, sizeof(buf),
                      "the largest pairwise annual precipitation difference is %.4f%% (needs %.4f%%): goes to the user: add a forcing, accept periodic weather, or drop the test",
                      largest * 100.0, mT.minRelativeDifference * 100.0);
        base.state = CheckState::Fail;   // reopenSection stays empty: WeatherTestbed never invents variability
    }
    base.detail.SetText(buf);
    return base;
}

// ---- seasonal_shape ----------------------------------------------------------------------------------------------

CheckRequirements T7SeasonalShape::Requirements() const { return PrecipitationRequirements(mT); }

CheckResult T7SeasonalShape::EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace*, const CheckInputs&) const
{
    CheckResult base = BaseResult(*this);
    base.threshold = mT.minSeasonCorrelation;
    const uint32_t weeks = mT.years * mT.weeksPerYear;
    if (const char* why = NotReadyReason(primary, weeks)) { return Message(base, CheckState::Pending, why); }
    if (primary.World().CellCount() == 0) { return Message(base, CheckState::InvalidWorld, "the world has no cells"); }
    const std::vector<double> weekly = WeeklyMeans(primary, weeks);
    uint32_t badWeek = 0;
    if (FirstNonFiniteWeek(weekly, badWeek))
    {
        char buf[96];
        std::snprintf(buf, sizeof(buf), "global mean precipitation is not finite in week %u", badWeek);
        CheckResult bad = Message(base, CheckState::Fail, buf);
        bad.reopenSection.SetText(Reopen::kA4S3);
        return bad;
    }

    constexpr uint32_t kSeasons = 4;
    std::vector<double> season(size_t(mT.years) * kSeasons, 0.0);
    uint32_t count[kSeasons] = {0, 0, 0, 0};
    for (uint32_t y = 0; y < mT.years; ++y)
    {
        for (uint32_t w = 0; w < mT.weeksPerYear; ++w)
        {
            Draoi::HexWorld::Weather::Season s;
            if (!SeasonOfWeek(w + 1, s)) { continue; }
            season[y * kSeasons + uint32_t(s)] += weekly[y * mT.weeksPerYear + w];
            if (y == 0) { ++count[uint32_t(s)]; }
        }
    }
    for (uint32_t y = 0; y < mT.years; ++y)
    {
        for (uint32_t s = 0; s < kSeasons; ++s) { season[y * kSeasons + s] /= double(std::max(count[s], 1u)); }
    }
    double pattern[kSeasons] = {0, 0, 0, 0};
    for (uint32_t s = 0; s < kSeasons; ++s)
    {
        for (uint32_t y = 0; y < mT.years; ++y) { pattern[s] += season[y * kSeasons + s]; }
        pattern[s] /= double(mT.years);
    }
    double patternMean = 0.0;
    for (uint32_t s = 0; s < kSeasons; ++s) { patternMean += pattern[s]; }
    patternMean /= double(kSeasons);
    double patternSS = 0.0;
    for (uint32_t s = 0; s < kSeasons; ++s) { patternSS += (pattern[s] - patternMean) * (pattern[s] - patternMean); }

    // Pearson r is undefined for a constant series (the pattern or any year): that is InvalidWorld, not Fail.
    double worst = std::numeric_limits<double>::infinity();
    uint32_t worstYear = 0;
    for (uint32_t y = 0; y < mT.years; ++y)
    {
        double mean = 0.0;
        for (uint32_t s = 0; s < kSeasons; ++s) { mean += season[y * kSeasons + s]; }
        mean /= double(kSeasons);
        double sxx = 0.0, sxy = 0.0;
        for (uint32_t s = 0; s < kSeasons; ++s)
        {
            const double dx = season[y * kSeasons + s] - mean;
            sxx += dx * dx;
            sxy += dx * (pattern[s] - patternMean);
        }
        if (sxx <= kVarianceEpsilon || patternSS <= kVarianceEpsilon)
        {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "seasonal precipitation is constant (%s), so the correlation is undefined; year %u",
                          patternSS <= kVarianceEpsilon ? "the mean pattern" : "that year", y + 1u);
            return Message(base, CheckState::InvalidWorld, buf);
        }
        const double r = sxy / std::sqrt(sxx * patternSS);
        if (r < worst) { worst = r; worstYear = y; }
    }
    base.measured = worst;
    char buf[256];
    const bool pass = worst >= mT.minSeasonCorrelation;
    std::snprintf(buf, sizeof(buf), "lowest seasonal correlation with the %u-year mean pattern is r = %.4f (year %u); needs r >= %.2f",
                  mT.years, worst, worstYear + 1u, mT.minSeasonCorrelation);
    base.state = pass ? CheckState::Pass : CheckState::Fail;
    base.detail.SetText(buf);
    if (!pass) { base.reopenSection.SetText(Reopen::kA4S3); }
    return base;
}

namespace ChecksT7 {

const std::vector<const ICheck*>& All()
{
    static const T7YearsDiffer differ;
    static const T7SeasonalShape shape;
    static const std::vector<const ICheck*> all = {&differ, &shape};
    return all;
}

}  // namespace ChecksT7
}  // namespace WeatherTestbed
}  // namespace CoW
