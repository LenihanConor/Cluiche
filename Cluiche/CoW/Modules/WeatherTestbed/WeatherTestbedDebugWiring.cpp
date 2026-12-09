#include "WeatherTestbedDebugWiring.h"

#include <Modules/WeatherDebug/WeatherDebugDomain.h>
#include <Shared/World/WorldSimNames.h>

#include <DiaCellHistory/CellHistoryRecorder.h>
#include <DiaObservation/Log/DiaLog.h>

namespace CoW {

namespace { constexpr const char* kLog = "WeatherTestbed"; }

//-----------------------------------------------------------------------------
bool WeatherTestbedDebugWiring::Wire(const Targets& targets, const Hosts& hosts)
{
    mTargets = targets;
    mHosts = hosts;

    // Seams that need no collaborator beyond what the module hands in: the day provider and the selector resolver.
    if (!mSeamsWired && targets.commands != nullptr)
    {
        if (hosts.day)
        {
            targets.commands->SetDayProvider([this]() { return mHosts.day ? mHosts.day() : Debug::ParamDayInfo(); });
        }
        else { DIA_LOG_WARNING(kLog, "WeatherTestbed: no day provider, cow.weather replies carry no effectiveDay/visibleDay"); }
        // The selector set follows the loaded world, so it is looked up on every call; none means the selector is unknown.
        targets.commands->SetSelectorResolver(
            [this](const char* name, Dia::Core::Containers::DynamicArray<uint32_t>& cells)
            {
                const Draoi::HexWorld::CellSelectorSet* set = mHosts.selectors ? mHosts.selectors() : nullptr;
                if (set == nullptr) { return false; }
                const int selector = set->FindSelector(Dia::Core::StringCRC(name));
                if (selector < 0) { return false; }
                const uint32_t index = static_cast<uint32_t>(selector);
                const uint32_t count = set->ResolvedCount(index);
                const uint32_t* resolved = set->ResolvedCells(index);
                for (uint32_t i = 0; i < count; ++i) { cells.Add(resolved[i]); }
                return true;
            });
        if (!hosts.selectors) { DIA_LOG_WARNING(kLog, "WeatherTestbed: no cell selector source, wind set_region selectors will not resolve"); }
        mSeamsWired = true;
    }

    // The recorder is created lazily by CellHistoryModule, so these pieces wire on a later call.
    if (mSink == nullptr && hosts.recorder != nullptr)
    {
        const Dia::Core::StringCRC precipitation(World::LayerId("weather", "precipitation").c_str());
        mSink.reset(new WeatherDebug::RecorderEventSink(*hosts.recorder));
        mHistory.reset(new Weather::PrecipitationHistoryAdapter(*hosts.recorder, precipitation));
        if (targets.events != nullptr)
        {
            targets.events->SetEventSink(mSink.get());
            targets.events->SetHistoryProvider(mHistory.get());
        }
        if (targets.commands != nullptr) { targets.commands->SetHistoryProvider(mHistory.get()); }
    }

#ifdef DIA_DEBUG
    if (!mDomainWired && targets.domain != nullptr)
    {
        if (!hosts.attach || !hosts.registerDomain)
        {
            if (!mDomainWarned)
            {
                DIA_LOG_WARNING(kLog, "WeatherTestbed: state relay / visual debugger unavailable - Weather card not shown");
                mDomainWarned = true;
            }
        }
        else
        {
            Dia::VisualDebugger::IDebugDomain* adapter = hosts.attach(*targets.domain);
            if (adapter == nullptr)
            {
                if (!mDomainWarned)
                {
                    DIA_LOG_WARNING(kLog, "WeatherTestbed: DomainStateRelay has no free slot - Weather card not shown");
                    mDomainWarned = true;
                }
            }
            else
            {
                hosts.registerDomain(*adapter);
                mAdapter = adapter;
                mDomainWired = true;
                DIA_LOG_INFO(kLog, "WeatherTestbed: Weather card registered with the visual debugger");
            }
        }
    }
    const bool domainDone = targets.domain == nullptr || mDomainWired;
#else
    const bool domainDone = true;
#endif
    return mSeamsWired && domainDone && mSink != nullptr;
}

//-----------------------------------------------------------------------------
void WeatherTestbedDebugWiring::Unwire()
{
#ifdef DIA_DEBUG
    // Registry first (it is read on Main), then the relay slot, then the domain's owner may stop.
    if (mDomainWired && mTargets.domain != nullptr)
    {
        if (mAdapter != nullptr && mHosts.unregisterDomain) { mHosts.unregisterDomain(*mAdapter); }
        if (mHosts.detach) { mHosts.detach(*mTargets.domain); }
    }
    mAdapter = nullptr;
#endif
    mDomainWired = false;
    mDomainWarned = false;

    if (mTargets.events != nullptr)
    {
        mTargets.events->SetEventSink(nullptr);
        mTargets.events->SetHistoryProvider(nullptr);
    }
    if (mTargets.commands != nullptr)
    {
        mTargets.commands->SetHistoryProvider(nullptr);
        mTargets.commands->SetSelectorResolver(nullptr);
        mTargets.commands->SetDayProvider(nullptr);
    }
    mHistory.reset();
    mSink.reset();
    mSeamsWired = false;
    mTargets = Targets();
    mHosts = Hosts();
}

} // namespace CoW
