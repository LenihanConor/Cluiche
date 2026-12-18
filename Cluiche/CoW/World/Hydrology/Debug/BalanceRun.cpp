#include <World/Hydrology/Debug/BalanceRun.h>

#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorldHydrology/WaterInput.h>

#include <cmath>

namespace CoW::Hydrology {

namespace {
BalanceRunResult Fail(const char* field, const char* error)
{
    BalanceRunResult r;
    r.field = field;
    r.error = error;
    return r;
}
}

BalanceRunResult RunBalance(const Draoi::HexWorld::Hydrology::HydrologySimulation& sim,
                            const Draoi::HexWorld::Hydrology::HydrologyParameters& params,
                            uint32_t weeks, const BalanceRunInput& input)
{
    using namespace Draoi::HexWorld::Hydrology;
    // Copies the whole simulation and steps it up to 4 weeks serially, per command.
    DIA_PROFILE_SCOPE("RunBalance", Dia::Observation::Profile::Category::kNone);
    if (weeks < kBalanceRunMinWeeks || weeks > kBalanceRunMaxWeeks)
        return Fail("weeks", "weeks: must be 1 to 4");
    if (!sim.IsInitialised())
        return Fail("simulation", "simulation: hydrology is not initialised");

    const uint32_t cells = sim.Fields().CellCount();
    FixedWaterInput driver(cells);
    if (!driver.SetConstant(input.waterToGround, input.temperature))
        return Fail("input", "input: water must be finite and not negative, temperature finite in 0 to 1");

    // Implicit member-wise copy: the simulation is plain value data (arrays, vectors, scratch), no pointers into itself.
    // Cost: one allocation per array, once per command, which is acceptable for a rare debug query (D8c).
    HydrologySimulation copy(sim);
    Dia::ParallelExecutor::SerialExecutor executor;

    BalanceRunResult r;
    r.weeks = weeks;
    for (uint32_t k = 0; k < weeks; ++k)
    {
        copy.Step(params, driver.ForWeek(k), executor);
        const WaterTotals& t = copy.LastTotals();
        r.weekError[k] = t.error;
        const double a = std::fabs(t.error);
        if (a > r.worstError) r.worstError = a;
        if (k + 1 == weeks) r.finalStores = WaterByStore::FromTotals(t);
    }
    r.ok = true;
    r.field = "";
    r.error = "";
    return r;
}

} // namespace CoW::Hydrology
