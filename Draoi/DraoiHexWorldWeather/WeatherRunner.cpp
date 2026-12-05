#include <DraoiHexWorldWeather/WeatherRunner.h>

#include <DiaObservation/Log/DiaLog.h>

namespace Draoi {
namespace HexWorld {
namespace Weather {

namespace
{
    // The calendar of the CoW game (13 weeks a season, 4 seasons); the library has no calendar of its own.
    constexpr uint64_t kWeeksPerSeasonLocal = 13;
    constexpr uint64_t kSeasonsPerYearLocal = 4;
    constexpr uint64_t kWeeksPerYearLocal = kWeeksPerSeasonLocal * kSeasonsPerYearLocal;

    Season SeasonOfWeek(uint64_t week) { return static_cast<Season>((week / kWeeksPerSeasonLocal) % kSeasonsPerYearLocal); }
    uint32_t WeekOfYear(uint64_t week) { return static_cast<uint32_t>(week % kWeeksPerYearLocal); }

    float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
}

void WeatherRunner::Fail()
{
    mReady = false;
    mStartColdness.RemoveAll();
    mStartMask.RemoveAll();
}

// Both values are read from the initial state, before week 1: Coldness at the freeze day, and the Summer target plus the
// cycle temperature offset at the freeze day against the melt threshold (the pass-1 formula, Clamp01(baseline + offset)).
void WeatherRunner::ComputeStartValues(const WeatherParameters& params, const SeasonalBaselineInput* baseline)
{
    const WeatherTerrain& terrain = mSim->Terrain();
    const uint32_t n = terrain.width * terrain.height;
    mStartColdness.RemoveAll();
    mStartMask.RemoveAll();
    mStartColdness.Reserve(n);
    mStartMask.Reserve(n);

    ClimateOffsets offsets;
    const bool haveClimate = mClimate != nullptr && mClimate->GetCellCount() == n;
    if (haveClimate)
    {
        offsets.Resize(n);
        mClimate->Evaluate(mFreezeDay, offsets);
    }
    Dia::Core::Containers::DynamicArray<float> summer;
    ResolveSeasonBaseline(Season::Summer, terrain, params, *mRegistry, baseline, summer);

    for (uint32_t c = 0; c < n; ++c)
    {
        mStartColdness.Add(haveClimate ? mClimate->Coldness(c, mFreezeDay) : 0.0f);
        const float offset = (haveClimate && offsets.active) ? offsets.tempOffset[c] : 0.0f;
        const float target = SeasonalTargetTemperature(Clamp01(summer[c] + offset), terrain.latitude[c],
                                                       params.latitudeCoolingFactor, terrain.elevation[c], params.lapseRate);
        mStartMask.Add(target < params.meltThreshold ? uint8_t(1) : uint8_t(0));
    }
}

bool WeatherRunner::Start(const WeatherTerrain& terrain, const WeatherParameters& params, const SeasonalBaselineInput* baseline,
                          uint32_t spinupWeeks, Dia::ParallelExecutor::IParallelExecutor& executor, uint32_t startWeekOffset,
                          const ClimateCycles* climate, uint64_t climateFreezeDay, SpinUpProgressFn spinupProgress,
                          void* progressContext)
{
    Fail();
    if (!mSim->Initialise(terrain, params, *mRegistry, baseline))
    {
        DIA_LOG_WARNING("Weather", "WeatherRunner: Start rejected, the simulation could not be initialised");
        return false;
    }
    mClimate = climate;
    mStartWeekOffset = startWeekOffset;
    mFreezeDay = climateFreezeDay;
    mSim->SetClimate(climate);
    ComputeStartValues(params, baseline);

    const HydrologyInputs noHydro;
    const InfluenceSnapshot noInfluences;
    if (spinupProgress != nullptr && !spinupProgress(progressContext, 0))
    {
        DIA_LOG_WARNING("Weather", "WeatherRunner: spin-up cancelled before week 1 of %u", static_cast<unsigned>(spinupWeeks));
        Fail();
        return false;
    }
    for (uint32_t week = 0; week < spinupWeeks; ++week)
    {
        const uint64_t calendarWeek = static_cast<uint64_t>(startWeekOffset) + week;
        mSim->Step(params, SeasonOfWeek(calendarWeek), WeekOfYear(calendarWeek), *mRegistry, baseline, noHydro, noInfluences,
                  executor, climateFreezeDay);
        if (spinupProgress != nullptr && !spinupProgress(progressContext, week + 1))
        {
            DIA_LOG_WARNING("Weather", "WeatherRunner: spin-up cancelled after week %u of %u", static_cast<unsigned>(week + 1),
                            static_cast<unsigned>(spinupWeeks));
            Fail();
            return false;
        }
    }
    mReady = true;
    return true;
}

bool WeatherRunner::StepWeek(uint64_t evalDay, const WeatherParameters& params, const HydrologyInputs& hydro,
                             const InfluenceSnapshot& influences, Dia::ParallelExecutor::IParallelExecutor& executor,
                             const SeasonalBaselineInput* baseline)
{
    if (!mReady)
    {
        DIA_LOG_WARNING("Weather", "WeatherRunner: StepWeek ignored, the runner is not started");
        return false;
    }
    const uint64_t calendarWeek = static_cast<uint64_t>(mStartWeekOffset) + mSim->GetCommittedWeek();
    mSim->Step(params, SeasonOfWeek(calendarWeek), WeekOfYear(calendarWeek), *mRegistry, baseline, hydro, influences, executor,
              evalDay);
    return true;
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
