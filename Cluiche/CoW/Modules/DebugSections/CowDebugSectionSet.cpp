#include "Modules/DebugSections/CowDebugSectionSet.h"

#ifdef DIA_DEBUG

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

void CowDebugSectionSet::Stop()
{
    if (!mRegistry)
    {
        return;
    }
    for (const auto& section : mSections)
    {
        mRegistry->Unregister(section->GetId());
    }
    mSections.clear();
    if (mSetResolver)
    {
        mSetResolver(nullptr);
    }
    mSetResolver = nullptr;
    mRegistry = nullptr;
}

void CowDebugSectionSet::Detach()
{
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
    (void)owners;
    // Tasks 5-8: one line per section, e.g.
    //     if (owners.gameSpeed) Add(std::make_unique<ClockSection>(*owners.gameSpeed));
}

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
