// Heavy owner headers first: RandomStream.h (via WorldGenerationModule.h) breaks if a windows min/max macro is already defined.
#include "Modules/WorldGen/WorldGenerationModule.h"
#include "Modules/DebugSections/CowDebugSectionSet.h"

#ifdef DIA_DEBUG

#include "Modules/DebugSections/ClockSection.h"
#include "Modules/DebugSections/ViewerSection.h"
#include "Modules/DebugSections/WorldSection.h"
#include "Modules/GameSpeed/GameSpeedControllerModule.h"
#include "Modules/HexWorldAssetBundle/HexWorldAssetBundleModule.h"
#include "Modules/WorldGen/WorldGenerationModule.h"
#include "Modules/WorldStep/WorldStepModule.h"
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
    AddSections(owners);
    if (mSetResolver)
    {
        mSetResolver(&mResolver);
    }
}

void CowDebugSectionSet::SetViewerDomain(Dia::CellLayers::CellLayerViewerDomain* domain)
{
    if (domain == mViewerDomain)
    {
        return;
    }
    mViewerDomain = domain;
    if (!mRegistry)
    {
        return;   // not started: Start registers it
    }
    RemoveViewerSection();
    if (mViewerDomain)
    {
        Add(std::make_unique<ViewerSection>(*mViewerDomain));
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
    if (mTiming)
    {
        mTiming->Stop();
        mTiming.reset();
    }
    mHealth = nullptr;
    mSections.clear();
    mSetResolver = nullptr;
    mRegistry = nullptr;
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
        // cellCount and launch providers have no source yet: the cells / preset / scenario / watch / mode rows stay unknown.
        Add(std::make_unique<WorldSection>(*owners.worldBundle, std::function<int()>(), WorldLaunchProvider()));
    }
    if (owners.worldStep)
    {
        // No per-size step budget exists anywhere: budget_ms reads null. Size name is empty until a source exists.
        auto health = std::make_unique<HealthSection>(*owners.worldStep, std::function<std::string()>(),
                                                      []() { return 0.0; }, *mRegistry);
        HealthSection* raw = health.get();
        if (Add(std::move(health)))
        {
            mHealth = raw;
        }
    }
    if (mViewerDomain)
    {
        Add(std::make_unique<ViewerSection>(*mViewerDomain));   // runtime source set before Start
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
