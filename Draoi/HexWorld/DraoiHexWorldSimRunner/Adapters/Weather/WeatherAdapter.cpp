#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherAdapter.h>

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherWorldView.h>

#include <DiaObservation/Log/DiaLog.h>
#include <DraoiHexWorldWeather/StormGenesis.h>
#include <DraoiHexWorldWeather/WeatherPresetApply.h>

#include <cstdio>

namespace Draoi::HexWorld::SimRunner::Weather
{
    namespace HW = ::Draoi::HexWorld::Weather;

    namespace
    {
        constexpr uint32_t kWeeksPerSeason = 13;
        constexpr uint32_t kSeasonsPerYear = 4;

        HW::Season SeasonOfCalendarWeek0(uint64_t week0)
        {
            return static_cast<HW::Season>((week0 / kWeeksPerSeason) % kSeasonsPerYear);
        }

        const char* SeasonName(HW::Season s)
        {
            switch (s)
            {
            case HW::Season::Spring: return "Spring";
            case HW::Season::Summer: return "Summer";
            case HW::Season::Autumn: return "Autumn";
            default:                 return "Winter";
            }
        }
    }

    WeatherAdapter::WeatherAdapter(const HW::WeatherParameters& params, const HexWorld::BiomeRegistry& registry,
                                   Dia::ParallelExecutor::IParallelExecutor& capped, IWeatherPresetResolver* presets)
        : mBaseParams(params)
        , mRunParams(params)
        , mRegistry(&registry)
        , mCapped(&capped)
        , mReverse7(7)
        , mPresets(presets)
        , mRunner(registry)
    {
    }

    Dia::ParallelExecutor::IParallelExecutor& WeatherAdapter::Executor()
    {
        if (mExecutor == ExecutorKind::ReverseOrder7)
        {
            return mReverse7;
        }
        return *mCapped;
    }

    bool WeatherAdapter::Start(const BakedWorld& world, const SimParams& /*params*/, const SetupList& setup, const RunConfig& config, AdapterError& err)
    {
        const bool ok = StartRun(world, setup, config, err);
        if (!ok)
        {
            DIA_LOG_WARNING("SimRunner", "WeatherAdapter: run rejected before any week ran: %s", err.message.AsCStr());
        }
        return ok;
    }

    bool WeatherAdapter::StartRun(const BakedWorld& world, const SetupList& setup, const RunConfig& config, AdapterError& err)
    {
        mReady = false;
        mStormPending = false;
        mStepsDone = 0;
        mPlan = WeatherSetupPlan();
        mRunParams = mBaseParams;
        mExecutor = config.executor;

        if (!world.terrain)
        {
            err.message.SetText("weather: the world has no terrain");
            return false;
        }
        const HW::WeatherTerrain* terrain = static_cast<const HW::WeatherTerrain*>(world.terrain->SimData(WeatherSimKind()));
        if (terrain == nullptr)
        {
            err.message.SetText("weather: the world carries no weather terrain");
            return false;
        }

        // Validate first (nothing is simulated or mutated until the whole list is accepted).
        WeatherSetupPlan plan;
        if (!ParseWeatherSetup(setup, config, world.terrain->CellCount(), plan, err))
        {
            return false;
        }

        const HW::WeatherPreset* preset = nullptr;
        const CellSelectorSet* resolved = nullptr;
        if (plan.info.hasPreset)
        {
            if (mPresets == nullptr)
            {
                err.message.SetText("weather: a preset step needs a preset resolver and none was given");
                return false;
            }
            AdapterError resolveErr;
            if (!mPresets->Resolve(plan.presetId, *terrain, preset, resolved, resolveErr) || preset == nullptr || resolved == nullptr)
            {
                char buf[256];
                std::snprintf(buf, sizeof buf, "weather: unknown or unresolvable preset '%s'%s%s", plan.presetId.AsChar(),
                              resolveErr.message.Length() > 0 ? ": " : "", resolveErr.message.AsCStr());
                err.message.SetText(buf);
                return false;
            }
            if (!plan.info.hasStartWeekOffset)
            {
                plan.info.startWeekOffset = static_cast<uint32_t>(preset->season) * kWeeksPerSeason;   // the preset's season start
            }
            else if (SeasonOfCalendarWeek0(plan.info.startWeekOffset) != preset->season)
            {
                char buf[256];
                std::snprintf(buf, sizeof buf, "weather: start week offset %u is in %s but preset '%s' starts in %s",
                              plan.info.startWeekOffset, SeasonName(SeasonOfCalendarWeek0(plan.info.startWeekOffset)),
                              plan.presetId.AsChar(), SeasonName(preset->season));
                err.message.SetText(buf);
                return false;
            }
        }

        for (unsigned int i = 0; i < plan.params.Size(); ++i)
        {
            ApplyWeatherSetupParameter(plan.params[i].key.AsCStr(), plan.params[i].value, mRunParams);   // validated above
        }

        if (!mRunner.Start(*terrain, mRunParams, nullptr, config.spinUpWeeks, Executor(), plan.info.startWeekOffset))
        {
            err.message.SetText("weather: the simulation rejected the terrain (inconsistent, empty, or no water source)");
            return false;
        }

        if (preset != nullptr)
        {
            const HW::PresetResult applied = HW::ApplyPreset(mRunner.Sim(), *preset, mRunParams, *mRegistry, *resolved);
            if (!applied.ok)
            {
                char buf[256];
                std::snprintf(buf, sizeof buf, "weather: preset '%s' rejected at %s: %s", plan.presetId.AsChar(),
                              applied.error.key.AsCStr(), applied.error.reason.AsCStr());
                err.message.SetText(buf);
                return false;
            }
        }

        mInfluences.Clear();
        if (plan.info.stormIsInfluence)
        {
            if (mCatalogue == nullptr || mCatalogue->Find(Dia::Core::StringCRC("storm")) == nullptr)
            {
                err.message.SetText("weather: a storm influence step needs an influence catalogue with a 'storm' kind (SetInfluenceCatalogue)");
                DIA_LOG_WARNING("SimRunner", "WeatherAdapter: a storm influence step has no influence catalogue with a 'storm' kind");
                return false;
            }
        }
        mPlan = plan;
        mTerrain = terrain;
        mStormPending = plan.info.hasStorm;
        mGenesisRejectLogged = false;
        mReady = true;
        return true;
    }

    bool WeatherAdapter::StepWeek(AdapterError& err)
    {
        if (!mReady)
        {
            err.message.SetText("weather: StepWeek before a successful Start");
            DIA_LOG_WARNING("SimRunner", "WeatherAdapter: StepWeek called before a successful Start");
            return false;
        }
        const uint32_t week = mStepsDone + 1;
        if (mStormPending && week == mPlan.info.stormStartWeek && mPlan.info.stormIsInfluence)
        {
            HW::InfluenceDesc desc;
            desc.kind = Dia::Core::StringCRC("storm");
            desc.source.system = Dia::Core::StringCRC("weather_adapter");
            desc.region.isCircle = true;
            desc.region.centre = mPlan.info.stormSpawnCell;
            desc.region.radius = static_cast<uint16_t>(mPlan.info.stormRadius);
            desc.strength = mPlan.info.stormIntensity;
            desc.lifetimeWeeks = 1;
            const uint32_t cellCount = mTerrain != nullptr ? mTerrain->width * mTerrain->height : 0u;
            const HW::InfluenceResult added = mInfluences.Add(desc, mStepsDone * 7u, HW::RulesFrom(mRunParams), *mCatalogue, cellCount, true);
            if (!added.Ok())
            {
                char buf[160];
                std::snprintf(buf, sizeof buf, "weather: the storm influence was rejected (%s)", HW::InfluenceRejectReasonName(added.reason));
                err.message.SetText(buf);
                DIA_LOG_WARNING("SimRunner", "WeatherAdapter: the storm influence was rejected at week %u (%s)", week,
                                HW::InfluenceRejectReasonName(added.reason));
                return false;
            }
            mStormPending = false;
        }
        else if (mStormPending && week == mPlan.info.stormStartWeek)
        {
            HW::WeatherForcing storm;
            storm.kind = HW::ForcingKind::PressureHold;
            storm.cell = mPlan.info.stormSpawnCell;
            storm.cellSet = HW::kNoCellSet;
            storm.value = mPlan.info.stormIntensity;
            storm.weeksRemaining = static_cast<uint16_t>(mPlan.info.holdWeeks);
            if (!mRunner.Sim().AddForcing(storm))
            {
                err.message.SetText("weather: the simulation refused the storm forcing");
                DIA_LOG_WARNING("SimRunner", "WeatherAdapter: the simulation refused the storm forcing at week %u", week);
                return false;
            }
            mStormPending = false;
        }
        // Living Weather: the run's own storms (source "weather"), added before the book is latched. Needs the kind catalogue
        // (a run without one has no genesis). The spin-up above never runs this, so a run starts calm.
        if (mRunParams.stormGenesisEnabled && mCatalogue != nullptr && mTerrain != nullptr)
        {
            const uint64_t stepDay = (static_cast<uint64_t>(mRunner.GetStartWeekOffset()) + mRunner.Sim().GetCommittedWeek()) * 7u;
            const HW::StormGenesis::StepResult genesis = HW::StormGenesis::AddForStep(
                mInfluences, *mCatalogue, mRunner.Sim().Fields(), *mTerrain, mRunParams, stepDay, mStepsDone * 7u, true);
            if (genesis.rejected > 0 && !mGenesisRejectLogged)
            {
                mGenesisRejectLogged = true;
                DIA_LOG_WARNING("SimRunner", "WeatherAdapter: %u genesis storms refused at week %u (%s); logged once",
                                genesis.rejected, week, HW::InfluenceRejectReasonName(genesis.firstReject));
            }
        }
        const HW::HydrologyInputs noHydro;
        const HW::InfluenceSnapshot noInfluences;
        const bool anyInfluence = mInfluences.Count() != 0;
        if (anyInfluence) { mInfluences.LatchInto(mSnapshot); }
        if (!mRunner.StepWeek(0, mRunParams, noHydro, anyInfluence ? mSnapshot : noInfluences, Executor()))
        {
            err.message.SetText("weather: the runner is not ready");
            return false;
        }
        if (anyInfluence) { mInfluences.Age((mStepsDone + 1u) * 7u); }
        ++mStepsDone;
        return true;
    }

    std::shared_ptr<const void> WeatherAdapter::RunData() const
    {
        if (!mReady)
        {
            return nullptr;
        }
        // One heap object owns the copies; the view points into it, so the trace's shared_ptr keeps everything alive.
        struct Snapshot
        {
            ::Draoi::HexWorld::Weather::WeatherParameters params;
            WeatherSetupInfo                              info;
            WeatherRunData                                view;
        };
        auto snap = std::make_shared<Snapshot>();
        snap->params = mRunParams;
        snap->info = mPlan.info;
        snap->view.terrain = mTerrain;
        snap->view.params = &snap->params;
        snap->view.setup = &snap->info;
        return std::shared_ptr<const void>(snap, &snap->view);
    }

    void WeatherAdapter::CommittedLayers(RecordingTrace& trace)
    {
        if (!mReady)
        {
            return;
        }
        const HW::WeatherFields& fields = mRunner.Sim().Fields();
        const uint32_t count = fields.CellCount();
        for (uint32_t i = 0; i < kWeatherLayerCount; ++i)
        {
            trace.AppendLayer(WeatherLayerId(i), kWeatherLayerNames[i], WeatherLayerValues(fields, i), count);
        }
    }

    StepProfile WeatherAdapter::GetLastProfile() const
    {
        StepProfile profile;
        if (mReady)
        {
            const HW::WeatherStepProfile& p = mRunner.Sim().GetLastProfile();
            profile.cpuMs = static_cast<double>(p.totalCpuMicros) / 1000.0;
            profile.rangeCount = p.lastRangeCount;
        }
        return profile;
    }

    uint32_t WeatherAdapter::CalendarWeekOfPublishedWeek(uint32_t week) const
    {
        return mPlan.info.startWeekOffset + mPlan.info.spinUpWeeks + week;
    }

    HW::Season WeatherAdapter::SeasonOfPublishedWeek(uint32_t week) const
    {
        return SeasonOfCalendarWeek0(static_cast<uint64_t>(mPlan.info.startWeekOffset) + mPlan.info.spinUpWeeks + (week > 0 ? week - 1 : 0));
    }
}
