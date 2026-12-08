#include <Shared/Weather/WeatherTestbed/WeatherTestbedRunTable.h>

#include <Shared/Weather/WeatherTestbed/WeatherTestbedWeatherChecks.h>

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherSetup.h>

namespace CoW {
namespace WeatherTestbed {

namespace SR = Draoi::HexWorld::SimRunner;
namespace SRW = Draoi::HexWorld::SimRunner::Weather;

namespace {

SR::RunSpec MakeRun(const char* id, const char* world, uint32_t spinUp, uint32_t weeks, SR::ExecutorKind executor)
{
    SR::RunSpec run;
    run.id.SetText(id);
    run.world = Dia::Core::StringCRC(world);
    run.spinUpWeeks = spinUp;
    run.weeks = weeks;
    run.executor = executor;
    return run;
}

// The run whose trace is the check's primary, and (when the check compares two runs) the comparison run.
struct FeedRuns
{
    const char* primary;
    const char* comparison;   // null when the check reads one run
};

FeedRuns FeedRunsOf(const SR::ICheck& check)
{
    switch (check.Test())
    {
    case 1:
    case 4:
    case 5: return {"R1", nullptr};
    case 2: return {"R5a", check.Requirements().needsComparison ? "R5b" : nullptr};
    case 3: return {"R4", nullptr};
    case 6: return {"R6", nullptr};
    case 7: return {"R7", nullptr};
    case 8: return {"R1", "R3"};   // edge inflow on (R1) against off (R3)
    case 9: return {"R1", "R2"};   // capped against the reverse-order executor
    default: return {nullptr, nullptr};
    }
}

}  // namespace

SR::RunPlan BuildRunPlan(uint32_t stormCell)
{
    SR::RunPlan plan;

    plan.AddRun(MakeRun("R1", kWorldCoastRange, kSpinUpWeeks, 65, SR::ExecutorKind::Capped));
    plan.AddRun(MakeRun("R2", kWorldCoastRange, kSpinUpWeeks, 65, SR::ExecutorKind::ReverseOrder7));

    SR::RunSpec r3 = MakeRun("R3", kWorldCoastRange, kSpinUpWeeks, 52, SR::ExecutorKind::Capped);
    r3.setup.Add(SRW::MakeSetParameter("boundary.edge_inflow", 0.0));   // from the start, including spin-up
    plan.AddRun(r3);

    SR::RunSpec r4 = MakeRun("R4", kWorldCoastRange, kSpinUpWeeks, static_cast<uint32_t>(kStormHoldWeeks) + 20u, SR::ExecutorKind::Capped);
    r4.setup.Add(SRW::MakeStormForcing(stormCell, kStormIntensity, kStormHoldWeeks));
    plan.AddRun(r4);

    SR::RunSpec r5a = MakeRun("R5a", kWorldCoastRange, 0, 13, SR::ExecutorKind::Capped);
    r5a.setup.Add(SRW::MakeApplyPreset("rain_shadow"));
    plan.AddRun(r5a);
    SR::RunSpec r5b = MakeRun("R5b", kWorldCoastRange, 0, 13, SR::ExecutorKind::ReverseOrder7);
    r5b.setup.Add(SRW::MakeApplyPreset("rain_shadow"));
    plan.AddRun(r5b);

    SR::RunSpec r6 = MakeRun("R6", kWorldDryInterior, 0, 52, SR::ExecutorKind::Capped);
    r6.setup.Add(SRW::MakeApplyPreset("drought"));
    plan.AddRun(r6);

    plan.AddRun(MakeRun("R7", kWorldDryInterior, kSpinUpWeeks, 208, SR::ExecutorKind::Capped));

    for (const SR::ICheck* check : WeatherTestbedWeatherChecks::AllChecks())
    {
        const FeedRuns runs = FeedRunsOf(*check);
        if (runs.primary == nullptr) { continue; }
        SR::RunFeed feed;
        feed.check = check->Id();
        if (runs.comparison != nullptr)
        {
            feed.hasComparison = true;
            feed.comparisonOf.SetText(runs.comparison);
        }
        const int index = plan.FindRun(runs.primary);
        if (index >= 0) { plan.runs[static_cast<unsigned int>(index)].feeds.Add(feed); }
    }
    return plan;
}

void RegisterChecks(SR::CheckRegistry& registry)
{
    WeatherTestbedWeatherChecks::RegisterAll(registry);
}

}  // namespace WeatherTestbed
}  // namespace CoW
