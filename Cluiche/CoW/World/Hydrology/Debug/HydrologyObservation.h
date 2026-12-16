// A5 hydrology debug (Feature 5, task 27): the health mapping and the throttled `HYD` Warnings of the observation code, on top
// of the stage's base reporter (WorldStepStageBase::ReportDegradedCause / FailStage). Runs on SimPU once per applied commit.
//   |error| > tolerance * max(in, out, 1)   -> Degraded `balance_over_tolerance`; a clean week clears it
//   any total NaN or infinite                -> Failing (FailStage, CauseCode::kNonFiniteTotal); a clean week recovers it
//   command registration failure             -> Degraded naming the entry that was refused (until it is cleared)
// Warnings (balance breach, unmet draws) are emitted at most once per simulated year (52 weeks) per cause; the next emission
// states how many were suppressed.
// Spec: hydrology-debug.md ("Instrumentation", AC 30, 31).
#pragma once

#include <DraoiHexWorldHydrology/WaterInput.h>

#include <cstdint>
#include <string>

namespace CoW {
namespace Hydrology {

class HydrologyStage;

// What the week looked like to the observation code.
enum class WeekVerdict : uint8_t { kClean, kOverTolerance, kNonFinite };

// At most one admission per simulated year, counting the suppressed ones in between.
class YearWarnThrottle
{
public:
    static constexpr uint64_t kWeeksPerYear = 52;
    // true = emit now; `suppressed` is how many calls were swallowed since the previous emission. A week earlier than the last
    // emission (a load or a new world) starts over.
    bool Admit(uint64_t week, uint32_t& suppressed);
    void Reset();

private:
    bool mHaveEmitted = false;
    uint64_t mLastEmitWeek = 0;
    uint32_t mSuppressed = 0;
};

class HydrologyObservation
{
public:
    // `stage` is borrowed and must outlive this object (health is reported on it).
    explicit HydrologyObservation(HydrologyStage& stage);

    // Relative weekly balance tolerance (HydroEventConfig::balanceTolerance). Non-finite or <= 0 is ignored.
    void SetBalanceTolerance(float tolerance);
    float BalanceTolerance() const { return mTolerance; }

    static bool AllFinite(const Draoi::HexWorld::Hydrology::WaterTotals& totals);
    static bool OverTolerance(const Draoi::HexWorld::Hydrology::WaterTotals& totals, double tolerance);

    // Once per applied commit with the committed week's totals.
    WeekVerdict OnCommit(const Draoi::HexWorld::Hydrology::WaterTotals& totals, uint64_t week);

    // The command set could not be registered: Degraded naming `entry`. Cleared by ClearCommandRegistrationFailure.
    void ReportCommandRegistrationFailure(const char* entry);
    void ClearCommandRegistrationFailure();
    bool CommandRegistrationFailed() const { return mCommandsFailed; }

    // A new world: the Warning throttles start over and a breach is forgotten (the next commit re-evaluates).
    void ResetWorld();

private:
    void Refresh();   // pushes the strongest active Degraded cause to the stage, or clears ours

    HydrologyStage& mStage;
    float mTolerance = 1e-4f;
    bool mBalanceBreached = false;
    bool mNonFinite = false;          // we raised the Failing fault
    bool mCommandsFailed = false;
    bool mReportedDegraded = false;   // we set a Degraded cause and have not cleared it
    std::string mFailedEntry;
    YearWarnThrottle mBreachThrottle;
    YearWarnThrottle mUnmetThrottle;
};

}  // namespace Hydrology
}  // namespace CoW
