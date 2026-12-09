// A4 weather runner: owns a WeatherSimulation, runs the frozen-climate spin-up and exposes the start values A5 seeds from.
// Plain library class: no module, no scheduler, state in / state out. The caller picks the thread and the executor.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/climate-cycles.md (Frozen phase, WeatherRunner additions, AC 28 to 31b)
#pragma once

#include <DiaParallelExecutor/IParallelExecutor.h>
#include <DraoiHexWorldWeather/ClimateCycles.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

#include <cstdint>

namespace Draoi {
namespace HexWorld {
namespace Weather {

class WeatherRunner
{
public:
    // Called with the number of spin-up weeks completed: once before the first week (0), then after each week (1..N).
    // Return false to cancel. Also the progress hook. A null function is never called.
    typedef bool (*SpinUpProgressFn)(void* context, uint32_t weeksDone);

    // `registry` is not owned and must outlive the runner.
    explicit WeatherRunner(const BiomeRegistry& registry) : mRegistry(&registry), mSim(&mOwnedSim) {}

    // Runs against a caller-owned simulation instead of an owned one; `external` must outlive the runner. Sim() returns it.
    WeatherRunner(const BiomeRegistry& registry, WeatherSimulation& external) : mRegistry(&registry), mSim(&external) {}

    // The runner holds a pointer to its own simulation, so copying or moving it would dangle.
    WeatherRunner(const WeatherRunner&) = delete;
    WeatherRunner& operator=(const WeatherRunner&) = delete;

    // Initialises the owned simulation, binds `climate` (null = no cycles; not owned, must outlive the runner), computes
    // StartColdness / StartSnowSurvivesSummer from the initial state, then runs exactly `spinupWeeks` weeks (no cap here;
    // the sidecar owns 0..520). Every spin-up week latches the climate evaluated at `climateFreezeDay` (frozen phase), so
    // all weeks carry identical offsets equal to ClimateCycles::Evaluate(climateFreezeDay). Nothing extends the spin-up.
    // Spin-up week i runs at calendar week (startWeekOffset + i): Season = ((w / 13) % 4), weekOfYear = w % 52.
    // Hydrology inputs and influences are the defaults (none). `baseline` is the optional per-cell baseline, as for
    // WeatherSimulation::Initialise, and is applied every week.
    // Returns false, with a logged warning, when Initialise rejects the terrain (inconsistent, empty, no water source,
    // baseline of the wrong length) or `spinupProgress` returns false. After a false return the runner is unusable
    // (IsReady() false, start arrays cleared) until the next successful Start.
    bool Start(const WeatherTerrain& terrain, const WeatherParameters& params, const SeasonalBaselineInput* baseline,
               uint32_t spinupWeeks, Dia::ParallelExecutor::IParallelExecutor& executor, uint32_t startWeekOffset = 0,
               const ClimateCycles* climate = nullptr, uint64_t climateFreezeDay = 0,
               SpinUpProgressFn spinupProgress = nullptr, void* progressContext = nullptr);

    // One live week after Start (or the last StepWeek): season and weekOfYear follow from
    // (startWeekOffset + committed week). The climate is evaluated at `evalDay`. False (nothing runs) when not ready.
    // Pass the day the live step runs on; with evalDay == climateFreezeDay its offsets equal the last spin-up week's (AC 29).
    bool StepWeek(uint64_t evalDay, const WeatherParameters& params, const HydrologyInputs& hydro,
                  const InfluenceSnapshot& influences, Dia::ParallelExecutor::IParallelExecutor& executor,
                  const SeasonalBaselineInput* baseline = nullptr);

    bool                IsReady() const { return mReady; }
    WeatherSimulation&       Sim()       { return *mSim; }
    const WeatherSimulation& Sim() const { return *mSim; }

    // A5's phase-scaled slow-store seed, evaluated at climateFreezeDay before the first spin-up week. Both are
    // deterministic and do not change during spin-up. Out-of-range cell (or not ready) = 0.
    // StartColdness: ClimateCycles::Coldness(cell, climateFreezeDay), 0 with no climate.
    // StartSnowSurvivesSummer: 1 when SeasonalTargetTemperature of the Summer baseline plus the cycle temperature offset
    // at climateFreezeDay stays below params.meltThreshold (snow there never melts), else 0.
    float   StartColdness(uint32_t cell) const { return cell < mStartColdness.Size() ? mStartColdness[cell] : 0.0f; }
    uint8_t StartSnowSurvivesSummer(uint32_t cell) const { return cell < mStartMask.Size() ? mStartMask[cell] : uint8_t(0); }
    // The same data as per-cell arrays (GetStartCellCount() entries; nullptr when not ready), for filling A5's SpinUpStart.
    const float*   StartColdnessArray() const { return mStartColdness.Size() ? &mStartColdness[0u] : nullptr; }
    const uint8_t* StartSnowSurvivesSummerArray() const { return mStartMask.Size() ? &mStartMask[0u] : nullptr; }
    uint32_t       GetStartCellCount() const { return mStartColdness.Size(); }

    uint32_t GetStartWeekOffset() const { return mStartWeekOffset; }
    uint64_t GetClimateFreezeDay() const { return mFreezeDay; }

private:
    void ComputeStartValues(const WeatherParameters& params, const SeasonalBaselineInput* baseline);
    void Fail();

    const BiomeRegistry*  mRegistry;
    WeatherSimulation     mOwnedSim;   // unused when constructed on an external simulation
    WeatherSimulation*    mSim;
    const ClimateCycles*  mClimate = nullptr;
    uint32_t              mStartWeekOffset = 0;
    uint64_t              mFreezeDay = 0;
    bool                  mReady = false;
    Dia::Core::Containers::DynamicArray<float>   mStartColdness;
    Dia::Core::Containers::DynamicArray<uint8_t> mStartMask;
};

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
