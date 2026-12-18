#include <World/Hydrology/Debug/HydrologyObservation.h>

#include <World/Hydrology/HydrologyCause.h>
#include <World/Hydrology/HydrologyStage.h>

#include <DiaObservation/Log/DiaLog.h>

#include <algorithm>
#include <cmath>

namespace CoW {
namespace Hydrology {

namespace
{
    constexpr const char* kNonFiniteReason = "non_finite_total";
    constexpr uint32_t kNonFiniteCause = static_cast<uint32_t>(CauseCode::kNonFiniteTotal);

    double OutSum(const Draoi::HexWorld::Hydrology::WaterTotals& t) { return t.seaOut + t.etOut + t.drawOut + t.basinEvapOut; }
}

bool YearWarnThrottle::Admit(uint64_t week, uint32_t& suppressed)
{
    if (mHaveEmitted && week < mLastEmitWeek) { Reset(); }   // the clock went back: a load or a new world
    if (mHaveEmitted && week - mLastEmitWeek < kWeeksPerYear)
    {
        ++mSuppressed;
        suppressed = 0;
        return false;
    }
    suppressed = mSuppressed;
    mSuppressed = 0;
    mHaveEmitted = true;
    mLastEmitWeek = week;
    return true;
}

void YearWarnThrottle::Reset()
{
    mHaveEmitted = false;
    mLastEmitWeek = 0;
    mSuppressed = 0;
}

HydrologyObservation::HydrologyObservation(HydrologyStage& stage) : mStage(stage) {}

void HydrologyObservation::SetBalanceTolerance(float tolerance)
{
    if (std::isfinite(tolerance) && tolerance > 0.0f) { mTolerance = tolerance; }
}

bool HydrologyObservation::AllFinite(const Draoi::HexWorld::Hydrology::WaterTotals& t)
{
    const double values[] = { t.in, t.seaOut, t.etOut, t.drawOut, t.drawUnmet, t.basinEvapOut, t.fixedLakeMakeup, t.storage, t.error,
                              t.soilStore, t.groundStore, t.surfaceStore, t.riverStore, t.basinStore, t.iceStore, t.glacierStore };
    for (double v : values)
    {
        if (!std::isfinite(v)) { return false; }
    }
    return true;
}

bool HydrologyObservation::OverTolerance(const Draoi::HexWorld::Hydrology::WaterTotals& t, double tolerance)
{
    const double scale = std::max(std::max(t.in, OutSum(t)), 1.0);
    return std::fabs(t.error) > tolerance * scale;
}

WeekVerdict HydrologyObservation::OnCommit(const Draoi::HexWorld::Hydrology::WaterTotals& totals, uint64_t week)
{
    if (!AllFinite(totals))
    {
        if (!mNonFinite && !mStage.IsFaulted())
        {
            mNonFinite = true;
            mStage.FailStage(kNonFiniteReason, kNonFiniteCause);
            DIA_LOG_ERROR(kLogChannel, "HYD: non-finite water total at week %llu (error %g, storage %g); stage Failing",
                          static_cast<unsigned long long>(week), totals.error, totals.storage);
        }
        return WeekVerdict::kNonFinite;
    }
    if (mNonFinite)
    {
        mNonFinite = false;
        mStage.RecoverStage(kNonFiniteCause);
        DIA_LOG_INFO(kLogChannel, "HYD: water totals finite again at week %llu; non-finite fault cleared", static_cast<unsigned long long>(week));
    }

    uint32_t suppressed = 0;
    const bool breached = OverTolerance(totals, static_cast<double>(mTolerance));
    if (breached && mBreachThrottle.Admit(week, suppressed))
    {
        DIA_LOG_WARNING(kLogChannel, "HYD: water balance error %g over tolerance %g (relative) at week %llu (%u suppressed since the last warning)",
                        totals.error, static_cast<double>(mTolerance), static_cast<unsigned long long>(week), static_cast<unsigned>(suppressed));
    }
    if (totals.drawUnmet > 0.0 && mUnmetThrottle.Admit(week, suppressed))
    {
        DIA_LOG_WARNING(kLogChannel, "HYD: unmet water draws %g at week %llu (%u suppressed since the last warning)",
                        totals.drawUnmet, static_cast<unsigned long long>(week), static_cast<unsigned>(suppressed));
    }
    mBalanceBreached = breached;
    Refresh();
    return breached ? WeekVerdict::kOverTolerance : WeekVerdict::kClean;
}

void HydrologyObservation::ReportCommandRegistrationFailure(const char* entry)
{
    mCommandsFailed = true;
    mFailedEntry = entry != nullptr ? entry : "";
    Refresh();
}

void HydrologyObservation::ClearCommandRegistrationFailure()
{
    mCommandsFailed = false;
    mFailedEntry.clear();
    Refresh();
}

void HydrologyObservation::ResetWorld()
{
    mBreachThrottle.Reset();
    mUnmetThrottle.Reset();
    mBalanceBreached = false;
    Refresh();
}

// Registration failure outranks a balance breach (it needs a person); with neither active only a cause we set is cleared.
void HydrologyObservation::Refresh()
{
    if (mCommandsFailed)
    {
        mStage.ReportDegradedCause(mFailedEntry.c_str());
        mReportedDegraded = true;
    }
    else if (mBalanceBreached)
    {
        mStage.ReportDegradedCause(kCauseBalanceOverTolerance);
        mReportedDegraded = true;
    }
    else if (mReportedDegraded)
    {
        mReportedDegraded = false;
        mStage.ClearDegradedCause();
    }
}

}  // namespace Hydrology
}  // namespace CoW
