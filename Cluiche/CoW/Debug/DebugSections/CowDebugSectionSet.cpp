// Heavy owner headers first: RandomStream.h (via WorldGenerationModule.h) breaks if a windows min/max macro is already defined.
#include "World/WorldGen/WorldGenerationModule.h"
#include "Debug/DebugSections/CowDebugSectionSet.h"

#ifdef DIA_DEBUG

#include "Debug/DebugSections/ClockSection.h"
#include "Debug/DebugSections/ViewerSection.h"
#include "Debug/DebugSections/WorldSection.h"
#include "Testbeds/WeatherTestbed/WeatherTestbedCardSection.h"
#include "Game/GameSpeed/GameSpeedControllerModule.h"
#include "World/AssetBundle/HexWorldAssetBundleModule.h"
#include "World/Weather/WeatherModule.h"
#include <DraoiHexWorld/WorldStructure.h>
#include <DraoiHexWorldTerrain/WorldGenSession.h>
#include <DiaAttribute/ParameterFile.h>
#include "World/WorldGen/WorldGenerationModule.h"
#include "World/WorldStep/WorldStepModule.h"
#include <DiaObservation/Log/DiaLog.h>

namespace CoW { namespace DebugSections {

void CowDebugSectionSet::Start(Dia::VisualDebugger::DebugSectionRegistry& registry, SetResolverFn setResolver, const Owners& owners)
{
    if (mRegistry)
    {
        DIA_LOG_WARNING("CoW", "CowDebugSectionSet: Start called twice, ignored");
        return;
    }
    mRegistry = &registry;
    mSetResolver = std::move(setResolver);
    AddOwnerParamSources(owners);
    AddSections(owners);
    if (mSetResolver)
    {
        mSetResolver(&mResolver);
    }
}

void CowDebugSectionSet::SetViewerDomain(Dia::CellLayers::CellLayerViewerDomain* domain, IWorldGenView* view)
{
    if (domain == mViewerDomain && view == mViewerView)
    {
        return;
    }
    mViewerDomain = domain;
    mViewerView = domain ? view : nullptr;
    if (!mRegistry)
    {
        return;   // not started: Start registers it
    }
    RemoveViewerSection();
    if (mViewerDomain)
    {
        Add(std::make_unique<ViewerSection>(*mViewerDomain, mViewerView));
    }
}

void CowDebugSectionSet::RemoveViewerSection()
{
    const Dia::Core::StringCRC id(ViewerSection::kId);
    for (auto it = mSections.begin(); it != mSections.end(); ++it)
    {
        if ((*it)->GetId() == id)
        {
            mRegistry->Unregister(id);
            mSections.erase(it);
            return;
        }
    }
}

void CowDebugSectionSet::Stop()
{
    mViewerDomain = nullptr;
    mViewerView = nullptr;
    if (!mRegistry)
    {
        return;
    }
    if (mTiming)
    {
        mTiming->Stop();   // removes its contributions and row values while the health section still exists
        mTiming.reset();
    }
    for (const auto& section : mSections)
    {
        mRegistry->Unregister(section->GetId());
    }
    mHealth = nullptr;
    mSections.clear();
    RemoveOwnerParamSources();
    if (mSetResolver)
    {
        mSetResolver(nullptr);
    }
    mSetResolver = nullptr;
    mRegistry = nullptr;
}

void CowDebugSectionSet::Update()
{
    if (mTiming)
    {
        mTiming->Update();
    }
}

void CowDebugSectionSet::Detach()
{
    mViewerDomain = nullptr;
    mViewerView = nullptr;
    if (mTiming)
    {
        mTiming->Stop();
        mTiming.reset();
    }
    mHealth = nullptr;
    mSections.clear();
    RemoveOwnerParamSources();
    mSetResolver = nullptr;
    mRegistry = nullptr;
}

void CowDebugSectionSet::AddOwnerParamSources(const Owners& owners)
{
    if (owners.stepBudgetSidecarText.empty()) { mStepBudget.LoadFromAlias(); }
    else { mStepBudget.Load(owners.stepBudgetSidecarText); }
    mParams.Add(&mStepBudget, [this]() { return mStepBudget.File(); });
    // Accessors, not pointers: WorldGenerationModule keeps its file for its lifetime but WeatherStage replaces its file on a
    // (re)load, so the file is fetched at each query. A null (nothing loaded) contributes nothing.
    if (owners.worldGen)
    {
        const WorldGenerationModule* wg = owners.worldGen;
        mWorldGenParamToken = wg;
        mParams.Add(mWorldGenParamToken, [wg]() { return wg->GetParamFile(); });
    }
    if (owners.weather)
    {
        WeatherModule* weather = owners.weather;
        mWeatherParamToken = weather;
        mParams.Add(mWeatherParamToken, [weather]() -> const Dia::Attribute::ParameterFile* { return weather->GetStage().ParameterFile(); });
    }
}

void CowDebugSectionSet::RemoveOwnerParamSources()
{
    mParams.Remove(&mStepBudget);
    if (mWorldGenParamToken) { mParams.Remove(mWorldGenParamToken); mWorldGenParamToken = nullptr; }
    if (mWeatherParamToken) { mParams.Remove(mWeatherParamToken); mWeatherParamToken = nullptr; }
}

bool CowDebugSectionSet::Add(std::unique_ptr<Dia::VisualDebugger::ISection> section)
{
    if (!mRegistry->Register(*section))
    {
        DIA_LOG_ERROR("CoW", "CowDebugSectionSet: section 0x%08x rejected by the registry (duplicate id)",
                      static_cast<unsigned>(section->GetId().Value()));
        return false;
    }
    mSections.push_back(std::move(section));
    return true;
}

void CowDebugSectionSet::AddSections(const Owners& owners)
{
    if (owners.testbedStats)
    {
        Add(std::make_unique<WeatherTestbedCardSection>(owners.testbedStats, owners.testbedPost));
    }
    if (owners.gameSpeed)
    {
        GameSpeedControllerModule* gs = owners.gameSpeed;
        auto step = [gs](ClockStepUnit unit) -> bool
        {
            uint32_t days = 1;
            switch (unit)
            {
            case ClockStepUnit::Day:    days = 1; break;
            case ClockStepUnit::Week:   days = static_cast<uint32_t>(CoW::kDaysPerWeek); break;
            case ClockStepUnit::Season: days = static_cast<uint32_t>(CoW::kDaysPerSeason); break;
            case ClockStepUnit::Year:   days = static_cast<uint32_t>(CoW::kDaysPerYear); break;
            }
            return gs->RequestManualAdvance(days);
        };
        Add(std::make_unique<ClockSection>(*owners.gameSpeed, owners.worldStep, step));
    }
    if (owners.worldBundle)
    {
        // cells: the world in memory (WorldGenerationModule) when that owner is present, else unknown (null). The launch
        // rows come from the host's provider (preset only today; scenario / watch / mode have no runtime source).
        std::function<int()> cells;
        if (owners.worldGen)
        {
            const WorldGenerationModule* wg = owners.worldGen;
            cells = [wg]() {
                const Draoi::HexWorld::WorldStructure* world = wg->GetCurrentWorld();
                return world ? world->CellCount() : -1;
            };
        }
        Add(std::make_unique<WorldSection>(*owners.worldBundle, std::move(cells), owners.launch, owners.worldAugment));
    }
    if (owners.worldStep || owners.worldGen)
    {
        // A stage with a worldGen owner but no WorldStep (the WorldGen testbed) still gets the section for the S-1 stage-timing
        // rows: no step source, so step_ms reads 0 and the health state reads "unknown".
        // budget_ms comes from the per-size StepBudget parameter file (<= 0 = none known, reads null). The size label
        // is the loaded bundle's terrain size, else the size of the world in memory.
        HexWorldAssetBundleModule* bundle = owners.worldBundle;
        const WorldGenerationModule* wg = owners.worldGen;
        auto sizeName = [bundle, wg]() -> std::string {
            if (bundle)
            {
                if (IHexWorldAssetBundleApi* api = bundle->Api())
                {
                    const std::string s = api->Describe().terrainSize;
                    if (!s.empty()) { return s; }
                }
            }
            if (wg && wg->GetCurrentWorld())
            {
                const Draoi::HexWorld::GridDimensions dims = wg->GetSession().Dimensions();
                const Draoi::HexWorld::WorldSize sizes[] = { Draoi::HexWorld::WorldSize::Small, Draoi::HexWorld::WorldSize::Standard, Draoi::HexWorld::WorldSize::Large };
                for (Draoi::HexWorld::WorldSize size : sizes)
                {
                    const Draoi::HexWorld::GridDimensions d = Draoi::HexWorld::WorldSizeDimensions(size);
                    if (d.width == dims.width && d.height == dims.height) { return Draoi::HexWorld::WorldSizeName(size); }
                }
            }
            return std::string();
        };
        auto budgetMs = [this, sizeName]() { return mStepBudget.BudgetMs(sizeName()); };
        std::unique_ptr<HealthSection> health;
        if (owners.worldStep)
        {
            health = std::make_unique<HealthSection>(*owners.worldStep, sizeName, budgetMs, *mRegistry);
        }
        else
        {
            HealthSource source;
            source.sizeName = sizeName;
            source.budgetMs = budgetMs;
            health = std::make_unique<HealthSection>(std::move(source), *mRegistry);
        }
        HealthSection* raw = health.get();
        if (Add(std::move(health)))
        {
            mHealth = raw;
        }
    }
    if (mViewerDomain)
    {
        Add(std::make_unique<ViewerSection>(*mViewerDomain, mViewerView));   // runtime source set before Start
    }
    if (mHealth && owners.worldGen)
    {
        auto timing = std::make_unique<WorldGenTimingContributor>(*mRegistry, *mHealth, *owners.worldGen);
        timing->Start();
        mTiming = std::move(timing);
    }
}

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
