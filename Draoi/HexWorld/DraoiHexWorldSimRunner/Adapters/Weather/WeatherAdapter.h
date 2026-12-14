// WeatherAdapter: the IWorldSimAdapter over DraoiHexWorldWeather's WeatherRunner. Applies a run's setup (start-week offset,
// preset, parameter overrides, storm hold and release, executor), steps published weeks and records the ten committed weather
// layers. Synchronous, no global state; one instance runs one run at a time and gives the same results on every reuse.
#pragma once

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherLayerIds.h>
#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherRunData.h>
#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherSetup.h>
#include <DraoiHexWorldSimRunner/WorldSimAdapter.h>

#include <DiaParallelExecutor/IParallelExecutor.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestExecutors.h>
#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <DraoiHexWorldWeather/WeatherParameters.h>
#include <DraoiHexWorldWeather/WeatherPreset.h>
#include <DraoiHexWorldWeather/WeatherRunner.h>

#include <memory>

namespace Draoi::HexWorld
{
    class BiomeRegistry;
}

namespace Draoi::HexWorld::SimRunner::Weather
{
    // Finds a preset and resolves its selectors over the world's terrain. Preset files and selector resolution are game
    // content, so the caller supplies this. Both outputs must stay valid until the next call or the end of the run.
    class IWeatherPresetResolver
    {
    public:
        virtual ~IWeatherPresetResolver() = default;
        virtual bool Resolve(Dia::Core::StringCRC presetId, const ::Draoi::HexWorld::Weather::WeatherTerrain& terrain,
                             const ::Draoi::HexWorld::Weather::WeatherPreset*& preset,
                             const ::Draoi::HexWorld::CellSelectorSet*& resolved, AdapterError& err) = 0;
    };

    class WeatherAdapter final : public IWorldSimAdapter
    {
    public:
        // `params` are the sidecar-bound parameters (no compiled fallback); copied. `registry` and `capped` must outlive the
        // adapter. `capped` runs ExecutorKind::Capped; ExecutorKind::ReverseOrder7 uses the weather package's deterministic
        // reverse-order 7-range executor. `presets` may be null (a preset step then fails the run).
        WeatherAdapter(const ::Draoi::HexWorld::Weather::WeatherParameters& params, const ::Draoi::HexWorld::BiomeRegistry& registry,
                       Dia::ParallelExecutor::IParallelExecutor& capped, IWeatherPresetResolver* presets = nullptr);

        Dia::Core::StringCRC SimKind() const override { return WeatherSimKind(); }
        bool Start(const BakedWorld& world, const SimParams& params, const SetupList& setup, const RunConfig& config, AdapterError& err) override;
        bool StepWeek(AdapterError& err) override;
        void CommittedLayers(RecordingTrace& trace) override;
        StepProfile GetLastProfile() const override;
        // A snapshot of the run just started (terrain, parameters after overrides, setup info) as a WeatherRunData; null before
        // a successful Start. Shared with the trace, so it outlives later runs of this adapter.
        std::shared_ptr<const void> RunData() const override;

        // The influence kind catalogue a weather.storm_influence step draws its "storm" row from (the shipped
        // influence_kinds.json in game use). Not owned; must outlive the runs that use it. A run with a storm influence
        // step and no catalogue fails Start.
        void SetInfluenceCatalogue(const ::Draoi::HexWorld::Weather::InfluenceKindCatalogue* catalogue) { mCatalogue = catalogue; }

        // Observations of the current (or last started) run; valid after a successful Start.
        bool                     IsReady() const { return mReady; }
        const WeatherSetupInfo&  SetupInfo() const { return mPlan.info; }
        const ::Draoi::HexWorld::Weather::WeatherParameters& RunParameters() const { return mRunParams; }   // after setup overrides
        const ::Draoi::HexWorld::Weather::WeatherSimulation& Sim() const { return mRunner.Sim(); }
        uint32_t                 StepsDone() const { return mStepsDone; }
        // 1-based calendar week of published week `week` (1-based): startWeekOffset + spin-up + week. The first published week of
        // a run with spin-up N and offset 0 is calendar week N + 1.
        uint32_t                 CalendarWeekOfPublishedWeek(uint32_t week) const;
        ::Draoi::HexWorld::Weather::Season SeasonOfPublishedWeek(uint32_t week) const;

    private:
        Dia::ParallelExecutor::IParallelExecutor& Executor();
        bool StartRun(const BakedWorld& world, const SetupList& setup, const RunConfig& config, AdapterError& err);

        ::Draoi::HexWorld::Weather::WeatherParameters mBaseParams;
        ::Draoi::HexWorld::Weather::WeatherParameters mRunParams;
        const ::Draoi::HexWorld::BiomeRegistry*       mRegistry;
        Dia::ParallelExecutor::IParallelExecutor*     mCapped;
        ::Draoi::HexWorld::Weather::Testing::ReverseRangeExecutor mReverse7;
        IWeatherPresetResolver*                       mPresets;
        ::Draoi::HexWorld::Weather::WeatherRunner     mRunner;

        const ::Draoi::HexWorld::Weather::WeatherTerrain* mTerrain = nullptr;   // the started run's terrain (world-owned)
        WeatherSetupPlan mPlan;
        ExecutorKind     mExecutor = ExecutorKind::Capped;
        bool             mReady = false;
        bool             mStormPending = false;
        bool             mGenesisRejectLogged = false;
        uint32_t         mStepsDone = 0;
        const ::Draoi::HexWorld::Weather::InfluenceKindCatalogue* mCatalogue = nullptr;
        ::Draoi::HexWorld::Weather::InfluenceBook      mInfluences;   // the run's influences (a storm influence step lands here)
        ::Draoi::HexWorld::Weather::InfluenceSnapshot  mSnapshot;
    };
}
